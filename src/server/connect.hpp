#pragma once


#include <map> 
#include <string>
#include <atomic>


#ifdef _WIN32
    #include <winsock2.h>
    using SocketType = SOCKET;
    inline constexpr SocketType BAD_SOCKET = INVALID_SOCKET;
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    using SocketType = int;
    inline constexpr SocketType BAD_SOCKET = -1;
#endif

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
private:
    int port_;
    SocketType listen_fd_ = BAD_SOCKET;
    SocketType epoll_fd_ = BAD_SOCKET;
    std::map<SocketType, ClientConnection> clients_;
public:
    Server(int port) : port_(port){}
    
    void ServerStart();
    
    void ServerRun();
    
    void ServerStop();

    ~Server();
};



