#pragma once

#include <common/connect_protocol.hpp>
#include <string> 


class ClientConnect {
public:
    ClientConnect(const std::string& host, int port);
    ~ClientConnect();
    ClientConnect(const ClientConnect&) = delete;
    ClientConnect& operator=(const ClientConnect&) = delete;
    
    void Connect();
    void Send(const std::string& str_json);
    std::string Receive();
    void Disconnect();

private:
    std::string host_;
    int port_;
    SocketType fd_ = BAD_SOCKET;
};
