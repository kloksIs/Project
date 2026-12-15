#pragma once

#include <cstdint>
#include <string>

// Transport abstraction used by ClientLogic. Tests can replace it with a mock.
class INetworkClient {
 public:
  virtual ~INetworkClient() = default;

  virtual bool Connect(const std::string& host, int port) = 0;
  virtual bool SendRequest(const std::string& request) = 0;
  virtual bool ReceiveResponse(std::string* response) = 0;
  virtual void Close() = 0;
};

// TCP client that mirrors the server framing:
// [uint32 big-endian payload size][JSON payload].
class TcpNetworkClient : public INetworkClient {
 public:
  TcpNetworkClient() = default;
  ~TcpNetworkClient() override;

  TcpNetworkClient(const TcpNetworkClient&) = delete;
  TcpNetworkClient& operator=(const TcpNetworkClient&) = delete;

  bool Connect(const std::string& host, int port) override;
  bool SendRequest(const std::string& request) override;
  bool ReceiveResponse(std::string* response) override;
  void Close() override;

 private:
  static constexpr std::uint32_t kMaxPacketSize = 1024 * 1024;

  int socket_fd_ = -1;
};
