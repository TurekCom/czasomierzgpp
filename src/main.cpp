#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#include <sapi.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include "nlohmann/json.hpp"

using json = nlohmann::json;
namespace fs = std::filesystem;

#ifndef NIN_SELECT
#define NIN_SELECT (WM_USER + 0)
#endif
#ifndef NIN_KEYSELECT
#define NIN_KEYSELECT (WM_USER + 1)
#endif

#define WM_TRAYICON (WM_USER + 1)
#define ID_TRAY_APP_ICON 1001
#define ID_TIMER_ANNOUNCE 1002
#define ID_TIMER_ENTER_SINGLE 1003

#define IDM_EXIT 2001
#define IDM_TOGGLE_ENABLED 2002
#define IDM_SETTINGS 2003
#define IDM_SAY_TIME_NOW 2004

#define IDM_VOICE_BASE 3000
#define IDM_RATE_BASE 4000
#define IDM_INTERVAL_BASE 5000

#define IDC_VOICE_COMBO 6001
#define IDC_RATE_COMBO 6002
#define IDC_INTERVAL_COMBO 6003
#define IDC_START_HOUR_COMBO 6004
#define IDC_START_MINUTE_COMBO 6005
#define IDC_END_HOUR_COMBO 6006
#define IDC_END_MINUTE_COMBO 6007

struct VoiceInfo {
    std::wstring id;
    std::wstring name;
};

struct Settings {
    int interval_minutes = 30;
    int start_hour = 7;
    int start_minute = 0;
    int end_hour = 22;
    int end_minute = 0;
    long speech_rate = 0;
    std::wstring voice_id;
    bool enabled = true;
};

struct IntervalOption {
    int minutes;
    const wchar_t* label;
};

static const IntervalOption kIntervalOptions[] = {
    {1, L"Co 1 minutę"},
    {15, L"Co 15 minut"},
    {30, L"Co 30 minut"},
    {60, L"Co 60 minut"}
};

Settings g_settings;
HWND g_hMainWnd = nullptr;
NOTIFYICONDATA g_nid{};
ISpVoice* g_pVoice = nullptr;
std::vector<VoiceInfo> g_voiceCache;

bool g_pendingTrayEnter = false;
DWORD g_lastTrayEnterTick = 0;
const UINT kDoubleEnterThresholdMs = 450;

LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
LRESULT CALLBACK SettingsWndProc(HWND, UINT, WPARAM, LPARAM);
void AddTrayIcon(HWND);
void RemoveTrayIcon();
void ShowContextMenu(HWND);
void Speak(const std::wstring& text, bool force = false, bool interrupt = false, bool sync = false);
void RunInteractiveConfig();
void LoadSettings();
void SaveSettings();
fs::path GetSettingsPath();
std::vector<VoiceInfo> GetSapiVoices();
void RefreshVoiceCache();
void SayCurrentTime(bool force = true);
bool ApplyVoiceById(const std::wstring& voiceId);
void EnsureValidVoiceSelection();
void SpeakVoiceRatePreview(const std::wstring& voiceId, long rate);
bool FindVoiceTokenById(const std::wstring& voiceId, ISpObjectToken** tokenOut);

std::string WideToUtf8(const std::wstring& text) {
    if (text.empty()) {
        return std::string();
    }
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 0) {
        return std::string();
    }
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), size, nullptr, nullptr);
    if (!out.empty()) {
        out.pop_back();
    }
    return out;
}

std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) {
        return std::wstring();
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (size <= 0) {
        return std::wstring();
    }
    std::wstring out(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), size);
    if (!out.empty()) {
        out.pop_back();
    }
    return out;
}

bool InitializeSAPI() {
    if (FAILED(CoInitialize(nullptr))) {
        return false;
    }
    const HRESULT hr = CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, reinterpret_cast<void**>(&g_pVoice));
    if (FAILED(hr)) {
        CoUninitialize();
        return false;
    }
    return true;
}

void UninitializeSAPI() {
    if (g_pVoice) {
        g_pVoice->Release();
        g_pVoice = nullptr;
    }
    CoUninitialize();
}

