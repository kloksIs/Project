#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <deque>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <common/protocol.hpp>

#include "client_logic.hpp"

namespace {

class MockClientConnection : public IClientConnection {
 public:
  void Connect() override {
    connect_called = true;
    if (connect_throws) {
      throw std::runtime_error("connect failed");
    }
  }

  void Send(const std::string& request) override {
    requests.push_back(request);
    if (send_throws) {
      throw std::runtime_error("send failed");
    }
  }

  std::string Receive() override {
    if (receive_throws) {
      throw std::runtime_error("receive failed");
    }
    if (receive_returns_empty || responses.empty()) {
      return "";
    }
    const std::string response = responses.front();
    responses.pop_front();
    return response;
  }

  void Disconnect() override { disconnect_called = true; }

  void PushResponse(const nlohmann::json& response) {
    responses.push_back(response.dump());
  }

  void PushRawResponse(const std::string& response) {
    responses.push_back(response);
  }

  bool connect_throws = false;
  bool send_throws = false;
  bool receive_throws = false;
  bool receive_returns_empty = false;
  bool connect_called = false;
  bool disconnect_called = false;
  std::vector<std::string> requests;
  std::deque<std::string> responses;
};

nlohmann::json MakeResponse(
    int command, protocol::Status status,
    const nlohmann::json& data = nlohmann::json::object(),
    const std::string& error_message = "") {
  return {
      {"cmd", command},
      {"status", static_cast<int>(status)},
      {"error_msg", error_message},
      {"data", data},
  };
}

nlohmann::json MakeFeedResponse(const nlohmann::json& messages) {
  return MakeResponse(static_cast<int>(protocol::Command::GetFeed),
                      protocol::Status::Ok, {{"messages", messages}});
}

nlohmann::json ParseRequest(const MockClientConnection& network,
                            std::size_t index) {
  return nlohmann::json::parse(network.requests.at(index));
}

class ClientFixture {
 public:
  ClientFixture()
      : network_owner_(std::make_unique<MockClientConnection>()),
        network_(network_owner_.get()),
        logic_(std::move(network_owner_)) {}

  MockClientConnection* network() { return network_; }
  ClientLogic* logic() { return &logic_; }

 private:
  std::unique_ptr<MockClientConnection> network_owner_;
  MockClientConnection* network_;
  ClientLogic logic_;
};

}  // namespace

TEST_CASE("ClientLogic builds register and login requests", "[client_logic]") {
  ClientFixture client;
  CHECK(client.network()->connect_called);

  SECTION("register") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::Register), protocol::Status::Ok));
    const ActionResult result = client.logic()->registerUser("alice", "secret");

    REQUIRE(result.success);
    REQUIRE(client.network()->requests.size() == 1);
    const nlohmann::json request = ParseRequest(*client.network(), 0);
    CHECK(request["cmd"] == static_cast<int>(protocol::Command::Register));
    CHECK(request["login"] == "alice");
    CHECK(request["password"] == "secret");
    CHECK(request["data"].is_object());
    CHECK(request["data"].empty());
  }

  SECTION("login") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::Login), protocol::Status::Ok));
    const ActionResult result = client.logic()->login("alice", "secret");

    REQUIRE(result.success);
    REQUIRE(client.network()->requests.size() == 1);
    const nlohmann::json request = ParseRequest(*client.network(), 0);
    CHECK(request["cmd"] == static_cast<int>(protocol::Command::Login));
    CHECK(request["login"] == "alice");
    CHECK(request["password"] == "secret");
    CHECK(request["data"].is_object());
    CHECK(request["data"].empty());
  }
}

