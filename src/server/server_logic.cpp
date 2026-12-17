#include "server_logic.hpp"
#include <cstdint>
#include <limits>

using nlohmann::json;
using protocol::Command;
using protocol::Status;

namespace {

// Непустая строка из data
bool readString(const json& data, const char* key, std::string& out) {
    const auto it = data.find(key);
    if (it == data.end() || !it->is_string()) return false;
    out = it->get<std::string>();
    return !out.empty();
}

// Положительный id, помещающийся в int
bool readId(const json& data, const char* key, int& out) {
    const auto it = data.find(key);
    if (it == data.end() || !it->is_number_integer()) return false;
    const auto value = it->get<std::int64_t>();
    if (value <= 0 || value > std::numeric_limits<int>::max()) return false;
    out = static_cast<int>(value);
    return true;
}

Status toStatus(DbStatus status) {
    switch (status) {
        case DbStatus::Success:      return Status::Ok;
        case DbStatus::UserExists:   return Status::UserExists;
        case DbStatus::AuthFailed:   return Status::AuthError;
        case DbStatus::NotFound:     return Status::NotFound;
        case DbStatus::AccessDenied: return Status::AccessDenied;
        case DbStatus::Error:        return Status::ServerError;
    }
    return Status::ServerError;
}

std::string errorText(Status status) {
    switch (status) {
        case Status::Ok:           return "";
        case Status::AuthError:    return "Неверный логин или пароль";
        case Status::UserExists:   return "Логин уже занят";
        case Status::AccessDenied: return "Нет прав на изменение чужой записи";
        case Status::NotFound:     return "Сообщение или комментарий не найдены";
        case Status::BadRequest:   return "Некорректный запрос";
        case Status::ServerError:  return "Внутренняя ошибка сервера";
    }
    return "Внутренняя ошибка сервера";
}

std::string makeResponse(std::int64_t cmd, Status status,
                         const json& data = json::object(),
                         const std::string& error = "") {
    const json response = {
        {"cmd", cmd},
        {"status", static_cast<int>(status)},
        {"error_msg", error.empty() ? errorText(status) : error},
        {"data", data}
    };
    // replace: битый UTF-8 из БД не должен ронять сервер
    return response.dump(-1, ' ', false, json::error_handler_t::replace);
}

} // namespace

ServerLogic::ServerLogic(UserRepository& users, MessageRepository& messages)
    : users_(users), messages_(messages) {}

std::string ServerLogic::processRequest(const std::string& request_json) {
    std::int64_t cmd = 0; // 0, если команду прочитать не удалось
    try {
        // Шаг 1: парсинг и базовая проверка
        const json request = json::parse(request_json, nullptr, false);
        if (!request.is_object()) return makeResponse(cmd, Status::BadRequest);

        if (request.contains("cmd") && request["cmd"].is_number_integer())
            cmd = request["cmd"].get<std::int64_t>();
        else
            return makeResponse(cmd, Status::BadRequest);

        if (!request.contains("login") || !request["login"].is_string() ||
            !request.contains("password") || !request["password"].is_string() ||
            !request.contains("data") || !request["data"].is_object())
            return makeResponse(cmd, Status::BadRequest);

        const auto login = request["login"].get<std::string>();
        const auto password = request["password"].get<std::string>();

        // Шаг 2: регистрация не требует авторизации
        if (cmd == static_cast<int>(Command::Register)) {
            if (login.empty() || password.empty())
                return makeResponse(cmd, Status::BadRequest);
            return makeResponse(cmd, toStatus(users_.registerUser(login, password)));
        }

        const int user_id = users_.authenticateUser(login, password);
        if (user_id <= 0) return makeResponse(cmd, Status::AuthError);

        // Отсекаем неизвестные коды до приведения к enum (защита от усечения int64)
        if (cmd < static_cast<int>(Command::Login) ||
            cmd > static_cast<int>(Command::DeleteComment))
            return makeResponse(cmd, Status::BadRequest, json::object(), "Неизвестная команда");

        // Шаги 3 и 4: выполнение и ответ
        json data = json::object();
        const Status status = execute(static_cast<Command>(cmd), user_id, request["data"], data);
        return makeResponse(cmd, status, data);
    } catch (...) {
        return makeResponse(cmd, Status::ServerError);
    }
}

Status ServerLogic::execute(Command cmd, int user_id, const json& data, json& out) {
    int id = 0;
    std::string category;
    std::string text;

    switch (cmd) {
        case Command::Login:
            return Status::Ok;

        case Command::GetFeed: {
            json feed = messages_.getFeedJson();
            if (!feed.is_array()) return Status::ServerError;
            out["messages"] = std::move(feed);
            return Status::Ok;
        }

        case Command::AddMessage:
            if (!readString(data, "category", category) || !readString(data, "text", text))
                return Status::BadRequest;
            return toStatus(messages_.addMessage(user_id, category, text));

        case Command::EditMessage:
            if (!readId(data, "message_id", id) ||
                !readString(data, "category", category) || !readString(data, "text", text))
                return Status::BadRequest;
            return toStatus(messages_.editMessage(user_id, id, category, text));

        case Command::DeleteMessage:
            if (!readId(data, "message_id", id)) return Status::BadRequest;
            return toStatus(messages_.deleteMessage(user_id, id));

        case Command::AddComment:
            if (!readId(data, "message_id", id) || !readString(data, "text", text))
                return Status::BadRequest;
            return toStatus(messages_.addComment(user_id, id, text));

        case Command::EditComment:
            if (!readId(data, "comment_id", id) || !readString(data, "text", text))
                return Status::BadRequest;
            return toStatus(messages_.editComment(user_id, id, text));

        case Command::DeleteComment:
            if (!readId(data, "comment_id", id)) return Status::BadRequest;
            return toStatus(messages_.deleteComment(user_id, id));

        case Command::Register: // обработана в processRequest
            break;
    }
    return Status::BadRequest;
}