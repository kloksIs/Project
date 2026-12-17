#include "client_logic.hpp"

#include <connect.hpp>
#include <nlohmann/json.hpp>

#include <exception>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr char kEmptyFieldsError[] = "Поля не могут быть пустыми";
constexpr char kConnectionError[] = "Ошибка соединения с сервером";

// Adapts the existing ClientConnect network layer to the mockable interface.
class ClientConnectAdapter final : public IClientConnection {
 public:
  ClientConnectAdapter(const std::string& host, int port)
      : client_(host, port) {}

  void Connect() override { client_.Connect(); }
  void Send(const std::string& message) override {
    std::string mutable_message = message;
    client_.Send(mutable_message);
  }
  std::string Receive() override { return client_.Receive(); }
  void Disconnect() override { client_.Disconnect(); }

 private:
  ClientConnect client_;
};

std::string StatusErrorMessage(protocol::Status status) {
  switch (status) {
    case protocol::Status::Ok:
      return "";
    case protocol::Status::AuthError:
      return "Неверный логин или пароль";
    case protocol::Status::UserExists:
      return "Логин уже занят";
    case protocol::Status::AccessDenied:
      return "Нет прав на изменение чужой записи";
    case protocol::Status::NotFound:
      return "Сообщение или комментарий не найдены";
    case protocol::Status::BadRequest:
      return "Некорректный запрос";
    case protocol::Status::ServerError:
      return "Внутренняя ошибка сервера";
  }
  return "Неизвестная ошибка сервера";
}

ActionResult SendCommand(IClientConnection* connection,
                         protocol::Command command,
                         const std::string& login,
                         const std::string& password,
                         const nlohmann::json& data,
                         nlohmann::json* response) {
  if (connection == nullptr || response == nullptr) {
    return {false, kConnectionError};
  }

  try {
    const nlohmann::json request = {
        {"cmd", static_cast<int>(command)},
        {"login", login},
        {"password", password},
        {"data", data},
    };
    const std::string request_json = request.dump();
    connection->Send(request_json);

    const std::string raw_response = connection->Receive();
    if (raw_response.empty()) {
      return {false, kConnectionError};
    }

    nlohmann::json parsed = nlohmann::json::parse(raw_response);
    if (!parsed.is_object() || !parsed.contains("status") ||
        !parsed["status"].is_number_integer()) {
      return {false, kConnectionError};
    }

    const int status_code = parsed["status"].get<int>();
    if (status_code != static_cast<int>(protocol::Status::Ok)) {
      std::string error_message;
      if (parsed.contains("error_msg") && parsed["error_msg"].is_string()) {
        error_message = parsed["error_msg"].get<std::string>();
      }
      if (error_message.empty()) {
        error_message =
            StatusErrorMessage(static_cast<protocol::Status>(status_code));
      }
      return {false, error_message};
    }

    *response = std::move(parsed);
    return {true, ""};
  } catch (const std::exception&) {
    return {false, kConnectionError};
  } catch (...) {
    return {false, kConnectionError};
  }
}

ActionResult ParseFeedResponse(const nlohmann::json& response,
                               std::vector<MessageView>* messages) {
  if (messages == nullptr) {
    return {false, kConnectionError};
  }

  try {
    const nlohmann::json& messages_json = response.at("data").at("messages");
    if (!messages_json.is_array()) {
      return {false, kConnectionError};
    }

    std::vector<MessageView> parsed_messages;
    parsed_messages.reserve(messages_json.size());

    for (const auto& message_json : messages_json) {
      MessageView message;
      message.id = message_json.at("id").get<int>();
      message.author = message_json.at("author").get<std::string>();
      message.category = message_json.at("category").get<std::string>();
      message.text = message_json.at("text").get<std::string>();

      if (message_json.contains("comments")) {
        const nlohmann::json& comments_json = message_json.at("comments");
        if (!comments_json.is_array()) {
          return {false, kConnectionError};
        }
        for (const auto& comment_json : comments_json) {
          CommentView comment;
          comment.id = comment_json.at("id").get<int>();
          comment.author = comment_json.at("author").get<std::string>();
          comment.text = comment_json.at("text").get<std::string>();
          message.comments.push_back(std::move(comment));
        }
      }
      parsed_messages.push_back(std::move(message));
    }

    *messages = std::move(parsed_messages);
    return {true, ""};
  } catch (const std::exception&) {
    return {false, kConnectionError};
  }
}

}  // namespace

ClientLogic::ClientLogic(const std::string& host, int port) {
  std::unique_ptr<ClientConnectAdapter> connection;
  try {
    connection = std::make_unique<ClientConnectAdapter>(host, port);
    connection->Connect();
    connection_ = std::move(connection);
  } catch (...) {
    if (connection != nullptr) {
      try {
        connection->Disconnect();
      } catch (...) {
      }
    }
    connection_.reset();
  }
}

