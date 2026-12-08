#include "database.hpp"

#include <openssl/crypto.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
#include <sqlite3.h>

#include <stdexcept>
#include <unordered_map>
#include <vector>

namespace {


class Stmt {
public:
    Stmt(sqlite3* db, const char* sql) : db_(db) {
        if (sqlite3_prepare_v2(db, sql, -1, &s_, nullptr) != SQLITE_OK)
            throw std::runtime_error(sqlite3_errmsg(db));
    }
    ~Stmt() { sqlite3_finalize(s_); }
    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;

    // Только биндинг параметров (?), склейки SQL нет нигде.
    void text(int i, const std::string& v) {
        sqlite3_bind_text(s_, i, v.c_str(), (int)v.size(), SQLITE_TRANSIENT);
    }
    void integer(int i, int v) { sqlite3_bind_int(s_, i, v); }
    int step() { return sqlite3_step(s_); }
    int colInt(int i) { return sqlite3_column_int(s_, i); }
    std::string colText(int i) {
        const unsigned char* p = sqlite3_column_text(s_, i);
        return p ? reinterpret_cast<const char*>(p) : "";
    }

private:
    sqlite3* db_;
    sqlite3_stmt* s_ = nullptr;
};

void execOrThrow(sqlite3* db, const char* sql) {
    char* err = nullptr;
    if (sqlite3_exec(db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        std::string m = err ? err : "sqlite error";
        sqlite3_free(err);
        throw std::runtime_error(m);
    }
}

bool isConstraint(int rc) { return (rc & 0xFF) == SQLITE_CONSTRAINT; }

constexpr int kSaltLen = 16;

std::string toHex(const unsigned char* data, size_t n) {
    static const char* d = "0123456789abcdef";
    std::string s;
    s.reserve(n * 2);
    for (size_t i = 0; i < n; ++i) {
        s.push_back(d[data[i] >> 4]);
        s.push_back(d[data[i] & 0x0F]);
    }
    return s;
}

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool fromHex(const std::string& hex, std::vector<unsigned char>& out) {
    if (hex.size() % 2 != 0) return false;
    out.clear();
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = hexVal(hex[i]), lo = hexVal(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back((unsigned char)(hi * 16 + lo));
    }
    return true;
}


std::string saltedHash(const std::vector<unsigned char>& salt, const std::string& password) {
    std::vector<unsigned char> buf(salt);
    buf.insert(buf.end(), password.begin(), password.end());
    unsigned char out[SHA256_DIGEST_LENGTH];
    SHA256(buf.data(), buf.size(), out);
    return toHex(out, SHA256_DIGEST_LENGTH);
}


DbStatus checkOwner(sqlite3* db, const char* sql, int record_id, int user_id) {
    Stmt s(db, sql);
    s.integer(1, record_id);
    int rc = s.step();
    if (rc == SQLITE_DONE) return DbStatus::NotFound;
    if (rc != SQLITE_ROW) return DbStatus::Error;
    return s.colInt(0) == user_id ? DbStatus::Success : DbStatus::AccessDenied;
}

}  
DbBase::DbBase(const std::string& db_path) {
    if (sqlite3_open(db_path.c_str(), &db_) != SQLITE_OK) {
        std::string m = db_ ? sqlite3_errmsg(db_) : "cannot open database";
        sqlite3_close(db_);
        db_ = nullptr;
        throw std::runtime_error(m);
    }
    try {
        sqlite3_busy_timeout(db_, 2000);
        execOrThrow(db_, "PRAGMA foreign_keys = ON;");
        execOrThrow(db_,
            "CREATE TABLE IF NOT EXISTS users ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " login TEXT UNIQUE NOT NULL,"
            " password_hash TEXT NOT NULL);"
            "CREATE TABLE IF NOT EXISTS messages ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " category TEXT NOT NULL,"
            " text TEXT NOT NULL,"
            " user_id INTEGER NOT NULL,"
            " FOREIGN KEY(user_id) REFERENCES users(id));"
            "CREATE TABLE IF NOT EXISTS comments ("
            " id INTEGER PRIMARY KEY AUTOINCREMENT,"
            " message_id INTEGER NOT NULL,"
            " user_id INTEGER NOT NULL,"
            " text TEXT NOT NULL,"
            " FOREIGN KEY(message_id) REFERENCES messages(id) ON DELETE CASCADE,"
            " FOREIGN KEY(user_id) REFERENCES users(id));");
    } catch (...) {
        sqlite3_close(db_);
        db_ = nullptr;
        throw;
    }
}

DbBase::~DbBase() { sqlite3_close(db_); }


DbStatus UserRepository::registerUser(const std::string& login, const std::string& raw_password) {
    try {
        {
            Stmt s(db_, "SELECT 1 FROM users WHERE login = ?");
            s.text(1, login);
            if (s.step() == SQLITE_ROW) return DbStatus::UserExists;
        }
        std::vector<unsigned char> salt(kSaltLen);
        if (RAND_bytes(salt.data(), kSaltLen) != 1) return DbStatus::Error;
        std::string stored = toHex(salt.data(), salt.size()) + ":" + saltedHash(salt, raw_password);

        Stmt ins(db_, "INSERT INTO users (login, password_hash) VALUES (?, ?)");
        ins.text(1, login);
        ins.text(2, stored);
        int rc = ins.step();
        if (rc == SQLITE_DONE) return DbStatus::Success;
        if (isConstraint(rc)) return DbStatus::UserExists;
        return DbStatus::Error;
    } catch (...) {
        return DbStatus::Error;
    }
}

int UserRepository::authenticateUser(const std::string& login, const std::string& raw_password) {
    try {
        Stmt s(db_, "SELECT id, password_hash FROM users WHERE login = ?");
        s.text(1, login);
        if (s.step() != SQLITE_ROW) return -1;
        int id = s.colInt(0);
        std::string stored = s.colText(1);

        size_t colon = stored.find(':');
        if (colon == std::string::npos) return -1;
        std::vector<unsigned char> salt;
        if (!fromHex(stored.substr(0, colon), salt)) return -1;

        std::string expected = stored.substr(colon + 1);
        std::string actual = saltedHash(salt, raw_password);
        if (expected.size() != actual.size()) return -1;
        return CRYPTO_memcmp(expected.data(), actual.data(), actual.size()) == 0 ? id : -1;
    } catch (...) {
        return -1;
    }
}


nlohmann::json MessageRepository::getFeedJson() {
    nlohmann::json messages = nlohmann::json::array();
    std::unordered_map<int, size_t> index;  // id сообщения -> позиция в массиве

    {
        Stmt s(db_,
               "SELECT m.id, u.login, m.category, m.text "
               "FROM messages m JOIN users u ON u.id = m.user_id ORDER BY m.id");
        while (s.step() == SQLITE_ROW) {
            int id = s.colInt(0);
            index[id] = messages.size();
            messages.push_back({{"id", id},
                                {"author", s.colText(1)},
                                {"category", s.colText(2)},
                                {"text", s.colText(3)},
                                {"comments", nlohmann::json::array()}});
        }
    }
    {
        Stmt s(db_,
               "SELECT c.id, c.message_id, u.login, c.text "
               "FROM comments c JOIN users u ON u.id = c.user_id ORDER BY c.id");
        while (s.step() == SQLITE_ROW) {
            auto it = index.find(s.colInt(1));
            if (it == index.end()) continue;
            messages[it->second]["comments"].push_back(
                {{"id", s.colInt(0)}, {"author", s.colText(2)}, {"text", s.colText(3)}});
        }
    }
    return messages;
}

DbStatus MessageRepository::addMessage(int user_id, const std::string& category,
                                       const std::string& text) {
    try {
        Stmt s(db_, "INSERT INTO messages (category, text, user_id) VALUES (?, ?, ?)");
        s.text(1, category);
        s.text(2, text);
        s.integer(3, user_id);
        return s.step() == SQLITE_DONE ? DbStatus::Success : DbStatus::Error;
    } catch (...) {
        return DbStatus::Error;
    }
}

DbStatus MessageRepository::editMessage(int user_id, int message_id, const std::string& category,
                                        const std::string& text) {
    try {
        DbStatus st = checkOwner(db_, "SELECT user_id FROM messages WHERE id = ?", message_id, user_id);
        if (st != DbStatus::Success) return st;
        Stmt s(db_, "UPDATE messages SET category = ?, text = ? WHERE id = ?");
        s.text(1, category);
        s.text(2, text);
        s.integer(3, message_id);
        return s.step() == SQLITE_DONE ? DbStatus::Success : DbStatus::Error;
    } catch (...) {
        return DbStatus::Error;
    }
}

DbStatus MessageRepository::deleteMessage(int user_id, int message_id) {
    try {
        DbStatus st = checkOwner(db_, "SELECT user_id FROM messages WHERE id = ?", message_id, user_id);
        if (st != DbStatus::Success) return st;
        Stmt s(db_, "DELETE FROM messages WHERE id = ?");  // комментарии уходят каскадом
        s.integer(1, message_id);
        return s.step() == SQLITE_DONE ? DbStatus::Success : DbStatus::Error;
    } catch (...) {
        return DbStatus::Error;
    }
}

DbStatus MessageRepository::addComment(int user_id, int message_id, const std::string& text) {
    try {
        {
            Stmt s(db_, "SELECT 1 FROM messages WHERE id = ?");
            s.integer(1, message_id);
            if (s.step() != SQLITE_ROW) return DbStatus::NotFound;
        }
        Stmt s(db_, "INSERT INTO comments (message_id, user_id, text) VALUES (?, ?, ?)");
        s.integer(1, message_id);
        s.integer(2, user_id);
        s.text(3, text);
        return s.step() == SQLITE_DONE ? DbStatus::Success : DbStatus::Error;
    } catch (...) {
        return DbStatus::Error;
    }
}

DbStatus MessageRepository::editComment(int user_id, int comment_id, const std::string& text) {
    try {
        DbStatus st = checkOwner(db_, "SELECT user_id FROM comments WHERE id = ?", comment_id, user_id);
        if (st != DbStatus::Success) return st;
        Stmt s(db_, "UPDATE comments SET text = ? WHERE id = ?");
        s.text(1, text);
        s.integer(2, comment_id);
        return s.step() == SQLITE_DONE ? DbStatus::Success : DbStatus::Error;
    } catch (...) {
        return DbStatus::Error;
    }
}

DbStatus MessageRepository::deleteComment(int user_id, int comment_id) {
    try {
        DbStatus st = checkOwner(db_, "SELECT user_id FROM comments WHERE id = ?", comment_id, user_id);
        if (st != DbStatus::Success) return st;
        Stmt s(db_, "DELETE FROM comments WHERE id = ?");
        s.integer(1, comment_id);
        return s.step() == SQLITE_DONE ? DbStatus::Success : DbStatus::Error;
    } catch (...) {
        return DbStatus::Error;
    }
}