bool FindVoiceTokenById(const std::wstring& voiceId, ISpObjectToken** tokenOut) {
    if (!tokenOut) {
        return false;
    }
    *tokenOut = nullptr;

    if (voiceId.empty()) {
        return false;
    }

    ISpObjectTokenCategory* category = nullptr;
    if (FAILED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, IID_ISpObjectTokenCategory, reinterpret_cast<void**>(&category)))) {
        return false;
    }

    if (FAILED(category->SetId(SPCAT_VOICES, FALSE))) {
        category->Release();
        return false;
    }

    IEnumSpObjectTokens* tokens = nullptr;
    if (FAILED(category->EnumTokens(nullptr, nullptr, &tokens))) {
        category->Release();
        return false;
    }

    bool found = false;
    while (true) {
        ISpObjectToken* token = nullptr;
        ULONG fetched = 0;
        if (FAILED(tokens->Next(1, &token, &fetched)) || fetched == 0 || !token) {
            break;
        }

        WCHAR* tokenId = nullptr;
        if (SUCCEEDED(token->GetId(&tokenId)) && tokenId) {
            if (voiceId == tokenId) {
                *tokenOut = token;
                found = true;
                CoTaskMemFree(tokenId);
                break;
            }
            CoTaskMemFree(tokenId);
        }

        token->Release();
    }

    tokens->Release();
    category->Release();
    return found;
}

bool ApplyVoiceById(const std::wstring& voiceId) {
    if (!g_pVoice || voiceId.empty()) {
        return false;
    }

    ISpObjectToken* token = nullptr;
    if (!FindVoiceTokenById(voiceId, &token) || !token) {
        return false;
    }

    const HRESULT setHr = g_pVoice->SetVoice(token);
    token->Release();
    return SUCCEEDED(setHr);
}

std::vector<VoiceInfo> GetSapiVoices() {
    std::vector<VoiceInfo> voices;
    ISpObjectTokenCategory* category = nullptr;
    if (FAILED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, IID_ISpObjectTokenCategory, reinterpret_cast<void**>(&category)))) {
        return voices;
    }

    if (FAILED(category->SetId(SPCAT_VOICES, FALSE))) {
        category->Release();
        return voices;
    }

    IEnumSpObjectTokens* tokens = nullptr;
    if (FAILED(category->EnumTokens(nullptr, nullptr, &tokens))) {
        category->Release();
        return voices;
    }

    ULONG count = 0;
    tokens->GetCount(&count);

    for (ULONG i = 0; i < count; ++i) {
        ISpObjectToken* token = nullptr;
        if (FAILED(tokens->Item(i, &token)) || !token) {
            continue;
        }

        WCHAR* tokenId = nullptr;
        WCHAR* tokenDesc = nullptr;
        if (SUCCEEDED(token->GetId(&tokenId))) {
            ISpDataKey* attr = nullptr;
            if (SUCCEEDED(token->OpenKey(L"Attributes", &attr))) {
                attr->GetStringValue(L"Name", &tokenDesc);
                attr->Release();
            }
            VoiceInfo info;
            info.id = tokenId;
            info.name = tokenDesc ? tokenDesc : L"(Brak nazwy)";
            voices.push_back(info);
        }

        if (tokenDesc) {
            CoTaskMemFree(tokenDesc);
        }
        if (tokenId) {
            CoTaskMemFree(tokenId);
        }
        token->Release();
    }

    tokens->Release();
    category->Release();
    return voices;
}

void RefreshVoiceCache() {
    g_voiceCache = GetSapiVoices();
}

void EnsureValidVoiceSelection() {
    RefreshVoiceCache();
    if (g_voiceCache.empty()) {
        g_settings.voice_id.clear();
        return;
    }

    const auto it = std::find_if(g_voiceCache.begin(), g_voiceCache.end(), [](const VoiceInfo& v) {
        return v.id == g_settings.voice_id;
    });

    if (it == g_voiceCache.end()) {
        g_settings.voice_id = g_voiceCache.front().id;
    }
}

void Speak(const std::wstring& text, bool force, bool interrupt, bool sync) {
    if (!g_pVoice || (!g_settings.enabled && !force)) {
        return;
    }

    EnsureValidVoiceSelection();
    ApplyVoiceById(g_settings.voice_id);
    g_pVoice->SetRate(g_settings.speech_rate);

    DWORD flags = sync ? SPF_DEFAULT : SPF_ASYNC;
    if (interrupt) {
        flags |= SPF_PURGEBEFORESPEAK;
    }
    g_pVoice->Speak(text.c_str(), flags, nullptr);
}

