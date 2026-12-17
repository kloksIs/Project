#pragma once
// Стык с модулем БД. Согласовать с его автором:
// UserRepository и MessageRepository наследуются от этих интерфейсов.
#include <string>
#include <nlohmann/json.hpp>

enum class DbStatus {
    Success = 0,
    UserExists = 1,
    AuthFailed = 2,
    NotFound = 3,
    AccessDenied = 4,
    Error = 5
};

class IUserRepository {
public:
    virtual ~IUserRepository() = default;
    virtual DbStatus registerUser(const std::string& login, const std::string& raw_password) = 0;
    // user_id (> 0) при успехе, -1 при ошибке
    virtual int authenticateUser(const std::string& login, const std::string& raw_password) = 0;
};

class IMessageRepository {
public:
    virtual ~IMessageRepository() = default;
    virtual nlohmann::json getFeedJson() = 0;
    virtual DbStatus addMessage(int user_id, const std::string& category, const std::string& text) = 0;
    virtual DbStatus editMessage(int user_id, int message_id, const std::string& category, const std::string& text) = 0;
    virtual DbStatus deleteMessage(int user_id, int message_id) = 0;
    virtual DbStatus addComment(int user_id, int message_id, const std::string& text) = 0;
    virtual DbStatus editComment(int user_id, int comment_id, const std::string& text) = 0;
    virtual DbStatus deleteComment(int user_id, int comment_id) = 0;
};
