#pragma once
#include <string>
#include <nlohmann/json.hpp>
#include "protocol.hpp"
#include "database.hpp"

class ServerLogic {
public:
    // Репозитории создаются снаружи и должны жить дольше, чем ServerLogic
    ServerLogic(UserRepository& users, MessageRepository& messages);

    // Единственная точка входа для сетевого слоя
    std::string processRequest(const std::string& request_json);

private:
    // Выполняет команду уже авторизованного пользователя; data ответа пишет в out
    protocol::Status execute(protocol::Command cmd, int user_id,
                             const nlohmann::json& data, nlohmann::json& out);

    UserRepository& users_;
    MessageRepository& messages_;
};