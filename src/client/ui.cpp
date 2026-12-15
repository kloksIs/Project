#include "ui.hpp"

#include <cctype>
#include <exception>
#include <string>
#include <utility>
#include <vector>

ConsoleUI::ConsoleUI(ClientLogic& logic, std::istream& input,
                     std::ostream& output)
    : logic_(logic), input_(input), output_(output) {}

void ConsoleUI::Run() {
  while (true) {
    PrintStartMenu();

    int choice = 0;
    if (ReadIntUntilValid("Выберите пункт: ",
                          "Ошибка: введите номер пункта цифрой.", &choice) ==
        InputStatus::kEnd) {
      return;
    }

    if (choice == 0) {
      return;
    }

    if (choice == 1 || choice == 2) {
      std::string login;
      std::string password;
      if (ReadLine("Логин: ", &login) != InputStatus::kOk ||
          ReadLine("Пароль: ", &password) != InputStatus::kOk) {
        return;
      }

      ActionResult result =
          choice == 1 ? logic_.login(login, password)
                      : logic_.registerUser(login, password);
      if (!result.success) {
        output_ << result.error_message << '\n';
        continue;
      }

      if (RunMainMenu() == MainMenuResult::kExit) {
        return;
      }
    } else {
      output_ << "Ошибка: такого пункта нет.\n";
    }
  }
}

ConsoleUI::MainMenuResult ConsoleUI::RunMainMenu() {
  RefreshAndPrint();

  while (true) {
    PrintMainMenu();

    int choice = 0;
    if (ReadIntUntilValid("Выберите пункт: ",
                          "Ошибка: введите номер пункта цифрой.", &choice) ==
        InputStatus::kEnd) {
      return MainMenuResult::kExit;
    }

    switch (choice) {
      case 0:
        return MainMenuResult::kExit;
      case 1:
        RefreshAndPrint();
        break;
      case 2: {
        std::string category;
        if (ReadLine("Категория: ", &category) != InputStatus::kOk) {
          return MainMenuResult::kExit;
        }
        PrintFeed(logic_.filterByCategory(category));
        break;
      }
      case 3: {
        std::string category;
        std::string text;
        if (ReadLine("Категория: ", &category) != InputStatus::kOk ||
            ReadLine("Текст поста: ", &text) != InputStatus::kOk) {
          return MainMenuResult::kExit;
        }
        ProcessActionResult(logic_.addMessage(category, text));
        break;
      }
      case 4: {
        int message_id = 0;
        std::string category;
        std::string text;
        if (ReadIntUntilValid("ID поста: ", "Ошибка: ID должен быть числом.",
                              &message_id) == InputStatus::kEnd) {
          return MainMenuResult::kExit;
        }
        if (ReadLine("Новая категория: ", &category) != InputStatus::kOk ||
            ReadLine("Новый текст: ", &text) != InputStatus::kOk) {
          return MainMenuResult::kExit;
        }
        ProcessActionResult(logic_.editMessage(message_id, category, text));
        break;
      }
      case 5: {
        int message_id = 0;
        if (ReadIntUntilValid("ID поста: ", "Ошибка: ID должен быть числом.",
                              &message_id) == InputStatus::kEnd) {
          return MainMenuResult::kExit;
        }
        ProcessActionResult(logic_.deleteMessage(message_id));
        break;
      }
      case 6: {
        int message_id = 0;
        std::string text;
        if (ReadIntUntilValid("ID поста: ", "Ошибка: ID должен быть числом.",
                              &message_id) == InputStatus::kEnd) {
          return MainMenuResult::kExit;
        }
        if (ReadLine("Текст комментария: ", &text) != InputStatus::kOk) {
          return MainMenuResult::kExit;
        }
        ProcessActionResult(logic_.addComment(message_id, text));
        break;
      }
      case 7: {
        int comment_id = 0;
        std::string text;
        if (ReadIntUntilValid("ID комментария: ",
                              "Ошибка: ID должен быть числом.",
                              &comment_id) == InputStatus::kEnd) {
          return MainMenuResult::kExit;
        }
        if (ReadLine("Новый текст: ", &text) != InputStatus::kOk) {
          return MainMenuResult::kExit;
        }
        ProcessActionResult(logic_.editComment(comment_id, text));
        break;
      }
      case 8: {
        int comment_id = 0;
        if (ReadIntUntilValid("ID комментария: ",
                              "Ошибка: ID должен быть числом.",
                              &comment_id) == InputStatus::kEnd) {
          return MainMenuResult::kExit;
        }
        ProcessActionResult(logic_.deleteComment(comment_id));
        break;
      }
      case 9:
        logic_.logout();
        output_ << "Вы вышли из аккаунта.\n";
        return MainMenuResult::kLogout;
      default:
        output_ << "Ошибка: такого пункта нет.\n";
        break;
    }
  }
}

