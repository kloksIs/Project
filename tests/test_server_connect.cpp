#ifndef _WIN32

#include <catch2/catch_test_macros.hpp>
#include "server/connect.hpp"
#include "client/connect.hpp"
#include "common/connect_protocol.hpp"
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <thread>
#include <chrono>
#include <string>
#include <vector>
#include <cstring>
#include <algorithm>
#include <stdexcept>
#include <memory>

TEST_CASE("Client and Server full network exchange", "[integration][net]") {
    constexpr int TEST_PORT = 54321;

    Server server(TEST_PORT, [](const std::string& req) -> std::string {
        return R"({"echo":)" + req + "}";
    });

    server.Start();
    std::thread server_thread([&server]() {
        server.Run();
    });

    try {
        SECTION("Single JSON request and response") {
            ClientConnect client("localhost", TEST_PORT);
            client.Connect();

            std::string payload = R"({"action":"login","user":"alice"})";
            client.Send(payload);

            std::string reply = client.Receive();
            REQUIRE(reply == R"({"echo":{"action":"login","user":"alice"}})");
        }

        SECTION("Multiple sequential messages over one connection") {
            ClientConnect client("127.0.0.1", TEST_PORT);
            client.Connect();

            for (int i = 0; i < 10; i++) {
                std::string payload = R"({"msg_id":)" + std::to_string(i) + "}";
                client.Send(payload);
                REQUIRE(client.Receive() == R"({"echo":)" + payload + "}");
            }
        }

        SECTION("Large payload exceeding 4KB temp buffer") {
            ClientConnect client("127.0.0.1", TEST_PORT);
            client.Connect();

            std::string big_text(20 * 1024, 'A');
            std::string payload = R"({"data":")" + big_text + R"("})";

            client.Send(payload);
            std::string reply = client.Receive();
            REQUIRE(reply == R"({"echo":)" + payload + "}");
        }

        SECTION("Validation of empty and oversized messages") {
            ClientConnect client("127.0.0.1", TEST_PORT);
            client.Connect();

            std::string empty_msg = "";
            REQUIRE_THROWS_AS(client.Send(empty_msg), std::invalid_argument);

            std::string huge_msg(connect_protocol::MAX_PACKET_SIZE + 1, 'X');
            REQUIRE_THROWS_AS(client.Send(huge_msg), std::invalid_argument);
        }

        SECTION("Server handles fragmented header and body sent byte-by-byte") {
            int raw_fd = socket(AF_INET, SOCK_STREAM, 0);
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(TEST_PORT);
            inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
            REQUIRE(::connect(raw_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);

            std::string body = R"({"test":"fragmented"})";
            uint32_t net_len = htonl(static_cast<uint32_t>(body.size()));
            std::string packet(4, '\0');
            std::memcpy(packet.data(), &net_len, 4);
            packet += body;

            for (size_t i = 0; i < packet.size(); i += 2) {
                size_t chunk = std::min<size_t>(2, packet.size() - i);
                send(raw_fd, packet.data() + i, chunk, 0);
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }

            uint32_t resp_len = 0;
            REQUIRE(recv(raw_fd, &resp_len, 4, MSG_WAITALL) == 4);
            resp_len = ntohl(resp_len);

            std::string resp(resp_len, '\0');
            REQUIRE(recv(raw_fd, resp.data(), resp_len, MSG_WAITALL) == static_cast<ssize_t>(resp_len));
            REQUIRE(resp == R"({"echo":{"test":"fragmented"}})");

            close(raw_fd);
        }
        SECTION("Server drops client sending invalid packet size in header") {
            int raw_fd = socket(AF_INET, SOCK_STREAM, 0);
            sockaddr_in addr{};
            addr.sin_family = AF_INET;
            addr.sin_port = htons(TEST_PORT);
            inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
            REQUIRE(::connect(raw_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0);

            uint32_t bad_size = htonl(0);
            send(raw_fd, &bad_size, 4, 0);

            char buf[16];
            ssize_t res = recv(raw_fd, buf, sizeof(buf), 0);
            REQUIRE(res == 0);

            close(raw_fd);
        }
        SECTION("Multiple concurrent clients") {
            constexpr int NUM_CLIENTS = 5;
            std::vector<std::unique_ptr<ClientConnect>> clients;
            for (int i = 0; i < NUM_CLIENTS; i++) {
                clients.push_back(std::make_unique<ClientConnect>("127.0.0.1", TEST_PORT));
                clients.back()->Connect();
            }

            for (int i = 0; i < NUM_CLIENTS; i++) {
                clients[i]->Send(R"({"client":)" + std::to_string(i) + "}");
            }

            for (int i = 0; i < NUM_CLIENTS; i++) {
                std::string expected = R"({"echo":{"client":)" + std::to_string(i) + "}}";
                REQUIRE(clients[i]->Receive() == expected);
            }
        }
    } catch (...) {
        server.RequestStop();
        if (server_thread.joinable()) server_thread.join();
        server.Stop();
        throw;
    }

    server.RequestStop();
    if (server_thread.joinable()) {
        server_thread.join();
    }
    server.Stop();
}

#endif