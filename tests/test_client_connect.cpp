#include <catch2/catch_test_macros.hpp>
#include "client/connect.hpp"
#include <stdexcept>
#include <system_error>
#include <string>


TEST_CASE("ClientConnect handles errors and invalid states", "[client][net]") {

    SECTION("Throws when calling Send or Receive before Connect") {
        ClientConnect client("127.0.0.1", 55555);
        std::string msg = R"({"cmd":"ping"})";

        REQUIRE_THROWS_AS(client.Send(msg), std::runtime_error);
        REQUIRE_THROWS_AS(client.Receive(), std::runtime_error);
    }

    SECTION("Throws on invalid host address") {
        ClientConnect client("not_a_valid_ip", 55555);

        REQUIRE_THROWS_AS(client.Connect(), std::invalid_argument);
    }

    SECTION("Throws when connecting to a port where no server is listening") {
        ClientConnect client("127.0.0.1", 59999);

        REQUIRE_THROWS_AS(client.Connect(), std::system_error);
    }

    SECTION("Disconnect can be safely called multiple times") {
        ClientConnect client("127.0.0.1", 55555);

        REQUIRE_NOTHROW(client.Disconnect());
        REQUIRE_NOTHROW(client.Disconnect());
    }
}
