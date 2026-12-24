#define _WIN32_WINNT 0x0A00
#define WINVER 0x0A00
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <shellapi.h>
#include <uiautomation.h>
#include <mmsystem.h>
#include <atomic>
#include <cwchar>
#include <cwctype>
#include <cmath>
#include <cstdlib>

// ============================================================================
// Minimal WinRT ABI Declarations for SMTC (MinGW / GCC Compatible)
// ============================================================================
typedef void* HSTRING;
typedef struct HSTRING_HEADER {
    union {
        void* Reserved1;
        char Reserved2[24];
    } Reserved;
} HSTRING_HEADER;

typedef enum AsyncStatus {
    AsyncStarted = 0,
    AsyncCompleted = 1,
    AsyncCanceled = 2,
    AsyncError = 3
} AsyncStatus;

struct IInspectable : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetIids(ULONG* iidCount, IID** iids) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING* className) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTrustLevel(int* trustLevel) = 0;
};

struct IAsyncInfo : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Id(unsigned int* id) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Status(AsyncStatus* status) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ErrorCode(HRESULT* errorCode) = 0;
    virtual HRESULT STDMETHODCALLTYPE Cancel() = 0;
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};

template <typename T>
struct IAsyncOperation : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE put_Completed(IUnknown* handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Completed(IUnknown** handler) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetResults(T** results) = 0;
};

template <typename T>
struct IVectorView : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetAt(unsigned int index, T** item) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(unsigned int* size) = 0;
    virtual HRESULT STDMETHODCALLTYPE IndexOf(T* value, unsigned int* index, boolean* found) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetMany(unsigned int startIndex, unsigned int capacity, T** items, unsigned int* actual) = 0;
};

struct ISmtcPlaybackInfo : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Controls(IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_PlaybackStatus(int* value) = 0; // 4 = Playing, 5 = Paused
};

