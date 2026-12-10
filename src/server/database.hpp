// Модуль базы данных: подключение к SQLite, авторизация пользователя, работа с сообщениями и комментариями.
#pragma once
#include <nlohmann/json.hpp>
#include <string>

struct sqlite3;

enum class DbStatus {
    Success = 0,
    UserExists = 1,
    AuthFailed = 2,
    NotFound = 3,
    AccessDenied = 4,
    Error = 5
};

class DbBase {
public:
    explicit DbBase(const std::string& db_path);
    virtual ~DbBase();
    DbBase(const DbBase&) = delete;
    DbBase& operator=(const DbBase&) = delete;

protected:
    sqlite3* db_ = nullptr;
};

class UserRepository : public DbBase {
public:
    using DbBase::DbBase;

    virtual DbStatus registerUser(const std::string& login, const std::string& raw_password);
    virtual int authenticateUser(const std::string& login, const std::string& raw_password);
};

class MessageRepository : public DbBase {
public:
    using DbBase::DbBase;

    virtual nlohmann::json getFeedJson();

    virtual DbStatus addMessage(int user_id, const std::string& category, const std::string& text);
    virtual DbStatus editMessage(int user_id, int message_id, const std::string& category,
                                 const std::string& text);
    virtual DbStatus deleteMessage(int user_id, int message_id);

    virtual DbStatus addComment(int user_id, int message_id, const std::string& text);
    virtual DbStatus editComment(int user_id, int comment_id, const std::string& text);
    virtual DbStatus deleteComment(int user_id, int comment_id);
};
