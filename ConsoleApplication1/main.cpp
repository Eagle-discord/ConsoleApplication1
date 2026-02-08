// binary_keyboard.cpp #ifndef UNICODE #define UNICODE #endif #ifndef _UNICODE #define _UNICODE #endif #define WIN32_LEAN_AND_MEAN #define NOMINMAX #include <windows.h> #include <iostream> #include <bitset> #include <string> #include <vector> #include <fstream> #include <ctime> #


/*


// binary_keyboard_improved.cpp
// Enhanced version with multiple encoding formats and tray menu controls

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <iostream>
#include <bitset>
#include <string>
#include <vector>
#include <fstream>
#include <ctime>
#include <shellapi.h>
#include <sstream>
#include <iomanip>
#include <mutex>
#include <algorithm>

// Constants
#ifndef LLKHF_INJECTED
#define LLKHF_INJECTED 0x00000010
#endif

// Menu command IDs
#define CMD_MODE_BINARY     100
#define CMD_MODE_HEX        101
#define CMD_MODE_OCTAL      102
#define CMD_MODE_DECIMAL    103
#define CMD_MODE_OFF        104
#define CMD_TOGGLE_SYMBOLS  200
#define CMD_DECODE_CLIP     300
#define CMD_EXIT            400

// Encoding modes
enum EncodingMode {
    MODE_OFF,
    MODE_BINARY,
    MODE_HEX,
    MODE_OCTAL,
    MODE_DECIMAL
};

// Globals
EncodingMode currentMode = MODE_OFF;
bool allowSymbols = false;

HHOOK keyboardHook = nullptr;
NOTIFYICONDATAW nid = {};
const UINT WM_TRAY = WM_USER + 1;
HWND hWnd = nullptr;
HINSTANCE hInst = nullptr;

std::mutex logMutex;

// UTF-8 helpers
std::string WStringToUTF8(const std::wstring & wstr) {
    if (wstr.empty()) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string result(size - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, wstr.c_str(), -1, &result[0], size, nullptr, nullptr);
    return result;
}

std::wstring UTF8ToWString(const std::string & str) {
    if (str.empty()) return L"";
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, nullptr, 0);
    std::wstring result(size - 1, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &result[0], size);
    return result;
}

// Logging with thread safety
void LogEvent(const std::wstring & msg) {
    std::lock_guard<std::mutex> lock(logMutex);
    std::ofstream log("binary_keyboard_log.txt", std::ios::app);
    if (!log) return;

    time_t now = time(nullptr);
    tm localTime;
    localtime_s(&localTime, &now);
    char timeStr[64];
    strftime(timeStr, sizeof(timeStr), "%Y-%m-%d %H:%M:%S", &localTime);
    log << "[" << timeStr << "] " << WStringToUTF8(msg) << std::endl;
}

// Clipboard operations
std::wstring GetClipboardText() {
    std::wstring result;
    if (!OpenClipboard(nullptr)) return L"";

    HANDLE hData = GetClipboardData(CF_UNICODETEXT);
    if (hData) {
        LPCWSTR text = static_cast<LPCWSTR>(GlobalLock(hData));
        if (text) {
            result = text;
            GlobalUnlock(hData);
        }
    }
    CloseClipboard();
    return result;
}

void SetClipboardText(const std::wstring & text) {
    if (OpenClipboard(nullptr)) {
        EmptyClipboard();
        size_t size = (text.length() + 1) * sizeof(wchar_t);
        HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, size);
        if (hMem) {
            memcpy(GlobalLock(hMem), text.c_str(), size);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        }
        CloseClipboard();
    }
}

// Tray icon management
void InitTrayIcon(HINSTANCE hInstance) {
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = hWnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    nid.uCallbackMessage = WM_TRAY;
    nid.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"Binary Keyboard - OFF");
    Shell_NotifyIconW(NIM_ADD, &nid);
    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
}

void UpdateTrayIcon() {
    const wchar_t* modeText = L"OFF";
    switch (currentMode) {
    case MODE_BINARY: modeText = L"Binary"; break;
    case MODE_HEX: modeText = L"Hex"; break;
    case MODE_OCTAL: modeText = L"Octal"; break;
    case MODE_DECIMAL: modeText = L"Decimal"; break;
    default: modeText = L"OFF"; break;
    }

    std::wstring tip = std::wstring(L"Binary Keyboard - ") + modeText;
    if (allowSymbols && currentMode != MODE_OFF) tip += L" [+Symbols]";

    wcscpy_s(nid.szTip, tip.c_str());
    nid.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void ShowTrayNotification(const std::wstring & msg) {
    nid.uFlags = NIF_INFO;
    wcscpy_s(nid.szInfo, msg.c_str());
    wcscpy_s(nid.szInfoTitle, L"Binary Keyboard");
    nid.dwInfoFlags = NIIF_INFO;
    nid.uTimeout = 3000;
    Shell_NotifyIconW(NIM_MODIFY, &nid);
    LogEvent(L"Notification: " + msg);
}

void RemoveTrayIcon() {
    Shell_NotifyIconW(NIM_DELETE, &nid);
}

bool IsCapsLockOn() {
    return (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
}

// Mode switching with notifications
void SetEncodingMode(EncodingMode newMode) {
    if (currentMode == newMode && newMode != MODE_OFF) {
        currentMode = MODE_OFF;
        UpdateTrayIcon();
        ShowTrayNotification(L"🔴 All Encoding Modes OFF\n\nNormal typing resumed.");
        LogEvent(L"Mode switched to: OFF");
        return;
    }

    currentMode = newMode;
    UpdateTrayIcon();

    std::wstring notification;
    std::wstring logMsg = L"Mode switched to: ";

    switch (newMode) {
    case MODE_BINARY:
        notification = L"🟢 Binary Mode ACTIVE\n\nExample: H = 01001000\nPress F5 again to disable";
        logMsg += L"BINARY";
        break;
    case MODE_HEX:
        notification = L"🟢 Hexadecimal Mode ACTIVE\n\nExample: H = 48\nPress F6 again to disable";
        logMsg += L"HEX";
        break;
    case MODE_OCTAL:
        notification = L"🟢 Octal Mode ACTIVE\n\nExample: H = 110\nPress F7 again to disable";
        logMsg += L"OCTAL";
        break;
    case MODE_DECIMAL:
        notification = L"🟢 Decimal Mode ACTIVE\n\nExample: H = 72\nPress F8 again to disable";
        logMsg += L"DECIMAL";
        break;
    case MODE_OFF:
        notification = L"🔴 All Encoding Modes OFF\n\nNormal typing resumed.";
        logMsg += L"OFF";
        break;
    }

    ShowTrayNotification(notification);
    LogEvent(logMsg);
}

// Decoding functions
std::wstring BinaryToText(const std::wstring & input) {
    std::wstring clean, result;

    for (wchar_t ch : input) {
        if (ch == L'0' || ch == L'1') clean += ch;
    }

    for (size_t i = 0; i + 7 < clean.size(); i += 8) {
        std::string byteStr;
        for (size_t j = 0; j < 8; ++j) {
            byteStr.push_back(static_cast<char>(clean[i + j]));
        }
        std::bitset<8> bits(byteStr);
        result += static_cast<wchar_t>(bits.to_ulong());
    }
    return result;
}

std::wstring HexToText(const std::wstring & input) {
    std::wstring clean, result;

    for (wchar_t ch : input) {
        if (iswxdigit(ch)) clean += ch;
    }

    for (size_t i = 0; i + 1 < clean.size(); i += 2) {
        std::wstring hexByte = clean.substr(i, 2);
        wchar_t ch = static_cast<wchar_t>(std::stoul(hexByte, nullptr, 16));
        result += ch;
    }
    return result;
}

std::wstring OctalToText(const std::wstring & input) {
    std::wstring result;
    std::wstringstream ss(input);
    std::wstring token;

    while (ss >> token) {
        try {
            unsigned long val = std::stoul(token, nullptr, 8);
            if (val <= 255) result += static_cast<wchar_t>(val);
        }
        catch (...) {}
    }
    return result;
}

std::wstring DecimalToText(const std::wstring & input) {
    std::wstring result;
    std::wstringstream ss(input);
    std::wstring token;

    while (ss >> token) {
        try {
            unsigned long val = std::stoul(token);
            if (val <= 255) result += static_cast<wchar_t>(val);
        }
        catch (...) {}
    }
    return result;
}

// Encoding functions
std::wstring CharToBinary(wchar_t c) {
    unsigned char byte = static_cast<unsigned char>(c);
    std::bitset<8> bits(byte);
    return UTF8ToWString(bits.to_string()) + L" ";
}

std::wstring CharToHex(wchar_t c) {
    unsigned char byte = static_cast<unsigned char>(c);
    std::wstringstream ss;
    ss << std::uppercase << std::hex << std::setw(2) << std::setfill(L'0') << static_cast<int>(byte) << L" ";
    return ss.str();
}

std::wstring CharToOctal(wchar_t c) {
    unsigned char byte = static_cast<unsigned char>(c);
    std::wstringstream ss;
    ss << std::oct << std::setw(3) << std::setfill(L'0') << static_cast<int>(byte) << L" ";
    return ss.str();
}

std::wstring CharToDecimal(wchar_t c) {
    unsigned char byte = static_cast<unsigned char>(c);
    std::wstringstream ss;
    ss << std::dec << static_cast<int>(byte) << L" ";
    return ss.str();
}

// Simulate keypresses
void SendString(const std::wstring & text) {
    std::vector<INPUT> inputs;

    for (wchar_t wc : text) {
        INPUT keyInput = {};
        keyInput.type = INPUT_KEYBOARD;
        keyInput.ki.wScan = wc;
        keyInput.ki.dwFlags = KEYEVENTF_UNICODE;
        inputs.push_back(keyInput);

        keyInput.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        inputs.push_back(keyInput);
    }

    if (!inputs.empty())
        SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

void SendEncodedChar(wchar_t c) {
    std::wstring encoded;

    switch (currentMode) {
    case MODE_BINARY:
        encoded = CharToBinary(c);
        break;
    case MODE_HEX:
        encoded = CharToHex(c);
        break;
    case MODE_OCTAL:
        encoded = CharToOctal(c);
        break;
    case MODE_DECIMAL:
        encoded = CharToDecimal(c);
        break;
    default:
        return;
    }

    LogEvent(L"Encoding '" + std::wstring(1, c) + L"' as: " + encoded);
    SendString(encoded);
}

// Get character from virtual key
wchar_t GetCharFromVK(DWORD vk, bool allowSymbols) {
    BYTE keyboardState[256] = {};
    GetKeyboardState(keyboardState);

    if (IsCapsLockOn()) {
        keyboardState[VK_CAPITAL] |= 0x01;
    }

    HKL layout = GetKeyboardLayout(0);
    wchar_t out[4] = {};
    UINT scan = MapVirtualKeyEx(vk, MAPVK_VK_TO_VSC, layout);

    int result = ToUnicodeEx(vk, scan, keyboardState, out, 4, 0, layout);

    if (result == 1) {
        if (iswalnum(out[0]) || out[0] == L' ') return out[0];
        if (allowSymbols && !iswcntrl(out[0])) return out[0];
    }

    return 0;
}

// Decode clipboard handler
void DecodeClipboard() {
    std::wstring clip = GetClipboardText();
    if (clip.empty()) {
        ShowTrayNotification(L"⚠️ Clipboard is empty\n\nCopy encoded text first.");
        return;
    }

    std::wstring decoded;
    std::wstring format;

    // Try binary first
    if (clip.find(L'0') != std::wstring::npos || clip.find(L'1') != std::wstring::npos) {
        decoded = BinaryToText(clip);
        if (!decoded.empty()) {
            format = L"Binary";
        }
    }

    // Try hex if binary failed
    if (decoded.empty() && clip.find_first_of(L"0123456789ABCDEFabcdef") != std::wstring::npos) {
        decoded = HexToText(clip);
        if (!decoded.empty()) {
            format = L"Hexadecimal";
        }
    }

    // Try decimal
    if (decoded.empty()) {
        decoded = DecimalToText(clip);
        if (!decoded.empty()) {
            format = L"Decimal";
        }
    }

    // Try octal
    if (decoded.empty()) {
        decoded = OctalToText(clip);
        if (!decoded.empty()) {
            format = L"Octal";
        }
    }

    if (!decoded.empty()) {
        SendString(decoded);
        ShowTrayNotification(L"✅ Decoded from " + format + L"\n\nResult: " + decoded.substr(0, 20) + (decoded.length() > 20 ? L"..." : L""));
        LogEvent(L"Decoded clipboard from " + format + L": " + decoded);
    }
    else {
        ShowTrayNotification(L"❌ Could not decode clipboard\n\nUnrecognized format.");
        LogEvent(L"Failed to decode clipboard content");
    }
}

// Keyboard hook procedure
LRESULT CALLBACK KeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION) {
        KBDLLHOOKSTRUCT* p = reinterpret_cast<KBDLLHOOKSTRUCT*>(lParam);

        if (p->flags & LLKHF_INJECTED) {
            return CallNextHookEx(nullptr, nCode, wParam, lParam);
        }

        if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
            // Mode switching hotkeys
            if (p->vkCode == VK_F5) {
                SetEncodingMode(MODE_BINARY);
                return 1;
            }

            if (p->vkCode == VK_F6) {
                SetEncodingMode(MODE_HEX);
                return 1;
            }

            if (p->vkCode == VK_F7) {
                SetEncodingMode(MODE_OCTAL);
                return 1;
            }

            if (p->vkCode == VK_F8) {
                SetEncodingMode(MODE_DECIMAL);
                return 1;
            }

            // Toggle symbols (Ctrl+Shift+S)
            if (p->vkCode == 'S' &&
                (GetAsyncKeyState(VK_CONTROL) & 0x8000) &&
                (GetAsyncKeyState(VK_SHIFT) & 0x8000)) {
                allowSymbols = !allowSymbols;
                UpdateTrayIcon();
                ShowTrayNotification(allowSymbols ?
                    L"✅ Symbol encoding ENABLED\n\nCan encode !@#$%^&*() etc." :
                    L"🔒 Symbol encoding DISABLED\n\nA-Z, 0-9, and space only");
                LogEvent(allowSymbols ? L"Symbols ENABLED" : L"Symbols DISABLED");
                return 1;
            }

            // Decode from clipboard (F9)
            if (p->vkCode == VK_F9) {
                DecodeClipboard();
                return 1;
            }

            // Exit (F12)
            if (p->vkCode == VK_F12) {
                ShowTrayNotification(L"👋 Binary Keyboard exiting...\n\nGoodbye!");
                LogEvent(L"Program exit triggered via F12 hotkey.");
                PostQuitMessage(0);
                return 1;
            }

            // Handle encoding mode
            if (currentMode != MODE_OFF) {
                // Allow Backspace, Enter, Tab, Escape
                if (p->vkCode == VK_BACK || p->vkCode == VK_RETURN ||
                    p->vkCode == VK_TAB || p->vkCode == VK_ESCAPE) {
                    return CallNextHookEx(nullptr, nCode, wParam, lParam);
                }

                // Allow Ctrl/Alt combinations
                bool ctrlDown = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
                bool altDown = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;

                if (ctrlDown || altDown) {
                    return CallNextHookEx(nullptr, nCode, wParam, lParam);
                }

                wchar_t ch = GetCharFromVK(p->vkCode, allowSymbols);
                if (ch != 0 && !iswcntrl(ch)) {
                    SendEncodedChar(ch);
                    return 1;
                }
            }
        }
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

// Window procedure for tray icon
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_TRAY:
        if (lParam == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            HMENU hMenu = CreatePopupMenu();

            // Current mode display
            const wchar_t* modeText = L"OFF";
            switch (currentMode) {
            case MODE_BINARY: modeText = L"Binary"; break;
            case MODE_HEX: modeText = L"Hexadecimal"; break;
            case MODE_OCTAL: modeText = L"Octal"; break;
            case MODE_DECIMAL: modeText = L"Decimal"; break;
            default: modeText = L"OFF"; break;
            }

            std::wstring statusText = std::wstring(L"Current Mode: ") + modeText;
            InsertMenu(hMenu, 0, MF_BYPOSITION | MF_STRING | MF_GRAYED, 0, statusText.c_str());
            InsertMenu(hMenu, 1, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);

            // Encoding mode selection submenu
            HMENU hModeMenu = CreatePopupMenu();
            UINT binaryFlags = MF_STRING | (currentMode == MODE_BINARY ? MF_CHECKED : 0);
            UINT hexFlags = MF_STRING | (currentMode == MODE_HEX ? MF_CHECKED : 0);
            UINT octalFlags = MF_STRING | (currentMode == MODE_OCTAL ? MF_CHECKED : 0);
            UINT decimalFlags = MF_STRING | (currentMode == MODE_DECIMAL ? MF_CHECKED : 0);
            UINT offFlags = MF_STRING | (currentMode == MODE_OFF ? MF_CHECKED : 0);

            AppendMenu(hModeMenu, binaryFlags, CMD_MODE_BINARY, L"Binary (F5) - 01001000");
            AppendMenu(hModeMenu, hexFlags, CMD_MODE_HEX, L"Hexadecimal (F6) - 48");
            AppendMenu(hModeMenu, octalFlags, CMD_MODE_OCTAL, L"Octal (F7) - 110");
            AppendMenu(hModeMenu, decimalFlags, CMD_MODE_DECIMAL, L"Decimal (F8) - 72");
            AppendMenu(hModeMenu, MF_SEPARATOR, 0, nullptr);
            AppendMenu(hModeMenu, offFlags, CMD_MODE_OFF, L"All OFF");

            InsertMenu(hMenu, 2, MF_BYPOSITION | MF_STRING | MF_POPUP,
                (UINT_PTR)hModeMenu, L"Select Encoding Mode");

            InsertMenu(hMenu, 3, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);

            // Symbol toggle
            UINT symbolFlags = MF_STRING | (allowSymbols ? MF_CHECKED : 0);
            InsertMenu(hMenu, 4, MF_BYPOSITION | symbolFlags, CMD_TOGGLE_SYMBOLS,
                L"Allow Symbols (Ctrl+Shift+S)");

            InsertMenu(hMenu, 5, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);

            // Decode clipboard
            InsertMenu(hMenu, 6, MF_BYPOSITION | MF_STRING, CMD_DECODE_CLIP,
                L"Decode Clipboard (F9)");

            InsertMenu(hMenu, 7, MF_BYPOSITION | MF_SEPARATOR, 0, nullptr);

            // Exit
            InsertMenu(hMenu, 8, MF_BYPOSITION | MF_STRING, CMD_EXIT, L"Exit (F12)");

            SetForegroundWindow(hwnd);
            int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON,
                pt.x, pt.y, 0, hwnd, nullptr);

            // Handle menu commands
            switch (cmd) {
            case CMD_MODE_BINARY:
                SetEncodingMode(MODE_BINARY);
                break;
            case CMD_MODE_HEX:
                SetEncodingMode(MODE_HEX);
                break;
            case CMD_MODE_OCTAL:
                SetEncodingMode(MODE_OCTAL);
                break;
            case CMD_MODE_DECIMAL:
                SetEncodingMode(MODE_DECIMAL);
                break;
            case CMD_MODE_OFF:
                SetEncodingMode(MODE_OFF);
                break;
            case CMD_TOGGLE_SYMBOLS:
                allowSymbols = !allowSymbols;
                UpdateTrayIcon();
                ShowTrayNotification(allowSymbols ?
                    L"✅ Symbol encoding ENABLED" :
                    L"🔒 Symbol encoding DISABLED");
                LogEvent(allowSymbols ? L"Symbols ENABLED" : L"Symbols DISABLED");
                break;
            case CMD_DECODE_CLIP:
                DecodeClipboard();
                break;
            case CMD_EXIT:
                ShowTrayNotification(L"👋 Binary Keyboard exiting...");
                LogEvent(L"Program exit via tray menu.");
                PostQuitMessage(0);
                break;
            }

            DestroyMenu(hMenu);
        }
        else if (lParam == WM_LBUTTONDBLCLK) {
            // Double-click to cycle modes
            EncodingMode newMode = static_cast<EncodingMode>((currentMode + 1) % 5);
            SetEncodingMode(newMode);
        }
        break;

    case WM_DESTROY:
        RemoveTrayIcon();
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProc(hwnd, msg, wParam, lParam);
    }
    return 0;
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    hInst = hInstance;

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"BinaryKeyboardTrayClass";
    RegisterClassW(&wc);

    hWnd = CreateWindowExW(0, wc.lpszClassName, L"BinaryKeyboardTrayWindow", 0,
        0, 0, 0, 0, HWND_MESSAGE, nullptr, hInstance, nullptr);

    InitTrayIcon(hInstance);
    LogEvent(L"Binary Keyboard started - Multi-encoding support");
    ShowTrayNotification(L"✨ Binary Keyboard Ready!\n\nF5=Binary F6=Hex F7=Octal F8=Decimal\nF9=Decode F12=Exit\n\nRight-click tray icon for menu");

    keyboardHook = SetWindowsHookEx(WH_KEYBOARD_LL, KeyboardProc, hInstance, 0);
    if (!keyboardHook) {
        MessageBoxW(nullptr, L"Failed to install keyboard hook.", L"Error", MB_ICONERROR);
        return 1;
    }

    MSG msg;
    while (GetMessage(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    if (keyboardHook) UnhookWindowsHookEx(keyboardHook);
    RemoveTrayIcon();
    LogEvent(L"Binary Keyboard exited.");

    return 0;
}*/