void SpeakVoiceRatePreview(const std::wstring& voiceId, long rate) {
    if (!g_pVoice) {
        return;
    }

    const std::wstring originalVoice = g_settings.voice_id;
    const long originalRate = g_settings.speech_rate;

    if (!voiceId.empty()) {
        ApplyVoiceById(voiceId);
    }
    g_pVoice->SetRate(rate);
    g_pVoice->Speak(L"Próbka głosu. Jest godzina dwunasta trzydzieści.", SPF_DEFAULT | SPF_PURGEBEFORESPEAK, nullptr);

    ApplyVoiceById(originalVoice);
    g_pVoice->SetRate(originalRate);
}

fs::path GetSettingsPath() {
    PWSTR pathTmp = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &pathTmp))) {
        fs::path configDir = fs::path(pathTmp) / "CzasomierzGlosowy";
        CoTaskMemFree(pathTmp);
        fs::create_directories(configDir);
        return configDir / "settings.json";
    }
    return fs::path();
}

void LoadSettings() {
    fs::path settingsFile = GetSettingsPath();
    if (!fs::exists(settingsFile)) {
        EnsureValidVoiceSelection();
        return;
    }

    std::ifstream f(settingsFile);
    try {
        const json j = json::parse(f);
        g_settings.interval_minutes = j.value("interval_minutes", 30);
        g_settings.start_hour = j.value("start_hour", 7);
        g_settings.start_minute = j.value("start_minute", 0);
        g_settings.end_hour = j.value("end_hour", 22);
        g_settings.end_minute = j.value("end_minute", 0);
        g_settings.speech_rate = j.value("speech_rate", 0L);
        g_settings.enabled = j.value("enabled", true);

        const std::string voiceIdUtf8 = j.value("voice_id", std::string());
        if (!voiceIdUtf8.empty()) {
            g_settings.voice_id = Utf8ToWide(voiceIdUtf8);
        } else {
            const int oldVoiceIndex = j.value("voice_index", 0);
            RefreshVoiceCache();
            if (!g_voiceCache.empty()) {
                const int idx = std::clamp(oldVoiceIndex, 0, static_cast<int>(g_voiceCache.size()) - 1);
                g_settings.voice_id = g_voiceCache[static_cast<size_t>(idx)].id;
            }
        }
    } catch (const json::parse_error&) {
    }

    g_settings.interval_minutes = std::clamp(g_settings.interval_minutes, 1, 60);
    g_settings.start_hour = std::clamp(g_settings.start_hour, 0, 23);
    g_settings.start_minute = std::clamp(g_settings.start_minute, 0, 59);
    g_settings.end_hour = std::clamp(g_settings.end_hour, 0, 23);
    g_settings.end_minute = std::clamp(g_settings.end_minute, 0, 59);
    g_settings.speech_rate = std::clamp(g_settings.speech_rate, -10L, 10L);

    EnsureValidVoiceSelection();
}

void SaveSettings() {
    fs::path settingsFile = GetSettingsPath();
    json j;
    j["interval_minutes"] = g_settings.interval_minutes;
    j["start_hour"] = g_settings.start_hour;
    j["start_minute"] = g_settings.start_minute;
    j["end_hour"] = g_settings.end_hour;
    j["end_minute"] = g_settings.end_minute;
    j["speech_rate"] = g_settings.speech_rate;
    j["voice_id"] = WideToUtf8(g_settings.voice_id);
    j["enabled"] = g_settings.enabled;
    std::ofstream out(settingsFile);
    out << std::setw(4) << j << std::endl;
}

void SayCurrentTime(bool force) {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buffer[128];
    swprintf(buffer, 128, L"Jest godzina %d %02d", st.wHour, st.wMinute);
    Speak(buffer, force, true, false);
}

