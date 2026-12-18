#include "database.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cstdio>
#include <string>
#include <string>
#include <sqlite3.h>

namespace {
  struct TempDb {
  std::string path = "test.db";
  TempDb() { std::remove(path.c_str()); }
  ~TempDb() { std::remove(path.c_str()); }
};

int countRows(const std::string& path, const char* sql) {
  sqlite3* db = nullptr;
  sqlite3_open(path.c_str(), &db);
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db, sql, -1, &st, nullptr);
  int n = (sqlite3_step(st) == SQLITE_ROW) ? sqlite3_column_int(st, 0) : -1;
  sqlite3_finalize(st);
  sqlite3_close(db);
  return n;
}

std::string storedHash(const std::string& path, const std::string& login) {
  sqlite3* db = nullptr;
  sqlite3_open(path.c_str(), &db);
  sqlite3_stmt* st = nullptr;
  sqlite3_prepare_v2(db, "SELECT password_hash FROM users WHERE login = ?", -1, &st, nullptr);
  sqlite3_bind_text(st, 1, login.c_str(), -1, SQLITE_TRANSIENT);
  std::string r;
  if (sqlite3_step(st) == SQLITE_ROW)
  r = reinterpret_cast<const char*>(sqlite3_column_text(st, 0));
  sqlite3_finalize(st);
  sqlite3_close(db);
  return r;
}
}

TEST_CASE("Users: registration and login", "[users]") {
  TempDb tmp;
  UserRepository users(tmp.path);

  SECTION("register new user") {
    CHECK(users.registerUser("alex", "pass123") == DbStatus::Success);
  }
  SECTION("duplicate login -> UserExists") {
    REQUIRE(users.registerUser("alex", "pass123") == DbStatus::Success);
    CHECK(users.registerUser("alex", "other") == DbStatus::UserExists);
  }
  SECTION("authenticate with correct password returns id > 0") {
    users.registerUser("alex", "pass123");
    CHECK(users.authenticateUser("alex", "pass123") > 0);
  }
  SECTION("wrong password -> -1") {
    users.registerUser("alex", "pass123");
    CHECK(users.authenticateUser("alex", "wrong") == -1);
    CHECK(users.authenticateUser("alex", "PASS123") == -1);
  }
  SECTION("unknown login -> -1") {
    CHECK(users.authenticateUser("nobody", "pass123") == -1);
  }
  SECTION("different users get different ids") {
    users.registerUser("alex", "pass123");
    users.registerUser("ivan", "pass456");
    int a = users.authenticateUser("alex", "pass123");
    int b = users.authenticateUser("ivan", "pass456");
    CHECK(a != b);
    CHECK(users.authenticateUser("alex", "pass456") == -1);
  }
}

TEST_CASE("Users: password storage", "[users][security]") {
  TempDb tmp;
  UserRepository users(tmp.path);
  users.registerUser("alex", "secret_pass");
  users.registerUser("ivan", "secret_pass");

  std::string h1 = storedHash(tmp.path, "alex");
  std::string h2 = storedHash(tmp.path, "ivan");

  SECTION("hash is stored as salt:hash, not plaintext") {CHECK(h1.find("secret_pass") == std::string::npos);
    CHECK(h1.find(':') != std::string::npos);
    CHECK(h1.size() == 32 + 1 + 64);
  }
  SECTION("same password gives different hashes (random salt)") {
    CHECK(h1 != h2);
  }
  SECTION("SQL injection in login is just a string") {
    CHECK(users.registerUser("x' OR '1'='1", "pass123") == DbStatus::Success);
    CHECK(users.authenticateUser("x' OR '1'='1", "pass123") > 0);
    CHECK(users.authenticateUser("x", "pass123") == -1);
  }
}

