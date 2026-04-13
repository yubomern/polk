#include <windows.h>
#include <string>
#include "sqlite3.h"

#define ID_LIST 1
#define ID_EDIT 2
#define ID_ADD 3
#define ID_DELETE 4
#define ID_UPDATE 5

HWND hList, hEdit;
sqlite3* db;

// ---------------- DATABASE ----------------
void InitDB()
{
    sqlite3_open("data.db", &db);

    const char* sql =
        "CREATE TABLE IF NOT EXISTS items ("
        "id INTEGER PRIMARY KEY AUTOINCREMENT,"
        "name TEXT);";

    sqlite3_exec(db, sql, 0, 0, 0);
}

void LoadData()
{
    SendMessage(hList, LB_RESETCONTENT, 0, 0);

    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "SELECT id, name FROM items;", -1, &stmt, 0);

    while (sqlite3_step(stmt) == SQLITE_ROW)
    {
        std::string row =
            std::to_string(sqlite3_column_int(stmt, 0)) + " - " +
            (const char*)sqlite3_column_text(stmt, 1);

        SendMessageA(hList, LB_ADDSTRING, 0, (LPARAM)row.c_str());
    }

    sqlite3_finalize(stmt);
}

void AddItem(const char* text)
{
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "INSERT INTO items(name) VALUES(?);", -1, &stmt, 0);

    sqlite3_bind_text(stmt, 1, text, -1, SQLITE_TRANSIENT);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

int GetSelectedID()
{
    int sel = SendMessage(hList, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR) return -1;

    char buffer[256];
    SendMessageA(hList, LB_GETTEXT, sel, (LPARAM)buffer);

    return atoi(buffer); // extrait ID
}

void DeleteItem(int id)
{
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "DELETE FROM items WHERE id=?;", -1, &stmt, 0);

    sqlite3_bind_int(stmt, 1, id);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

void UpdateItem(int id, const char* text)
{
    sqlite3_stmt* stmt;
    sqlite3_prepare_v2(db, "UPDATE items SET name=? WHERE id=?;", -1, &stmt, 0);

    sqlite3_bind_text(stmt, 1, text, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, id);

    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

// ---------------- GUI ----------------
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch(msg)
    {
    case WM_CREATE:
        hList = CreateWindow("LISTBOX", NULL,
            WS_VISIBLE | WS_CHILD | WS_BORDER,
            10, 10, 260, 150,
            hwnd, (HMENU)ID_LIST, NULL, NULL);

        hEdit = CreateWindow("EDIT", NULL,
            WS_VISIBLE | WS_CHILD | WS_BORDER,
            10, 170, 260, 25,
            hwnd, (HMENU)ID_EDIT, NULL, NULL);

        CreateWindow("BUTTON", "Add",
            WS_VISIBLE | WS_CHILD,
            10, 210, 80, 30,
            hwnd, (HMENU)ID_ADD, NULL, NULL);

        CreateWindow("BUTTON", "Delete",
            WS_VISIBLE | WS_CHILD,
            100, 210, 80, 30,
            hwnd, (HMENU)ID_DELETE, NULL, NULL);

        CreateWindow("BUTTON", "Update",
            WS_VISIBLE | WS_CHILD,
            190, 210, 80, 30,
            hwnd, (HMENU)ID_UPDATE, NULL, NULL);

        InitDB();
        LoadData();
        break;

    case WM_COMMAND:
        switch(LOWORD(wParam))
        {
        case ID_ADD:
        {
            char text[256];
            GetWindowTextA(hEdit, text, 256);

            if(strlen(text) > 0)
            {
                AddItem(text);
                SetWindowText(hEdit, "");
                LoadData();
            }
        }
        break;

        case ID_DELETE:
        {
            int id = GetSelectedID();
            if(id != -1)
            {
                DeleteItem(id);
                LoadData();
            }
        }
        break;

        case ID_UPDATE:
        {
            int id = GetSelectedID();

            char text[256];
            GetWindowTextA(hEdit, text, 256);

            if(id != -1)
            {
                UpdateItem(id, text);
                LoadData();
            }
        }
        break;
        }
        break;

    case WM_DESTROY:
        sqlite3_close(db);
        PostQuitMessage(0);
        break;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// ---------------- ENTRY ----------------
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow)
{
    WNDCLASS wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = "MyApp";

    RegisterClass(&wc);

    HWND hwnd = CreateWindow("MyApp", "Win32 SQLite CRUD",
        WS_OVERLAPPEDWINDOW,
        100, 100, 300, 300,
        NULL, NULL, hInstance, NULL);

    ShowWindow(hwnd, nCmdShow);

    MSG msg = {};
    while(GetMessage(&msg, NULL, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return 0;
}