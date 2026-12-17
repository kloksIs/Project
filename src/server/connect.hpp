#pragma once


#include <common/connect_protocol.hpp>
#include <map> 
#include <string>
#include <atomic>


std::atomic<bool> running{true};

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
    Server(int port) : port_(port){}
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;
    
    void Start();
    void Run();
    void Stop();

private:
    int port_;
    SocketType listen_fd_ = BAD_SOCKET;
    SocketType epoll_fd_ = BAD_SOCKET;
    std::map<SocketType, ClientConnection> clients_; 
};



