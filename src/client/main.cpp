#include "client_logic.hpp"
#include "ui.hpp"

#include <cstddef>
#include <exception>
#include <iostream>
#include <string>

namespace {

bool ParsePort(const std::string& text, int* port) {
  try {
    std::size_t processed = 0;
    const int value = std::stoi(text, &processed);
    if (processed != text.size() || value <= 0 || value > 65535) {
      return false;
    }
    *port = value;
    return true;
  } catch (const std::exception&) {
    return false;
  }
}

}  // namespace

int main(int argc, char* argv[]) {
  if (argc != 3) {
    std::cerr << "Usage: client <host> <port>\n";
    return 1;
  }

  int port = 0;
  if (!ParsePort(argv[2], &port)) {
    std::cerr << "Invalid port: " << argv[2] << '\n';
    return 1;
  }

  try {
    ClientLogic logic(argv[1], port);
    ConsoleUI ui(logic);
    ui.Run();
  } catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
  }
  return 0;
}
