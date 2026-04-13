cmake_minimum_required(VERSION 3.16)
project(CaisseStockApp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ─── Unicode ────────────────────────────────────────────────
add_compile_definitions(UNICODE _UNICODE)

# ─── SQLite3 (téléchargé automatiquement) ──────────────────
include(FetchContent)

FetchContent_Declare(
    sqlite3
    URL https://www.sqlite.org/2024/sqlite-amalgamation-3450000.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(sqlite3)

# ─── Exécutable principal avec sqlite3.c compilé directement ──
add_executable(CaisseStockApp WIN32
    main.cpp
    ${sqlite3_SOURCE_DIR}/sqlite3.c  # ✅ SQLite compilé avec l'exe
)

# ─── Include directories ───────────────────────────────────
target_include_directories(CaisseStockApp PRIVATE ${sqlite3_SOURCE_DIR})

# ─── Bibliothèques Windows ───────────────────────────────
target_link_libraries(CaisseStockApp PRIVATE
    comctl32
    gdiplus
    comdlg32
    shell32
    shlwapi
)

# ─── Options compilateur ───────────────────────────────────
if(MSVC)
    target_compile_options(CaisseStockApp PRIVATE
        /W3      # Warning level 3
        /utf-8   # Encodage UTF-8
        /MP      # Compilation multi-processeur
    )
    # Sous-système Windows (GUI, pas console)
    set_target_properties(CaisseStockApp PROPERTIES
        WIN32_EXECUTABLE YES
        LINK_FLAGS "/SUBSYSTEM:WINDOWS"
    )
else()
    # MinGW / GCC
    target_compile_options(CaisseStockApp PRIVATE -Wall -Wextra)
    target_link_libraries(CaisseStockApp PRIVATE -static-libgcc -static-libstdc++)
    set_target_properties(CaisseStockApp PROPERTIES WIN32_EXECUTABLE YES)
endif()

# ─── Message de build ──────────────────────────────────────
message(STATUS "✅ CaisseStockApp configuré — C++17 | SQLite3 intégré | Win32 | GDI+")