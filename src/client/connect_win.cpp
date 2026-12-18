#ifdef _WIN32

#include <BaseTsd.h>
using ssize_t = SSIZE_T;
#include "client/connect.hpp"
#include "common/connect_protocol.hpp"
#include <ws2tcpip.h>
#include <string>
#include <system_error>
#include <stdexcept>
#include <array>
#include <algorithm>
#include <cstring>

namespace {
    constexpr int ERROR_CODE = SOCKET_ERROR;
    constexpr uint32_t MAX_TEMP_BUFFER_SIZE = 1024 * 4; // 4 Кб
    constexpr uint32_t HEADER_SIZE = connect_protocol::HEADER_SIZE;
    constexpr uint32_t MAX_PACKET_SIZE = connect_protocol::MAX_PACKET_SIZE;
}

ClientConnect::ClientConnect(const std::string& host, int port) : port_(port) {
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        throw std::system_error(WSAGetLastError(), std::system_category(), "WSAStartup failed");
    }

    if (host == "localhost") {
        host_ = "127.0.0.1";
        return;
    }
    host_ = host;
}

ClientConnect::~ClientConnect() {
    Disconnect();
    WSACleanup();
}

void ClientConnect::Connect() {
    try {
        Disconnect();
        fd_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fd_ == BAD_SOCKET) {
            throw std::system_error(WSAGetLastError(), std::generic_category(), "Socket creation failed");
        }

        const char* str_host = host_.data();
        sockaddr_in addr {};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port_);
        if (inet_pton(AF_INET, str_host, &addr.sin_addr) != 1) {
            throw std::invalid_argument("Bad host");
        }

        if (::connect(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == ERROR_CODE) {
            throw std::system_error(WSAGetLastError(), std::generic_category(), "Socket connect failed on port " + std::to_string(port_));
        }
        return;
    }
    catch (...) {
        Disconnect();
        throw;
    }
}

void ClientConnect::Send(const std::string& str_json) {
    if (fd_ == BAD_SOCKET) throw std::runtime_error("Socket is not connected");
    if (str_json.size() == 0 || str_json.size() > MAX_PACKET_SIZE) {
        throw std::invalid_argument("Bad size str_json");
    }
    uint32_t size_json = htonl(static_cast<uint32_t>(str_json.size()));
    std::string msg(HEADER_SIZE, '\0');
    std::memcpy(msg.data(), &size_json, HEADER_SIZE);
    msg += str_json;

    size_t sent = 0;
    while (sent < msg.size()) {
        int bytes = send(fd_, msg.data() + sent, static_cast<int>(msg.size() - sent), 0);
        if (bytes == ERROR_CODE) {
            if (WSAGetLastError() == WSAEINTR) continue;
            throw std::system_error(WSAGetLastError(), std::generic_category(), "ERROR in send");
        }
        if (bytes == 0) throw std::runtime_error("Disconnect");
        sent += static_cast<size_t>(bytes);
    }
    return;
}

std::string ClientConnect::Receive() {
    if (fd_ == BAD_SOCKET) throw std::runtime_error("Socket is not connected");
    std::string msg = "";
    uint32_t size_msg = 0;

    // Приём головы сообщения
    size_t need = HEADER_SIZE;
    while (need > 0) {
        std::array<char, MAX_TEMP_BUFFER_SIZE> temp;
        int bytes = recv(fd_, temp.data(), static_cast<int>(std::min<size_t>(temp.size(), need)), 0);
        if (bytes == ERROR_CODE) {
            if (WSAGetLastError() == WSAEINTR) continue;
            throw std::system_error(WSAGetLastError(), std::generic_category(), "ERROR in recv");
        }
        if (bytes == 0) throw std::runtime_error("Disconnect");
        msg.append(temp.data(), bytes);
        need -= static_cast<size_t>(bytes);
    }
    std::memcpy(&size_msg, msg.data(), HEADER_SIZE);
    size_msg = ntohl(size_msg);
    if (size_msg == 0 || size_msg > MAX_PACKET_SIZE) {
        throw std::runtime_error("Bad header size");
    }
    msg.clear();

    // Основное сообщение
    msg.reserve(size_msg);
    need = size_msg;
    while (need > 0) {
        std::array<char, MAX_TEMP_BUFFER_SIZE> temp;
        ssize_t bytes = recv(fd_, temp.data(), static_cast<int>(std::min<size_t>(temp.size(), need)), 0);
        if (bytes == ERROR_CODE) {
            if (WSAGetLastError() == WSAEINTR) continue;
            throw std::system_error(WSAGetLastError(), std::generic_category(), "ERROR in recv");
        }
        if (bytes == 0) {
            throw std::runtime_error("Disconnect");
        }
        msg.append(temp.data(), bytes);
        need -= static_cast<size_t>(bytes);
    }

    return msg;
}

void ClientConnect::Disconnect() {
    if (fd_ != BAD_SOCKET) {
        closesocket(fd_);
        fd_ = BAD_SOCKET;
    }
    return;
}

#endif