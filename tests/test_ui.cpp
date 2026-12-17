// Тесты консольного UI (Catch2). Сеть и сервер не нужны: вместо ClientLogic
// подставляется MockClientLogic, а ввод и вывод идут через stringstream.

#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "catch2/catch_test_macros.hpp"
#include "ui.hpp"

namespace {

// Заглушка логики клиента: запоминает вызовы и возвращает заданные результаты.
// Имена методов повторяют интерфейс ClientLogic из ТЗ (camelCase), поэтому
// не соответствуют стилю Google.
class MockClientLogic {
 public:
  void SetFeed(std::vector<MessageView> feed) { feed_ = std::move(feed); }
  void SetFeedResult(ActionResult result) { feed_result_ = std::move(result); }
  // Задаёт результат для конкретного метода, например "login".
  void SetResult(const std::string& method, ActionResult result) {
    overrides_[method] = std::move(result);
  }

  // Журнал вызовов в порядке выполнения.
  const std::vector<std::string>& calls() const { return calls_; }

  int Count(const std::string& call) const {
    int count = 0;
    for (const std::string& c : calls_) {
      if (c == call) ++count;
    }
    return count;
  }

  ActionResult registerUser(const std::string& login,
                            const std::string& password) {
    calls_.push_back("register(" + login + "," + password + ")");
    return ResultFor("register");
  }
  ActionResult login(const std::string& login, const std::string& password) {
    calls_.push_back("login(" + login + "," + password + ")");
    return ResultFor("login");
  }
  void logout() { calls_.push_back("logout"); }

  ActionResult fetchFeed(std::vector<MessageView>& out_messages) {
    calls_.push_back("fetchFeed");
    if (feed_result_.success) out_messages = feed_;
    return feed_result_;
  }
  std::vector<MessageView> filterByCategory(const std::string& category) const {
    calls_.push_back("filter(" + category + ")");
    std::vector<MessageView> result;
    for (const MessageView& message : feed_) {
      if (message.category == category) result.push_back(message);
    }
    return result;
  }

  ActionResult addMessage(const std::string& category,
                          const std::string& text) {
    calls_.push_back("addMessage(" + category + "|" + text + ")");
    return ResultFor("addMessage");
  }
  ActionResult editMessage(int message_id, const std::string& category,
                           const std::string& text) {
    calls_.push_back("editMessage(" + std::to_string(message_id) + "|" +
                     category + "|" + text + ")");
    return ResultFor("editMessage");
  }
  ActionResult deleteMessage(int message_id) {
    calls_.push_back("deleteMessage(" + std::to_string(message_id) + ")");
    return ResultFor("deleteMessage");
  }
  ActionResult addComment(int message_id, const std::string& text) {
    calls_.push_back("addComment(" + std::to_string(message_id) + "|" + text +
                     ")");
    return ResultFor("addComment");
  }
  ActionResult editComment(int comment_id, const std::string& text) {
    calls_.push_back("editComment(" + std::to_string(comment_id) + "|" + text +
                     ")");
    return ResultFor("editComment");
  }
  ActionResult deleteComment(int comment_id) {
    calls_.push_back("deleteComment(" + std::to_string(comment_id) + ")");
    return ResultFor("deleteComment");
  }

 private:
  ActionResult ResultFor(const std::string& method) const {
    const auto it = overrides_.find(method);
    return it != overrides_.end() ? it->second : ActionResult{true, ""};
  }

  std::vector<MessageView> feed_;
  ActionResult feed_result_{true, ""};
  std::map<std::string, ActionResult> overrides_;
  // mutable: filterByCategory() в ClientLogic объявлен const.
  mutable std::vector<std::string> calls_;
};

// Прогоняет UI на заданном вводе и возвращает всё, что он напечатал.
std::string RunUi(MockClientLogic& logic, const std::string& input) {
  std::istringstream in(input);
  std::ostringstream out;
  ConsoleUI<MockClientLogic> ui(logic, in, out);
  ui.Run();
  return out.str();
}

bool Contains(const std::string& haystack, const std::string& needle) {
  return haystack.find(needle) != std::string::npos;
}

MessageView MakePost(int id, const std::string& author,
                     const std::string& category, const std::string& text,
                     std::vector<CommentView> comments = {}) {
  MessageView message;
  message.id = id;
  message.author = author;
  message.category = category;
  message.text = text;
  message.comments = std::move(comments);
  return message;
}

MockClientLogic MakeLogic() {
  MockClientLogic logic;
  logic.SetFeed({
      MakePost(12, "alex", "it", "Всем привет, как дела?",
               {{5, "ivan", "Всё отлично!"}, {6, "maria", "Привет!"}}),
      MakePost(13, "maria", "algebra", "Задача про группы"),
  });
  return logic;
}

using Calls = std::vector<std::string>;

// Ввод, который входит в аккаунт и попадает в главное меню.
const char kLogin[] = "1\nalex\nsecret\n";

}  // namespace