struct ISmtcMediaProperties : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Title(HSTRING* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Subtitle(HSTRING* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_AlbumArtist(HSTRING* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Artist(HSTRING* value) = 0;
};

struct ISmtcSession : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_SourceAppUserModelId(HSTRING* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryGetMediaPropertiesAsync(IAsyncOperation<ISmtcMediaProperties>** operation) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetTimelineProperties(IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPlaybackInfo(ISmtcPlaybackInfo** value) = 0;
};

struct ISmtcSessionManager : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE GetCurrentSession(ISmtcSession** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetSessions(IVectorView<ISmtcSession>** value) = 0;
};

struct ISmtcSessionManagerStatics : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE RequestAsync(IAsyncOperation<ISmtcSessionManager>** operation) = 0;
};

const IID IID_IAsyncInfo_Custom = { 0x00000036, 0x0000, 0x0000, { 0xC0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
const IID IID_ISmtcManagerStatics = { 0x2050C4EE, 0x11A0, 0x57DE, { 0xAE, 0xD7, 0xC9, 0x7C, 0x70, 0x33, 0x82, 0x45 } };
const CLSID CLSID_CUIAuto = { 0xFF48DBA4, 0x60EF, 0x4201, { 0xAA, 0x87, 0x54, 0x10, 0x3E, 0xEF, 0x59, 0x4E } };
const IID IID_IUIAuto = { 0x30CBE57D, 0xD9D0, 0x452A, { 0xAB, 0x13, 0x7A, 0xC5, 0xAC, 0x48, 0x25, 0xEE } };
const IID IID_IUIValuePattern = { 0xA94CD8B1, 0x0844, 0x4CD6, { 0x9D, 0x2D, 0x64, 0x05, 0x37, 0xAB, 0x39, 0xE9 } };

// ============================================================================
// App Globals & Resource IDs
// ============================================================================
#define IDI_APP_ICON    101

#define WM_TRAYICON     (WM_USER + 1)
#define ID_TIMER        1
#define ID_TIMER_MANUAL 2

#define IDM_ACTIVATE_NOW 1000
#define IDM_TIME_1M      1001
#define IDM_TIME_5M      1002
#define IDM_TIME_10M     1003
#define IDM_TIME_CUSTOM  1004
#define IDM_VOL_0        1010
#define IDM_VOL_25       1011
#define IDM_VOL_50       1012
#define IDM_VOL_75       1013
#define IDM_VOL_100      1014
#define IDM_PAUSE        1005
#define IDM_EXIT         1006

const char* G_MUTEX_NAME = "Global\\TraySaver_SingleInstance_Mutex_98F72A";
const char* G_REG_SUBKEY = "Software\\TraySaver";

char g_iconPath[MAX_PATH] = { 0 };
char g_meowPath[MAX_PATH] = { 0 };

void InitAssetPaths() {
    char exePath[MAX_PATH] = { 0 };
    DWORD len = GetModuleFileNameA(NULL, exePath, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        lstrcpyA(g_iconPath, "assets\\icon.ico");
        lstrcpyA(g_meowPath, "assets\\meow.mp3");
        return;
    }

    char* lastSlash = strrchr(exePath, '\\');
    if (lastSlash) {
        *(lastSlash + 1) = '\0';
    } else {
        exePath[0] = '\0';
    }

    size_t baseLen = strlen(exePath);
    const char* iconRel = "assets\\icon.ico";
    const char* meowRel = "assets\\meow.mp3";

    if (baseLen + strlen(iconRel) < MAX_PATH) {
        lstrcpyA(g_iconPath, exePath);
        lstrcatA(g_iconPath, iconRel);
    } else {
        lstrcpyA(g_iconPath, iconRel);
    }

    if (baseLen + strlen(meowRel) < MAX_PATH) {
        lstrcpyA(g_meowPath, exePath);
        lstrcatA(g_meowPath, meowRel);
    } else {
        lstrcpyA(g_meowPath, meowRel);
    }
}

DWORD g_idleThresholdMs = 300000; // Default: 5 min
DWORD g_meowVolume = 80;          // Default: 80% (0..100)
std::atomic<bool> g_isUserPaused(false);
std::atomic<bool> g_smtcYouTubePlaying(false);

BOOL g_isVideoPaused = FALSE;
BOOL g_isOverlayVisible = FALSE;
BOOL g_isManualActivation = FALSE;
DWORD g_overlayShownTick = 0;
BOOL g_trayIconAdded = FALSE;
UINT g_wmTaskbarCreated = 0;

HANDLE g_hStopEvent = NULL;
HANDLE g_hWakeEvent = NULL;
HANDLE g_hSmtcThread = NULL;

HWND g_hwndOverlay = NULL;
HWND g_hwndCustomDlg = NULL;
HWND g_hEditInput = NULL;
POINT g_lastCursorPos = { 0, 0 };
NOTIFYICONDATAA g_nid = { 0 };

HBRUSH g_hDarkBgBrush = NULL;
HBRUSH g_hDarkEditBrush = NULL;
HFONT g_hSegoeFont = NULL;

// ============================================================================
// Persistent Configuration (Windows Registry)
// ============================================================================
void SaveConfig() {
    HKEY hKey = NULL;
    if (RegCreateKeyExA(HKEY_CURRENT_USER, G_REG_SUBKEY, 0, NULL,
        REG_OPTION_NON_VOLATILE, KEY_WRITE, NULL, &hKey, NULL) == ERROR_SUCCESS) {
        RegSetValueExA(hKey, "IdleThresholdMs", 0, REG_DWORD,
            (const BYTE*)&g_idleThresholdMs, sizeof(g_idleThresholdMs));
        RegSetValueExA(hKey, "MeowVolume", 0, REG_DWORD,
            (const BYTE*)&g_meowVolume, sizeof(g_meowVolume));
        RegCloseKey(hKey);
    }
}

void LoadConfig() {
    HKEY hKey = NULL;
    if (RegOpenKeyExA(HKEY_CURRENT_USER, G_REG_SUBKEY, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD savedMs = 0;
        DWORD dataSize = sizeof(savedMs);
        DWORD type = 0;
        if (RegQueryValueExA(hKey, "IdleThresholdMs", NULL, &type,
            (BYTE*)&savedMs, &dataSize) == ERROR_SUCCESS && type == REG_DWORD) {
            if (savedMs >= 60000 && savedMs <= 1440 * 60000) {
                g_idleThresholdMs = savedMs;
            }
        }

        DWORD savedVol = 0;
        dataSize = sizeof(savedVol);
        type = 0;
        if (RegQueryValueExA(hKey, "MeowVolume", NULL, &type,
            (BYTE*)&savedVol, &dataSize) == ERROR_SUCCESS && type == REG_DWORD) {
            if (savedVol <= 100) {
                g_meowVolume = savedVol;
            }
        }
        RegCloseKey(hKey);
    }
}

// ============================================================================
// Meow Audio Playback (MCI / winmm.dll - Overlapping Aliases for Spam-Click)
// ============================================================================
static const int G_MEOW_POOL_SIZE = 16;
static DWORD g_meowSeq = 0;

void CleanupFinishedMeowAliases() {
    for (int i = 0; i < G_MEOW_POOL_SIZE; i++) {
        char alias[32];
        wsprintfA(alias, "TraySaverMeow_%d", i);

        char statusCmd[64];
        wsprintfA(statusCmd, "status %s mode", alias);

        char mode[32] = { 0 };
        if (mciSendStringA(statusCmd, mode, sizeof(mode) - 1, NULL) == 0) {
            if (lstrcmpiA(mode, "stopped") == 0) {
                char closeCmd[64];
                wsprintfA(closeCmd, "close %s", alias);
                mciSendStringA(closeCmd, NULL, 0, NULL);
            }
        }
    }
}

void PlayMeowSound() {
    if (g_meowVolume == 0) return;

    char alias[32];
    wsprintfA(alias, "TraySaverMeow_%lu", g_meowSeq++ % G_MEOW_POOL_SIZE);

    char closeCmd[64];
    wsprintfA(closeCmd, "close %s", alias);
    mciSendStringA(closeCmd, NULL, 0, NULL);

    char openCmd[MAX_PATH + 96];
    wsprintfA(openCmd, "open \"%s\" type mpegvideo alias %s", g_meowPath, alias);
    if (mciSendStringA(openCmd, NULL, 0, NULL) != 0) {
        return;
    }

    DWORD mciVolume = (g_meowVolume * 1000) / 100;
    char volCmd[96];
    wsprintfA(volCmd, "setaudio %s volume to %lu", alias, mciVolume);
    mciSendStringA(volCmd, NULL, 0, NULL);

    char playCmd[96];
    wsprintfA(playCmd, "play %s from 0", alias);
    mciSendStringA(playCmd, NULL, 0, NULL);
}

void StopMeowSound() {
    for (int i = 0; i < G_MEOW_POOL_SIZE; i++) {
        char closeCmd[64];
        wsprintfA(closeCmd, "close TraySaverMeow_%d", i);
        mciSendStringA(closeCmd, NULL, 0, NULL);
    }
}

// Enable Per-Monitor V2 DPI Awareness so screen bounds use exact physical pixels
void EnableDpiAwareness() {
    HMODULE hUser32 = LoadLibraryA("user32.dll");
    if (hUser32) {
        typedef BOOL(WINAPI* fnSetProcessDpiAwarenessContext)(HANDLE);
        fnSetProcessDpiAwarenessContext setDpiContext =
            (fnSetProcessDpiAwarenessContext)GetProcAddress(hUser32, "SetProcessDpiAwarenessContext");
        if (setDpiContext) {
            if (setDpiContext((HANDLE)-4)) {
                FreeLibrary(hUser32);
                return;
            }
        }
        FreeLibrary(hUser32);
    }
    SetProcessDPIAware();
}

// Enable Windows System-Wide Dark Mode (resolves DLL exports once per process)
void InitDarkMode(HWND hwnd) {
    typedef enum PreferredAppMode { AllowDark = 1, ForceDark = 2 } PreferredAppMode;
    typedef PreferredAppMode(WINAPI* fnSetPreferredAppMode)(PreferredAppMode appMode);
    typedef BOOL(WINAPI* fnAllowDarkModeForWindow)(HWND hwnd, BOOL allow);
    typedef void(WINAPI* fnFlushMenuThemes)();
    typedef HRESULT(WINAPI* fnDwmSetWindowAttribute)(HWND, DWORD, LPCVOID, DWORD);

    static bool s_resolved = false;
    static fnSetPreferredAppMode s_SetPreferredAppMode = NULL;
    static fnAllowDarkModeForWindow s_AllowDarkModeForWindow = NULL;
    static fnFlushMenuThemes s_FlushMenuThemes = NULL;
    static fnDwmSetWindowAttribute s_DwmSetWindowAttribute = NULL;

    if (!s_resolved) {
        s_resolved = true;

        HMODULE hUxTheme = GetModuleHandleA("uxtheme.dll");
        if (!hUxTheme) hUxTheme = LoadLibraryA("uxtheme.dll");
        if (hUxTheme) {
            s_SetPreferredAppMode = (fnSetPreferredAppMode)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(135));
            s_AllowDarkModeForWindow = (fnAllowDarkModeForWindow)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(133));
            s_FlushMenuThemes = (fnFlushMenuThemes)GetProcAddress(hUxTheme, MAKEINTRESOURCEA(136));
        }

        HMODULE hDwm = GetModuleHandleA("dwmapi.dll");
        if (!hDwm) hDwm = LoadLibraryA("dwmapi.dll");
        if (hDwm) {
            s_DwmSetWindowAttribute = (fnDwmSetWindowAttribute)GetProcAddress(hDwm, "DwmSetWindowAttribute");
        }

        if (s_SetPreferredAppMode) s_SetPreferredAppMode(ForceDark);
        if (s_FlushMenuThemes) s_FlushMenuThemes();
    }

    if (s_AllowDarkModeForWindow) s_AllowDarkModeForWindow(hwnd, TRUE);

    if (s_DwmSetWindowAttribute) {
        BOOL useDarkMode = TRUE;
        s_DwmSetWindowAttribute(hwnd, 20, &useDarkMode, sizeof(useDarkMode));
        s_DwmSetWindowAttribute(hwnd, 19, &useDarkMode, sizeof(useDarkMode));
    }
}

// Fallback generated 32-bit Zzz Icon
HICON CreateFallbackZzzIcon() {
    int cx = GetSystemMetrics(SM_CXSMICON);
    int cy = GetSystemMetrics(SM_CYSMICON);
    if (cx < 16) cx = 16;
    if (cy < 16) cy = 16;

    BITMAPINFO bmi = { 0 };
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = cx;
    bmi.bmiHeader.biHeight = -cy;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    HDC hdcScreen = GetDC(NULL);
    void* pBits = NULL;
    HBITMAP hbmColor = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &pBits, NULL, 0);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hOldBmp = (HBITMAP)SelectObject(hdcMem, hbmColor);

    HBITMAP hbmMask = CreateBitmap(cx, cy, 1, 1, NULL);

    RECT rc = { 0, 0, cx, cy };
    HBRUSH hBg = CreateSolidBrush(RGB(20, 22, 34));
    FillRect(hdcMem, &rc, hBg);
    DeleteObject(hBg);

    HFONT hFont = CreateFontW(
        -cy + 2, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI Emoji"
    );
    HFONT hOldFont = (HFONT)SelectObject(hdcMem, hFont);

    SetBkMode(hdcMem, TRANSPARENT);
    SetTextColor(hdcMem, RGB(255, 215, 0));

    wchar_t emojiZzz[] = { 0xD83D, 0xDCA4, 0 };
    DrawTextW(hdcMem, emojiZzz, 2, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdcMem, hOldFont);
    DeleteObject(hFont);
    SelectObject(hdcMem, hOldBmp);
    DeleteDC(hdcMem);
    ReleaseDC(NULL, hdcScreen);

    ICONINFO ii = { 0 };
    ii.fIcon = TRUE;
    ii.hbmColor = hbmColor;
    ii.hbmMask = hbmMask;

    HICON hIcon = CreateIconIndirect(&ii);

    DeleteObject(hbmColor);
    DeleteObject(hbmMask);

    return hIcon;
}

// Load the embedded icon (or file fallback) at exact tray icon dimensions
HICON LoadAppTrayIcon() {
    int cx = GetSystemMetrics(SM_CXSMICON);
    int cy = GetSystemMetrics(SM_CYSMICON);

    HICON hIcon = (HICON)LoadImageA(
        GetModuleHandleA(NULL),
        MAKEINTRESOURCEA(IDI_APP_ICON),
        IMAGE_ICON,
        cx, cy,
        LR_DEFAULTCOLOR
    );
    if (hIcon) return hIcon;

    hIcon = (HICON)LoadImageA(
        NULL,
        g_iconPath,
        IMAGE_ICON,
        cx, cy,
        LR_LOADFROMFILE
    );
    if (hIcon) return hIcon;

    return CreateFallbackZzzIcon();
}

BOOL ContainsCaseInsensitiveW(const wchar_t* haystack, const wchar_t* needle) {
    if (!haystack || !needle || !*needle) return FALSE;
    size_t needleLen = wcslen(needle);
    for (const wchar_t* p = haystack; *p; ++p) {
        size_t i = 0;
        while (i < needleLen && p[i] && towlower(p[i]) == towlower(needle[i])) {
            ++i;
        }
        if (i == needleLen) return TRUE;
    }
    return FALSE;
}

void GetProcessNameByPid(DWORD pid, char* outName, DWORD maxLen) {
    outName[0] = '\0';
    HANDLE hProcess = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (hProcess) {
        DWORD size = maxLen;
        if (QueryFullProcessImageNameA(hProcess, 0, outName, &size)) {
            char* fileName = strrchr(outName, '\\');
            if (fileName) {
                lstrcpyA(outName, fileName + 1);
            }
        }
        CloseHandle(hProcess);
    }
}

// ============================================================================
// Verify that Chrome's active SMTC media session is from youtube.com
// ============================================================================
struct ChromeYouTubeVerifyCtx {
    IUIAutomation* pAutomation;
    IUIAutomationCondition* pEditCond;
    IUIAutomationCondition* pTabCond;
    const wchar_t* smtcTitle;
    BOOL matched;
};

BOOL InspectChromeWindow(HWND hwnd, ChromeYouTubeVerifyCtx* ctx) {
    wchar_t winTitle[512] = { 0 };
    GetWindowTextW(hwnd, winTitle, 511);

    // Fast path: active tab title already confirms YouTube (handles notification badges/truncation)
    if (wcsstr(winTitle, L" - YouTube") != NULL) {
        return TRUE;
    }

    if (!ctx->pAutomation) return FALSE;

    IUIAutomationElement* pRoot = NULL;
    if (FAILED(ctx->pAutomation->ElementFromHandle(hwnd, &pRoot)) || !pRoot) {
        return FALSE;
    }

    BOOL found = FALSE;

    if (ctx->pEditCond) {
        IUIAutomationElementArray* pEdits = NULL;
        if (SUCCEEDED(pRoot->FindAll(TreeScope_Descendants, ctx->pEditCond, &pEdits)) && pEdits) {
            int count = 0;
            pEdits->get_Length(&count);
            for (int i = 0; i < count && !found; i++) {
                IUIAutomationElement* pEdit = NULL;
                if (SUCCEEDED(pEdits->GetElement(i, &pEdit)) && pEdit) {
                    IUIAutomationValuePattern* pValPat = NULL;
                    if (SUCCEEDED(pEdit->GetCurrentPatternAs(UIA_ValuePatternId, IID_IUIValuePattern, (void**)&pValPat)) && pValPat) {
                        BSTR bstrVal = NULL;
                        if (SUCCEEDED(pValPat->get_CurrentValue(&bstrVal)) && bstrVal) {
                            if (ContainsCaseInsensitiveW(bstrVal, L"youtube.com")) {
                                found = TRUE;
                            }
                            SysFreeString(bstrVal);
                        }
                        pValPat->Release();
                    }
                    pEdit->Release();
                }
            }
            pEdits->Release();
        }
    }

    if (!found && ctx->pTabCond) {
        IUIAutomationElementArray* pTabs = NULL;
        if (SUCCEEDED(pRoot->FindAll(TreeScope_Descendants, ctx->pTabCond, &pTabs)) && pTabs) {
            int count = 0;
            pTabs->get_Length(&count);
            for (int i = 0; i < count && !found; i++) {
                IUIAutomationElement* pTab = NULL;
                if (SUCCEEDED(pTabs->GetElement(i, &pTab)) && pTab) {
                    BSTR bstrName = NULL;
                    if (SUCCEEDED(pTab->get_CurrentName(&bstrName)) && bstrName) {
                        if (wcsstr(bstrName, L" - YouTube") != NULL &&
                            wcsstr(bstrName, L"Audio playing") != NULL) {
                            found = TRUE;
                        }
                        SysFreeString(bstrName);
                    }
                    pTab->Release();
                }
            }
            pTabs->Release();
        }
    }

    pRoot->Release();
    return found;
}

BOOL CALLBACK EnumChromeVerifyProc(HWND hwnd, LPARAM lParam) {
    ChromeYouTubeVerifyCtx* ctx = (ChromeYouTubeVerifyCtx*)lParam;
    if (!IsWindowVisible(hwnd)) return TRUE;

    char className[64] = { 0 };
    if (GetClassNameA(hwnd, className, sizeof(className)) == 0 ||
        lstrcmpA(className, "Chrome_WidgetWin_1") != 0) {
        return TRUE;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) return TRUE;

    char exeName[MAX_PATH] = { 0 };
    GetProcessNameByPid(pid, exeName, sizeof(exeName));
    if (lstrcmpiA(exeName, "chrome.exe") != 0) return TRUE;

    if (InspectChromeWindow(hwnd, ctx)) {
        ctx->matched = TRUE;
        return FALSE;
    }
    return TRUE;
}

BOOL VerifyChromeHasYouTubeVideo(
    IUIAutomation* pAutomation,
    IUIAutomationCondition* pEditCond,
    IUIAutomationCondition* pTabCond,
    const wchar_t* smtcTitle
) {
    ChromeYouTubeVerifyCtx ctx = { pAutomation, pEditCond, pTabCond, smtcTitle, FALSE };
    EnumWindows(EnumChromeVerifyProc, (LPARAM)&ctx);
    return ctx.matched;
}

// ============================================================================
// SMTC Async Wait Helper (Runs on MTA Background Thread)
// ============================================================================
template <typename T>
bool WaitForAsyncOp(IAsyncOperation<T>* pOp, T** ppResult) {
    if (!pOp || !ppResult) return false;
    *ppResult = NULL;

    IAsyncInfo* pInfo = NULL;
    if (FAILED(pOp->QueryInterface(IID_IAsyncInfo_Custom, (void**)&pInfo)) || !pInfo) {
        return false;
    }

    AsyncStatus status = AsyncStarted;
    for (int i = 0; i < 200; i++) {
        if (FAILED(pInfo->get_Status(&status))) break;
        if (status != AsyncStarted) break;
        Sleep(5);
    }
    pInfo->Release();

    if (status == AsyncCompleted) {
        return SUCCEEDED(pOp->GetResults(ppResult)) && (*ppResult != NULL);
    }
    return false;
}

// ============================================================================
// Background MTA Thread: Polls Windows SMTC for YouTube Playback in Chrome
// ============================================================================
DWORD WINAPI SmtcMonitorThread(LPVOID lpParam) {
    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    HMODULE hCombase = LoadLibraryA("combase.dll");
    if (!hCombase) {
        CoUninitialize();
        return 0;
    }

    typedef HRESULT(WINAPI* fnRoGetActivationFactory)(HSTRING, REFIID, void**);
    typedef HRESULT(WINAPI* fnWindowsCreateStringReference)(PCWSTR, UINT32, HSTRING_HEADER*, HSTRING*);
    typedef PCWSTR(WINAPI* fnWindowsGetStringRawBuffer)(HSTRING, UINT32*);
    typedef HRESULT(WINAPI* fnWindowsDeleteString)(HSTRING);

    fnRoGetActivationFactory pRoGetActivationFactory =
        (fnRoGetActivationFactory)GetProcAddress(hCombase, "RoGetActivationFactory");
    fnWindowsCreateStringReference pWindowsCreateStringReference =
        (fnWindowsCreateStringReference)GetProcAddress(hCombase, "WindowsCreateStringReference");
    fnWindowsGetStringRawBuffer pWindowsGetStringRawBuffer =
        (fnWindowsGetStringRawBuffer)GetProcAddress(hCombase, "WindowsGetStringRawBuffer");
    fnWindowsDeleteString pWindowsDeleteString =
        (fnWindowsDeleteString)GetProcAddress(hCombase, "WindowsDeleteString");

    if (!pRoGetActivationFactory || !pWindowsCreateStringReference ||
        !pWindowsGetStringRawBuffer || !pWindowsDeleteString) {
        FreeLibrary(hCombase);
        CoUninitialize();
        return 0;
    }

    IUIAutomation* pAutomation = NULL;
    IUIAutomationCondition* pEditCond = NULL;
    IUIAutomationCondition* pTabCond = NULL;
    CoCreateInstance(CLSID_CUIAuto, NULL, CLSCTX_INPROC_SERVER, IID_IUIAuto, (void**)&pAutomation);

    if (pAutomation) {
        VARIANT varEdit;
        VariantInit(&varEdit);
        varEdit.vt = VT_I4;
        varEdit.lVal = UIA_EditControlTypeId;
        pAutomation->CreatePropertyCondition(UIA_ControlTypePropertyId, varEdit, &pEditCond);
        VariantClear(&varEdit);

        VARIANT varTab;
        VariantInit(&varTab);
        varTab.vt = VT_I4;
        varTab.lVal = UIA_TabItemControlTypeId;
        pAutomation->CreatePropertyCondition(UIA_ControlTypePropertyId, varTab, &pTabCond);
        VariantClear(&varTab);
    }

    const wchar_t* className = L"Windows.Media.Control.GlobalSystemMediaTransportControlsSessionManager";
    HSTRING_HEADER hsHeader;
    HSTRING hsClass = NULL;
    pWindowsCreateStringReference(className, (UINT32)wcslen(className), &hsHeader, &hsClass);

    ISmtcSessionManagerStatics* pStatics = NULL;
    pRoGetActivationFactory(hsClass, IID_ISmtcManagerStatics, (void**)&pStatics);

    ISmtcSessionManager* pManager = NULL;

    ULONGLONG lastUiaCheckTick = 0;
    bool cachedYouTubeMatch = false;
    wchar_t lastSmtcTitle[512] = { 0 };

    HANDLE waitHandles[2] = { g_hStopEvent, g_hWakeEvent };

    while (WaitForSingleObject(g_hStopEvent, 0) != WAIT_OBJECT_0) {
        if (g_isUserPaused.load()) {
            g_smtcYouTubePlaying.store(false);
            lastSmtcTitle[0] = L'\0';
            lastUiaCheckTick = 0;
            cachedYouTubeMatch = false;

            DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);
            if (waitRes == WAIT_OBJECT_0) break;
            continue;
        }

        if (!pManager && pStatics) {
            IAsyncOperation<ISmtcSessionManager>* pMgrOp = NULL;
            if (SUCCEEDED(pStatics->RequestAsync(&pMgrOp)) && pMgrOp) {
                WaitForAsyncOp(pMgrOp, &pManager);
                pMgrOp->Release();
            }
        }

        bool isYouTubePlayingNow = false;
        bool sawChromePlaying = false;

        if (pManager) {
            IVectorView<ISmtcSession>* pSessions = NULL;
            if (SUCCEEDED(pManager->GetSessions(&pSessions)) && pSessions) {
                unsigned int count = 0;
                pSessions->get_Size(&count);

                for (unsigned int i = 0; i < count && !isYouTubePlayingNow; i++) {
                    ISmtcSession* pSession = NULL;
                    if (SUCCEEDED(pSessions->GetAt(i, &pSession)) && pSession) {
                        HSTRING hsAppId = NULL;
                        bool isChrome = false;
                        if (SUCCEEDED(pSession->get_SourceAppUserModelId(&hsAppId)) && hsAppId) {
                            PCWSTR rawAppId = pWindowsGetStringRawBuffer(hsAppId, NULL);
                            if (ContainsCaseInsensitiveW(rawAppId, L"chrome")) {
                                isChrome = true;
                            }
                            pWindowsDeleteString(hsAppId);
                        }

                        if (isChrome) {
                            ISmtcPlaybackInfo* pPlaybackInfo = NULL;
                            if (SUCCEEDED(pSession->GetPlaybackInfo(&pPlaybackInfo)) && pPlaybackInfo) {
                                int status = 0;
                                if (SUCCEEDED(pPlaybackInfo->get_PlaybackStatus(&status)) && status == 4) {
                                    sawChromePlaying = true;

                                    wchar_t smtcTitle[512] = { 0 };
                                    IAsyncOperation<ISmtcMediaProperties>* pPropsOp = NULL;
                                    if (SUCCEEDED(pSession->TryGetMediaPropertiesAsync(&pPropsOp)) && pPropsOp) {
                                        ISmtcMediaProperties* pProps = NULL;
                                        if (WaitForAsyncOp(pPropsOp, &pProps) && pProps) {
                                            HSTRING hsTitle = NULL;
                                            if (SUCCEEDED(pProps->get_Title(&hsTitle)) && hsTitle) {
                                                PCWSTR rawTitle = pWindowsGetStringRawBuffer(hsTitle, NULL);
                                                if (rawTitle) {
                                                    wcsncpy(smtcTitle, rawTitle, 511);
                                                    smtcTitle[511] = L'\0';
                                                }
                                                pWindowsDeleteString(hsTitle);
                                            }
                                            pProps->Release();
                                        }
                                        pPropsOp->Release();
                                    }

                                    ULONGLONG nowTick = GetTickCount64();
                                    bool titleChanged = (wcscmp(lastSmtcTitle, smtcTitle) != 0);
                                    if (titleChanged || (nowTick - lastUiaCheckTick) >= 5000) {
                                        cachedYouTubeMatch = VerifyChromeHasYouTubeVideo(
                                            pAutomation, pEditCond, pTabCond, smtcTitle
                                        ) ? true : false;
                                        wcsncpy(lastSmtcTitle, smtcTitle, 511);
                                        lastSmtcTitle[511] = L'\0';
                                        lastUiaCheckTick = nowTick;
                                    }

                                    if (cachedYouTubeMatch) {
                                        isYouTubePlayingNow = true;
                                    }
                                }
                                pPlaybackInfo->Release();
                            }
                        }
                        pSession->Release();
                    }
                }
                pSessions->Release();
            } else {
                pManager->Release();
                pManager = NULL;
            }
        }

        // Refresh stale SMTC manager when Chrome isn't actively playing so restarts/new sessions are picked up
        if (!sawChromePlaying) {
            lastSmtcTitle[0] = L'\0';
            lastUiaCheckTick = 0;
            cachedYouTubeMatch = false;
            if (pManager) {
                pManager->Release();
                pManager = NULL;
            }
        }

        g_smtcYouTubePlaying.store(isYouTubePlayingNow);

        DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 4000);
        if (waitRes == WAIT_OBJECT_0) break;
    }

    if (pManager) pManager->Release();
    if (pStatics) pStatics->Release();
    if (pEditCond) pEditCond->Release();
    if (pTabCond) pTabCond->Release();
    if (pAutomation) pAutomation->Release();
    FreeLibrary(hCombase);
    CoUninitialize();
    return 0;
}

