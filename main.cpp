/*
 * ============================================================
 *  CAISSE & GESTION DE STOCK — Application C++ Avancée
 *  SQLite3 | Win32 GUI | Threads | Mutex | Condition Variables
 *  Génération de Tickets | Upload Image Produit
 * ============================================================
 */

#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <gdiplus.h>
#include "sqlite3.h"

#include <string>
#include <vector>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <queue>
#include <functional>
#include <sstream>
#include <fstream>
#include <iomanip>
#include <ctime>
#include <atomic>
#include <algorithm>
#include <memory>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")

using namespace Gdiplus;

// ============================================================
//  CONSTANTES IDs
// ============================================================
#define IDC_TAB           100
#define IDC_STOCK_LIST    101
#define IDC_CAISSE_LIST   102
#define IDC_VENTE_LIST    103

// Stock panel
#define IDC_S_NOM         200
#define IDC_S_PRIX        201
#define IDC_S_QTE         202
#define IDC_S_CAT         203
#define IDC_S_IMAGE       204
#define IDC_S_ADD         205
#define IDC_S_DEL         206
#define IDC_S_UPD         207
#define IDC_S_SEARCH      208
#define IDC_S_IMG_PREV    209

// Caisse panel
#define IDC_C_PRODUCT     300
#define IDC_C_QTE         301
#define IDC_C_ADD_CART    302
#define IDC_C_REMOVE      303
#define IDC_C_VALIDER     304
#define IDC_C_TOTAL       305
#define IDC_C_CLIENT      306
#define IDC_C_REMISE      307

// Ventes panel
#define IDC_V_LIST        400
#define IDC_V_PRINT       401
#define IDC_V_DETAIL      402

// Status bar
#define IDC_STATUS        500

// Timers
#define TIMER_CLOCK       1001
#define TIMER_REFRESH     1002

// Custom messages
#define WM_REFRESH_STOCK  (WM_USER + 20)
#define WM_VENTE_COMPLETE (WM_USER + 21)

// ============================================================
//  STRUCTURES DE DONNÉES
// ============================================================
struct Produit {
    int    id;
    std::wstring nom;
    std::wstring categorie;
    double prix;
    int    quantite;
    std::wstring image_path;
};

struct LigneVente {
    int    produit_id;
    std::wstring produit_nom;
    int    quantite;
    double prix_unit;
    double sous_total;
};

struct Vente {
    int    id;
    std::wstring date_heure;
    std::wstring client;
    double total;
    double remise;
    double net_paye;
    std::vector<LigneVente> lignes;
};

// ============================================================
//  THREAD POOL — Tâches asynchrones
// ============================================================
class ThreadPool {
public:
    ThreadPool(size_t nThreads) : stop(false) {
        for (size_t i = 0; i < nThreads; ++i)
            workers.emplace_back([this] {
                while (true) {
                    std::function<void()> task;
                    {
                        std::unique_lock<std::mutex> lock(mtx);
                        cv.wait(lock, [this] { return stop || !tasks.empty(); });
                        if (stop && tasks.empty()) return;
                        task = std::move(tasks.front());
                        tasks.pop();
                    }
                    task();
                }
            });
    }

    template<class F>
    void enqueue(F&& f) {
        {
            std::lock_guard<std::mutex> lock(mtx);
            tasks.emplace(std::forward<F>(f));
        }
        cv.notify_one();
    }

    ~ThreadPool() {
        {
            std::lock_guard<std::mutex> lock(mtx);
            stop = true;
        }
        cv.notify_all();
        for (auto& w : workers) w.join();
    }

private:
    std::vector<std::thread>          workers;
    std::queue<std::function<void()>> tasks;
    std::mutex                        mtx;
    std::condition_variable           cv;
    std::atomic<bool>                 stop;
};

// ============================================================
//  GLOBALS
// ============================================================
HWND g_hwnd, g_hTab;
HWND g_hPanelStock, g_hPanelCaisse, g_hPanelVentes;
HWND g_hStatus;

// Stock controls
HWND g_hStockList, g_hSNom, g_hSPrix, g_hSQte, g_hSCat, g_hSSearch;
HWND g_hSImgPath, g_hSImgPrev;
HWND g_hSBtnAdd, g_hSBtnDel, g_hSBtnUpd;

// Caisse controls
HWND g_hCaisseList, g_hCProduct, g_hCQte, g_hCClient, g_hCRemise;
HWND g_hCTotal, g_hCBtnAdd, g_hCBtnRemove, g_hCBtnValider;

// Ventes controls
HWND g_hVenteList, g_hVBtnPrint, g_hVBtnDetail;

sqlite3* g_db = nullptr;
std::mutex g_dbMutex;

std::vector<Produit>    g_produits;
std::vector<LigneVente> g_panier;
std::vector<Vente>      g_ventes;
std::mutex              g_dataMutex;

double g_totalPanier = 0.0;

std::unique_ptr<ThreadPool> g_pool;

ULONG_PTR g_gdiplusToken;
HBRUSH    g_hBrushBg;
HBRUSH    g_hBrushPanel;
HFONT     g_hFontTitle;
HFONT     g_hFontNormal;
HFONT     g_hFontBold;

std::wstring g_currentImagePath;

// ============================================================
//  HELPERS — STRING
// ============================================================
std::wstring ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int sz = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    std::wstring w(sz, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, &w[0], sz);
    if (!w.empty() && w.back() == L'\0') w.pop_back();
    return w;
}

std::string ToUTF8(const std::wstring& w) {
    if (w.empty()) return "";
    int sz = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(sz, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], sz, nullptr, nullptr);
    if (!s.empty() && s.back() == '\0') s.pop_back();
    return s;
}

std::wstring GetWndText(HWND h) {
    wchar_t buf[512] = {};
    GetWindowTextW(h, buf, 512);
    return buf;
}

std::wstring GetNowString() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t buf[64];
    swprintf_s(buf, L"%04d-%02d-%02d %02d:%02d:%02d",
        st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond);
    return buf;
}