// ------------------------------------------------------------ Формат ленты

TEST_CASE("Лента печатается в формате из ТЗ", "[format]") {
  std::ostringstream out;
  ConsoleUI<MockClientLogic>::PrintFeed(
      out, {MakePost(12, "alex", "it", "Всем привет, как дела?",
                     {{5, "ivan", "Всё отлично!"}, {6, "maria", "Привет!"}})});

  const std::string expected =
      "[ID: 12] | Категория: #it | Автор: alex\n"
      "Текст поста: Всем привет, как дела?\n"
      "   -> [Коммент ID: 5] ivan: Всё отлично!\n"
      "   -> [Коммент ID: 6] maria: Привет!\n"
      "-----------------------------------------\n";
  REQUIRE(out.str() == expected);
}

TEST_CASE("Пустая лента и пост без комментариев", "[format]") {
  std::ostringstream empty;
  ConsoleUI<MockClientLogic>::PrintFeed(empty, {});
  REQUIRE(Contains(empty.str(), "Лента пуста"));

  std::ostringstream one;
  ConsoleUI<MockClientLogic>::PrintFeed(one, {MakePost(1, "a", "it", "x")});
  REQUIRE_FALSE(Contains(one.str(), "->"));
}

// ---------------------------------------------------------- Экран 1: старт

TEST_CASE("Стартовое меню: выход по 0 без обращений к логике", "[start]") {
  MockClientLogic logic;
  const std::string out = RunUi(logic, "0\n");
  REQUIRE(Contains(out, "1 - Вход"));
  REQUIRE(Contains(out, "2 - Регистрация"));
  REQUIRE(Contains(out, "0 - Выход"));
  REQUIRE(logic.calls().empty());
}

TEST_CASE("Вход: данные уходят в login(), затем показывается лента",
          "[start]") {
  MockClientLogic logic = MakeLogic();
  const std::string out = RunUi(logic, std::string(kLogin) + "0\n");
  REQUIRE(logic.calls() == Calls{"login(alex,secret)", "fetchFeed"});
  REQUIRE(Contains(out, "Вход выполнен"));
  REQUIRE(Contains(out, "[ID: 12] | Категория: #it | Автор: alex"));
  REQUIRE(Contains(out, "Главное меню"));
}

TEST_CASE("Регистрация вызывает registerUser() и ведёт в главное меню",
          "[start]") {
  MockClientLogic logic = MakeLogic();
  const std::string out = RunUi(logic, "2\nnewbie\npw 123\n0\n");
  REQUIRE(logic.calls().front() == "register(newbie,pw 123)");
  REQUIRE(Contains(out, "Регистрация прошла успешно"));
  REQUIRE(Contains(out, "Главное меню"));
}

TEST_CASE("Ошибка входа выводится, пользователь остаётся на старте",
          "[start][errors]") {
  MockClientLogic logic;
  logic.SetResult("login", {false, "Неверный логин или пароль"});
  const std::string out = RunUi(logic, std::string(kLogin) + "0\n");
  REQUIRE(Contains(out, "[Ошибка] Неверный логин или пароль"));
  REQUIRE_FALSE(Contains(out, "Главное меню"));
  REQUIRE(logic.Count("fetchFeed") == 0);
}

TEST_CASE("Ошибка регистрации: логин занят", "[start][errors]") {
  MockClientLogic logic;
  logic.SetResult("register", {false, "Логин уже занят"});
  const std::string out = RunUi(logic, "2\nalex\npw\n0\n");
  REQUIRE(Contains(out, "[Ошибка] Логин уже занят"));
  REQUIRE_FALSE(Contains(out, "Главное меню"));
}

// ------------------------------------------------------ Экран 2: главное меню

TEST_CASE("Сбой получения ленты: ошибка показана, UI не падает",
          "[main][errors]") {
  MockClientLogic logic;
  logic.SetFeedResult({false, "Ошибка соединения с сервером"});
  const std::string out = RunUi(logic, std::string(kLogin) + "1\n0\n");
  REQUIRE(Contains(out, "[Ошибка] Ошибка соединения с сервером"));
  REQUIRE(logic.Count("fetchFeed") == 2);  // При входе и по пункту 1.
}

