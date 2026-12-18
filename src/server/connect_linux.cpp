#ifndef _WIN32


#include "server/connect.hpp"

#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <sys/epoll.h>
#include <stdexcept>
#include <system_error>
#include <errno.h>
#include <csignal>
#include <signal.h>
#include <syslog.h>
#include <string>
#include <cstring>
#include <vector>
#include <array>
#include <algorithm>
#include <functional>
#include <utility>


namespace {
    #include <common/connect_protocol.hpp>
    constexpr int ERROR = -1;
    constexpr int MAX_EVENT = 1024;
    constexpr uint32_t HEADER_SIZE = connect_protocol::HEADER_SIZE;
    constexpr uint32_t MAX_PACKET_SIZE = connect_protocol::MAX_PACKET_SIZE;
    constexpr uint32_t MAX_TEMP_BUFFER_SIZE = 1024 * 4; // 4 Кб 

    void set_running(int){
        running = false;
    }

    void set_sig();

    std::string get_IP(const ClientConnection& client_data);
    
    void client_del(const SocketType epoll_fd, const SocketType client_fd, const char* massage, const char* IP);

    void listen_process(SocketType epoll_fd, SocketType listen_fd, std::map<SocketType, ClientConnection>& clients);

    bool bad_bytes(ssize_t bytes, SocketType epoll_fd, SocketType client_fd,const char* IP, std::map<SocketType, ClientConnection>& clients);
}

Server::Server(int port, RequestHandler handler)
    : port_(port), handler_(std::move(handler)){
        if (!handler_) throw std::invalid_argument("Empty request handler");
}

void Server::Start(){
    running = true;
    set_sig();
    listen_fd_ = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, IPPROTO_TCP); //Не блокирующий на TCP, не даёт доступ к сокетам другим программам
    if (listen_fd_ == BAD_SOCKET){
        throw std::system_error(errno, std::generic_category(), "Socket creation failed");
    }
    
    int opt = 1;
    if (setsockopt(listen_fd_, SOL_SOCKET,SO_REUSEADDR, &opt, sizeof(opt)) == ERROR){ //Разрешаем перезапуск на том де порту
        throw std::system_error(errno, std::generic_category(), "Failed to set SO_REUSEADDR");
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port_);
    if(bind(listen_fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == ERROR){
        throw std::system_error(errno, std::generic_category(), "Socket bind failed on port " + std::to_string(port_));
    }
    
    if (listen(listen_fd_, SOMAXCONN) == ERROR){
        throw std::system_error(errno, std::generic_category(), "Listen socket failed");
    }
    
    epoll_fd_ = epoll_create1(EPOLL_CLOEXEC);
    if (epoll_fd_ == BAD_SOCKET){
        throw std::system_error(errno, std::generic_category(), "Epoll creation failed");
    }
    epoll_event event{};
    event.events = EPOLLIN; //Ждём от очереди входящих событий
    event.data.fd = listen_fd_;
    if (epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, listen_fd_, &event) == ERROR){
        throw std::system_error(errno, std::generic_category(), "Epoll add listen failed");
    }

    
}

