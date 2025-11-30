#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <sapi.h>
#include <shlobj.h> // For SHGetFolderPathW
#include <iostream>
#include <string>
#include <vector>
#include <fstream>
#include <filesystem> // For std::filesystem
#include "nlohmann/json.hpp"

// Use nlohmann/json library
using json = nlohmann::json;
namespace fs = std::filesystem;

// --- Defines for custom messages and IDs ---
#define WM_TRAYICON (WM_USER + 1)
#define ID_TRAY_APP_ICON 1001
#define ID_TIMER 1002

// Menu Item IDs
#define IDM_EXIT 2001
#define IDM_TOGGLE_ENABLED 2002
#define IDM_SETTINGS 2003
#define IDM_SAY_TIME_NOW 2004

// --- Settings Structure and Globals ---
struct Settings {
    int interval_minutes = 30;
    int start_hour = 7;
    int end_hour = 22;
    long speech_rate = 0; // SAPI rate is -10 to 10
    int voice_index = 0;
    bool enabled = true;
};

Settings g_settings;
HWND g_hMainWnd;
NOTIFYICONDATA g_nid;
ISpVoice *g_pVoice = NULL;

// --- Function Prototypes ---
LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
void AddTrayIcon(HWND);
void RemoveTrayIcon();
void ShowContextMenu(HWND);
void UpdateTrayMenu();
void Speak(const std::wstring& text, bool force = false);
void RunInteractiveConfig();
void LoadSettings();
void SaveSettings();
fs::path GetSettingsPath();
std::vector<std::wstring> GetSapiVoices();

// --- SAPI Functions ---
bool InitializeSAPI() {
    if (FAILED(CoInitialize(NULL))) return false;
    HRESULT hr = CoCreateInstance(CLSID_SpVoice, NULL, CLSCTX_ALL, IID_ISpVoice, (void **)&g_pVoice);
    if (FAILED(hr)) {
        CoUninitialize();
        return false;
    }
    return true;
}

void UninitializeSAPI() {
    if (g_pVoice) {
        g_pVoice->Release();
        g_pVoice = NULL;
    }
    CoUninitialize();
}

void Speak(const std::wstring& text, bool force) {
    if (g_pVoice && (g_settings.enabled || force)) {
        // Set voice
        ISpObjectTokenCategory* pSpCategory = NULL;
        if (SUCCEEDED(CoCreateInstance(CLSID_SpObjectTokenCategory, NULL, CLSCTX_ALL, IID_ISpObjectTokenCategory, (void**)&pSpCategory))) {
            if (SUCCEEDED(pSpCategory->SetId(SPCAT_VOICES, FALSE))) {
                IEnumSpObjectTokens* pEnumTokens = NULL;
                if (SUCCEEDED(pSpCategory->EnumTokens(NULL, NULL, &pEnumTokens))) {
                    ULONG count = 0;
                    pEnumTokens->GetCount(&count);
                    if (g_settings.voice_index < (int)count) {
                        ISpObjectToken* pVoiceToken = NULL;
                        if (SUCCEEDED(pEnumTokens->Item(g_settings.voice_index, &pVoiceToken))) {
                            g_pVoice->SetVoice(pVoiceToken);
                            pVoiceToken->Release();
                        }
                    }
                    pEnumTokens->Release();
                }
            }
            pSpCategory->Release();
        }

        // Set rate
        g_pVoice->SetRate(g_settings.speech_rate);
        g_pVoice->Speak(text.c_str(), SPF_ASYNC, NULL);
    }
}

// --- Settings Management ---
fs::path GetSettingsPath() {
    PWSTR path_tmp;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, NULL, &path_tmp))) {
        fs::path config_dir = fs::path(path_tmp) / "CzasomierzGlosowy";
        CoTaskMemFree(path_tmp);
        fs::create_directories(config_dir);
        return config_dir / "settings.json";
    }
    return fs::path(""); // Fallback
}