TEST_CASE("Пункт 1 обновляет ленту", "[main]") {
  MockClientLogic logic = MakeLogic();
  RunUi(logic, std::string(kLogin) + "1\n0\n");
  REQUIRE(logic.Count("fetchFeed") == 2);
}

TEST_CASE("Пункт 2: поиск по категории (с '#' и без)", "[main][filter]") {
  MockClientLogic logic = MakeLogic();
  const std::string out =
      RunUi(logic, std::string(kLogin) + "2\n#algebra\n2\nit\n0\n");
  REQUIRE(logic.Count("filter(algebra)") == 1);
  REQUIRE(logic.Count("filter(it)") == 1);
  REQUIRE(Contains(out, "Категория #algebra"));
  REQUIRE(Contains(out, "Задача про группы"));
  // Поиск локальный: сервер не нагружаем.
  REQUIRE(logic.Count("fetchFeed") == 1);
}

TEST_CASE("Пункт 2: нет постов или пустая категория", "[main][filter]") {
  MockClientLogic logic = MakeLogic();
  const std::string out =
      RunUi(logic, std::string(kLogin) + "2\nphysics\n2\n   \n0\n");
  REQUIRE(Contains(out, "Постов в категории #physics не найдено"));
  REQUIRE(Contains(out, "Категория не может быть пустой"));
  REQUIRE(logic.Count("filter()") == 0);
}

TEST_CASE("Пункт 3: новый пост, многословный текст передаётся целиком",
          "[main][crud]") {
  MockClientLogic logic = MakeLogic();
  const std::string out =
      RunUi(logic,
            std::string(kLogin) + "3\n#diff_eq\nКак решить y'' + y = 0 ?\n0\n");
  REQUIRE(logic.Count("addMessage(diff_eq|Как решить y'' + y = 0 ?)") == 1);
  REQUIRE(Contains(out, "Пост опубликован"));
}

TEST_CASE("Пункт 4: редактирование поста", "[main][crud]") {
  MockClientLogic logic = MakeLogic();
  const std::string out =
      RunUi(logic, std::string(kLogin) + "4\n12\nnews\nновый текст поста\n0\n");
  REQUIRE(logic.Count("editMessage(12|news|новый текст поста)") == 1);
  REQUIRE(Contains(out, "Пост изменён"));
}

TEST_CASE("Пункт 5: удаление поста", "[main][crud]") {
  MockClientLogic logic = MakeLogic();
  const std::string out = RunUi(logic, std::string(kLogin) + "5\n12\n0\n");
  REQUIRE(logic.Count("deleteMessage(12)") == 1);
  REQUIRE(Contains(out, "Пост удалён"));
}

TEST_CASE("Пункт 6: комментарий к посту", "[main][crud]") {
  MockClientLogic logic = MakeLogic();
  const std::string out =
      RunUi(logic, std::string(kLogin) + "6\n12\nОтличный пост, спасибо!\n0\n");
  REQUIRE(logic.Count("addComment(12|Отличный пост, спасибо!)") == 1);
  REQUIRE(Contains(out, "Комментарий добавлен"));
}

TEST_CASE("Пункт 7: редактирование комментария", "[main][crud]") {
  MockClientLogic logic = MakeLogic();
  const std::string out =
      RunUi(logic, std::string(kLogin) + "7\n5\nисправил опечатку\n0\n");
  REQUIRE(logic.Count("editComment(5|исправил опечатку)") == 1);
  REQUIRE(Contains(out, "Комментарий изменён"));
}

TEST_CASE("Пункт 8: удаление комментария", "[main][crud]") {
  MockClientLogic logic = MakeLogic();
  const std::string out = RunUi(logic, std::string(kLogin) + "8\n5\n0\n");
  REQUIRE(logic.Count("deleteComment(5)") == 1);
  REQUIRE(Contains(out, "Комментарий удалён"));
}

TEST_CASE("После успешных действий 3-8 лента запрашивается заново",
          "[main][refresh]") {
  const std::vector<std::string> actions = {
      "3\nit\nтекст\n", "4\n12\nit\nтекст\n", "5\n12\n",
      "6\n12\nтекст\n", "7\n5\nтекст\n",      "8\n5\n"};
  for (const std::string& action : actions) {
    MockClientLogic logic = MakeLogic();
    RunUi(logic, std::string(kLogin) + action + "0\n");
    INFO("действие: " << action);
    REQUIRE(logic.Count("fetchFeed") == 2);  // При входе и после действия.
  }
}