DWORD GetSystemIdleTimeMs() {
    LASTINPUTINFO lii = { sizeof(LASTINPUTINFO) };
    if (GetLastInputInfo(&lii)) {
        return GetTickCount() - lii.dwTime;
    }
    return 0;
}

void ShowScreensaverOverlay() {
    GetCursorPos(&g_lastCursorPos);
    g_isOverlayVisible = TRUE;
    g_overlayShownTick = GetTickCount();

    int x = GetSystemMetrics(SM_XVIRTUALSCREEN);
    int y = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int w = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int h = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    SetWindowPos(g_hwndOverlay, HWND_TOPMOST, x, y, w, h, SWP_SHOWWINDOW);

    SetForegroundWindow(g_hwndOverlay);
    ShowCursor(FALSE);
}

void HideScreensaverOverlay() {
    if (!g_isOverlayVisible) return;
    g_isOverlayVisible = FALSE;
    g_isManualActivation = FALSE;
    ShowWindow(g_hwndOverlay, SW_HIDE);
    ShowCursor(TRUE);
}

void AddTrayIcon(HWND hwnd) {
    if (g_nid.hIcon) {
        DestroyIcon(g_nid.hIcon);
        g_nid.hIcon = NULL;
    }
    g_nid.cbSize = sizeof(NOTIFYICONDATAA);
    g_nid.hWnd = hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadAppTrayIcon();
    lstrcpyA(g_nid.szTip, "TraySaver");
    g_trayIconAdded = Shell_NotifyIconA(NIM_ADD, &g_nid);
}