void LoadSettings() {
    fs::path settings_file = GetSettingsPath();
    if (fs::exists(settings_file)) {
        std::ifstream f(settings_file);
        try {
            json j = json::parse(f);
            g_settings.interval_minutes = j.value("interval_minutes", 30);
            g_settings.start_hour = j.value("start_hour", 7);
            g_settings.end_hour = j.value("end_hour", 22);
            g_settings.speech_rate = j.value("speech_rate", 0);
            g_settings.voice_index = j.value("voice_index", 0);
            g_settings.enabled = j.value("enabled", true);
        } catch (json::parse_error&) {
            // File is corrupted, use defaults
        }
    }
}

void SaveSettings() {
    fs::path settings_file = GetSettingsPath();
    json j;
    j["interval_minutes"] = g_settings.interval_minutes;
    j["start_hour"] = g_settings.start_hour;
    j["end_hour"] = g_settings.end_hour;
    j["speech_rate"] = g_settings.speech_rate;
    j["voice_index"] = g_settings.voice_index;
    j["enabled"] = g_settings.enabled;
    std::ofstream o(settings_file);
    o << std::setw(4) << j << std::endl;
}

// --- Main Application ---
int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
    const wchar_t CLASS_NAME[] = L"CzasomierzGlosowyWindowClass";

    WNDCLASS wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    if (!RegisterClass(&wc)) return 0;

    g_hMainWnd = CreateWindowEx(0, CLASS_NAME, L"Czasomierz Głosowy", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, hInstance, NULL);
    if (g_hMainWnd == NULL) return 0;

    if (!InitializeSAPI()) {
        MessageBox(NULL, L"SAPI Initialization Failed!", L"Error", MB_OK);
        return 0;
    }

    LoadSettings();
    Speak(L"program czasomierz został uruchomiony", true);
    AddTrayIcon(g_hMainWnd);
    SetTimer(g_hMainWnd, ID_TIMER, 1000, NULL); // Timer ticks every second

    MSG msg = {};
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    KillTimer(g_hMainWnd, ID_TIMER);
    RemoveTrayIcon();
    UninitializeSAPI();
    return (int)msg.wParam;
}

// --- Window Procedure ---
LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
        case WM_CREATE:
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            break;
        case WM_TIMER:
            if (wParam == ID_TIMER) {
                SYSTEMTIME st;
                GetLocalTime(&st);

                bool is_active_time = (g_settings.start_hour <= g_settings.end_hour) ?
                    (st.wHour >= g_settings.start_hour && st.wHour < g_settings.end_hour) :
                    (st.wHour >= g_settings.start_hour || st.wHour < g_settings.end_hour);

                if (is_active_time && (st.wMinute % g_settings.interval_minutes == 0) && st.wSecond == 0) {
                    wchar_t buffer[100];
                    if (st.wMinute == 0) {
                        swprintf(buffer, 100, L"Jest godzina %d", st.wHour);
                    } else {
                        swprintf(buffer, 100, L"Jest godzina %d %d", st.wHour, st.wMinute);
                    }
                    Speak(buffer);
                }
            }
            break;
        case WM_TRAYICON:
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                ShowContextMenu(hWnd);
            }
            break;
        case WM_COMMAND:
            switch (LOWORD(wParam)) {
                case IDM_EXIT:
                    Speak(L"Zamykanie czasomierza", true);
                    Sleep(1000); // Give time for speech to finish
                    DestroyWindow(hWnd);
                    break;
                case IDM_TOGGLE_ENABLED:
                    g_settings.enabled = !g_settings.enabled;
                    SaveSettings();
                    UpdateTrayMenu();
                    Speak(g_settings.enabled ? L"Ogłoszenia włączone" : L"Ogłoszenia wyłączone", true);
                    break;
                case IDM_SETTINGS:
                    RunInteractiveConfig();
                    break;
                case IDM_SAY_TIME_NOW: {
                    SYSTEMTIME st;
                    GetLocalTime(&st);
                    wchar_t buffer[100];
                    swprintf(buffer, 100, L"Jest godzina %d %d", st.wHour, st.wMinute);
                    Speak(buffer, true);
                    break;
                }
            }
            break;
        default:
            return DefWindowProc(hWnd, message, wParam, lParam);
    }
    return 0;
}