TEST_CASE("Пункт 9: выход из аккаунта возвращает на стартовый экран",
          "[main][logout]") {
  MockClientLogic logic = MakeLogic();
  const std::string out =
      RunUi(logic, std::string(kLogin) + "9\n1\nbob\npw2\n0\n");
  REQUIRE(logic.calls() == Calls{"login(alex,secret)", "fetchFeed", "logout",
                                 "login(bob,pw2)", "fetchFeed"});
  REQUIRE(Contains(out, "Вы вышли из аккаунта"));
}

TEST_CASE("Пункт 0 в главном меню завершает программу", "[main]") {
  MockClientLogic logic = MakeLogic();
  const std::string out = RunUi(logic, std::string(kLogin) + "0\n");
  REQUIRE(Contains(out, "До свидания"));
}

// -------------------------------------------------------------- Ошибки и ввод

TEST_CASE("Ошибки ClientLogic печатаются, после них лента не обновляется",
          "[errors]") {
  MockClientLogic logic = MakeLogic();
  logic.SetResult("deleteMessage", {false, "Нельзя удалить чужой пост"});
  logic.SetResult("editComment", {false, "Комментарий не найден"});
  const std::string out =
      RunUi(logic, std::string(kLogin) + "5\n13\n7\n99\nтекст\n0\n");
  REQUIRE(Contains(out, "[Ошибка] Нельзя удалить чужой пост"));
  REQUIRE(Contains(out, "[Ошибка] Комментарий не найден"));
  REQUIRE(logic.Count("fetchFeed") == 1);  // Только при входе.
}

TEST_CASE("Буквы вместо цифры в меню: ошибка, программа не падает", "[input]") {
  MockClientLogic logic;
  const std::string out = RunUi(logic, "abc\n1x\n\n-\n0\n");
  REQUIRE(Contains(out, "Введите номер пункта меню цифрой"));
  REQUIRE(logic.calls().empty());
}

TEST_CASE("Неизвестный номер пункта", "[input]") {
  MockClientLogic logic;
  const std::string out = RunUi(logic, "42\n0\n");
  REQUIRE(Contains(out, "Нет такого пункта меню"));
}

TEST_CASE("Буквы в главном меню не ломают цикл", "[input]") {
  MockClientLogic logic = MakeLogic();
  const std::string out =
      RunUi(logic, std::string(kLogin) + "привет\n77\n1\n0\n");
  REQUIRE(Contains(out, "Введите номер пункта меню цифрой"));
  REQUIRE(Contains(out, "Нет такого пункта меню"));
  // Пункт "1" после мусора всё же сработал.
  REQUIRE(logic.Count("fetchFeed") == 2);
}

TEST_CASE("Нечисловой ID: ошибка и ни одного обращения к логике", "[input]") {
  MockClientLogic logic = MakeLogic();
  const std::string out =
      RunUi(logic, std::string(kLogin) +
                       "5\nabc\n4\n1.5\n6\n12abc\n7\n\n8\n99999999999\n0\n");
  REQUIRE(Contains(out, "ID должен быть числом"));
  REQUIRE(logic.calls() == Calls{"login(alex,secret)", "fetchFeed"});
}

TEST_CASE("Ввод после числа не теряется (нет проблемы с cin.ignore)",
          "[input]") {
  // Пункт меню (число) и следующая за ним строка с пробелами читаются
  // раздельно.
  MockClientLogic logic = MakeLogic();
  RunUi(logic, std::string(kLogin) + "3\nit\nодин два   три\n0\n");
  REQUIRE(logic.Count("addMessage(it|один два   три)") == 1);
}

TEST_CASE("Windows-переводы строк (\\r\\n) обрабатываются", "[input]") {
  MockClientLogic logic = MakeLogic();
  RunUi(logic, "1\r\nalex\r\nsecret\r\n3\r\nit\r\nтекст\r\n0\r\n");
  REQUIRE(logic.Count("login(alex,secret)") == 1);
  REQUIRE(logic.Count("addMessage(it|текст)") == 1);
}

TEST_CASE("Конец входного потока в любом месте даёт корректный выход",
          "[input]") {
  SECTION("на стартовом экране") {
    MockClientLogic logic;
    REQUIRE_NOTHROW(RunUi(logic, ""));
  }
  SECTION("посреди ввода пароля") {
    MockClientLogic logic;
    RunUi(logic, "1\nalex\n");
    REQUIRE(logic.calls().empty());
  }
  SECTION("в главном меню") {
    MockClientLogic logic = MakeLogic();
    REQUIRE_NOTHROW(RunUi(logic, kLogin));
  }
  SECTION("посреди создания поста") {
    MockClientLogic logic = MakeLogic();
    RunUi(logic, std::string(kLogin) + "3\nit\n");
    REQUIRE(logic.Count("addMessage(it|)") == 0);
  }
}