void ConsoleUI::PrintStartMenu() const {
  output_ << "\n=== MathChat ===\n"
          << "1 - Вход в аккаунт\n"
          << "2 - Регистрация\n"
          << "0 - Выход\n";
}

void ConsoleUI::PrintMainMenu() const {
  output_ << "\n"
          << "1 - Обновить ленту\n"
          << "2 - Найти посты по категории\n"
          << "3 - Написать новый пост\n"
          << "4 - Редактировать свой пост\n"
          << "5 - Удалить свой пост\n"
          << "6 - Оставить комментарий\n"
          << "7 - Редактировать свой комментарий\n"
          << "8 - Удалить свой комментарий\n"
          << "9 - Выйти из аккаунта\n"
          << "0 - Выход\n";
}

void ConsoleUI::PrintFeed(const std::vector<MessageView>& messages) const {
  if (messages.empty()) {
    output_ << "Лента пуста.\n";
    return;
  }

  for (const MessageView& message : messages) {
    output_ << "[ID: " << message.id << "] | Категория: #"
            << message.category << " | Автор: " << message.author << "\n";
    output_ << "Текст поста: " << message.text << "\n";
    for (const CommentView& comment : message.comments) {
      output_ << "   -> [Коммент ID: " << comment.id << "] "
              << comment.author << ": " << comment.text << "\n";
    }
    output_ << "-----------------------------------------\n";
  }
}

void ConsoleUI::ProcessActionResult(const ActionResult& result) {
  if (!result.success) {
    output_ << result.error_message << '\n';
    return;
  }
  RefreshAndPrint();
}

bool ConsoleUI::RefreshAndPrint() {
  std::vector<MessageView> messages;
  ActionResult result = logic_.fetchFeed(messages);
  if (!result.success) {
    output_ << result.error_message << '\n';
    return false;
  }
  PrintFeed(messages);
  return true;
}

ConsoleUI::InputStatus ConsoleUI::ReadLine(const std::string& prompt,
                                           std::string* value) {
  output_ << prompt;
  if (!std::getline(input_, *value)) {
    output_ << '\n';
    return InputStatus::kEnd;
  }
  return InputStatus::kOk;
}

ConsoleUI::InputStatus ConsoleUI::ReadInt(const std::string& prompt,
                                          int* value) {
  std::string line;
  const InputStatus line_status = ReadLine(prompt, &line);
  if (line_status != InputStatus::kOk) {
    return line_status;
  }

  try {
    std::size_t processed = 0;
    const int parsed = std::stoi(line, &processed);
    while (processed < line.size() &&
           std::isspace(static_cast<unsigned char>(line[processed]))) {
      ++processed;
    }
    if (processed != line.size()) {
      return InputStatus::kInvalid;
    }
    *value = parsed;
    return InputStatus::kOk;
  } catch (const std::exception&) {
    return InputStatus::kInvalid;
  }
}

ConsoleUI::InputStatus ConsoleUI::ReadIntUntilValid(
    const std::string& prompt, const std::string& error_message, int* value) {
  while (true) {
    const InputStatus status = ReadInt(prompt, value);
    if (status == InputStatus::kInvalid) {
      output_ << error_message << '\n';
      continue;
    }
    return status;
  }
}