void Server::Run(){
    std::array<epoll_event, MAX_EVENT> events{};
    sigset_t empty_mask;
    sigemptyset(&empty_mask);

    while (running){
        int num_events = epoll_pwait(epoll_fd_, events.data(), static_cast<int>(events.size()), -1, &empty_mask);
        if (!running) break;
        if (num_events == ERROR){
            if (errno == EINTR) continue;   //Вызовится функция реагирующая на сигналы и поставит ranning = false
            throw std::system_error(errno, std::generic_category(), "Epoll pwait failed");
        }
        for (int i = 0; i < num_events; i++){
            if (events[i].data.fd == listen_fd_){   //Значит в очереди новые клиенты
                listen_process(epoll_fd_, listen_fd_, clients_);
                continue;
            }

            //Обработка клиентов
            SocketType client_fd = events[i].data.fd;
            ClientConnection* client_data;
            if (auto it = clients_.find(client_fd); it != clients_.end()){
                client_data = &it->second;
            } else {
                syslog(LOG_WARNING, "Invalid descriptor in processing clients: fd=%d", client_fd);
                continue;
            }
                
            //Сбор первых 4 байт - размера сообщения
            if (client_data->state == ClientState::kReadHeader){
                std::array<char, MAX_TEMP_BUFFER_SIZE> temp;
                size_t need = HEADER_SIZE - client_data->buffer.size();
                ssize_t bytes = recv(client_fd, temp.data(), std::min(temp.size(), need), 0);
                if(bad_bytes(bytes, epoll_fd_, client_fd, get_IP(*client_data).c_str(), clients_)){
                    continue;
                }
                //Байты есть
                client_data->buffer.append(temp.data(), bytes);
                if (client_data->buffer.size() < HEADER_SIZE){ // Пока что не хватает байт
                    continue;
                }
                //Если 4 байта пришло, узнаём длину сообщения
                std::memcpy(&client_data->size, client_data->buffer.data(), HEADER_SIZE);
                client_data->size = ntohl(client_data->size);
                if (client_data->size  == 0 || client_data->size  > MAX_PACKET_SIZE){  // Очень странный, неподходящий пакет
                    client_del(epoll_fd_, client_fd, "Del client (Bad packet): IP=%s", get_IP(*client_data).c_str());
                    clients_.erase(client_fd);
                    close(client_fd);
                    continue;
                }
                client_data->state = ClientState::kReadBody;
            }

            //Сбор всего сообщения и обработка
            if (client_data->state == ClientState::kReadBody){
                std::array<char, MAX_TEMP_BUFFER_SIZE> temp;
                size_t need = (HEADER_SIZE + client_data->size) - client_data->buffer.size();
                ssize_t bytes = recv(client_fd, temp.data(), std::min(temp.size(), need), 0);
                if(bad_bytes(bytes, epoll_fd_, client_fd, get_IP(*client_data).c_str(), clients_)){
                    continue;
                }
                //Байты есть
                client_data->buffer.append(temp.data(), bytes);
                if ((client_data->buffer.size() - HEADER_SIZE) < client_data->size){ // Пока что не хватает байт
                    continue;
                }
                //Пришло нужное количество байт. Перемещаем и отчищаем буфферот этого сообщения
                std::string full_message = client_data->buffer.substr(HEADER_SIZE, client_data->size);
                client_data->buffer = handler_(full_message);

                client_data->size = client_data->buffer.size();
                uint32_t num_bytes = htonl(client_data->size);
                std::string header(4, '\0');
                std::memcpy(header.data(), &num_bytes, HEADER_SIZE);
                client_data->buffer.insert(0, header);

                //Переводим на отправку сообщения
                events[i].events = EPOLLOUT;
                if (epoll_ctl(epoll_fd_, EPOLL_CTL_MOD, client_fd, &events[i]) == ERROR){
                    syslog(LOG_WARNING, "Set EPOLLOUT client in epoll failed: %m");
                    client_del(epoll_fd_, client_fd, "Del client: IP=%s", get_IP(*client_data).c_str());
                    clients_.erase(client_fd);
                    close(client_fd);
                    continue;
                }
                client_data->state = ClientState::kWriteResponse;
            
            //Отправка
            } else if (client_data->state == ClientState::kWriteResponse){
                ssize_t bytes = send(client_fd, client_data->buffer.data(), client_data->buffer.size(), MSG_NOSIGNAL);
                if(bad_bytes(bytes, epoll_fd_, client_fd, get_IP(*client_data).c_str(), clients_)){
                    continue;
                }

                //Корректно отправили
                client_data->buffer.erase(0, bytes);
                if (!client_data->buffer.empty()){
                    continue; // Если не всё отправили
                }

                //Переводим на получение
                events[i].events = EPOLLIN;
                if (epoll_ctl(epoll_fd_, EPOLL_CTL_MOD, client_fd, &events[i]) == ERROR){
                    syslog(LOG_WARNING, "Set EPOLLIN client in epoll failed: %m");
                    client_del(epoll_fd_, client_fd, "Del client: IP=%s", get_IP(*client_data).c_str());
                    clients_.erase(client_fd);
                    close(client_fd);
                    continue;
                }
                client_data->state = ClientState::kReadHeader;
            }

        }
        
    }
    
}

void Server::RequestStop() {
    if (!running.exchange(false)) {
        return;
    }

    SocketType wake = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, IPPROTO_TCP);
    if (wake != BAD_SOCKET) {
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port_);
        inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
        ::connect(wake, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        close(wake);
    }
}