TEST_CASE("ClientLogic builds requests for all authenticated commands",
          "[client_logic]") {
  ClientFixture client;
  client.network()->PushResponse(MakeResponse(
      static_cast<int>(protocol::Command::Login), protocol::Status::Ok));
  REQUIRE(client.logic()->login("alice", "secret").success);
  client.network()->requests.clear();

  SECTION("GetFeed") {
    client.network()->PushResponse(MakeFeedResponse(nlohmann::json::array()));
    std::vector<MessageView> messages;

    REQUIRE(client.logic()->fetchFeed(messages).success);
    REQUIRE(client.network()->requests.size() == 1);
    const nlohmann::json request = ParseRequest(*client.network(), 0);
    CHECK(request["cmd"] == static_cast<int>(protocol::Command::GetFeed));
    CHECK(request["login"] == "alice");
    CHECK(request["password"] == "secret");
    CHECK(request["data"].is_object());
    CHECK(request["data"].empty());
  }

  SECTION("AddMessage") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::AddMessage), protocol::Status::Ok));
    REQUIRE(client.logic()->addMessage("algebra", "Solve x^2 = 4").success);

    const nlohmann::json request = ParseRequest(*client.network(), 0);
    CHECK(request["cmd"] == static_cast<int>(protocol::Command::AddMessage));
    CHECK(request["login"] == "alice");
    CHECK(request["password"] == "secret");
    CHECK(request["data"]["category"] == "algebra");
    CHECK(request["data"]["text"] == "Solve x^2 = 4");
  }

  SECTION("EditMessage") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::EditMessage),
        protocol::Status::Ok));
    REQUIRE(client.logic()
                ->editMessage(42, "analysis", "Updated text")
                .success);

    const nlohmann::json request = ParseRequest(*client.network(), 0);
    CHECK(request["cmd"] == static_cast<int>(protocol::Command::EditMessage));
    CHECK(request["login"] == "alice");
    CHECK(request["password"] == "secret");
    CHECK(request["data"]["message_id"] == 42);
    CHECK(request["data"]["category"] == "analysis");
    CHECK(request["data"]["text"] == "Updated text");
  }

  SECTION("DeleteMessage") {
    client.network()->PushResponse(
        MakeResponse(static_cast<int>(protocol::Command::DeleteMessage),
                     protocol::Status::Ok));
    REQUIRE(client.logic()->deleteMessage(42).success);

    const nlohmann::json request = ParseRequest(*client.network(), 0);
    CHECK(request["cmd"] ==
          static_cast<int>(protocol::Command::DeleteMessage));
    CHECK(request["login"] == "alice");
    CHECK(request["password"] == "secret");
    CHECK(request["data"].size() == 1);
    CHECK(request["data"]["message_id"] == 42);
  }

  SECTION("AddComment") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::AddComment), protocol::Status::Ok));
    REQUIRE(client.logic()->addComment(7, "Nice problem").success);

    const nlohmann::json request = ParseRequest(*client.network(), 0);
    CHECK(request["cmd"] == static_cast<int>(protocol::Command::AddComment));
    CHECK(request["login"] == "alice");
    CHECK(request["password"] == "secret");
    CHECK(request["data"]["message_id"] == 7);
    CHECK(request["data"]["text"] == "Nice problem");
  }

  SECTION("EditComment") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::EditComment),
        protocol::Status::Ok));
    REQUIRE(client.logic()->editComment(9, "Fixed comment").success);

    const nlohmann::json request = ParseRequest(*client.network(), 0);
    CHECK(request["cmd"] == static_cast<int>(protocol::Command::EditComment));
    CHECK(request["login"] == "alice");
    CHECK(request["password"] == "secret");
    CHECK(request["data"]["comment_id"] == 9);
    CHECK(request["data"]["text"] == "Fixed comment");
  }

  SECTION("DeleteComment") {
    client.network()->PushResponse(
        MakeResponse(static_cast<int>(protocol::Command::DeleteComment),
                     protocol::Status::Ok));
    REQUIRE(client.logic()->deleteComment(9).success);

    const nlohmann::json request = ParseRequest(*client.network(), 0);
    CHECK(request["cmd"] ==
          static_cast<int>(protocol::Command::DeleteComment));
    CHECK(request["login"] == "alice");
    CHECK(request["password"] == "secret");
    CHECK(request["data"].size() == 1);
    CHECK(request["data"]["comment_id"] == 9);
  }
}

