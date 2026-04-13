cmake_minimum_required(VERSION 3.14)
project(Win32SQLiteCRUDv1)

set(CMAKE_CXX_STANDARD 17)

include(FetchContent)

# Télécharger SQLite
FetchContent_Declare(
    sqlite3
    URL https://www.sqlite.org/2024/sqlite-amalgamation-3450000.zip
)

FetchContent_MakeAvailable(sqlite3)

# Executable
add_executable(Win32SQLiteCRUDv1
    main.cpp
    ${sqlite3_SOURCE_DIR}/sqlite3.c
)

target_include_directories(Win32SQLiteCRUDv1 PRIVATE
    ${sqlite3_SOURCE_DIR}
)

# Mode GUI Windows
set_target_properties(Win32SQLiteCRUDv1 PROPERTIES WIN32_EXECUTABLE YES)