// Window Procedure for the Modern Dark Custom Time Dialog
LRESULT CALLBACK CustomDlgProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_CREATE: {
        InitDarkMode(hwnd);

        g_hSegoeFont = CreateFontA(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, "Segoe UI");

        HWND hStatic = CreateWindowExA(0, "STATIC", "Inactivity timeout (minutes):",
            WS_CHILD | WS_VISIBLE, 20, 18, 220, 20, hwnd, NULL, NULL, NULL);
        SendMessageA(hStatic, WM_SETFONT, (WPARAM)g_hSegoeFont, TRUE);

        char defaultBuf[16];
        wsprintfA(defaultBuf, "%d", g_idleThresholdMs / 60000);

        g_hEditInput = CreateWindowExA(0, "EDIT", defaultBuf,
            WS_CHILD | WS_VISIBLE | ES_NUMBER | ES_AUTOHSCROLL | WS_BORDER, 20, 44, 210, 28, hwnd, (HMENU)2001, NULL, NULL);
        SendMessageA(g_hEditInput, WM_SETFONT, (WPARAM)g_hSegoeFont, TRUE);

        HWND hBtn = CreateWindowExA(0, "BUTTON", "OK",
            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 85, 82, 80, 28, hwnd, (HMENU)IDOK, NULL, NULL);
        SendMessageA(hBtn, WM_SETFONT, (WPARAM)g_hSegoeFont, TRUE);

        SetFocus(g_hEditInput);
        SendMessageA(g_hEditInput, EM_SETSEL, 0, -1);
        break;
    }

    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(220, 220, 225));
        return (INT_PTR)g_hDarkBgBrush;
    }

    case WM_CTLCOLOREDIT: {
        HDC hdc = (HDC)wParam;
        SetBkColor(hdc, RGB(45, 45, 52));
        SetTextColor(hdc, RGB(255, 255, 255));
        return (INT_PTR)g_hDarkEditBrush;
    }

    case WM_DRAWITEM: {
        LPDRAWITEMSTRUCT pdis = (LPDRAWITEMSTRUCT)lParam;
        if (pdis->CtlID == IDOK) {
            HDC hdc = pdis->hDC;
            BOOL isSelected = (pdis->itemState & ODS_SELECTED);

            HBRUSH hBtnBrush = CreateSolidBrush(isSelected ? RGB(0, 90, 158) : RGB(0, 120, 212));
            FillRect(hdc, &pdis->rcItem, hBtnBrush);
            DeleteObject(hBtnBrush);

            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, RGB(255, 255, 255));

            HFONT hOldFont = (HFONT)SelectObject(hdc, g_hSegoeFont);
            DrawTextA(hdc, "OK", -1, &pdis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(hdc, hOldFont);

            return TRUE;
        }
        break;
    }

    case WM_COMMAND:
        if (LOWORD(wParam) == IDOK) {
            char text[16] = { 0 };
            GetWindowTextA(g_hEditInput, text, 15);
            int mins = std::atoi(text);
            if (mins > 0 && mins <= 1440) {
                g_idleThresholdMs = mins * 60000;
                SaveConfig();
                DestroyWindow(hwnd);
            } else {
                MessageBoxA(hwnd, "Please enter a number between 1 and 1440 minutes.", "Invalid Input", MB_OK | MB_ICONWARNING);
            }
        }
        break;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        break;

    case WM_DESTROY:
        if (g_hSegoeFont) {
            DeleteObject(g_hSegoeFont);
            g_hSegoeFont = NULL;
        }
        g_hEditInput = NULL;
        g_hwndCustomDlg = NULL;
        break;

    default:
        return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
    return 0;
}