bool IsWithinActiveWindow(const SYSTEMTIME& st) {
    const int now = st.wHour * 60 + st.wMinute;
    const int start = g_settings.start_hour * 60 + g_settings.start_minute;
    const int end = g_settings.end_hour * 60 + g_settings.end_minute;

    if (start == end) {
        return true;
    }
    if (start < end) {
        return now >= start && now < end;
    }
    return now >= start || now < end;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    const wchar_t CLASS_NAME[] = L"CzasomierzGlosowyWindowClass";

    WNDCLASS wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    if (!RegisterClass(&wc)) {
        return 0;
    }

    g_hMainWnd = CreateWindowEx(0, CLASS_NAME, L"Czasomierz Głosowy", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, hInstance, nullptr);
    if (!g_hMainWnd) {
        return 0;
    }

    if (!InitializeSAPI()) {
        MessageBox(nullptr, L"SAPI Initialization Failed!", L"Error", MB_OK | MB_ICONERROR);
        return 0;
    }

    LoadSettings();
    Speak(L"Program czasomierz został uruchomiony.", true, true, false);

    AddTrayIcon(g_hMainWnd);
    SetTimer(g_hMainWnd, ID_TIMER_ANNOUNCE, 1000, nullptr);

    MSG msg{};
    while (GetMessage(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    KillTimer(g_hMainWnd, ID_TIMER_ANNOUNCE);
    KillTimer(g_hMainWnd, ID_TIMER_ENTER_SINGLE);
    RemoveTrayIcon();
    UninitializeSAPI();
    return static_cast<int>(msg.wParam);
}

void AddTrayIcon(HWND hWnd) {
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(NOTIFYICONDATA);
    g_nid.hWnd = hWnd;
    g_nid.uID = ID_TRAY_APP_ICON;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    wcscpy_s(g_nid.szTip, _countof(g_nid.szTip), L"Czasomierz Głosowy");
    Shell_NotifyIcon(NIM_ADD, &g_nid);
}

void RemoveTrayIcon() {
    Shell_NotifyIcon(NIM_DELETE, &g_nid);
}

HMENU BuildVoicesSubMenu() {
    HMENU sub = CreatePopupMenu();
    RefreshVoiceCache();
    for (size_t i = 0; i < g_voiceCache.size(); ++i) {
        UINT flags = MF_BYPOSITION | MF_STRING;
        if (g_voiceCache[i].id == g_settings.voice_id) {
            flags |= MF_CHECKED;
        }
        InsertMenu(sub, -1, flags, IDM_VOICE_BASE + static_cast<UINT>(i), g_voiceCache[i].name.c_str());
    }
    if (g_voiceCache.empty()) {
        InsertMenu(sub, -1, MF_BYPOSITION | MF_GRAYED, IDM_VOICE_BASE, L"Brak głosów SAPI");
    }
    return sub;
}

HMENU BuildRatesSubMenu() {
    HMENU sub = CreatePopupMenu();
    for (int rate = -10; rate <= 10; ++rate) {
        wchar_t label[32];
        swprintf(label, 32, L"Prędkość %d", rate);
        UINT flags = MF_BYPOSITION | MF_STRING;
        if (rate == g_settings.speech_rate) {
            flags |= MF_CHECKED;
        }
        InsertMenu(sub, -1, flags, IDM_RATE_BASE + (rate + 10), label);
    }
    return sub;
}

HMENU BuildIntervalSubMenu() {
    HMENU sub = CreatePopupMenu();
    for (size_t i = 0; i < _countof(kIntervalOptions); ++i) {
        UINT flags = MF_BYPOSITION | MF_STRING;
        if (kIntervalOptions[i].minutes == g_settings.interval_minutes) {
            flags |= MF_CHECKED;
        }
        InsertMenu(sub, -1, flags, IDM_INTERVAL_BASE + static_cast<UINT>(i), kIntervalOptions[i].label);
    }
    return sub;
}

void ShowContextMenu(HWND hWnd) {
    POINT pt{};
    GetCursorPos(&pt);

    HMENU menu = CreatePopupMenu();
    if (!menu) {
        return;
    }

    HMENU voiceSubMenu = BuildVoicesSubMenu();
    HMENU rateSubMenu = BuildRatesSubMenu();
    HMENU intervalSubMenu = BuildIntervalSubMenu();

    const UINT enabledFlags = g_settings.enabled ? MF_CHECKED : MF_UNCHECKED;
    InsertMenu(menu, -1, MF_BYPOSITION | enabledFlags, IDM_TOGGLE_ENABLED, L"Włącz ogłoszenia");
    InsertMenu(menu, -1, MF_BYPOSITION, IDM_SAY_TIME_NOW, L"Powiedz czas teraz");
    InsertMenu(menu, -1, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(voiceSubMenu), L"Syntezator");
    InsertMenu(menu, -1, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(rateSubMenu), L"Prędkość" );
    InsertMenu(menu, -1, MF_BYPOSITION | MF_POPUP, reinterpret_cast<UINT_PTR>(intervalSubMenu), L"Interwał");
    InsertMenu(menu, -1, MF_BYPOSITION, IDM_SETTINGS, L"Ustawienia...");
    InsertMenu(menu, -1, MF_SEPARATOR, 0, nullptr);
    InsertMenu(menu, -1, MF_BYPOSITION, IDM_EXIT, L"Zamknij");

    SetForegroundWindow(hWnd);
    TrackPopupMenu(menu, TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hWnd, nullptr);
    DestroyMenu(menu);
}

void HandleTrayEnterGesture(HWND hWnd) {
    const DWORD now = GetTickCount();
    if (g_pendingTrayEnter && (now - g_lastTrayEnterTick <= kDoubleEnterThresholdMs)) {
        g_pendingTrayEnter = false;
        KillTimer(hWnd, ID_TIMER_ENTER_SINGLE);
        ShowContextMenu(hWnd);
        return;
    }

    g_pendingTrayEnter = true;
    g_lastTrayEnterTick = now;
    SetTimer(hWnd, ID_TIMER_ENTER_SINGLE, kDoubleEnterThresholdMs, nullptr);
}

void AddComboIntValues(HWND combo, int from, int to, int selected) {
    int selectedIndex = 0;
    for (int v = from, i = 0; v <= to; ++v, ++i) {
        wchar_t text[16];
        swprintf(text, 16, L"%02d", v);
        SendMessage(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
        if (v == selected) {
            selectedIndex = i;
        }
    }
    SendMessage(combo, CB_SETCURSEL, selectedIndex, 0);
}

void AddIntervalOptionsToCombo(HWND combo, int selectedMinutes) {
    int selectedIndex = 0;
    for (int i = 0; i < static_cast<int>(_countof(kIntervalOptions)); ++i) {
        const int idx = static_cast<int>(SendMessage(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(kIntervalOptions[i].label)));
        SendMessage(combo, CB_SETITEMDATA, idx, static_cast<LPARAM>(kIntervalOptions[i].minutes));
        if (kIntervalOptions[i].minutes == selectedMinutes) {
            selectedIndex = i;
        }
    }
    SendMessage(combo, CB_SETCURSEL, selectedIndex, 0);
}

void AddRateOptionsToCombo(HWND combo, long selectedRate) {
    int selectedIndex = 10;
    for (int rate = -10, i = 0; rate <= 10; ++rate, ++i) {
        wchar_t label[32];
        swprintf(label, 32, L"%d", rate);
        const int idx = static_cast<int>(SendMessage(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label)));
        SendMessage(combo, CB_SETITEMDATA, idx, static_cast<LPARAM>(rate));
        if (rate == selectedRate) {
            selectedIndex = i;
        }
    }
    SendMessage(combo, CB_SETCURSEL, selectedIndex, 0);
}

struct SettingsDialogState {
    Settings working;
    std::vector<VoiceInfo> voices;
    bool accepted = false;
};

void PopulateSettingsControls(HWND hWnd, SettingsDialogState* state) {
    HFONT hFont = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));

    auto makeLabel = [&](int x, int y, int w, int h, const wchar_t* text) {
        HWND ctl = CreateWindowEx(0, L"STATIC", text, WS_CHILD | WS_VISIBLE,
            x, y, w, h, hWnd, nullptr, nullptr, nullptr);
        SendMessage(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), TRUE);
    };

    const DWORD comboStyle = WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL;

    makeLabel(20, 12, 490, 30, L"Użyj klawisza Tab, aby przechodzić po polach. Zmiana głosu i prędkości odtwarza próbkę.");

    makeLabel(20, 48, 180, 20, L"Syntezator:");
    HWND voiceCombo = CreateWindowEx(0, L"COMBOBOX", nullptr, comboStyle, 220, 46, 290, 200, hWnd, reinterpret_cast<HMENU>(IDC_VOICE_COMBO), nullptr, nullptr);
    makeLabel(220, 70, 290, 18, L"Opis: wybór aktywnego głosu SAPI.");

    makeLabel(20, 92, 180, 20, L"Prędkość mowy:");
    HWND rateCombo = CreateWindowEx(0, L"COMBOBOX", nullptr, comboStyle, 220, 90, 120, 240, hWnd, reinterpret_cast<HMENU>(IDC_RATE_COMBO), nullptr, nullptr);
    makeLabel(350, 92, 160, 18, L"Opis: -10 wolniej, 10 szybciej.");

    makeLabel(20, 126, 180, 20, L"Interwał ogłoszeń:");
    HWND intervalCombo = CreateWindowEx(0, L"COMBOBOX", nullptr, comboStyle, 220, 124, 180, 160, hWnd, reinterpret_cast<HMENU>(IDC_INTERVAL_COMBO), nullptr, nullptr);
    makeLabel(410, 126, 100, 18, L"Opis: co ile minut.");

    makeLabel(20, 160, 190, 20, L"Czas rozpoczęcia ogłaszania:");
    HWND startHourCombo = CreateWindowEx(0, L"COMBOBOX", nullptr, comboStyle, 220, 158, 80, 220, hWnd, reinterpret_cast<HMENU>(IDC_START_HOUR_COMBO), nullptr, nullptr);
    makeLabel(305, 160, 20, 20, L":");
    HWND startMinuteCombo = CreateWindowEx(0, L"COMBOBOX", nullptr, comboStyle, 325, 158, 80, 220, hWnd, reinterpret_cast<HMENU>(IDC_START_MINUTE_COMBO), nullptr, nullptr);
    makeLabel(410, 160, 100, 18, L"Opis: godzina i minuta.");

    makeLabel(20, 194, 190, 20, L"Czas zakończenia ogłaszania:");
    HWND endHourCombo = CreateWindowEx(0, L"COMBOBOX", nullptr, comboStyle, 220, 192, 80, 220, hWnd, reinterpret_cast<HMENU>(IDC_END_HOUR_COMBO), nullptr, nullptr);
    makeLabel(305, 194, 20, 20, L":");
    HWND endMinuteCombo = CreateWindowEx(0, L"COMBOBOX", nullptr, comboStyle, 325, 192, 80, 220, hWnd, reinterpret_cast<HMENU>(IDC_END_MINUTE_COMBO), nullptr, nullptr);
    makeLabel(410, 194, 100, 18, L"Opis: godzina i minuta.");

    HWND saveBtn = CreateWindowEx(0, L"BUTTON", L"Zapisz", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
        320, 244, 90, 30, hWnd, reinterpret_cast<HMENU>(IDOK), nullptr, nullptr);
    HWND cancelBtn = CreateWindowEx(0, L"BUTTON", L"Anuluj", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
        420, 244, 90, 30, hWnd, reinterpret_cast<HMENU>(IDCANCEL), nullptr, nullptr);

    const HWND controls[] = { voiceCombo, rateCombo, intervalCombo, startHourCombo, startMinuteCombo, endHourCombo, endMinuteCombo, saveBtn, cancelBtn };
    for (HWND ctl : controls) {
        SendMessage(ctl, WM_SETFONT, reinterpret_cast<WPARAM>(hFont), TRUE);
    }

    int voiceSelection = 0;
    for (size_t i = 0; i < state->voices.size(); ++i) {
        const int idx = static_cast<int>(SendMessage(voiceCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(state->voices[i].name.c_str())));
        SendMessage(voiceCombo, CB_SETITEMDATA, idx, static_cast<LPARAM>(i));
        if (state->voices[i].id == state->working.voice_id) {
            voiceSelection = static_cast<int>(i);
        }
    }
    if (!state->voices.empty()) {
        SendMessage(voiceCombo, CB_SETCURSEL, voiceSelection, 0);
    }

    AddRateOptionsToCombo(rateCombo, state->working.speech_rate);
    AddIntervalOptionsToCombo(intervalCombo, state->working.interval_minutes);
    AddComboIntValues(startHourCombo, 0, 23, state->working.start_hour);
    AddComboIntValues(startMinuteCombo, 0, 59, state->working.start_minute);
    AddComboIntValues(endHourCombo, 0, 23, state->working.end_hour);
    AddComboIntValues(endMinuteCombo, 0, 59, state->working.end_minute);

    SetFocus(voiceCombo);
}

