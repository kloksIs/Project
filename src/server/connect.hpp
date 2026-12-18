#pragma once


#include "common/connect_protocol.hpp"
#include <map> 
#include <string>
#include <atomic>
#include <functional>


inline std::atomic<bool> running{true};

enum class ClientState{
    kReadHeader,
    kReadBody,
    kWriteResponse
};

struct ClientConnection{
    sockaddr_in addr{};
    ClientState state = ClientState::kReadHeader;
    uint32_t size = 0;
    std::string buffer;
};

class Server {
public:
    using RequestHandler = std::function<std::string(const std::string&)>;
    Server(int port, RequestHandler handler);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    
    void Start();
    void Run();
    void RequestStop();
    void Stop();

private:
    RequestHandler handler_;
    int port_;
    SocketType listen_fd_ = BAD_SOCKET;
    SocketType epoll_fd_ = BAD_SOCKET;
    std::map<SocketType, ClientConnection> clients_; 
};