void Server::Stop(){
    for(const auto& client : clients_){
        SocketType client_fd = client.first;
        close(client_fd);
    }
    clients_.clear();

    if (epoll_fd_ != BAD_SOCKET){
        close(epoll_fd_);
        epoll_fd_ = BAD_SOCKET;
    }
    if (listen_fd_ != BAD_SOCKET){
        close(listen_fd_);
        listen_fd_ = BAD_SOCKET;
    }

    syslog(LOG_INFO, "Server stopped");
}

Server::~Server(){
    Stop();
}

namespace {
    void set_sig(){
        std::signal(SIGPIPE, SIG_IGN);

        struct sigaction sa{};
        sa.sa_handler = set_running;
        sigaction(SIGINT, &sa, nullptr);
        sigaction(SIGTERM, &sa, nullptr);

        sigset_t block_mask;
        sigemptyset(&block_mask);
        sigaddset(&block_mask, SIGINT);
        sigaddset(&block_mask, SIGTERM);
        sigprocmask(SIG_BLOCK, &block_mask, nullptr);
    }    

    std::string get_IP(const ClientConnection& client_data){
        char ip_buf[INET_ADDRSTRLEN]{};
        inet_ntop(AF_INET, &client_data.addr.sin_addr, ip_buf, INET_ADDRSTRLEN);
        std::string ip(ip_buf);
        return ip;
    }
    
    void client_del(const SocketType epoll_fd, const SocketType client_fd, const char* massage, const char* IP){
            if (epoll_ctl(epoll_fd, EPOLL_CTL_DEL, client_fd, nullptr) == ERROR){
                syslog(LOG_WARNING, "Epoll del client failed: IP=%s", IP);
            }
            syslog(LOG_INFO, massage, IP);
    }

    void listen_process(SocketType epoll_fd, SocketType listen_fd, std::map<SocketType, ClientConnection>& clients){
        while (true){
                ClientConnection client_data;
                socklen_t len_addr = sizeof(client_data.addr);
                SocketType client_fd = accept4(listen_fd, reinterpret_cast<sockaddr*>(&client_data.addr), &len_addr, SOCK_NONBLOCK | SOCK_CLOEXEC);
                if (client_fd == BAD_SOCKET){
                    if (errno == EAGAIN || errno == EWOULDBLOCK){  
                        break;  //Заканчиваем цикл, очередь пуста
                    }
                    if (errno == EINTR || errno == ECONNABORTED) continue; //Сигнал или клиент уже отвалился

                    //Серьёзная ошибка
                    syslog(LOG_WARNING, "accept4 failed: %m");
                    break;
                }

                int opt = 1;
                setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt)); //Убираем алг Нейгла, если не получится не критично
                    
                //Начинаем проверку после 10 секунд; Каждые 3 секунды пустые проверочные пакеты
                //Макс 3 неудачные попытки, кто не прошёл - выключаем
                int idle = 10, interval = 3, count = 3;
                if (setsockopt(client_fd, SOL_SOCKET, SO_KEEPALIVE, &opt, sizeof(opt)) == ERROR ||
                    setsockopt(client_fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle)) == ERROR ||
                    setsockopt(client_fd, IPPROTO_TCP, TCP_KEEPINTVL, &interval, sizeof(interval)) == ERROR ||
                    setsockopt(client_fd, IPPROTO_TCP, TCP_KEEPCNT, &count, sizeof(count)) == ERROR){
                        syslog(LOG_WARNING, "Verify setup failed: %m");
                        close(client_fd);
                        continue;
                }

                epoll_event event_in{};
                event_in.events = EPOLLIN; //Сначала ждём входящих данных
                event_in.data.fd = client_fd;
                if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, client_fd, &event_in) == ERROR){
                    syslog(LOG_WARNING, "Add client in epoll failed: %m");
                    close(client_fd);
                    continue;
                }

                clients[client_fd] = client_data; //Успешное добавление на обработку
            }
        return;
    }

    bool bad_bytes(ssize_t bytes, SocketType epoll_fd, SocketType client_fd,const char* IP, std::map<SocketType, ClientConnection>& clients){
        if (bytes == ERROR){ 
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR){ // Пока нет данных или клиент пока не может принять
                return true;
            }
            // Клиент отвалился
            client_del(epoll_fd, client_fd, "Del Client: IP=%s", IP);
            clients.erase(client_fd);
            close(client_fd);
            return true;

            }
        if (bytes == 0){ //Клиент корректно разорвал соединение
            client_del(epoll_fd, client_fd, "Correct close client: IP=%s", IP);
            clients.erase(client_fd);
            close(client_fd);
            return true;
        }
        return false;
    }
}

#endif