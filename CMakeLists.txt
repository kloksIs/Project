cmake_minimum_required(VERSION 3.16)
project(MathChat LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)


# --- Скачиваем сторонние библиотеки ---
include(FetchContent)

FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1
)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)

FetchContent_Declare(
    json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
)
FetchContent_MakeAvailable(json)



# --- Собираем логику в библиотеки ---

# Модуль сервера (БД + логика + сеть)
if(NOT WIN32)
    find_package(SQLite3 REQUIRED)
    find_package(OpenSSL REQUIRED)
    add_library(server_lib
        src/server/database.cpp
        src/server/server_logic.cpp
        src/server/connect_linux.cpp
    )
    target_include_directories(server_lib PUBLIC src src/server src/common)
    target_link_libraries(server_lib PUBLIC
        SQLite::SQLite3
        OpenSSL::Crypto
        nlohmann_json::nlohmann_json
    )
endif()

# Модуль клиента (логика + сеть)
if(MSVC)
    add_compile_options(/utf-8)
endif()

add_library(client_lib
    src/client/client_logic.cpp
    src/client/connect_linux.cpp
    src/client/connect_win.cpp
)
target_include_directories(client_lib PUBLIC src src/client src/common)
target_link_libraries(client_lib PUBLIC nlohmann_json::nlohmann_json)
if(WIN32)
    target_link_libraries(client_lib PUBLIC ws2_32)
endif()


# --- Собираем 2 главные программы ---
if(NOT WIN32)
    add_executable(server src/server/main.cpp)
    target_link_libraries(server PRIVATE server_lib)
endif()

add_executable(client src/client/main.cpp)
target_link_libraries(client PRIVATE client_lib)


# --- Собираем тесты ---
include(CTest)
include(Catch)

add_executable(unit_tests
    tests/test_client_connect.cpp
    tests/test_client_logic.cpp
    tests/test_ui.cpp
)
target_link_libraries(unit_tests PRIVATE
    client_lib
    Catch2::Catch2WithMain
)

if(NOT WIN32)
    target_sources(unit_tests PRIVATE
        tests/test_database.cpp
        tests/test_server_connect.cpp
        tests/test_server_logic.cpp
    )
    target_link_libraries(unit_tests PRIVATE server_lib)
endif()

catch_discover_tests(unit_tests)
