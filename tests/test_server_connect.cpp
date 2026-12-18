#include <catch2/catch_test_macros.hpp>
#include "server/connect.hpp"
#include "client/connect.hpp"
#include "common/connect_protocol.hpp"
#include <thread>
#include <chrono>
#include <string>
#include <stdexcept>

TEST_CASE("Client and Server full network exchange", "[integration][net]") {
    constexpr int TEST_PORT = 54321;

    Server server(TEST_PORT, [](const std::string& req) -> std::string {
        return R"({"echo":)" + req + "}";
    });

    std::thread server_thread([&server]() {
        server.Run();
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(50));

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

            std::string big_text(20 * 1024, 'A'); // 20 КБ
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

    } catch (...) {
        server.Stop();
        if (server_thread.joinable()) server_thread.join();
        throw;
    }

    server.Stop();
    if (server_thread.joinable()) {
        server_thread.join();
    }
}