ClientLogic::ClientLogic(std::unique_ptr<IClientConnection> connection)
    : connection_(std::move(connection)) {
  if (connection_ == nullptr) {
    return;
  }
  try {
    connection_->Connect();
  } catch (...) {
    try {
      connection_->Disconnect();
    } catch (...) {
    }
    connection_.reset();
  }
}

ClientLogic::~ClientLogic() {
  if (connection_ != nullptr) {
    try {
      connection_->Disconnect();
    } catch (...) {
    }
  }
}

ActionResult ClientLogic::registerUser(const std::string& login,
                                       const std::string& password) {
  if (login.empty() || password.empty()) {
    return {false, kEmptyFieldsError};
  }

  nlohmann::json response;
  ActionResult result =
      SendCommand(connection_.get(), protocol::Command::Register, login,
                  password, nlohmann::json::object(), &response);
  if (!result.success) {
    return result;
  }

  login_ = login;
  password_ = password;
  feed_cache_.clear();
  return {true, ""};
}

ActionResult ClientLogic::login(const std::string& login,
                                const std::string& password) {
  if (login.empty() || password.empty()) {
    return {false, kEmptyFieldsError};
  }

  nlohmann::json response;
  ActionResult result =
      SendCommand(connection_.get(), protocol::Command::Login, login,
                  password, nlohmann::json::object(), &response);
  if (!result.success) {
    return result;
  }

  login_ = login;
  password_ = password;
  feed_cache_.clear();
  return {true, ""};
}

void ClientLogic::logout() {
  login_.clear();
  password_.clear();
  feed_cache_.clear();
}

ActionResult ClientLogic::fetchFeed(std::vector<MessageView>& out_messages) {
  nlohmann::json response;
  ActionResult result = SendCommand(
      connection_.get(), protocol::Command::GetFeed, login_, password_,
      nlohmann::json::object(), &response);
  if (!result.success) {
    return result;
  }

  std::vector<MessageView> parsed_messages;
  result = ParseFeedResponse(response, &parsed_messages);
  if (!result.success) {
    return result;
  }

  feed_cache_ = parsed_messages;
  out_messages = std::move(parsed_messages);
  return {true, ""};
}

std::vector<MessageView> ClientLogic::filterByCategory(
    const std::string& category) const {
  std::vector<MessageView> result;
  for (const MessageView& message : feed_cache_) {
    if (message.category == category) {
      result.push_back(message);
    }
  }
  return result;
}

ActionResult ClientLogic::addMessage(const std::string& category,
                                     const std::string& text) {
  if (category.empty() || text.empty()) {
    return {false, kEmptyFieldsError};
  }

  const nlohmann::json data = {
      {"category", category},
      {"text", text},
  };
  nlohmann::json response;
  return SendCommand(connection_.get(), protocol::Command::AddMessage, login_,
                     password_, data, &response);
}

ActionResult ClientLogic::editMessage(int message_id,
                                      const std::string& category,
                                      const std::string& text) {
  if (category.empty() || text.empty()) {
    return {false, kEmptyFieldsError};
  }

  const nlohmann::json data = {
      {"message_id", message_id},
      {"category", category},
      {"text", text},
  };
  nlohmann::json response;
  return SendCommand(connection_.get(), protocol::Command::EditMessage, login_,
                     password_, data, &response);
}

ActionResult ClientLogic::deleteMessage(int message_id) {
  const nlohmann::json data = {
      {"message_id", message_id},
  };
  nlohmann::json response;
  return SendCommand(connection_.get(), protocol::Command::DeleteMessage,
                     login_, password_, data, &response);
}

ActionResult ClientLogic::addComment(int message_id, const std::string& text) {
  if (text.empty()) {
    return {false, kEmptyFieldsError};
  }

  const nlohmann::json data = {
      {"message_id", message_id},
      {"text", text},
  };
  nlohmann::json response;
  return SendCommand(connection_.get(), protocol::Command::AddComment, login_,
                     password_, data, &response);
}

ActionResult ClientLogic::editComment(int comment_id, const std::string& text) {
  if (text.empty()) {
    return {false, kEmptyFieldsError};
  }

  const nlohmann::json data = {
      {"comment_id", comment_id},
      {"text", text},
  };
  nlohmann::json response;
  return SendCommand(connection_.get(), protocol::Command::EditComment, login_,
                     password_, data, &response);
}

ActionResult ClientLogic::deleteComment(int comment_id) {
  const nlohmann::json data = {
      {"comment_id", comment_id},
  };
  nlohmann::json response;
  return SendCommand(connection_.get(), protocol::Command::DeleteComment,
                     login_, password_, data, &response);
}