TEST_CASE("Feed: building getFeedJson", "[feed]") {
  TempDb tmp;
  UserRepository users(tmp.path);
  MessageRepository msgs(tmp.path);
  users.registerUser("alex", "pass123");
  users.registerUser("ivan", "pass456");
  int alex = users.authenticateUser("alex", "pass123");
  int ivan = users.authenticateUser("ivan", "pass456");

  SECTION("empty feed is an empty array") {
    auto feed = msgs.getFeedJson();
    CHECK(feed.is_array());
    CHECK(feed.empty());
  }
  SECTION("message with comments, authors are logins") {
    REQUIRE(msgs.addMessage(alex, "it", "Всем привет!") == DbStatus::Success);
    int mid = msgs.getFeedJson()[0]["id"].get<int>();
    REQUIRE(msgs.addComment(ivan, mid, "Привет!") == DbStatus::Success);
    REQUIRE(msgs.addComment(alex, mid, "Как дела?") == DbStatus::Success);

    auto feed = msgs.getFeedJson();
    REQUIRE(feed.size() == 1);
    CHECK(feed[0]["author"] == "alex");
    CHECK(feed[0]["category"] == "it");
    CHECK(feed[0]["text"] == "Всем привет!");
    REQUIRE(feed[0]["comments"].size() == 2);
    CHECK(feed[0]["comments"][0]["author"] == "ivan");
    CHECK(feed[0]["comments"][0]["text"] == "Привет!");
    CHECK(feed[0]["comments"][1]["author"] == "alex");
  }
  SECTION("message without comments has empty comments array") {msgs.addMessage(alex, "news", "text");
    auto feed = msgs.getFeedJson();
    REQUIRE(feed.size() == 1);
    CHECK(feed[0]["comments"].is_array());
    CHECK(feed[0]["comments"].empty());
  }
  SECTION("no user ids, passwords or hashes leak") {
    msgs.addMessage(alex, "it", "text");
    int mid = msgs.getFeedJson()[0]["id"].get<int>();
    msgs.addComment(ivan, mid, "comment");
    auto feed = msgs.getFeedJson();
    CHECK(feed[0].size() == 5); // id, author, category, text, comments
    CHECK(feed[0]["comments"][0].size() == 3);
    std::string dump = feed.dump();
    CHECK(dump.find("password") == std::string::npos);
    CHECK(dump.find("hash") == std::string::npos);
    CHECK(dump.find("salt") == std::string::npos);
    CHECK(dump.find("user_id") == std::string::npos);
  }
  SECTION("several messages keep their own comments") {
    msgs.addMessage(alex, "a", "first");
    msgs.addMessage(ivan, "b", "second");
    auto f = msgs.getFeedJson();
    int m1 = f[0]["id"].get<int>();
    int m2 = f[1]["id"].get<int>();
    msgs.addComment(ivan, m2, "to second");
    msgs.addComment(alex, m1, "to first");

    auto feed = msgs.getFeedJson();
    CHECK(feed[0]["comments"].size() == 1);
    CHECK(feed[0]["comments"][0]["text"] == "to first");
    CHECK(feed[1]["comments"][0]["text"] == "to second");
  }
  SECTION("SQL injection in text stays plain text") {
    std::string evil = "x'); DROP TABLE messages;--";
    CHECK(msgs.addMessage(alex, "it", evil) == DbStatus::Success);
    auto feed = msgs.getFeedJson();
    REQUIRE(feed.size() == 1);
    CHECK(feed[0]["text"] == evil);
  }
  SECTION("data survives reopening the file") {
    msgs.addMessage(alex, "it", "persistent");
    MessageRepository again(tmp.path);
    CHECK(again.getFeedJson().size() == 1);
  }
}

TEST_CASE("Ownership: edit and delete messages", "[access]") {
  TempDb tmp;
  UserRepository users(tmp.path);
  MessageRepository msgs(tmp.path);
  users.registerUser("alex", "pass123");
  users.registerUser("ivan", "pass456");
  int alex = users.authenticateUser("alex", "pass123");
  int ivan = users.authenticateUser("ivan", "pass456");
  msgs.addMessage(alex, "it", "original");
  int mid = msgs.getFeedJson()[0]["id"].get<int>();

  SECTION("author can edit") {
    CHECK(msgs.editMessage(alex, mid, "news", "changed") == DbStatus::Success);
    auto feed = msgs.getFeedJson();
    CHECK(feed[0]["category"] == "news");
    CHECK(feed[0]["text"] == "changed");
  }
  SECTION("foreign edit -> AccessDenied, data unchanged") {
    CHECK(msgs.editMessage(ivan, mid, "x", "hacked") == DbStatus::AccessDenied);
    CHECK(msgs.getFeedJson()[0]["text"] == "original");
  }
  SECTION("edit missing message -> NotFound") {
    CHECK(msgs.editMessage(alex, 9999, "x", "y") == DbStatus::NotFound);
  }
  SECTION("foreign delete -> AccessDenied, message stays") {
    CHECK(msgs.deleteMessage(ivan, mid) == DbStatus::AccessDenied);
    CHECK(msgs.getFeedJson().size() == 1);
  }
  SECTION("delete missing message -> NotFound") {
    CHECK(msgs.deleteMessage(alex, 9999) == DbStatus::NotFound);
  }
  SECTION("author can delete") {
    CHECK(msgs.deleteMessage(alex, mid) == DbStatus::Success);
    CHECK(msgs.getFeedJson().empty());
  }
}