// ============================================================
//  DATABASE
// ============================================================
void DB_Init() {
    std::lock_guard<std::mutex> lk(g_dbMutex);
    int rc = sqlite3_open("caisse_stock.db", &g_db);
    if (rc != SQLITE_OK) {
        MessageBoxA(NULL, "Cannot open database", "Error", MB_OK);
        return;
    }

    const char* sql = R"(
        PRAGMA journal_mode=WAL;
        PRAGMA foreign_keys=ON;

        CREATE TABLE IF NOT EXISTS produits (
            id        INTEGER PRIMARY KEY AUTOINCREMENT,
            nom       TEXT NOT NULL,
            categorie TEXT DEFAULT '',
            prix      REAL NOT NULL DEFAULT 0,
            quantite  INTEGER NOT NULL DEFAULT 0,
            image     TEXT DEFAULT ''
        );

        CREATE TABLE IF NOT EXISTS ventes (
            id        INTEGER PRIMARY KEY AUTOINCREMENT,
            date_heure TEXT NOT NULL,
            client    TEXT DEFAULT 'Client',
            total     REAL NOT NULL DEFAULT 0,
            remise    REAL NOT NULL DEFAULT 0,
            net_paye  REAL NOT NULL DEFAULT 0
        );

        CREATE TABLE IF NOT EXISTS vente_lignes (
            id          INTEGER PRIMARY KEY AUTOINCREMENT,
            vente_id    INTEGER NOT NULL,
            produit_id  INTEGER NOT NULL,
            produit_nom TEXT NOT NULL,
            quantite    INTEGER NOT NULL DEFAULT 1,
            prix_unit   REAL NOT NULL DEFAULT 0,
            sous_total  REAL NOT NULL DEFAULT 0,
            FOREIGN KEY(vente_id) REFERENCES ventes(id) ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_vente_lignes_vente_id ON vente_lignes(vente_id);
        CREATE INDEX IF NOT EXISTS idx_produits_nom ON produits(nom);
    )";
    
    char* errMsg = nullptr;
    rc = sqlite3_exec(g_db, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        MessageBoxA(NULL, errMsg, "Database Error", MB_OK);
        sqlite3_free(errMsg);
    }
}

