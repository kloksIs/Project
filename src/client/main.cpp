// Точка входа консольного клиента: ./client [host] [port]
#include <exception>
#include <iostream>
#include <string>

#include "client_logic.hpp"
#include "ui.hpp"
#ifdef _WIN32
#include <windows.h>
#endif

int main(int argc, char* argv[]) {
  #ifdef _WIN32
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleCP(CP_UTF8);
  #endif

  std::string host = "127.0.0.1";
  int port = 8080;

  try {
    if (argc >= 2) host = argv[1];
    if (argc >= 3) port = std::stoi(argv[2]);
  } catch (const std::exception&) {
    std::cerr << "Использование: client [host] [port]\n";
    return 1;
  }

  try {
    ClientLogic logic(host, port);  // Открывает соединение, закрывает в ~.
    ConsoleUI<ClientLogic> ui(logic);
    ui.Run();
  } catch (const std::exception& e) {
    std::cerr << "Критическая ошибка клиента: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
