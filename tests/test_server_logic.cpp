#include <catch2/catch_test_macros.hpp>
#include <stdexcept>
#include "server_logic.hpp"

using nlohmann::json;
using protocol::Status;

struct MockUsers : UserRepository {
    MockUsers() : UserRepository(":memory:") {}
    DbStatus register_result = DbStatus::Success;
    DbStatus registerUser(const std::string&, const std::string&) override { return register_result; }
    int authenticateUser(const std::string&, const std::string& password) override {
        return password == "ok" ? 42 : -1;
    }
};

struct MockMessages : MessageRepository {
    MockMessages() : MessageRepository(":memory:") {}
    DbStatus result = DbStatus::Success;
    bool fail = false;
    std::string called;
    int user = 0;
    int id = 0;

    DbStatus record(const std::string& name, int user_id, int record_id = 0) {
        if (fail) throw std::runtime_error("sqlite");
        called = name; user = user_id; id = record_id;
        return result;
    }
    json getFeedJson() override {
        called = "feed";
        return json::array({{{"id", 1}, {"author", "alex"}, {"category", "algebra"},
                             {"text", "Привет"}, {"comments", json::array()}}});
    }
    DbStatus addMessage(int u, const std::string&, const std::string&) override { return record("addMessage", u); }
    DbStatus editMessage(int u, int i, const std::string&, const std::string&) override { return record("editMessage", u, i); }
    DbStatus deleteMessage(int u, int i) override { return record("deleteMessage", u, i); }
    DbStatus addComment(int u, int i, const std::string&) override { return record("addComment", u, i); }
    DbStatus editComment(int u, int i, const std::string&) override { return record("editComment", u, i); }
    DbStatus deleteComment(int u, int i) override { return record("deleteComment", u, i); }
};

struct Fixture {
    MockUsers users;
    MockMessages messages;
    ServerLogic logic{users, messages};

    json send(int cmd, const json& data = json::object(), const std::string& password = "ok") {
        const json request = {{"cmd", cmd}, {"login", "user1"}, {"password", password}, {"data", data}};
        return json::parse(logic.processRequest(request.dump()));
    }
    static int code(Status s) { return static_cast<int>(s); }
};

TEST_CASE_METHOD(Fixture, "Битый JSON и отсутствие полей") {
    for (const char* bad : {"{oops", "[]", "{}", R"({"cmd":"1"})",
                            R"({"cmd":2,"login":"a","password":"ok"})"}) {
        CHECK(json::parse(logic.processRequest(bad))["status"] == code(Status::BadRequest));
    }
}

TEST_CASE_METHOD(Fixture, "Неверный пароль блокирует все команды, кроме Register") {
    for (int cmd = 2; cmd <= 9; ++cmd)
        CHECK(send(cmd, json::object(), "wrong")["status"] == code(Status::AuthError));
    CHECK(messages.called.empty());
    CHECK(send(1, json::object(), "wrong")["status"] == code(Status::Ok));
}

TEST_CASE_METHOD(Fixture, "Register, Login, неизвестная команда") {
    users.register_result = DbStatus::UserExists;
    CHECK(send(1)["status"] == code(Status::UserExists));
    CHECK(send(1, json::object(), "")["status"] == code(Status::BadRequest));
    CHECK(send(2)["status"] == code(Status::Ok));
    CHECK(send(999)["status"] == code(Status::BadRequest));
}

TEST_CASE_METHOD(Fixture, "GetFeed собирает ответ") {
    const json r = send(3);
    CHECK(r["cmd"] == 3);
    CHECK(r["error_msg"] == "");
    CHECK(r["data"]["messages"][0]["author"] == "alex");
}

TEST_CASE_METHOD(Fixture, "Маршрутизация и передача user_id") {
    const json data = {{"message_id", 12}, {"comment_id", 5}, {"category", "algebra"}, {"text", "t"}};
    const char* names[] = {"addMessage", "editMessage", "deleteMessage",
                           "addComment", "editComment", "deleteComment"};
    const int ids[] = {0, 12, 12, 12, 5, 5};
    for (int i = 0; i < 6; ++i) {
        const json r = send(4 + i, data);
        CHECK(r["status"] == code(Status::Ok));
        CHECK(r["data"] == json::object());
        CHECK(messages.called == names[i]);
        CHECK(messages.user == 42);
        CHECK(messages.id == ids[i]);
    }
}

TEST_CASE_METHOD(Fixture, "Плохие параметры не доходят до БД") {
    for (int cmd = 4; cmd <= 9; ++cmd)
        CHECK(send(cmd)["status"] == code(Status::BadRequest));
    CHECK(send(6, {{"message_id", "12"}})["status"] == code(Status::BadRequest));
    CHECK(send(6, {{"message_id", -1}})["status"] == code(Status::BadRequest));
    CHECK(messages.called.empty());
}

TEST_CASE_METHOD(Fixture, "Ошибки БД переводятся в коды протокола") {
    messages.result = DbStatus::AccessDenied;
    CHECK(send(6, {{"message_id", 1}})["status"] == code(Status::AccessDenied));
    messages.result = DbStatus::NotFound;
    CHECK(send(9, {{"comment_id", 1}})["status"] == code(Status::NotFound));
    messages.fail = true;
    CHECK(send(6, {{"message_id", 1}})["status"] == code(Status::ServerError));
}