#pragma once

#include <memory>
#include <string>
#include <vector>

#include <common/protocol.hpp>

struct CommentView {
  int id;
  std::string author;
  std::string text;
};

struct MessageView {
  int id;
  std::string author;
  std::string category;
  std::string text;
  std::vector<CommentView> comments;
};

struct ActionResult {
  bool success;
  std::string error_message;
};

// Minimal transport interface matching ClientConnect. The production adapter
// wraps ClientConnect, while unit tests inject a mock implementation.
class IClientConnection {
 public:
  virtual ~IClientConnection() = default;

  virtual void Connect() = 0;
  virtual void Send(const std::string& message) = 0;
  virtual std::string Receive() = 0;
  virtual void Disconnect() = 0;
};

// Client-side logic and session state for the MathChat protocol.
class ClientLogic {
 public:
  ClientLogic(const std::string& host, int port);
  explicit ClientLogic(std::unique_ptr<IClientConnection> connection);
  ~ClientLogic();

  ClientLogic(const ClientLogic&) = delete;
  ClientLogic& operator=(const ClientLogic&) = delete;

  ActionResult registerUser(const std::string& login,
                            const std::string& password);
  ActionResult login(const std::string& login, const std::string& password);
  void logout();

  ActionResult fetchFeed(std::vector<MessageView>& out_messages);
  std::vector<MessageView> filterByCategory(
      const std::string& category) const;

  ActionResult addMessage(const std::string& category, const std::string& text);
  ActionResult editMessage(int message_id, const std::string& category,
                           const std::string& text);
  ActionResult deleteMessage(int message_id);

  ActionResult addComment(int message_id, const std::string& text);
  ActionResult editComment(int comment_id, const std::string& text);
  ActionResult deleteComment(int comment_id);

 private:
  std::unique_ptr<IClientConnection> connection_;
  std::string login_;
  std::string password_;
  std::vector<MessageView> feed_cache_;
};
