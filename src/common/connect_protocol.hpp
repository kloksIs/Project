#pragma once

#include <cstdint>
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

namespace connect_protocol {
    constexpr uint32_t HEADER_SIZE = 4;
    constexpr uint32_t MAX_PACKET_SIZE = 1024 * 1024; // 1 МБ
}