// -------- PRODUITS --------
std::vector<Produit> DB_LoadProduits(const std::wstring& search = L"") {
    std::lock_guard<std::mutex> lk(g_dbMutex);
    std::vector<Produit> list;
    sqlite3_stmt* stmt = nullptr;

    std::string q = search.empty()
        ? "SELECT id, nom, categorie, prix, quantite, image FROM produits ORDER BY nom;"
        : "SELECT id, nom, categorie, prix, quantite, image FROM produits WHERE nom LIKE ? OR categorie LIKE ? ORDER BY nom;";

    int rc = sqlite3_prepare_v2(g_db, q.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return list;

    if (!search.empty()) {
        std::string s = "%" + ToUTF8(search) + "%";
        sqlite3_bind_text(stmt, 1, s.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, s.c_str(), -1, SQLITE_TRANSIENT);
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Produit p;
        p.id        = sqlite3_column_int(stmt, 0);
        p.nom       = ToWide((const char*)sqlite3_column_text(stmt, 1));
        p.categorie = ToWide((const char*)sqlite3_column_text(stmt, 2));
        p.prix      = sqlite3_column_double(stmt, 3);
        p.quantite  = sqlite3_column_int(stmt, 4);
        const char* img = (const char*)sqlite3_column_text(stmt, 5);
        p.image_path = img ? ToWide(img) : L"";
        list.push_back(p);
    }
    sqlite3_finalize(stmt);
    return list;
}

bool DB_AddProduit(const Produit& p) {
    std::lock_guard<std::mutex> lk(g_dbMutex);
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(g_db,
        "INSERT INTO produits(nom, categorie, prix, quantite, image) VALUES(?,?,?,?,?);",
        -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return false;
    
    sqlite3_bind_text(stmt, 1, ToUTF8(p.nom).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, ToUTF8(p.categorie).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 3, p.prix);
    sqlite3_bind_int(stmt, 4, p.quantite);
    sqlite3_bind_text(stmt, 5, ToUTF8(p.image_path).c_str(), -1, SQLITE_TRANSIENT);
    
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool DB_UpdateProduit(const Produit& p) {
    std::lock_guard<std::mutex> lk(g_dbMutex);
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(g_db,
        "UPDATE produits SET nom=?, categorie=?, prix=?, quantite=?, image=? WHERE id=?;",
        -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return false;
    
    sqlite3_bind_text(stmt, 1, ToUTF8(p.nom).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, ToUTF8(p.categorie).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 3, p.prix);
    sqlite3_bind_int(stmt, 4, p.quantite);
    sqlite3_bind_text(stmt, 5, ToUTF8(p.image_path).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 6, p.id);
    
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool DB_DeleteProduit(int id) {
    std::lock_guard<std::mutex> lk(g_dbMutex);
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(g_db, "DELETE FROM produits WHERE id=?;", -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return false;
    
    sqlite3_bind_int(stmt, 1, id);
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

bool DB_UpdateStock(int produit_id, int delta) {
    std::lock_guard<std::mutex> lk(g_dbMutex);
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(g_db,
        "UPDATE produits SET quantite = quantite + ? WHERE id=? AND quantite + ? >= 0;",
        -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return false;
    
    sqlite3_bind_int(stmt, 1, delta);
    sqlite3_bind_int(stmt, 2, produit_id);
    sqlite3_bind_int(stmt, 3, delta);
    
    bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
    sqlite3_finalize(stmt);
    return ok;
}

// -------- VENTES --------
std::vector<Vente> DB_LoadVentes() {
    std::lock_guard<std::mutex> lk(g_dbMutex);
    std::vector<Vente> list;
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(g_db,
        "SELECT id, date_heure, client, total, remise, net_paye FROM ventes ORDER BY id DESC;",
        -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return list;
    
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        Vente v;
        v.id        = sqlite3_column_int(stmt, 0);
        v.date_heure= ToWide((const char*)sqlite3_column_text(stmt, 1));
        v.client    = ToWide((const char*)sqlite3_column_text(stmt, 2));
        v.total     = sqlite3_column_double(stmt, 3);
        v.remise    = sqlite3_column_double(stmt, 4);
        v.net_paye  = sqlite3_column_double(stmt, 5);
        list.push_back(v);
    }
    sqlite3_finalize(stmt);
    return list;
}

std::vector<LigneVente> DB_LoadLignes(int vente_id) {
    std::lock_guard<std::mutex> lk(g_dbMutex);
    std::vector<LigneVente> list;
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(g_db,
        "SELECT produit_id, produit_nom, quantite, prix_unit, sous_total FROM vente_lignes WHERE vente_id=?;",
        -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return list;
    
    sqlite3_bind_int(stmt, 1, vente_id);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        LigneVente l;
        l.produit_id  = sqlite3_column_int(stmt, 0);
        l.produit_nom = ToWide((const char*)sqlite3_column_text(stmt, 1));
        l.quantite    = sqlite3_column_int(stmt, 2);
        l.prix_unit   = sqlite3_column_double(stmt, 3);
        l.sous_total  = sqlite3_column_double(stmt, 4);
        list.push_back(l);
    }
    sqlite3_finalize(stmt);
    return list;
}

int DB_SaveVente(const Vente& v) {
    std::lock_guard<std::mutex> lk(g_dbMutex);
    sqlite3_stmt* stmt = nullptr;
    
    // Insert vente
    int rc = sqlite3_prepare_v2(g_db,
        "INSERT INTO ventes(date_heure, client, total, remise, net_paye) VALUES(?,?,?,?,?);",
        -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return -1;
    
    sqlite3_bind_text(stmt, 1, ToUTF8(v.date_heure).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, ToUTF8(v.client).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 3, v.total);
    sqlite3_bind_double(stmt, 4, v.remise);
    sqlite3_bind_double(stmt, 5, v.net_paye);
    
    if (sqlite3_step(stmt) != SQLITE_DONE) {
        sqlite3_finalize(stmt);
        return -1;
    }
    sqlite3_finalize(stmt);
    
    int vid = (int)sqlite3_last_insert_rowid(g_db);
    
    // Insert lignes
    for (auto& l : v.lignes) {
        rc = sqlite3_prepare_v2(g_db,
            "INSERT INTO vente_lignes(vente_id, produit_id, produit_nom, quantite, prix_unit, sous_total) VALUES(?,?,?,?,?,?);",
            -1, &stmt, nullptr);
        if (rc != SQLITE_OK) continue;
        
        sqlite3_bind_int(stmt, 1, vid);
        sqlite3_bind_int(stmt, 2, l.produit_id);
        sqlite3_bind_text(stmt, 3, ToUTF8(l.produit_nom).c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 4, l.quantite);
        sqlite3_bind_double(stmt, 5, l.prix_unit);
        sqlite3_bind_double(stmt, 6, l.sous_total);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }
    return vid;
}

// ============================================================
//  TICKET GENERATOR — Fichier texte
// ============================================================
std::wstring GenerateTicket(const Vente& v) {
    std::wostringstream ss;
    ss << L"╔════════════════════════════════════════════╗\n";
    ss << L"║          TICKET DE CAISSE                  ║\n";
    ss << L"╠════════════════════════════════════════════╣\n";
    ss << L"║ Date    : " << std::setw(32) << std::left << v.date_heure << L"║\n";
    ss << L"║ Client  : " << std::setw(32) << v.client << L"║\n";
    ss << L"║ N° Vente: " << std::setw(32) << v.id << L"║\n";
    ss << L"╠════════════════════════════════════════════╣\n";
    ss << L"║ " << std::left << std::setw(20) << L"Produit"
       << std::right << std::setw(5) << L"Qté"
       << std::setw(10) << L"P.U."
       << std::setw(10) << L"Total" << L" ║\n";
    ss << L"╠════════════════════════════════════════════╣\n";
    
    for (auto& l : v.lignes) {
        ss << L"║ " << std::left << std::setw(20) << l.produit_nom.substr(0, 20)
           << std::right << std::setw(5) << l.quantite
           << std::setw(10) << std::fixed << std::setprecision(2) << l.prix_unit
           << std::setw(10) << l.sous_total << L" ║\n";
    }
    
    ss << L"╠════════════════════════════════════════════╣\n";
    ss << L"║ " << std::right << std::setw(30) << L"TOTAL    : " 
       << std::setw(10) << v.total << L" DT ║\n";
    if (v.remise > 0) {
        ss << L"║ " << std::setw(30) << L"REMISE   : " 
           << std::setw(10) << v.remise << L" DT ║\n";
    }
    ss << L"║ " << std::setw(30) << L"NET PAYÉ : " 
       << std::setw(10) << v.net_paye << L" DT ║\n";
    ss << L"╚════════════════════════════════════════════╝\n";
    ss << L"\n             Merci de votre visite !\n";
    ss << L"         À bientôt dans notre magasin\n";
    
    return ss.str();
}

void SaveTicketToFile(const Vente& v) {
    std::wstring content = GenerateTicket(v);
    wchar_t filename[MAX_PATH];
    
    // Create tickets directory if it doesn't exist
    CreateDirectoryW(L"tickets", NULL);
    
    swprintf_s(filename, L"tickets\\ticket_%d_%s.txt",
        v.id,
        v.date_heure.substr(0, 10).c_str());
    
    // Replace ':' and spaces
    for (auto& c : std::wstring(filename)) {
        if (c == L':' || c == L' ') c = L'_';
    }
    
    HANDLE hFile = CreateFileW(filename, GENERIC_WRITE, 0, nullptr,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile != INVALID_HANDLE_VALUE) {
        // Write UTF-16 LE with BOM
        WORD bom = 0xFEFF;
        DWORD written;
        WriteFile(hFile, &bom, 2, &written, nullptr);
        
        std::string utf8Content = ToUTF8(content);
        WriteFile(hFile, utf8Content.c_str(), (DWORD)utf8Content.size(), &written, nullptr);
        CloseHandle(hFile);
        
        // Ask user if they want to open the ticket
        if (MessageBoxW(g_hwnd, L"Ticket généré avec succès!\n\nVoulez-vous l'ouvrir ?", 
            L"Ticket", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            ShellExecuteW(nullptr, L"open", L"notepad.exe", filename, nullptr, SW_SHOW);
        }
    }
}

// ============================================================
//  UI UPDATE HELPERS (toujours appelé depuis le thread UI)
// ============================================================
void RefreshStockList(const std::wstring& search = L"") {
    SendMessageW(g_hStockList, LB_RESETCONTENT, 0, 0);
    {
        std::lock_guard<std::mutex> lk(g_dataMutex);
        g_produits = DB_LoadProduits(search);
    }
    
    for (auto& p : g_produits) {
        wchar_t buf[1024];
        swprintf_s(buf, L"[%d] %-30s | Cat: %-15s | %.2f DT | Stock: %d",
            p.id, p.nom.c_str(), p.categorie.c_str(), p.prix, p.quantite);
        SendMessageW(g_hStockList, LB_ADDSTRING, 0, (LPARAM)buf);
    }
    
    // Update product combo in cashier panel
    SendMessageW(g_hCProduct, CB_RESETCONTENT, 0, 0);
    for (auto& p : g_produits) {
        wchar_t buf[512];
        swprintf_s(buf, L"%s (%.2f DT) - Stock: %d", p.nom.c_str(), p.prix, p.quantite);
        SendMessageW(g_hCProduct, CB_ADDSTRING, 0, (LPARAM)buf);
    }
}

void RefreshPanier() {
    SendMessageW(g_hCaisseList, LB_RESETCONTENT, 0, 0);
    g_totalPanier = 0.0;
    
    for (size_t i = 0; i < g_panier.size(); ++i) {
        auto& l = g_panier[i];
        wchar_t buf[512];
        swprintf_s(buf, L"[%d] %-25s x%d  @ %.2f DT = %.2f DT",
            (int)(i + 1), l.produit_nom.c_str(), l.quantite, l.prix_unit, l.sous_total);
        SendMessageW(g_hCaisseList, LB_ADDSTRING, 0, (LPARAM)buf);
        g_totalPanier += l.sous_total;
    }
    
    wchar_t tot[64];
    swprintf_s(tot, L"TOTAL : %.2f DT", g_totalPanier);
    SetWindowTextW(g_hCTotal, tot);
}

void RefreshVentes() {
    SendMessageW(g_hVenteList, LB_RESETCONTENT, 0, 0);
    {
        std::lock_guard<std::mutex> lk(g_dataMutex);
        g_ventes = DB_LoadVentes();
    }
    
    for (auto& v : g_ventes) {
        wchar_t buf[512];
        swprintf_s(buf, L"[%d] %s | %s | Total: %.2f DT | Net: %.2f DT",
            v.id, v.date_heure.c_str(), v.client.c_str(), v.total, v.net_paye);
        SendMessageW(g_hVenteList, LB_ADDSTRING, 0, (LPARAM)buf);
    }
}

// ============================================================
//  IMAGE PREVIEW
// ============================================================
void DrawImagePreview(HWND hwnd, const std::wstring& path) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    HDC hdc = GetDC(hwnd);
    
    // Fill with white background
    HBRUSH hBrush = CreateSolidBrush(RGB(255, 255, 255));
    FillRect(hdc, &rc, hBrush);
    DeleteObject(hBrush);
    
    if (!path.empty()) {
        // Check if file exists
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
            Graphics gfx(hdc);
            Image img(path.c_str());
            if (img.GetLastStatus() == Ok) {
                // Calculate aspect ratio
                int imgWidth = img.GetWidth();
                int imgHeight = img.GetHeight();
                int drawWidth = rc.right - rc.left;
                int drawHeight = rc.bottom - rc.top;
                
                if (imgWidth > drawWidth || imgHeight > drawHeight) {
                    double ratio = min((double)drawWidth / imgWidth, (double)drawHeight / imgHeight);
                    drawWidth = (int)(imgWidth * ratio);
                    drawHeight = (int)(imgHeight * ratio);
                }
                
                int x = (rc.right - drawWidth) / 2;
                int y = (rc.bottom - drawHeight) / 2;
                
                gfx.DrawImage(&img, x, y, drawWidth, drawHeight);
            } else {
                // Draw error message
                SetBkMode(hdc, TRANSPARENT);
                SetTextColor(hdc, RGB(255, 0, 0));
                DrawTextW(hdc, L"Image non chargée", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            }
        } else {
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(255, 0, 0));
            DrawTextW(hdc, L"Fichier introuvable", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    } else {
        // Draw placeholder text
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(128, 128, 128));
        DrawTextW(hdc, L"Aucune image sélectionnée", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    
    ReleaseDC(hwnd, hdc);
}

// ============================================================
//  DIALOG — DÉTAIL VENTE
// ============================================================
INT_PTR CALLBACK DlgVenteDetail(HWND hDlg, UINT msg, WPARAM wParam, LPARAM lParam) {
    static Vente* pV = nullptr;
    
    switch (msg) {
    case WM_INITDIALOG: {
        pV = (Vente*)lParam;
        wchar_t title[128];
        swprintf_s(title, L"Détail Vente #%d — %s", pV->id, pV->date_heure.c_str());
        SetWindowTextW(hDlg, title);
        
        // Create edit control
        HWND hEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", nullptr,
            WS_VISIBLE | WS_CHILD | ES_MULTILINE | ES_READONLY | WS_VSCROLL | ES_AUTOVSCROLL,
            10, 10, 465, 350, hDlg, nullptr, GetModuleHandle(NULL), nullptr);
        
        std::wstring content = GenerateTicket(*pV);
        SetWindowTextW(hEdit, content.c_str());
        SendMessageW(hEdit, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
        
        // Create close button
        CreateWindowW(L"BUTTON", L"Fermer", WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
            200, 370, 90, 30, hDlg, (HMENU)IDOK, GetModuleHandle(NULL), nullptr);
        
        return TRUE;
    }
    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
            EndDialog(hDlg, 0);
        return TRUE;
    }
    return FALSE;
}

// ============================================================
//  ACTIONS STOCK
// ============================================================
void OnStockAdd() {
    std::wstring nom = GetWndText(g_hSNom);
    std::wstring prix_s = GetWndText(g_hSPrix);
    std::wstring qte_s = GetWndText(g_hSQte);
    std::wstring cat = GetWndText(g_hSCat);
    
    if (nom.empty() || prix_s.empty()) {
        MessageBoxW(g_hwnd, L"Nom et prix obligatoires.", L"Erreur", MB_OK | MB_ICONWARNING);
        return;
    }
    
    Produit p;
    p.nom       = nom;
    p.categorie = cat;
    p.prix      = _wtof(prix_s.c_str());
    p.quantite  = _wtoi(qte_s.c_str());
    p.image_path= g_currentImagePath;
    
    // Async processing
    g_pool->enqueue([p]() {
        bool ok = DB_AddProduit(p);
        if (ok) {
            PostMessage(g_hwnd, WM_REFRESH_STOCK, 0, 0);
            PostMessage(g_hwnd, WM_USER + 100, 1, 0); // Success message
        } else {
            PostMessage(g_hwnd, WM_USER + 101, 0, 0); // Error message
        }
    });
    
    // Clear form
    SetWindowTextW(g_hSNom, L"");
    SetWindowTextW(g_hSPrix, L"");
    SetWindowTextW(g_hSQte, L"0");
    SetWindowTextW(g_hSCat, L"");
    g_currentImagePath.clear();
    InvalidateRect(g_hSImgPrev, nullptr, TRUE);
}

void OnStockDelete() {
    int sel = (int)SendMessageW(g_hStockList, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR) return;
    if ((size_t)sel >= g_produits.size()) return;
    int id = g_produits[sel].id;
    
    if (MessageBoxW(g_hwnd, L"Supprimer ce produit ?\nCette action est irréversible.", 
        L"Confirmation", MB_YESNO | MB_ICONQUESTION) == IDYES) {
        g_pool->enqueue([id]() {
            bool ok = DB_DeleteProduit(id);
            if (ok) {
                PostMessage(g_hwnd, WM_REFRESH_STOCK, 0, 0);
                PostMessage(g_hwnd, WM_USER + 100, 2, 0);
            } else {
                PostMessage(g_hwnd, WM_USER + 101, 0, 0);
            }
        });
    }
}

void OnStockUpdate() {
    int sel = (int)SendMessageW(g_hStockList, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR || (size_t)sel >= g_produits.size()) {
        MessageBoxW(g_hwnd, L"Sélectionnez un produit.", L"Info", MB_OK | MB_ICONINFORMATION);
        return;
    }
    
    Produit p;
    p.id        = g_produits[sel].id;
    p.nom       = GetWndText(g_hSNom);
    p.prix      = _wtof(GetWndText(g_hSPrix).c_str());
    p.quantite  = _wtoi(GetWndText(g_hSQte).c_str());
    p.categorie = GetWndText(g_hSCat);
    p.image_path = g_currentImagePath.empty() ? g_produits[sel].image_path : g_currentImagePath;
    
    if (p.nom.empty()) {
        MessageBoxW(g_hwnd, L"Le nom du produit est obligatoire.", L"Erreur", MB_OK | MB_ICONWARNING);
        return;
    }
    
    g_pool->enqueue([p]() {
        bool ok = DB_UpdateProduit(p);
        if (ok) {
            PostMessage(g_hwnd, WM_REFRESH_STOCK, 0, 0);
            PostMessage(g_hwnd, WM_USER + 100, 3, 0);
        } else {
            PostMessage(g_hwnd, WM_USER + 101, 0, 0);
        }
    });
}

void OnStockSelect() {
    int sel = (int)SendMessageW(g_hStockList, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR || (size_t)sel >= g_produits.size()) return;
    
    auto& p = g_produits[sel];
    SetWindowTextW(g_hSNom,  p.nom.c_str());
    wchar_t buf[64];
    swprintf_s(buf, L"%.2f", p.prix); 
    SetWindowTextW(g_hSPrix, buf);
    swprintf_s(buf, L"%d", p.quantite); 
    SetWindowTextW(g_hSQte, buf);
    SetWindowTextW(g_hSCat,  p.categorie.c_str());
    g_currentImagePath = p.image_path;
    InvalidateRect(g_hSImgPrev, nullptr, TRUE);
}

void OnPickImage() {
    wchar_t path[MAX_PATH] = {0};
    OPENFILENAMEW ofn = {0};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = g_hwnd;
    ofn.lpstrFilter = L"Images (*.png;*.jpg;*.jpeg;*.bmp;*.gif)\0*.png;*.jpg;*.jpeg;*.bmp;*.gif\0"
                      L"Tous les fichiers (*.*)\0*.*\0";
    ofn.lpstrFile   = path;
    ofn.nMaxFile    = MAX_PATH;
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY;
    ofn.lpstrTitle  = L"Sélectionner une image pour le produit";
    
    if (GetOpenFileNameW(&ofn)) {
        g_currentImagePath = path;
        SetWindowTextW(g_hSImgPath, path);
        InvalidateRect(g_hSImgPrev, nullptr, TRUE);
    }
}

// ============================================================
//  ACTIONS CAISSE
// ============================================================
void OnCaisseAddToCart() {
    int sel = (int)SendMessageW(g_hCProduct, CB_GETCURSEL, 0, 0);
    if (sel == CB_ERR || (size_t)sel >= g_produits.size()) {
        MessageBoxW(g_hwnd, L"Sélectionnez un produit.", L"Info", MB_OK | MB_ICONINFORMATION);
        return;
    }
    
    auto& p = g_produits[sel];
    int qte = _wtoi(GetWndText(g_hCQte).c_str());
    if (qte <= 0) qte = 1;
    
    if (qte > p.quantite) {
        wchar_t msg[256];
        swprintf_s(msg, L"Stock insuffisant!\nStock disponible: %d", p.quantite);
        MessageBoxW(g_hwnd, msg, L"Erreur", MB_OK | MB_ICONWARNING);
        return;
    }
    
    // Check if already in cart
    bool found = false;
    for (auto& l : g_panier) {
        if (l.produit_id == p.id) {
            int newQte = l.quantite + qte;
            if (newQte > p.quantite) {
                MessageBoxW(g_hwnd, L"La quantité totale dépasse le stock disponible.", 
                    L"Erreur", MB_OK | MB_ICONWARNING);
                return;
            }
            l.quantite  = newQte;
            l.sous_total = l.quantite * l.prix_unit;
            found = true;
            break;
        }
    }
    
    if (!found) {
        LigneVente l;
        l.produit_id  = p.id;
        l.produit_nom = p.nom;
        l.quantite    = qte;
        l.prix_unit   = p.prix;
        l.sous_total  = p.prix * qte;
        g_panier.push_back(l);
    }
    
    RefreshPanier();
    SetWindowTextW(g_hCQte, L"1"); // Reset quantity
}

void OnCaisseRemove() {
    int sel = (int)SendMessageW(g_hCaisseList, LB_GETCURSEL, 0, 0);
    if (sel == LB_ERR || (size_t)sel >= g_panier.size()) return;
    g_panier.erase(g_panier.begin() + sel);
    RefreshPanier();
}

void OnCaisseValider() {
    if (g_panier.empty()) {
        MessageBoxW(g_hwnd, L"Ajoutez des produits avant de valider.", 
            L"Panier vide", MB_OK | MB_ICONINFORMATION);
        return;
    }
    
    double remise = _wtof(GetWndText(g_hCRemise).c_str());
    if (remise < 0) remise = 0;
    double net = g_totalPanier - remise;
    if (net < 0) net = 0;
    
    Vente v;
    v.date_heure = GetNowString();
    v.client     = GetWndText(g_hCClient);
    if (v.client.empty()) v.client = L"Client";
    v.total      = g_totalPanier;
    v.remise     = remise;
    v.net_paye   = net;
    v.lignes     = g_panier;
    
    // Copy for async processing
    std::vector<LigneVente> panier_copy = g_panier;
    
    // Ask for confirmation
    wchar_t confirmMsg[512];
    swprintf_s(confirmMsg, L"Confirmer la vente ?\n\nTotal: %.2f DT\nRemise: %.2f DT\nNet à payer: %.2f DT",
        v.total, v.remise, v.net_paye);
    
    if (MessageBoxW(g_hwnd, confirmMsg, L"Validation de la vente", 
        MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }
    
    // Async: save sale + update stock + generate ticket
    g_pool->enqueue([v, panier_copy]() mutable {
        // Update stock first
        bool stockOk = true;
        for (auto& l : panier_copy) {
            if (!DB_UpdateStock(l.produit_id, -l.quantite)) {
                stockOk = false;
                break;
            }
        }
        
        if (stockOk) {
            v.id = DB_SaveVente(v);
            if (v.id > 0) {
                v.lignes = panier_copy;
                SaveTicketToFile(v);
                PostMessage(g_hwnd, WM_VENTE_COMPLETE, 0, 0);
            } else {
                // Rollback stock if sale failed
                for (auto& l : panier_copy) {
                    DB_UpdateStock(l.produit_id, l.quantite);
                }
                PostMessage(g_hwnd, WM_USER + 101, 1, 0);
            }
        } else {
            PostMessage(g_hwnd, WM_USER + 101, 2, 0);
        }
    });
    
    // Clear cart immediately
    g_panier.clear();
    SetWindowTextW(g_hCClient, L"");
    SetWindowTextW(g_hCRemise, L"0");
    RefreshPanier();
}

// ============================================================
//  CRÉATION DES PANNEAUX
// ============================================================
void CreateStockPanel(HWND parent) {
    HINSTANCE hi = (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE);
    RECT rc;
    GetClientRect(parent, &rc);
    int W = rc.right, H = rc.bottom;
    
    // Title
    CreateWindowW(L"STATIC", L"📦 GESTION DU STOCK", WS_VISIBLE | WS_CHILD | SS_CENTER,
        0, 5, W, 25, parent, nullptr, hi, nullptr);
    
    // Search bar
    CreateWindowW(L"STATIC", L"🔍 Recherche:", WS_VISIBLE | WS_CHILD,
        10, 35, 80, 20, parent, nullptr, hi, nullptr);
    g_hSSearch = CreateWindowW(L"EDIT", nullptr,
        WS_VISIBLE | WS_CHILD | WS_BORDER | ES_AUTOHSCROLL,
        95, 32, 200, 24, parent, (HMENU)IDC_S_SEARCH, hi, nullptr);
    
    // Product list
    g_hStockList = CreateWindowW(L"LISTBOX", nullptr,
        WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
        10, 65, W - 320, H - 75, parent, (HMENU)IDC_STOCK_LIST, hi, nullptr);
    
    // Right panel
    int px = W - 305, py = 35, pw = 295;
    
    auto MkLabel = [&](const wchar_t* t, int y) {
        CreateWindowW(L"STATIC", t, WS_VISIBLE | WS_CHILD,
            px, y, pw, 20, parent, nullptr, hi, nullptr);
    };
    
    auto MkEdit = [&](HWND& h, int id, int y, const wchar_t* def = L"") {
        h = CreateWindowW(L"EDIT", def,
            WS_VISIBLE | WS_CHILD | WS_BORDER | ES_AUTOHSCROLL,
            px, y, pw, 26, parent, (HMENU)id, hi, nullptr);
        SendMessageW(h, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    };
    
    MkLabel(L"Nom du produit:", py);        MkEdit(g_hSNom, IDC_S_NOM, py + 22);    py += 55;
    MkLabel(L"Catégorie:", py);             MkEdit(g_hSCat, IDC_S_CAT, py + 22);    py += 55;
    MkLabel(L"Prix (DT):", py);             MkEdit(g_hSPrix, IDC_S_PRIX, py + 22);  py += 55;
    MkLabel(L"Quantité:", py);              MkEdit(g_hSQte, IDC_S_QTE, py + 22, L"0"); py += 55;
    
    MkLabel(L"Image produit:", py);
    g_hSImgPath = CreateWindowW(L"EDIT", L"",
        WS_VISIBLE | WS_CHILD | WS_BORDER | ES_READONLY,
        px, py + 22, pw - 90, 26, parent, (HMENU)IDC_S_IMAGE, hi, nullptr);
    CreateWindowW(L"BUTTON", L"📷 Choisir",
        WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        px + pw - 85, py + 22, 85, 26, parent, (HMENU)IDC_S_IMAGE, hi, nullptr);
    py += 55;
    
    // Image preview
    g_hSImgPrev = CreateWindowW(L"STATIC", nullptr,
        WS_VISIBLE | WS_CHILD | WS_BORDER | SS_OWNERDRAW,
        px, py, pw, 120, parent, (HMENU)IDC_S_IMG_PREV, hi, nullptr);
    py += 130;
    
    // Buttons
    auto MkBtn = [&](const wchar_t* t, int id, int x, int y, int w, int h) -> HWND {
        HWND btn = CreateWindowW(L"BUTTON", t, WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
            x, y, w, h, parent, (HMENU)id, hi, nullptr);
        SendMessageW(btn, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
        return btn;
    };
    
    g_hSBtnAdd = MkBtn(L"➕ Ajouter", IDC_S_ADD, px, py, 90, 32);
    g_hSBtnUpd = MkBtn(L"✏️ Modifier", IDC_S_UPD, px + 100, py, 90, 32);
    g_hSBtnDel = MkBtn(L"🗑 Supprimer", IDC_S_DEL, px + 200, py, 90, 32);
    
    SendMessageW(g_hStockList, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    SendMessageW(g_hSSearch, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
}

void CreateCaissePanel(HWND parent) {
    HINSTANCE hi = (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE);
    RECT rc;
    GetClientRect(parent, &rc);
    int W = rc.right, H = rc.bottom;
    
    CreateWindowW(L"STATIC", L"🛒 CAISSE — POINT DE VENTE", WS_VISIBLE | WS_CHILD | SS_CENTER,
        0, 5, W, 25, parent, nullptr, hi, nullptr);
    
    // Product selection
    CreateWindowW(L"STATIC", L"Produit:", WS_VISIBLE | WS_CHILD, 10, 38, 60, 22, parent, nullptr, hi, nullptr);
    g_hCProduct = CreateWindowW(L"COMBOBOX", nullptr,
        WS_VISIBLE | WS_CHILD | WS_BORDER | CBS_DROPDOWNLIST | WS_VSCROLL,
        75, 35, 350, 200, parent, (HMENU)IDC_C_PRODUCT, hi, nullptr);
    SendMessageW(g_hCProduct, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    
    CreateWindowW(L"STATIC", L"Qté:", WS_VISIBLE | WS_CHILD, 435, 38, 35, 22, parent, nullptr, hi, nullptr);
    g_hCQte = CreateWindowW(L"EDIT", L"1",
        WS_VISIBLE | WS_CHILD | WS_BORDER | ES_NUMBER,
        475, 35, 70, 26, parent, (HMENU)IDC_C_QTE, hi, nullptr);
    SendMessageW(g_hCQte, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    
    g_hCBtnAdd = CreateWindowW(L"BUTTON", L"➕ Ajouter au panier",
        WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        555, 35, 180, 30, parent, (HMENU)IDC_C_ADD_CART, hi, nullptr);
    SendMessageW(g_hCBtnAdd, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    
    // Cart
    CreateWindowW(L"STATIC", L"🛒 Panier:", WS_VISIBLE | WS_CHILD, 10, 72, 100, 22, parent, nullptr, hi, nullptr);
    g_hCaisseList = CreateWindowW(L"LISTBOX", nullptr,
        WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
        10, 95, W - 20, H - 210, parent, (HMENU)IDC_CAISSE_LIST, hi, nullptr);
    SendMessageW(g_hCaisseList, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    
    // Client info
    int by = H - 105;
    CreateWindowW(L"STATIC", L"Client:", WS_VISIBLE | WS_CHILD, 10, by, 60, 24, parent, nullptr, hi, nullptr);
    g_hCClient = CreateWindowW(L"EDIT", L"",
        WS_VISIBLE | WS_CHILD | WS_BORDER,
        75, by, 200, 26, parent, (HMENU)IDC_C_CLIENT, hi, nullptr);
    SendMessageW(g_hCClient, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    
    CreateWindowW(L"STATIC", L"Remise (DT):", WS_VISIBLE | WS_CHILD, 285, by, 80, 24, parent, nullptr, hi, nullptr);
    g_hCRemise = CreateWindowW(L"EDIT", L"0",
        WS_VISIBLE | WS_CHILD | WS_BORDER | ES_NUMBER,
        370, by, 100, 26, parent, (HMENU)IDC_C_REMISE, hi, nullptr);
    SendMessageW(g_hCRemise, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    
    g_hCTotal = CreateWindowW(L"STATIC", L"TOTAL : 0.00 DT",
        WS_VISIBLE | WS_CHILD | SS_RIGHT | SS_CENTERIMAGE,
        480, by, 260, 32, parent, (HMENU)IDC_C_TOTAL, hi, nullptr);
    SendMessageW(g_hCTotal, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);
    
    // Buttons
    int bby = H - 65;
    g_hCBtnRemove = CreateWindowW(L"BUTTON", L"❌ Retirer ligne",
        WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        10, bby, 150, 38, parent, (HMENU)IDC_C_REMOVE, hi, nullptr);
    
    g_hCBtnValider = CreateWindowW(L"BUTTON", L"✅ VALIDER LA VENTE",
        WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        170, bby, 200, 38, parent, (HMENU)IDC_C_VALIDER, hi, nullptr);
    
    SendMessageW(g_hCBtnRemove, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    SendMessageW(g_hCBtnValider, WM_SETFONT, (WPARAM)g_hFontBold, TRUE);
}

void CreateVentesPanel(HWND parent) {
    HINSTANCE hi = (HINSTANCE)GetWindowLongPtrW(parent, GWLP_HINSTANCE);
    RECT rc;
    GetClientRect(parent, &rc);
    int W = rc.right, H = rc.bottom;
    
    CreateWindowW(L"STATIC", L"📊 HISTORIQUE DES VENTES", WS_VISIBLE | WS_CHILD | SS_CENTER,
        0, 5, W, 25, parent, nullptr, hi, nullptr);
    
    g_hVenteList = CreateWindowW(L"LISTBOX", nullptr,
        WS_VISIBLE | WS_CHILD | WS_BORDER | WS_VSCROLL | LBS_NOTIFY,
        10, 35, W - 20, H - 100, parent, (HMENU)IDC_VENTE_LIST, hi, nullptr);
    SendMessageW(g_hVenteList, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    
    int by = H - 58;
    g_hVBtnDetail = CreateWindowW(L"BUTTON", L"📄 Voir Détail",
        WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        10, by, 150, 38, parent, (HMENU)IDC_V_DETAIL, hi, nullptr);
    
    g_hVBtnPrint = CreateWindowW(L"BUTTON", L"🖨️ Générer Ticket",
        WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        170, by, 150, 38, parent, (HMENU)IDC_V_PRINT, hi, nullptr);
    
    SendMessageW(g_hVBtnDetail, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
    SendMessageW(g_hVBtnPrint, WM_SETFONT, (WPARAM)g_hFontNormal, TRUE);
}

// ============================================================
//  WNDPROC PRINCIPALE
// ============================================================
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        HINSTANCE hi = ((CREATESTRUCTW*)lParam)->hInstance;
        RECT rc;
        GetClientRect(hwnd, &rc);
        int W = rc.right, H = rc.bottom;
        
        // Status bar
        g_hStatus = CreateWindowW(STATUSCLASSNAMEW, nullptr,
            WS_VISIBLE | WS_CHILD | SBARS_SIZEGRIP,
            0, 0, 0, 0, hwnd, (HMENU)IDC_STATUS, hi, nullptr);
        
        // Tab control
        g_hTab = CreateWindowW(WC_TABCONTROLW, nullptr,
            WS_VISIBLE | WS_CHILD | TCS_FLATBUTTONS,
            0, 0, W, H - 22, hwnd, (HMENU)IDC_TAB, hi, nullptr);
        
        TCITEMW tci = {};
        tci.mask = TCIF_TEXT;
        tci.pszText = (LPWSTR)L"📦 Stock";       TabCtrl_InsertItem(g_hTab, 0, &tci);
        tci.pszText = (LPWSTR)L"🛒 Caisse";      TabCtrl_InsertItem(g_hTab, 1, &tci);
        tci.pszText = (LPWSTR)L"📊 Historique";  TabCtrl_InsertItem(g_hTab, 2, &tci);
        
        // Tab client area
        RECT tabRc = {0, 28, W, H - 22};
        TabCtrl_AdjustRect(g_hTab, FALSE, &tabRc);
        int tw = tabRc.right - tabRc.left;
        int th = tabRc.bottom - tabRc.top;
        
        g_hPanelStock  = CreateWindowW(L"STATIC", nullptr,
            WS_VISIBLE | WS_CHILD, tabRc.left, tabRc.top, tw, th, hwnd, nullptr, hi, nullptr);
        g_hPanelCaisse = CreateWindowW(L"STATIC", nullptr,
            WS_CHILD, tabRc.left, tabRc.top, tw, th, hwnd, nullptr, hi, nullptr);
        g_hPanelVentes = CreateWindowW(L"STATIC", nullptr,
            WS_CHILD, tabRc.left, tabRc.top, tw, th, hwnd, nullptr, hi, nullptr);
        
        CreateStockPanel(g_hPanelStock);
        CreateCaissePanel(g_hPanelCaisse);
        CreateVentesPanel(g_hPanelVentes);
        
        SetTimer(hwnd, TIMER_CLOCK, 1000, nullptr);
        SetTimer(hwnd, TIMER_REFRESH, 10000, nullptr);
        break;
    }
    
    case WM_TIMER: {
        if (wParam == TIMER_CLOCK) {
            wchar_t buf[256];
            swprintf_s(buf, L"  ⏰ %s  |  Base: caisse_stock.db  |  Produits: %d  |  Ventes: %d",
                GetNowString().c_str(), (int)g_produits.size(), (int)g_ventes.size());
            SendMessageW(g_hStatus, SB_SETTEXTW, 0, (LPARAM)buf);
        }
        if (wParam == TIMER_REFRESH) {
            // Silent refresh in background
            g_pool->enqueue([]() {
                PostMessage(g_hwnd, WM_REFRESH_STOCK, 0, 0);
            });
        }
        break;
    }
    
    case WM_REFRESH_STOCK:
        RefreshStockList();
        RefreshVentes();
        break;
    
    case WM_VENTE_COMPLETE:
        RefreshStockList();
        RefreshVentes();
        MessageBoxW(g_hwnd, L"Vente validée avec succès!\nLe ticket a été généré.", 
            L"Succès", MB_OK | MB_ICONINFORMATION);
        break;
    
    case WM_USER + 100: { // Success messages
        int action = (int)wParam;
        switch (action) {
            case 1: MessageBoxW(g_hwnd, L"Produit ajouté avec succès!", L"Succès", MB_OK | MB_ICONINFORMATION); break;
            case 2: MessageBoxW(g_hwnd, L"Produit supprimé avec succès!", L"Succès", MB_OK | MB_ICONINFORMATION); break;
            case 3: MessageBoxW(g_hwnd, L"Produit modifié avec succès!", L"Succès", MB_OK | MB_ICONINFORMATION); break;
        }
        break;
    }
    
    case WM_USER + 101: { // Error messages
        int error = (int)wParam;
        switch (error) {
            case 0: MessageBoxW(g_hwnd, L"Erreur lors de l'opération sur le produit.", L"Erreur", MB_OK | MB_ICONERROR); break;
            case 1: MessageBoxW(g_hwnd, L"Erreur lors de l'enregistrement de la vente.", L"Erreur", MB_OK | MB_ICONERROR); break;
            case 2: MessageBoxW(g_hwnd, L"Stock insuffisant pour compléter la vente.", L"Erreur", MB_OK | MB_ICONERROR); break;
        }
        break;
    }
    
    case WM_NOTIFY: {
        NMHDR* nm = (NMHDR*)lParam;
        if (nm->hwndFrom == g_hTab && nm->code == TCN_SELCHANGE) {
            int tab = TabCtrl_GetCurSel(g_hTab);
            ShowWindow(g_hPanelStock,  tab == 0 ? SW_SHOW : SW_HIDE);
            ShowWindow(g_hPanelCaisse, tab == 1 ? SW_SHOW : SW_HIDE);
            ShowWindow(g_hPanelVentes, tab == 2 ? SW_SHOW : SW_HIDE);
            if (tab == 1) RefreshPanier();
            if (tab == 2) RefreshVentes();
        }
        break;
    }
    
    case WM_COMMAND: {
        HWND src = (HWND)lParam;
        int code = HIWORD(wParam);
        int id = LOWORD(wParam);
        
        switch (id) {
        // Stock
        case IDC_S_ADD:    OnStockAdd();    break;
        case IDC_S_DEL:    OnStockDelete(); break;
        case IDC_S_UPD:    OnStockUpdate(); break;
        case IDC_S_IMAGE:
            if (src == g_hSImgPath || code == BN_CLICKED)
                OnPickImage();
            break;
        
        case IDC_STOCK_LIST:
            if (code == LBN_SELCHANGE) OnStockSelect();
            break;
        
        case IDC_S_SEARCH:
            if (code == EN_CHANGE) {
                std::wstring s = GetWndText(g_hSSearch);
                RefreshStockList(s);
            }
            break;
        
        // Caisse
        case IDC_C_ADD_CART: OnCaisseAddToCart(); break;
        case IDC_C_REMOVE:   OnCaisseRemove();    break;
        case IDC_C_VALIDER:  OnCaisseValider();   break;
        
        // Ventes
        case IDC_V_PRINT: {
            int sel = (int)SendMessageW(g_hVenteList, LB_GETCURSEL, 0, 0);
            if (sel != LB_ERR && (size_t)sel < g_ventes.size()) {
                Vente v = g_ventes[sel];
                g_pool->enqueue([v]() mutable {
                    v.lignes = DB_LoadLignes(v.id);
                    SaveTicketToFile(v);
                });
            } else {
                MessageBoxW(g_hwnd, L"Sélectionnez une vente.", L"Info", MB_OK | MB_ICONINFORMATION);
            }
            break;
        }
        case IDC_V_DETAIL: {
            int sel = (int)SendMessageW(g_hVenteList, LB_GETCURSEL, 0, 0);
            if (sel != LB_ERR && (size_t)sel < g_ventes.size()) {
                Vente v = g_ventes[sel];
                v.lignes = DB_LoadLignes(v.id);
                DialogBoxParamW(GetModuleHandle(NULL), L"#32770", hwnd, DlgVenteDetail, (LPARAM)&v);
            } else {
                MessageBoxW(g_hwnd, L"Sélectionnez une vente.", L"Info", MB_OK | MB_ICONINFORMATION);
            }
            break;
        }
        }
        break;
    }
    
    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lParam;
        if (dis->CtlID == IDC_S_IMG_PREV) {
            DrawImagePreview(dis->hwndItem, g_currentImagePath);
            return TRUE;
        }
        break;
    }
    
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetBkColor(hdc, RGB(245, 248, 255));
        SetTextColor(hdc, RGB(30, 30, 60));
        return (LRESULT)g_hBrushPanel;
    }
    
    case WM_SIZE: {
        SendMessageW(g_hStatus, WM_SIZE, 0, 0);
        if (g_hTab) {
            RECT rc;
            GetClientRect(hwnd, &rc);
            SetWindowPos(g_hTab, NULL, 0, 0, rc.right, rc.bottom - 22, SWP_NOZORDER);
            
            // Resize panels
            RECT tabRc = {0, 28, rc.right, rc.bottom - 22};
            TabCtrl_AdjustRect(g_hTab, FALSE, &tabRc);
            int tw = tabRc.right - tabRc.left;
            int th = tabRc.bottom - tabRc.top;
            
            SetWindowPos(g_hPanelStock, NULL, tabRc.left, tabRc.top, tw, th, SWP_NOZORDER);
            SetWindowPos(g_hPanelCaisse, NULL, tabRc.left, tabRc.top, tw, th, SWP_NOZORDER);
            SetWindowPos(g_hPanelVentes, NULL, tabRc.left, tabRc.top, tw, th, SWP_NOZORDER);
        }
        break;
    }
    
    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillRect(hdc, &rc, g_hBrushBg);
        return 1;
    }
    
    case WM_DESTROY:
        KillTimer(hwnd, TIMER_CLOCK);
        KillTimer(hwnd, TIMER_REFRESH);
        if (g_pool) g_pool.reset(); // Stop thread pool
        if (g_db) sqlite3_close(g_db);
        DeleteObject(g_hBrushBg);
        DeleteObject(g_hBrushPanel);
        DeleteObject(g_hFontTitle);
        DeleteObject(g_hFontNormal);
        DeleteObject(g_hFontBold);
        GdiplusShutdown(g_gdiplusToken);
        PostQuitMessage(0);
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// ============================================================
//  WINMAIN
// ============================================================
int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR, int nCmdShow) {
    // Initialize GDI+
    GdiplusStartupInput gdiplusInput;
    GdiplusStartup(&g_gdiplusToken, &gdiplusInput, nullptr);
    
    // Initialize common controls
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_TAB_CLASSES | ICC_BAR_CLASSES };
    InitCommonControlsEx(&icc);
    
    // Thread pool (4 workers)
    g_pool = std::make_unique<ThreadPool>(4);
    
    // GDI resources
    g_hBrushBg    = CreateSolidBrush(RGB(235, 240, 255));
    g_hBrushPanel = CreateSolidBrush(RGB(245, 248, 255));
    g_hFontNormal = CreateFontW(16, 0, 0, 0, FW_NORMAL, 0, 0, 0,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, VARIABLE_PITCH, L"Segoe UI");
    g_hFontBold   = CreateFontW(17, 0, 0, 0, FW_BOLD, 0, 0, 0,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, VARIABLE_PITCH, L"Segoe UI");
    g_hFontTitle  = CreateFontW(22, 0, 0, 0, FW_BOLD, 0, 0, 0,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, VARIABLE_PITCH, L"Segoe UI");
    
    // Initialize database
    DB_Init();
    
    // Register window class
    WNDCLASSEXW wc = {};
    wc.cbSize        = sizeof(wc);
    wc.lpfnWndProc   = WndProc;
    wc.hInstance     = hInstance;
    wc.lpszClassName = L"CaisseApp";
    wc.hCursor       = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon         = LoadIcon(nullptr, IDI_APPLICATION);
    wc.hbrBackground = g_hBrushBg;
    RegisterClassExW(&wc);
    
    // Create main window
    g_hwnd = CreateWindowExW(
        WS_EX_APPWINDOW,
        L"CaisseApp",
        L"💼 Caisse & Gestion de Stock — Système Avancé C++",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        100, 50, 1100, 750,
        nullptr, nullptr, hInstance, nullptr);
    
    if (!g_hwnd) {
        MessageBoxW(NULL, L"Failed to create window", L"Error", MB_OK);
        return 1;
    }
    
    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);
    
    // Initial data load
    RefreshStockList();
    RefreshVentes();
    
    // Message loop
    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    
    return 0;
}