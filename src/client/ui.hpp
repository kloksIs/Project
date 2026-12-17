// Консольный интерфейс (UI).
//
// UI отвечает только за ввод с клавиатуры и вывод в консоль. Работы с JSON,
// сокетами и проверки прав доступа здесь нет: всё идёт через методы
// ClientLogic.
//
// Класс сделан шаблоном по типу логики, чтобы в тестах вместо настоящего
// ClientLogic можно было подставить MockClientLogic без сети и сервера.
#ifndef SRC_CLIENT_UI_HPP_
#define SRC_CLIENT_UI_HPP_

#include <cctype>
#include <cstddef>
#include <exception>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include "client_logic.hpp"

namespace ui_internal {

// Убирает пробельные символы (включая '\r' от Windows) по краям строки.
inline std::string Trim(const std::string& s) {
  std::size_t begin = 0;
  std::size_t end = s.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(s[begin]))) {
    ++begin;
  }
  while (end > begin && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
    --end;
  }
  return s.substr(begin, end - begin);
}

// Разбирает строку целиком как число. Буквы, мусор и пустая строка дают
// std::nullopt.
inline std::optional<int> ParseInt(const std::string& raw) {
  const std::string s = Trim(raw);
  if (s.empty()) return std::nullopt;
  try {
    std::size_t pos = 0;
    const int value = std::stoi(s, &pos);
    if (pos != s.size()) return std::nullopt;
    return value;
  } catch (const std::exception&) {  // invalid_argument или out_of_range
    return std::nullopt;
  }
}

// Категория вводится как "it" или "#it": ведущий '#' отбрасывается.
inline std::string NormalizeCategory(const std::string& raw) {
  std::string s = Trim(raw);
  if (!s.empty() && s.front() == '#') s.erase(s.begin());
  return Trim(s);
}

inline std::string WithHash(const std::string& category) {
  if (!category.empty() && category.front() == '#') return category;
  return "#" + category;
}

}  // namespace ui_internal

template <typename Logic>
class ConsoleUI {
 public:
  explicit ConsoleUI(Logic& logic, std::istream& in = std::cin,
                     std::ostream& out = std::cout)
      : logic_(logic), in_(in), out_(out) {}

  // Бесконечный цикл меню. Завершается пунктом "0" или концом входного потока
  // (Ctrl+D / Ctrl+Z).
  void Run() {
    Screen screen = Screen::kStart;
    while (screen != Screen::kExit) {
      screen = (screen == Screen::kStart) ? StartMenu() : MainMenu();
    }
    out_ << "До свидания!\n";
  }

  // Печатает ленту в формате из ТЗ. Статический, чтобы тестировать отдельно.
  static void PrintFeed(std::ostream& out,
                        const std::vector<MessageView>& messages) {
    if (messages.empty()) {
      out << "Лента пуста.\n";
      return;
    }
    for (const MessageView& message : messages) {
      out << "[ID: " << message.id
          << "] | Категория: " << ui_internal::WithHash(message.category)
          << " | Автор: " << message.author << "\n";
      out << "Текст поста: " << message.text << "\n";
      for (const CommentView& comment : message.comments) {
        out << "   -> [Коммент ID: " << comment.id << "] " << comment.author
            << ": " << comment.text << "\n";
      }
      out << "-----------------------------------------\n";
    }
  }

 private:
  enum class Screen { kStart, kMain, kExit };

  // ---------- Ввод ----------