long GetComboSelectedItemData(HWND combo) {
    const int idx = static_cast<int>(SendMessage(combo, CB_GETCURSEL, 0, 0));
    if (idx == CB_ERR) {
        return 0;
    }
    return static_cast<long>(SendMessage(combo, CB_GETITEMDATA, idx, 0));
}

int GetComboSelectedNumber(HWND combo, int fallback) {
    wchar_t buf[32]{};
    const int idx = static_cast<int>(SendMessage(combo, CB_GETCURSEL, 0, 0));
    if (idx == CB_ERR) {
        return fallback;
    }
    SendMessage(combo, CB_GETLBTEXT, idx, reinterpret_cast<LPARAM>(buf));
    return _wtoi(buf);
}

LRESULT CALLBACK SettingsWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* state = reinterpret_cast<SettingsDialogState*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));

    switch (msg) {
    case WM_NCCREATE: {
        auto* create = reinterpret_cast<CREATESTRUCT*>(lParam);
        SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        return TRUE;
    }
    case WM_CREATE:
        state = reinterpret_cast<SettingsDialogState*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));
        PopulateSettingsControls(hWnd, state);
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        const int code = HIWORD(wParam);

        if (id == IDC_VOICE_COMBO && code == CBN_SELCHANGE && state) {
            const HWND voiceCombo = GetDlgItem(hWnd, IDC_VOICE_COMBO);
            const int sel = static_cast<int>(SendMessage(voiceCombo, CB_GETCURSEL, 0, 0));
            if (sel != CB_ERR && sel >= 0 && sel < static_cast<int>(state->voices.size())) {
                state->working.voice_id = state->voices[static_cast<size_t>(sel)].id;
                SpeakVoiceRatePreview(state->working.voice_id, state->working.speech_rate);
            }
        }

        if (id == IDC_RATE_COMBO && code == CBN_SELCHANGE && state) {
            const HWND rateCombo = GetDlgItem(hWnd, IDC_RATE_COMBO);
            state->working.speech_rate = GetComboSelectedItemData(rateCombo);
            SpeakVoiceRatePreview(state->working.voice_id, state->working.speech_rate);
        }

        if (id == IDOK && state) {
            const HWND voiceCombo = GetDlgItem(hWnd, IDC_VOICE_COMBO);
            const HWND rateCombo = GetDlgItem(hWnd, IDC_RATE_COMBO);
            const HWND intervalCombo = GetDlgItem(hWnd, IDC_INTERVAL_COMBO);
            const HWND startHourCombo = GetDlgItem(hWnd, IDC_START_HOUR_COMBO);
            const HWND startMinuteCombo = GetDlgItem(hWnd, IDC_START_MINUTE_COMBO);
            const HWND endHourCombo = GetDlgItem(hWnd, IDC_END_HOUR_COMBO);
            const HWND endMinuteCombo = GetDlgItem(hWnd, IDC_END_MINUTE_COMBO);

            const int voiceSel = static_cast<int>(SendMessage(voiceCombo, CB_GETCURSEL, 0, 0));
            if (voiceSel != CB_ERR && voiceSel >= 0 && voiceSel < static_cast<int>(state->voices.size())) {
                state->working.voice_id = state->voices[static_cast<size_t>(voiceSel)].id;
            }

            state->working.speech_rate = GetComboSelectedItemData(rateCombo);
            state->working.interval_minutes = static_cast<int>(GetComboSelectedItemData(intervalCombo));
            state->working.start_hour = GetComboSelectedNumber(startHourCombo, state->working.start_hour);
            state->working.start_minute = GetComboSelectedNumber(startMinuteCombo, state->working.start_minute);
            state->working.end_hour = GetComboSelectedNumber(endHourCombo, state->working.end_hour);
            state->working.end_minute = GetComboSelectedNumber(endMinuteCombo, state->working.end_minute);

            state->accepted = true;
            DestroyWindow(hWnd);
            return 0;
        }

        if (id == IDCANCEL) {
            DestroyWindow(hWnd);
            return 0;
        }
        break;
    }
    case WM_CLOSE:
        DestroyWindow(hWnd);
        return 0;
    }

    return DefWindowProc(hWnd, msg, wParam, lParam);
}