TEST_CASE("Comments: add, edit, delete", "[comments]") {
  TempDb tmp;
  UserRepository users(tmp.path);
  MessageRepository msgs(tmp.path);
  users.registerUser("alex", "pass123");
  users.registerUser("ivan", "pass456");
  int alex = users.authenticateUser("alex", "pass123");int ivan = users.authenticateUser("ivan", "pass456");
  msgs.addMessage(alex, "it", "post");
  int mid = msgs.getFeedJson()[0]["id"].get<int>();
  
  SECTION("comment on missing message -> NotFound") {
    CHECK(msgs.addComment(ivan, 9999, "orphan") == DbStatus::NotFound);
    CHECK(countRows(tmp.path, "SELECT COUNT(*) FROM comments") == 0);
  }
  
  REQUIRE(msgs.addComment(ivan, mid, "answer") == DbStatus::Success);
  int cid = msgs.getFeedJson()[0]["comments"][0]["id"].get<int>();
  
  SECTION("author can edit own comment") {
    CHECK(msgs.editComment(ivan, cid, "edited") == DbStatus::Success);
    CHECK(msgs.getFeedJson()[0]["comments"][0]["text"] == "edited");
  }
  SECTION("foreign edit -> AccessDenied") {
    CHECK(msgs.editComment(alex, cid, "hacked") == DbStatus::AccessDenied);
    CHECK(msgs.getFeedJson()[0]["comments"][0]["text"] == "answer");
  }
  SECTION("edit missing comment -> NotFound") {
    CHECK(msgs.editComment(ivan, 9999, "x") == DbStatus::NotFound);
  }
  SECTION("foreign delete -> AccessDenied") {
    CHECK(msgs.deleteComment(alex, cid) == DbStatus::AccessDenied);
    CHECK(msgs.getFeedJson()[0]["comments"].size() == 1);
  }
  SECTION("delete missing comment -> NotFound") {
    CHECK(msgs.deleteComment(ivan, 9999) == DbStatus::NotFound);
  }
  SECTION("author can delete own comment") {
    CHECK(msgs.deleteComment(ivan, cid) == DbStatus::Success);
    CHECK(msgs.getFeedJson()[0]["comments"].empty());
  }
}

TEST_CASE("Cascade: deleting a message removes its comments", "[cascade]") {
  TempDb tmp;
  UserRepository users(tmp.path);
  MessageRepository msgs(tmp.path);
  users.registerUser("alex", "pass123");
  users.registerUser("ivan", "pass456");
  int alex = users.authenticateUser("alex", "pass123");
  int ivan = users.authenticateUser("ivan", "pass456");
  
  msgs.addMessage(alex, "it", "to delete");
  msgs.addMessage(ivan, "it", "to keep");auto f = msgs.getFeedJson();
  int doomed = f[0]["id"].get<int>();
  int kept = f[1]["id"].get<int>();
  msgs.addComment(ivan, doomed, "c1");
  msgs.addComment(alex, doomed, "c2");
  msgs.addComment(alex, kept, "c3");
  REQUIRE(countRows(tmp.path, "SELECT COUNT(*) FROM comments") == 3);
  
  REQUIRE(msgs.deleteMessage(alex, doomed) == DbStatus::Success);
  
  CHECK(countRows(tmp.path, "SELECT COUNT(*) FROM comments") == 1);
  auto feed = msgs.getFeedJson();
  REQUIRE(feed.size() == 1);
  CHECK(feed[0]["id"].get<int>() == kept);
  CHECK(feed[0]["comments"].size() == 1);
}