// --- Tray Icon & Menu ---
void AddTrayIcon(HWND hWnd) {
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(NOTIFYICONDATA);
    g_nid.hWnd = hWnd;
    g_nid.uID = ID_TRAY_APP_ICON;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wcscpy_s(g_nid.szTip, _countof(g_nid.szTip), L"Czasomierz Głosowy");
    Shell_NotifyIcon(NIM_ADD, &g_nid);
}

void RemoveTrayIcon() {
    Shell_NotifyIcon(NIM_DELETE, &g_nid);
}

void UpdateTrayMenu() {
    // The menu is dynamically created, so we don't need to do anything here to update the checkmark
    // It will be correctly drawn the next time ShowContextMenu is called.
}

void ShowContextMenu(HWND hWnd) {
    POINT pt;
    GetCursorPos(&pt);
    HMENU hMenu = CreatePopupMenu();
    if (hMenu) {
        UINT flags = g_settings.enabled ? MF_CHECKED : MF_UNCHECKED;
        InsertMenu(hMenu, -1, MF_BYPOSITION | flags, IDM_TOGGLE_ENABLED, L"Włącz ogłoszenia");
        InsertMenu(hMenu, -1, MF_BYPOSITION, IDM_SAY_TIME_NOW, L"Powiedz czas teraz");
        InsertMenu(hMenu, -1, MF_BYPOSITION, IDM_SETTINGS, L"Ustawienia...");
        InsertMenu(hMenu, -1, MF_SEPARATOR, 0, NULL);
        InsertMenu(hMenu, -1, MF_BYPOSITION, IDM_EXIT, L"Zamknij");

        SetForegroundWindow(hWnd);
        TrackPopupMenu(hMenu, TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hWnd, NULL);
        DestroyMenu(hMenu);
    }
}

// --- Interactive Configuration ---
std::vector<std::wstring> GetSapiVoices() {
    std::vector<std::wstring> voices;
    ISpObjectTokenCategory* pSpCategory = NULL;
    if (FAILED(CoCreateInstance(CLSID_SpObjectTokenCategory, NULL, CLSCTX_ALL, IID_ISpObjectTokenCategory, (void**)&pSpCategory))) {
        return voices;
    }

    if (FAILED(pSpCategory->SetId(SPCAT_VOICES, FALSE))) {
        pSpCategory->Release();
        return voices;
    }

    IEnumSpObjectTokens* pEnumTokens = NULL;
    if (FAILED(pSpCategory->EnumTokens(NULL, NULL, &pEnumTokens))) {
        pSpCategory->Release();
        return voices;
    }

    ULONG count = 0;
    pEnumTokens->GetCount(&count);

    for (ULONG i = 0; i < count; i++) {
        ISpObjectToken* pVoiceToken = NULL;
        if (SUCCEEDED(pEnumTokens->Next(1, &pVoiceToken, NULL))) {
            ISpDataKey* pDataKey = NULL;
            if (SUCCEEDED(pVoiceToken->OpenKey(L"Attributes", &pDataKey))) {
                WCHAR* pszDescription = NULL;
                if (SUCCEEDED(pDataKey->GetStringValue(L"Name", &pszDescription))) {
                    voices.push_back(pszDescription);
                    CoTaskMemFree(pszDescription);
                }
                pDataKey->Release();
            }
            pVoiceToken->Release();
        }
    }

    pEnumTokens->Release();
    pSpCategory->Release();
    return voices;
}