// Fullscreen Black Overlay Window Proc
LRESULT CALLBACK OverlayProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    switch (uMsg) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        if (GetTickCount() - g_overlayShownTick < 350) {
            break;
        }
        HideScreensaverOverlay();
        break;

    case WM_MOUSEMOVE: {
        if (GetTickCount() - g_overlayShownTick < 350) {
            GetCursorPos(&g_lastCursorPos);
            break;
        }
        POINT pt;
        GetCursorPos(&pt);
        if (std::abs(pt.x - g_lastCursorPos.x) > 5 || std::abs(pt.y - g_lastCursorPos.y) > 5) {
            HideScreensaverOverlay();
        }
        break;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        FillRect(hdc, &ps.rcPaint, (HBRUSH)GetStockObject(BLACK_BRUSH));
        EndPaint(hwnd, &ps);
        return 0;
    }
    default:
        return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
    return 0;
}

// Main Background Window Proc
LRESULT CALLBACK MainProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (g_wmTaskbarCreated != 0 && uMsg == g_wmTaskbarCreated) {
        AddTrayIcon(hwnd);
        return 0;
    }

    switch (uMsg) {
    case WM_TRAYICON:
        if (lParam == WM_LBUTTONUP) {
            PlayMeowSound();
        } else if (lParam == WM_RBUTTONUP) {
            HMENU hMenu = CreatePopupMenu();
            AppendMenuA(hMenu, MF_STRING, IDM_ACTIVATE_NOW, "Activate Now");
            AppendMenuA(hMenu, MF_SEPARATOR, 0, NULL);

            // Options submenu (duration presets + meow volume)
            HMENU hOptionsMenu = CreatePopupMenu();
            AppendMenuA(hOptionsMenu, MF_STRING | (g_idleThresholdMs == 60000 ? MF_CHECKED : 0), IDM_TIME_1M, "1 Minute");
            AppendMenuA(hOptionsMenu, MF_STRING | (g_idleThresholdMs == 300000 ? MF_CHECKED : 0), IDM_TIME_5M, "5 Minutes");
            AppendMenuA(hOptionsMenu, MF_STRING | (g_idleThresholdMs == 600000 ? MF_CHECKED : 0), IDM_TIME_10M, "10 Minutes");

            char customLabel[32];
            if (g_idleThresholdMs != 60000 && g_idleThresholdMs != 300000 && g_idleThresholdMs != 600000) {
                wsprintfA(customLabel, "Custom (%d min)...", g_idleThresholdMs / 60000);
                AppendMenuA(hOptionsMenu, MF_STRING | MF_CHECKED, IDM_TIME_CUSTOM, customLabel);
            } else {
                AppendMenuA(hOptionsMenu, MF_STRING, IDM_TIME_CUSTOM, "Custom...");
            }

            AppendMenuA(hOptionsMenu, MF_SEPARATOR, 0, NULL);

            HMENU hVolumeMenu = CreatePopupMenu();
            AppendMenuA(hVolumeMenu, MF_STRING | (g_meowVolume == 0 ? MF_CHECKED : 0), IDM_VOL_0, "Mute (0%)");
            AppendMenuA(hVolumeMenu, MF_STRING | (g_meowVolume == 25 ? MF_CHECKED : 0), IDM_VOL_25, "25%");
            AppendMenuA(hVolumeMenu, MF_STRING | (g_meowVolume == 50 ? MF_CHECKED : 0), IDM_VOL_50, "50%");
            AppendMenuA(hVolumeMenu, MF_STRING | (g_meowVolume == 75 ? MF_CHECKED : 0), IDM_VOL_75, "75%");
            AppendMenuA(hVolumeMenu, MF_STRING | (g_meowVolume == 100 ? MF_CHECKED : 0), IDM_VOL_100, "100%");

            char volSubLabel[48];
            if (g_meowVolume == 0 || g_meowVolume == 25 || g_meowVolume == 50 || g_meowVolume == 75 || g_meowVolume == 100) {
                lstrcpyA(volSubLabel, "Meow Volume");
            } else {
                wsprintfA(volSubLabel, "Meow Volume (%lu%%)", g_meowVolume);
            }
            AppendMenuA(hOptionsMenu, MF_POPUP, (UINT_PTR)hVolumeMenu, volSubLabel);

            AppendMenuA(hMenu, MF_POPUP, (UINT_PTR)hOptionsMenu, "Options");
            AppendMenuA(hMenu, MF_SEPARATOR, 0, NULL);

            char pauseLabel[64] = "Pause";
            UINT pauseFlags = MF_STRING;

            if (g_isUserPaused.load()) {
                pauseFlags |= MF_CHECKED;
            } else if (g_isVideoPaused) {
                lstrcpyA(pauseLabel, "Pause (Auto-paused: YouTube)");
                pauseFlags |= MF_CHECKED;
            }

            AppendMenuA(hMenu, pauseFlags, IDM_PAUSE, pauseLabel);
            AppendMenuA(hMenu, MF_SEPARATOR, 0, NULL);
            AppendMenuA(hMenu, MF_STRING, IDM_EXIT, "Exit");

            POINT pt;
            GetCursorPos(&pt);
            SetForegroundWindow(hwnd);
            TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(hMenu);
        }
        break;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDM_ACTIVATE_NOW:
            SetTimer(hwnd, ID_TIMER_MANUAL, 750, NULL);
            break;
        case IDM_TIME_1M:
            g_idleThresholdMs = 60000;
            SaveConfig();
            break;
        case IDM_TIME_5M:
            g_idleThresholdMs = 300000;
            SaveConfig();
            break;
        case IDM_TIME_10M:
            g_idleThresholdMs = 600000;
            SaveConfig();
            break;
        case IDM_TIME_CUSTOM:
            if (g_hwndCustomDlg && IsWindow(g_hwndCustomDlg)) {
                SetForegroundWindow(g_hwndCustomDlg);
                if (g_hEditInput) SetFocus(g_hEditInput);
            } else {
                g_hwndCustomDlg = CreateWindowExA(
                    WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
                    "TraySaverCustomDlg", "Set Timeout",
                    WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                    (GetSystemMetrics(SM_CXSCREEN) - 260) / 2,
                    (GetSystemMetrics(SM_CYSCREEN) - 150) / 2,
                    260, 150,
                    hwnd, NULL, GetModuleHandle(NULL), NULL
                );
            }
            break;
        case IDM_VOL_0:
            g_meowVolume = 0;
            SaveConfig();
            break;
        case IDM_VOL_25:
            g_meowVolume = 25;
            SaveConfig();
            break;
        case IDM_VOL_50:
            g_meowVolume = 50;
            SaveConfig();
            break;
        case IDM_VOL_75:
            g_meowVolume = 75;
            SaveConfig();
            break;
        case IDM_VOL_100:
            g_meowVolume = 100;
            SaveConfig();
            break;
        case IDM_PAUSE: {
            bool paused = !g_isUserPaused.load();
            g_isUserPaused.store(paused);
            if (g_hWakeEvent) SetEvent(g_hWakeEvent);
            break;
        }
        case IDM_EXIT:
            DestroyWindow(hwnd);
            break;
        }
        break;

    case WM_TIMER:
        if (wParam == ID_TIMER_MANUAL) {
            KillTimer(hwnd, ID_TIMER_MANUAL);
            if (!g_isOverlayVisible) {
                g_isManualActivation = TRUE;
                ShowScreensaverOverlay();
            }
        } else if (wParam == ID_TIMER) {
            CleanupFinishedMeowAliases();

            if (!g_trayIconAdded) {
                AddTrayIcon(hwnd);
            }

            if (g_isOverlayVisible && GetWindow(g_hwndOverlay, GW_HWNDPREV) != NULL) {
                SetWindowPos(g_hwndOverlay, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }

            g_isVideoPaused = g_smtcYouTubePlaying.load() ? TRUE : FALSE;

            if (g_isVideoPaused && g_isOverlayVisible && !g_isManualActivation) {
                HideScreensaverOverlay();
            }

            if (!g_isUserPaused.load() && !g_isVideoPaused) {
                if (GetSystemIdleTimeMs() >= g_idleThresholdMs && !g_isOverlayVisible) {
                    g_isManualActivation = FALSE;
                    ShowScreensaverOverlay();
                }
            }
        }
        break;

    case WM_DESTROY:
        SaveConfig();
        StopMeowSound();
        KillTimer(hwnd, ID_TIMER);
        KillTimer(hwnd, ID_TIMER_MANUAL);
        if (g_nid.hIcon) {
            DestroyIcon(g_nid.hIcon);
            g_nid.hIcon = NULL;
        }
        Shell_NotifyIconA(NIM_DELETE, &g_nid);
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProc(hwnd, uMsg, wParam, lParam);
    }
    return 0;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    EnableDpiAwareness();
    InitAssetPaths();

    HANDLE hMutex = CreateMutexA(NULL, TRUE, G_MUTEX_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hMutex) CloseHandle(hMutex);
        return 0;
    }

    LoadConfig();

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);

    g_wmTaskbarCreated = RegisterWindowMessageA("TaskbarCreated");

    g_hDarkBgBrush = CreateSolidBrush(RGB(28, 28, 32));
    g_hDarkEditBrush = CreateSolidBrush(RGB(45, 45, 52));

    WNDCLASSA wcDlg = { 0 };
    wcDlg.lpfnWndProc = CustomDlgProc;
    wcDlg.hInstance = hInstance;
    wcDlg.hbrBackground = g_hDarkBgBrush;
    wcDlg.lpszClassName = "TraySaverCustomDlg";
    RegisterClassA(&wcDlg);

    WNDCLASSA wcOvl = { 0 };
    wcOvl.lpfnWndProc = OverlayProc;
    wcOvl.hInstance = hInstance;
    wcOvl.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wcOvl.lpszClassName = "TraySaverOverlay";
    RegisterClassA(&wcOvl);

    g_hwndOverlay = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW, "TraySaverOverlay", "", WS_POPUP,
        GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
        GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN),
        NULL, NULL, hInstance, NULL
    );

    WNDCLASSA wcMain = { 0 };
    wcMain.lpfnWndProc = MainProc;
    wcMain.hInstance = hInstance;
    wcMain.hIcon = LoadIconA(hInstance, MAKEINTRESOURCEA(IDI_APP_ICON));
    wcMain.lpszClassName = "TraySaverMain";
    RegisterClassA(&wcMain);

    HWND hwndMain = CreateWindowExA(
        WS_EX_TOOLWINDOW, "TraySaverMain", "Screensaver App",
        WS_OVERLAPPED, 0, 0, 0, 0,
        NULL, NULL, hInstance, NULL
    );

    if (g_wmTaskbarCreated != 0) {
        ChangeWindowMessageFilterEx(hwndMain, g_wmTaskbarCreated, MSGFLT_ALLOW, NULL);
    }

    InitDarkMode(hwndMain);
    AddTrayIcon(hwndMain);

    g_hStopEvent = CreateEventA(NULL, TRUE, FALSE, NULL);
    g_hWakeEvent = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (g_hStopEvent && g_hWakeEvent) {
        g_hSmtcThread = CreateThread(NULL, 0, SmtcMonitorThread, NULL, 0, NULL);
    }

    SetTimer(hwndMain, ID_TIMER, 1000, NULL);

    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    if (g_hStopEvent) SetEvent(g_hStopEvent);
    if (g_hSmtcThread) {
        WaitForSingleObject(g_hSmtcThread, 2000);
        CloseHandle(g_hSmtcThread);
        g_hSmtcThread = NULL;
    }
    if (g_hStopEvent) {
        CloseHandle(g_hStopEvent);
        g_hStopEvent = NULL;
    }
    if (g_hWakeEvent) {
        CloseHandle(g_hWakeEvent);
        g_hWakeEvent = NULL;
    }

    CoUninitialize();

    if (g_hDarkBgBrush) DeleteObject(g_hDarkBgBrush);
    if (g_hDarkEditBrush) DeleteObject(g_hDarkEditBrush);

    if (hMutex) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
    }

    return 0;
}