  // Читает строку целиком (многословный текст работает). При конце потока
  // выставляет eof_.
  std::string Ask(const std::string& prompt) {
    out_ << prompt << std::flush;
    std::string line;
    if (!std::getline(in_, line)) {
      eof_ = true;
      return {};
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return line;
  }

  // Читает ID. При ошибке ввода печатает сообщение и возвращает nullopt.
  std::optional<int> AskId(const std::string& prompt) {
    const std::string line = Ask(prompt);
    if (eof_) return std::nullopt;
    const std::optional<int> id = ui_internal::ParseInt(line);
    if (!id) PrintError("ID должен быть числом.");
    return id;
  }

  // ---------- Вывод ----------

  void PrintError(const std::string& message) {
    out_ << "[Ошибка] " << message << "\n";
  }

  // Запрашивает ленту у логики и печатает её. Возвращает true при успехе.
  bool ShowFeed() {
    std::vector<MessageView> messages;
    const ActionResult result = logic_.fetchFeed(messages);
    if (!result.success) {
      PrintError(result.error_message);
      return false;
    }
    out_ << "\n=========== ЛЕНТА СООБЩЕНИЙ ===========\n";
    PrintFeed(out_, messages);
    return true;
  }

  // Единая реакция на результат операции: при успехе сообщение и свежая лента,
  // при неудаче текст ошибки.
  void Report(const ActionResult& result, const std::string& ok_message) {
    if (!result.success) {
      PrintError(result.error_message);
      return;
    }
    out_ << ok_message << "\n";
    ShowFeed();
  }

  // ---------- Экран 1: стартовое меню ----------

  Screen StartMenu() {
    while (true) {
      if (eof_) return Screen::kExit;
      out_ << "\n===== MathChat =====\n"
              "1 - Вход\n"
              "2 - Регистрация\n"
              "0 - Выход\n";
      const std::string line = Ask("Ваш выбор: ");
      if (eof_) return Screen::kExit;

      const std::optional<int> choice = ui_internal::ParseInt(line);
      if (!choice) {
        PrintError("Введите номер пункта меню цифрой.");
        continue;
      }
      switch (*choice) {
        case 1:
          if (Authenticate(/*is_login=*/true)) return Screen::kMain;
          break;
        case 2:
          if (Authenticate(/*is_login=*/false)) return Screen::kMain;
          break;
        case 0:
          return Screen::kExit;
        default:
          PrintError("Нет такого пункта меню.");
      }
    }
  }

  // Запрашивает логин и пароль, вызывает login() или registerUser().
  // Возвращает true, если вход выполнен.
  bool Authenticate(bool is_login) {
    const std::string login = ui_internal::Trim(Ask("Логин: "));
    const std::string password = Ask("Пароль: ");
    if (eof_) return false;

    const ActionResult result = is_login ? logic_.login(login, password)
                                         : logic_.registerUser(login, password);
    if (!result.success) {
      PrintError(result.error_message);
      return false;
    }
    out_ << (is_login ? "Вход выполнен.\n"
                      : "Регистрация прошла успешно. Вы вошли в аккаунт.\n");
    return true;
  }

  // ---------- Экран 2: главное меню ----------

  Screen MainMenu() {
    ShowFeed();  // При входе сразу показываем актуальную ленту.
    while (true) {
      if (eof_) return Screen::kExit;
      out_ << "\n===== Главное меню =====\n"
              "1 - Обновить ленту\n"
              "2 - Найти посты по категории\n"
              "3 - Написать новый пост\n"
              "4 - Редактировать свой пост\n"
              "5 - Удалить свой пост\n"
              "6 - Оставить комментарий\n"
              "7 - Редактировать свой комментарий\n"
              "8 - Удалить свой комментарий\n"
              "9 - Выйти из аккаунта\n"
              "0 - Выход из программы\n";
      const std::string line = Ask("Ваш выбор: ");
      if (eof_) return Screen::kExit;

      const std::optional<int> choice = ui_internal::ParseInt(line);
      if (!choice) {
        PrintError("Введите номер пункта меню цифрой.");
        continue;
      }
      switch (*choice) {
        case 1:
          ShowFeed();
          break;
        case 2:
          FindByCategory();
          break;
        case 3:
          AddMessage();
          break;
        case 4:
          EditMessage();
          break;
        case 5:
          DeleteMessage();
          break;
        case 6:
          AddComment();
          break;
        case 7:
          EditComment();
          break;
        case 8:
          DeleteComment();
          break;
        case 9:
          logic_.logout();
          out_ << "Вы вышли из аккаунта.\n";
          return Screen::kStart;
        case 0:
          return Screen::kExit;
        default:
          PrintError("Нет такого пункта меню.");
      }
    }
  }

  void FindByCategory() {
    const std::string category = ui_internal::NormalizeCategory(
        Ask("Категория (например, it или #it): "));
    if (eof_) return;
    if (category.empty()) {
      PrintError("Категория не может быть пустой.");
      return;
    }
    const std::vector<MessageView> found = logic_.filterByCategory(category);
    if (found.empty()) {
      out_ << "Постов в категории #" << category << " не найдено.\n";
      return;
    }
    out_ << "\n=========== Категория #" << category << " ===========\n";
    PrintFeed(out_, found);
  }

  void AddMessage() {
    const std::string category =
        ui_internal::NormalizeCategory(Ask("Категория: "));
    const std::string text = ui_internal::Trim(Ask("Текст поста: "));
    if (eof_) return;
    Report(logic_.addMessage(category, text), "Пост опубликован.");
  }

  void EditMessage() {
    const std::optional<int> id = AskId("ID поста: ");
    if (!id) return;
    const std::string category =
        ui_internal::NormalizeCategory(Ask("Новая категория: "));
    const std::string text = ui_internal::Trim(Ask("Новый текст: "));
    if (eof_) return;
    Report(logic_.editMessage(*id, category, text), "Пост изменён.");
  }

  void DeleteMessage() {
    const std::optional<int> id = AskId("ID поста: ");
    if (!id) return;
    Report(logic_.deleteMessage(*id), "Пост удалён.");
  }

  void AddComment() {
    const std::optional<int> id = AskId("ID поста: ");
    if (!id) return;
    const std::string text = ui_internal::Trim(Ask("Текст комментария: "));
    if (eof_) return;
    Report(logic_.addComment(*id, text), "Комментарий добавлен.");
  }

  void EditComment() {
    const std::optional<int> id = AskId("ID комментария: ");
    if (!id) return;
    const std::string text = ui_internal::Trim(Ask("Новый текст: "));
    if (eof_) return;
    Report(logic_.editComment(*id, text), "Комментарий изменён.");
  }

  void DeleteComment() {
    const std::optional<int> id = AskId("ID комментария: ");
    if (!id) return;
    Report(logic_.deleteComment(*id), "Комментарий удалён.");
  }

  Logic& logic_;
  std::istream& in_;
  std::ostream& out_;
  // Входной поток закончился: нужно корректно выйти из программы.
  bool eof_ = false;
};

#endif  // SRC_CLIENT_UI_HPP_
