#pragma once

#include <iostream>
#include <string>
#include <vector>

#include "client_logic.hpp"

// Console interface from the module specification. It never touches JSON or
// sockets directly; all operations go through ClientLogic.
class ConsoleUI {
 public:
  ConsoleUI(ClientLogic& logic, std::istream& input = std::cin,
            std::ostream& output = std::cout);

  ConsoleUI(const ConsoleUI&) = delete;
  ConsoleUI& operator=(const ConsoleUI&) = delete;

  void Run();

 private:
  enum class InputStatus { kOk, kInvalid, kEnd };
  enum class MainMenuResult { kLogout, kExit };

  MainMenuResult RunMainMenu();
  void PrintStartMenu() const;
  void PrintMainMenu() const;
  void PrintFeed(const std::vector<MessageView>& messages) const;
  void ProcessActionResult(const ActionResult& result);
  bool RefreshAndPrint();

  InputStatus ReadLine(const std::string& prompt, std::string* value);
  InputStatus ReadInt(const std::string& prompt, int* value);
  InputStatus ReadIntUntilValid(const std::string& prompt,
                                const std::string& error_message,
                                int* value);

  ClientLogic& logic_;
  std::istream& input_;
  std::ostream& output_;
};
