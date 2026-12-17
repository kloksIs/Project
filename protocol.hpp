#pragma once

namespace protocol {

// Коды команд от клиента к серверу
enum class Command : int {
    Register = 1,
    Login = 2,
    GetFeed = 3,
    AddMessage = 4,
    EditMessage = 5,
    DeleteMessage = 6,
    AddComment = 7,
    EditComment = 8,
    DeleteComment = 9
};

// Коды статусов ответа от сервера
enum class Status : int {
    Ok = 0,           // Успешно
    AuthError = 1,    // Неверный логин или пароль
    UserExists = 2,   // Логин уже занят
    AccessDenied = 3, // Чужой пост или комментарий
    NotFound = 4,     // Пост или комментарий не найден
    BadRequest = 5,   // Ошибка формата JSON или пустые поля
    ServerError = 6   // Внутренняя ошибка БД или сервера
};

} // namespace protocol