void RunInteractiveConfig() {
    RefreshVoiceCache();

    SettingsDialogState state;
    state.working = g_settings;
    state.voices = g_voiceCache;

    const wchar_t SETTINGS_CLASS[] = L"CzasomierzSettingsWindowClass";
    static bool classRegistered = false;

    if (!classRegistered) {
        WNDCLASS wc{};
        wc.lpfnWndProc = SettingsWndProc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = SETTINGS_CLASS;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
        if (!RegisterClass(&wc)) {
            MessageBox(g_hMainWnd, L"Nie można zarejestrować okna ustawień.", L"Błąd", MB_OK | MB_ICONERROR);
            return;
        }
        classRegistered = true;
    }

    RECT rc{};
    GetWindowRect(GetDesktopWindow(), &rc);
    const int width = 540;
    const int height = 340;
    const int x = (rc.right - width) / 2;
    const int y = (rc.bottom - height) / 2;

    EnableWindow(g_hMainWnd, FALSE);
    HWND hSettings = CreateWindowEx(
        WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT,
        SETTINGS_CLASS,
        L"Ustawienia Czasomierza Głosowego",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU,
        x,
        y,
        width,
        height,
        g_hMainWnd,
        nullptr,
        GetModuleHandle(nullptr),
        &state);

    if (!hSettings) {
        EnableWindow(g_hMainWnd, TRUE);
        MessageBox(g_hMainWnd, L"Nie można otworzyć okna ustawień.", L"Błąd", MB_OK | MB_ICONERROR);
        return;
    }

    ShowWindow(hSettings, SW_SHOW);
    UpdateWindow(hSettings);

    MSG msg{};
    while (IsWindow(hSettings) && GetMessage(&msg, nullptr, 0, 0)) {
        if (!IsDialogMessage(hSettings, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    EnableWindow(g_hMainWnd, TRUE);
    SetForegroundWindow(g_hMainWnd);

    if (state.accepted) {
        g_settings = state.working;
        EnsureValidVoiceSelection();
        SaveSettings();
        Speak(L"Ustawienia zapisane.", true, true, false);
    }
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    case WM_TIMER:
        if (wParam == ID_TIMER_ANNOUNCE) {
            SYSTEMTIME st{};
            GetLocalTime(&st);

            if (IsWithinActiveWindow(st) &&
                (st.wMinute % g_settings.interval_minutes == 0) &&
                st.wSecond == 0) {
                SayCurrentTime(false);
            }
            return 0;
        }

        if (wParam == ID_TIMER_ENTER_SINGLE) {
            KillTimer(hWnd, ID_TIMER_ENTER_SINGLE);
            if (g_pendingTrayEnter) {
                g_pendingTrayEnter = false;
                SayCurrentTime(true);
            }
            return 0;
        }
        break;

    case WM_TRAYICON:
        if (wParam == ID_TRAY_APP_ICON) {
            if (lParam == WM_LBUTTONUP) {
                ShowContextMenu(hWnd);
                return 0;
            }
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                SayCurrentTime(true);
                return 0;
            }
            if (lParam == NIN_KEYSELECT || lParam == NIN_SELECT) {
                HandleTrayEnterGesture(hWnd);
                return 0;
            }
        }
        break;

    case WM_COMMAND: {
        const UINT id = LOWORD(wParam);

        if (id == IDM_EXIT) {
            Speak(L"Zamykanie czasomierza.", true, true, true);
            DestroyWindow(hWnd);
            return 0;
        }

        if (id == IDM_TOGGLE_ENABLED) {
            g_settings.enabled = !g_settings.enabled;
            SaveSettings();
            Speak(g_settings.enabled ? L"Ogłoszenia włączone." : L"Ogłoszenia wyłączone.", true, true, false);
            return 0;
        }

        if (id == IDM_SETTINGS) {
            RunInteractiveConfig();
            return 0;
        }

        if (id == IDM_SAY_TIME_NOW) {
            SayCurrentTime(true);
            return 0;
        }

        if (id >= IDM_VOICE_BASE && id < IDM_RATE_BASE) {
            RefreshVoiceCache();
            const size_t idx = static_cast<size_t>(id - IDM_VOICE_BASE);
            if (idx < g_voiceCache.size()) {
                g_settings.voice_id = g_voiceCache[idx].id;
                SaveSettings();
                SpeakVoiceRatePreview(g_settings.voice_id, g_settings.speech_rate);
            }
            return 0;
        }

        if (id >= IDM_RATE_BASE && id < IDM_INTERVAL_BASE) {
            g_settings.speech_rate = static_cast<long>(id - IDM_RATE_BASE) - 10;
            SaveSettings();
            SpeakVoiceRatePreview(g_settings.voice_id, g_settings.speech_rate);
            return 0;
        }

        if (id >= IDM_INTERVAL_BASE && id < IDM_INTERVAL_BASE + _countof(kIntervalOptions)) {
            const size_t idx = static_cast<size_t>(id - IDM_INTERVAL_BASE);
            g_settings.interval_minutes = kIntervalOptions[idx].minutes;
            SaveSettings();
            Speak(L"Interwał został zmieniony.", true, true, false);
            return 0;
        }
        break;
    }
    }

    return DefWindowProc(hWnd, message, wParam, lParam);
}