void RunInteractiveConfig() {
    if (!AllocConsole()) {
        MessageBox(g_hMainWnd, L"Nie można utworzyć konsoli do konfiguracji.", L"Błąd", MB_OK);
        return;
    }
    
    FILE* dummy;
    freopen_s(&dummy, "CONOUT$", "w", stdout);
    freopen_s(&dummy, "CONIN$", "r", stdin);
    
    SetConsoleOutputCP(CP_UTF8);
    std::wcout.imbue(std::locale(""));
    std::wcin.imbue(std::locale(""));

    std::wcout << L"--- Konfiguracja Czasomierza Głosowego ---\n" << std::endl;

    // 1. Voice Selection
    auto voices = GetSapiVoices();
    if (!voices.empty()) {
        std::wcout << L"Wybierz głos syntezatora:" << std::endl;
        for (size_t i = 0; i < voices.size(); ++i) {
            std::wcout << L"  " << (i + 1) << L": " << voices[i] << std::endl;
        }
        std::wstring input;
        int choice = -1;
        while (true) {
            std::wcout << L"\nWybierz numer głosu [" << (g_settings.voice_index + 1) << L"]: ";
            std::getline(std::wcin, input);
            if (input.empty()) {
                break; // Keep current setting
            }
            try {
                choice = std::stoi(input) - 1;
                if (choice >= 0 && choice < (int)voices.size()) {
                    g_settings.voice_index = choice;
                    std::wstring test_msg = L"Wybrano głos: " + voices[choice];
                    Speak(test_msg, true);
                    break;
                }
                std::wcout << L"Numer poza zakresem." << std::endl;
            } catch (...) {
                std::wcout << L"Nieprawidłowa wartość." << std::endl;
            }
        }
    }

    // 2. Speech Rate
    std::wcout << L"\nUstaw szybkość mowy (od -10 do 10, obecna: " << g_settings.speech_rate << L")." << std::endl;
    std::wstring input;
    int rate = 0;
    while (true) {
        std::wcout << L"Podaj szybkość [-10 do 10] [" << g_settings.speech_rate << L"]: ";
        std::getline(std::wcin, input);
        if (input.empty()) break;
        try {
            rate = std::stoi(input);
            if (rate >= -10 && rate <= 10) {
                g_settings.speech_rate = rate;
                Speak(L"Test szybkości mowy.", true);
                break;
            }
            std::wcout << L"Wartość poza zakresem." << std::endl;
        } catch (...) {
            std::wcout << L"Nieprawidłowa wartość." << std::endl;
        }
    }

    // 3. Interval
    std::wcout << L"\nWybierz interwał ogłoszeń:" << std::endl;
    std::wcout << L"1. Co 1 minutę\n2. Co 15 minut\n3. Co 30 minut\n4. Co godzinę (60 min)" << std::endl;
    int current_interval_option = (g_settings.interval_minutes == 1) ? 1 : (g_settings.interval_minutes == 15) ? 2 : (g_settings.interval_minutes == 60) ? 4 : 3;
    while (true) {
        std::wcout << L"Wybierz opcję [" << current_interval_option << L"]: ";
        std::getline(std::wcin, input);
        if (input.empty()) break;
        if (input == L"1") { g_settings.interval_minutes = 1; break; }
        if (input == L"2") { g_settings.interval_minutes = 15; break; }
        if (input == L"3") { g_settings.interval_minutes = 30; break; }
        if (input == L"4") { g_settings.interval_minutes = 60; break; }
        std::wcout << L"Nieprawidłowy wybór." << std::endl;
    }

    // 4. Active Hours
    std::wcout << L"\nUstaw zakres godzin działania:" << std::endl;
    while (true) {
        std::wcout << L"Godzina rozpoczęcia (0-23) [" << g_settings.start_hour << L"]: ";
        std::getline(std::wcin, input);
        if (input.empty()) break;
        try {
            int hour = std::stoi(input);
            if (hour >= 0 && hour <= 23) { g_settings.start_hour = hour; break; }
        } catch (...) {}
        std::wcout << L"Nieprawidłowa wartość." << std::endl;
    }
    while (true) {
        std::wcout << L"Godzina zakończenia (0-23) [" << g_settings.end_hour << L"]: ";
        std::getline(std::wcin, input);
        if (input.empty()) break;
        try {
            int hour = std::stoi(input);
            if (hour >= 0 && hour <= 23) { g_settings.end_hour = hour; break; }
        } catch (...) {}
        std::wcout << L"Nieprawidłowa wartość." << std::endl;
    }

    SaveSettings();
    std::wcout << L"\n--- Konfiguracja zakończona. Zmiany zostaną zastosowane. ---" << std::endl;
    std::wcout << L"Naciśnij Enter, aby zamknąć to okno." << std::endl;
    std::wcin.get();

    FreeConsole();
}