TEST_CASE("ClientLogic stores and clears session credentials",
          "[client_logic]") {
  ClientFixture client;
  client.network()->PushResponse(MakeResponse(
      static_cast<int>(protocol::Command::Login), protocol::Status::Ok));
  REQUIRE(client.logic()->login("alice", "secret").success);
  client.network()->requests.clear();

  client.network()->PushResponse(MakeResponse(
      static_cast<int>(protocol::Command::AddMessage), protocol::Status::Ok));
  REQUIRE(client.logic()->addMessage("algebra", "text").success);
  nlohmann::json request = ParseRequest(*client.network(), 0);
  CHECK(request["login"] == "alice");
  CHECK(request["password"] == "secret");

  client.logic()->logout();
  client.network()->requests.clear();
  client.network()->PushResponse(MakeResponse(
      static_cast<int>(protocol::Command::AddMessage), protocol::Status::Ok));
  REQUIRE(client.logic()->addMessage("algebra", "text").success);
  request = ParseRequest(*client.network(), 0);
  CHECK(request["login"] == "");
  CHECK(request["password"] == "");
}

TEST_CASE("ClientLogic stores credentials after successful registration",
          "[client_logic]") {
  ClientFixture client;
  client.network()->PushResponse(MakeResponse(
      static_cast<int>(protocol::Command::Register), protocol::Status::Ok));
  REQUIRE(client.logic()->registerUser("alice", "secret").success);
  client.network()->requests.clear();

  client.network()->PushResponse(MakeResponse(
      static_cast<int>(protocol::Command::AddMessage), protocol::Status::Ok));
  REQUIRE(client.logic()->addMessage("algebra", "text").success);
  const nlohmann::json request = ParseRequest(*client.network(), 0);
  CHECK(request["login"] == "alice");
  CHECK(request["password"] == "secret");
}

TEST_CASE("ClientLogic does not store credentials after failed registration",
          "[client_logic]") {
  ClientFixture client;
  client.network()->PushResponse(MakeResponse(
      static_cast<int>(protocol::Command::Register),
      protocol::Status::UserExists));
  const ActionResult result = client.logic()->registerUser("alice", "secret");
  REQUIRE_FALSE(result.success);
  CHECK(result.error_message == "Логин уже занят");

  client.network()->requests.clear();
  client.network()->PushResponse(MakeResponse(
      static_cast<int>(protocol::Command::AddMessage), protocol::Status::Ok));
  REQUIRE(client.logic()->addMessage("algebra", "text").success);
  const nlohmann::json request = ParseRequest(*client.network(), 0);
  CHECK(request["login"] == "");
  CHECK(request["password"] == "");
}

TEST_CASE("ClientLogic parses the feed and filters locally", "[client_logic]") {
  ClientFixture client;

  const nlohmann::json comment1 = {
      {"id", 10}, {"author", "bob"}, {"text", "x = 2"}};
  const nlohmann::json comment2 = {
      {"id", 11}, {"author", "alice"}, {"text", "And x = -2"}};
  const nlohmann::json message1 = {
      {"id", 1},
      {"author", "alice"},
      {"category", "algebra"},
      {"text", "Solve x^2 = 4"},
      {"comments", nlohmann::json::array({comment1, comment2})},
  };
  const nlohmann::json message2 = {
      {"id", 2},
      {"author", "bob"},
      {"category", "geometry"},
      {"text", "Parallel lines"},
      {"comments", nlohmann::json::array()},
  };
  const nlohmann::json messages =
      nlohmann::json::array({message1, message2});
  client.network()->PushResponse(MakeFeedResponse(messages));

  std::vector<MessageView> feed;
  REQUIRE(client.logic()->fetchFeed(feed).success);
  REQUIRE(feed.size() == 2);
  CHECK(feed[0].id == 1);
  CHECK(feed[0].author == "alice");
  CHECK(feed[0].category == "algebra");
  CHECK(feed[0].text == "Solve x^2 = 4");
  REQUIRE(feed[0].comments.size() == 2);
  CHECK(feed[0].comments[0].id == 10);
  CHECK(feed[0].comments[0].author == "bob");
  CHECK(feed[0].comments[0].text == "x = 2");
  CHECK(feed[1].id == 2);
  CHECK(feed[1].comments.empty());

  const std::vector<MessageView> algebra =
      client.logic()->filterByCategory("algebra");
  REQUIRE(algebra.size() == 1);
  CHECK(algebra[0].id == 1);
  CHECK(algebra[0].comments.size() == 2);

  const std::vector<MessageView> empty =
      client.logic()->filterByCategory("analysis");
  CHECK(empty.empty());
  CHECK(client.network()->requests.size() == 1);
}

