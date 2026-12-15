#include "client.hpp"

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <string>

namespace {

constexpr int kIoTimeoutSeconds = 10;

bool SendAll(int socket_fd, const char* data, std::size_t size) {
  std::size_t sent = 0;
  while (sent < size) {
    const ssize_t bytes =
        ::send(socket_fd, data + sent, size - sent, MSG_NOSIGNAL);
    if (bytes < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    if (bytes == 0) {
      return false;
    }
    sent += static_cast<std::size_t>(bytes);
  }
  return true;
}

bool ReceiveAll(int socket_fd, char* data, std::size_t size) {
  std::size_t received = 0;
  while (received < size) {
    const ssize_t bytes =
        ::recv(socket_fd, data + received, size - received, 0);
    if (bytes < 0) {
      if (errno == EINTR) {
        continue;
      }
      return false;
    }
    if (bytes == 0) {
      return false;
    }
    received += static_cast<std::size_t>(bytes);
  }
  return true;
}

}  // namespace

TcpNetworkClient::~TcpNetworkClient() { Close(); }

bool TcpNetworkClient::Connect(const std::string& host, int port) {
  Close();
  if (port <= 0 || port > 65535) {
    return false;
  }

  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;

  const std::string port_text = std::to_string(port);
  addrinfo* addresses = nullptr;
  if (getaddrinfo(host.c_str(), port_text.c_str(), &hints, &addresses) != 0) {
    return false;
  }

  bool connected = false;
  for (addrinfo* address = addresses; address != nullptr;
       address = address->ai_next) {
    const int socket_fd = ::socket(
        address->ai_family, address->ai_socktype, address->ai_protocol);
    if (socket_fd < 0) {
      continue;
    }
    if (::connect(socket_fd, address->ai_addr, address->ai_addrlen) == 0) {
      socket_fd_ = socket_fd;
      connected = true;
      break;
    }
    ::close(socket_fd);
  }
  freeaddrinfo(addresses);

  if (!connected) {
    return false;
  }

  const int enable = 1;
  (void)setsockopt(socket_fd_, IPPROTO_TCP, TCP_NODELAY, &enable,
                   sizeof(enable));
  timeval timeout{};
  timeout.tv_sec = kIoTimeoutSeconds;
  timeout.tv_usec = 0;
  (void)setsockopt(socket_fd_, SOL_SOCKET, SO_RCVTIMEO, &timeout,
                   sizeof(timeout));
  (void)setsockopt(socket_fd_, SOL_SOCKET, SO_SNDTIMEO, &timeout,
                   sizeof(timeout));
  return true;
}

bool TcpNetworkClient::SendRequest(const std::string& request) {
  if (socket_fd_ < 0 || request.empty() ||
      request.size() > kMaxPacketSize) {
    return false;
  }
  const std::uint32_t network_size =
      htonl(static_cast<std::uint32_t>(request.size()));
  return SendAll(socket_fd_, reinterpret_cast<const char*>(&network_size),
                 sizeof(network_size)) &&
         SendAll(socket_fd_, request.data(), request.size());
}

bool TcpNetworkClient::ReceiveResponse(std::string* response) {
  if (socket_fd_ < 0 || response == nullptr) {
    return false;
  }
  std::uint32_t network_size = 0;
  if (!ReceiveAll(socket_fd_, reinterpret_cast<char*>(&network_size),
                  sizeof(network_size))) {
    return false;
  }
  const std::uint32_t size = ntohl(network_size);
  if (size == 0 || size > kMaxPacketSize) {
    return false;
  }
  response->resize(size);
  return ReceiveAll(socket_fd_, response->data(), size);
}

void TcpNetworkClient::Close() {
  if (socket_fd_ >= 0) {
    ::close(socket_fd_);
    socket_fd_ = -1;
  }
}