TEST_CASE("ClientLogic maps server and network errors", "[client_logic]") {
  ClientFixture client;

  SECTION("AuthError with empty error_msg uses a readable fallback") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::Login),
        protocol::Status::AuthError));
    const ActionResult result = client.logic()->login("alice", "wrong");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Неверный логин или пароль");
  }

  SECTION("server error_msg is used when present") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::Login),
        protocol::Status::AuthError, nlohmann::json::object(),
        "Пользователь заблокирован"));
    const ActionResult result = client.logic()->login("alice", "wrong");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Пользователь заблокирован");
  }

  SECTION("AccessDenied fallback") {
    client.network()->PushResponse(
        MakeResponse(static_cast<int>(protocol::Command::DeleteMessage),
                     protocol::Status::AccessDenied));
    const ActionResult result = client.logic()->deleteMessage(1);
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Нет прав на изменение чужой записи");
  }

  SECTION("NotFound fallback") {
    client.network()->PushResponse(
        MakeResponse(static_cast<int>(protocol::Command::AddComment),
                     protocol::Status::NotFound));
    const ActionResult result = client.logic()->addComment(999, "orphan");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Сообщение или комментарий не найдены");
  }

  SECTION("ServerError fallback") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::Login),
        protocol::Status::ServerError));
    const ActionResult result = client.logic()->login("alice", "secret");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Внутренняя ошибка сервера");
  }

  SECTION("invalid JSON") {
    client.network()->PushRawResponse("{not valid json");
    const ActionResult result = client.logic()->login("alice", "secret");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Ошибка соединения с сервером");
  }

  SECTION("receive failure") {
    client.network()->receive_returns_empty = true;
    const ActionResult result = client.logic()->login("alice", "secret");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Ошибка соединения с сервером");
  }

  SECTION("send failure") {
    client.network()->send_throws = true;
    const ActionResult result = client.logic()->login("alice", "secret");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Ошибка соединения с сервером");
  }

  SECTION("receive exception") {
    client.network()->receive_throws = true;
    const ActionResult result = client.logic()->login("alice", "secret");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Ошибка соединения с сервером");
  }

  SECTION("malformed feed response") {
    client.network()->PushResponse(MakeResponse(
        static_cast<int>(protocol::Command::GetFeed), protocol::Status::Ok));
    std::vector<MessageView> messages;
    const ActionResult result = client.logic()->fetchFeed(messages);
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Ошибка соединения с сервером");
    CHECK(messages.empty());
  }
}

TEST_CASE("ClientLogic reports connection failure during construction",
          "[client_logic]") {
  auto mock_owner = std::make_unique<MockClientConnection>();
  mock_owner->connect_throws = true;
  ClientLogic logic(std::move(mock_owner));

  const ActionResult result = logic.login("alice", "secret");
  REQUIRE_FALSE(result.success);
  CHECK(result.error_message == "Ошибка соединения с сервером");
}

TEST_CASE("ClientLogic validates empty fields before sending",
          "[client_logic]") {
  ClientFixture client;

  SECTION("registerUser with empty login") {
    const ActionResult result = client.logic()->registerUser("", "secret");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }

  SECTION("registerUser with empty password") {
    const ActionResult result = client.logic()->registerUser("alice", "");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }

  SECTION("login with empty login") {
    const ActionResult result = client.logic()->login("", "secret");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }

  SECTION("login with empty password") {
    const ActionResult result = client.logic()->login("alice", "");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }

  SECTION("addMessage with empty category") {
    const ActionResult result = client.logic()->addMessage("", "text");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }

  SECTION("addMessage with empty text") {
    const ActionResult result = client.logic()->addMessage("algebra", "");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }

  SECTION("editMessage with empty category") {
    const ActionResult result =
        client.logic()->editMessage(1, "", "text");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }

  SECTION("editMessage with empty text") {
    const ActionResult result =
        client.logic()->editMessage(1, "algebra", "");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }

  SECTION("addComment with empty text") {
    const ActionResult result = client.logic()->addComment(1, "");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }

  SECTION("editComment with empty text") {
    const ActionResult result = client.logic()->editComment(1, "");
    REQUIRE_FALSE(result.success);
    CHECK(result.error_message == "Поля не могут быть пустыми");
    CHECK(client.network()->requests.empty());
  }
}
