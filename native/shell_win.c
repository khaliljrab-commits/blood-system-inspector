// Minimal Windows shell FFI shim for Blood System Inspector.
// Tray icon/context menu, balloon notifications, clipboard text, folder
// opening, single-instance guard, append-only logging, work-area sizing,
// runtime window icon, and per-user startup registration.

#include <windows.h>
#include <shellapi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "shell_win.h"

#define INSPECTOR_TRAY_CLASS L"InspectorTrayWindowClass"
#define INSPECTOR_TRAY_ID 1u
#define INSPECTOR_WINDOW_TITLE L"Blood System Inspector"
#define INSPECTOR_TRAY_CALLBACK (WM_APP + 1u)
#define INSPECTOR_STARTUP_VALUE L"BloodSystemInspector"
#define INSPECTOR_RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define INSPECTOR_MINI_W 468
#define INSPECTOR_MINI_H 360

static HWND g_tray_hwnd = NULL;
static int g_tray_icon_added = 0;
static int g_tray_wanted = 0;
static LONG g_tray_exit_requested = 0;
static LONG g_tray_snooze_minutes = 0;
static LONG g_tray_mini_requested = 0;
static int g_mini_mode = 0;
static int g_mini_saved_valid = 0;
static WINDOWPLACEMENT g_mini_saved_place;
static UINT g_taskbar_created_msg = 0;
static HICON g_icon_big = NULL;
static HICON g_icon_small = NULL;
static SRWLOCK g_shell_lock = SRWLOCK_INIT;

static WCHAR *utf8_to_wide(const char *text) {
    if (!text) text = "";
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    if (n <= 0) return NULL;
    WCHAR *out = (WCHAR *)malloc((size_t)n * sizeof(WCHAR));
    if (!out) return NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, text, -1, out, n) <= 0) {
        free(out);
        return NULL;
    }
    return out;
}

/* ---------- runtime droplet icon ---------- */

static int droplet_inside(float x, float y) {
    float dx = x - 0.5f;
    float dy = y - 0.62f;
    if (dx * dx + dy * dy <= 0.30f * 0.30f) return 1;
    const float tip_y = 0.06f;
    const float base_y = 0.4593f;
    const float half_w = 0.2533f;
    if (y >= tip_y && y <= base_y) {
        float t = (y - tip_y) / (base_y - tip_y);
        float w = t * half_w;
        if (dx >= -w && dx <= w) return 1;
    }
    return 0;
}

static HICON make_droplet_icon(int size, COLORREF color) {
    if (size < 8 || size > 64) return NULL;
    BITMAPV5HEADER bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = size;
    bi.bV5Height = -size;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000u;
    bi.bV5GreenMask = 0x0000FF00u;
    bi.bV5BlueMask = 0x000000FFu;
    bi.bV5AlphaMask = 0xFF000000u;

    void *bits = NULL;
    HDC dc = GetDC(NULL);
    HBITMAP color_bmp = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
    ReleaseDC(NULL, dc);
    if (!color_bmp || !bits) {
        if (color_bmp) DeleteObject(color_bmp);
        return NULL;
    }

    uint32_t *px = (uint32_t *)bits;
    unsigned int r = GetRValue(color);
    unsigned int g = GetGValue(color);
    unsigned int b = GetBValue(color);
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int hits = 0;
            for (int sy = 0; sy < 3; sy++) {
                for (int sx = 0; sx < 3; sx++) {
                    float fx = ((float)x + ((float)sx + 0.5f) / 3.0f) / (float)size;
                    float fy = ((float)y + ((float)sy + 0.5f) / 3.0f) / (float)size;
                    if (droplet_inside(fx, fy)) hits++;
                }
            }
            unsigned int a = (unsigned int)((hits * 255 + 4) / 9);
            if (a > 255u) a = 255u;
            px[y * size + x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }

    BYTE mask_bits[512];
    ZeroMemory(mask_bits, sizeof(mask_bits));
    HBITMAP mask_bmp = CreateBitmap(size, size, 1, 1, mask_bits);
    ICONINFO ii;
    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE;
    ii.hbmMask = mask_bmp;
    ii.hbmColor = color_bmp;
    HICON icon = CreateIconIndirect(&ii);
    if (mask_bmp) DeleteObject(mask_bmp);
    DeleteObject(color_bmp);
    return icon;
}

static void ensure_icons_locked(void) {
    if (!g_icon_big) g_icon_big = make_droplet_icon(32, RGB(0xDC, 0x1F, 0x3A));
    if (!g_icon_small) g_icon_small = make_droplet_icon(16, RGB(0xDC, 0x1F, 0x3A));
}

/* ---------- main window visibility ---------- */

static void show_main_window(void) {
    HWND window = FindWindowW(NULL, INSPECTOR_WINDOW_TITLE);
    if (!window) return;
    if (!IsWindowVisible(window)) ShowWindow(window, SW_SHOW);
    if (IsIconic(window)) ShowWindow(window, SW_RESTORE);
    SetForegroundWindow(window);
}

static void hide_main_window(void) {
    HWND window = FindWindowW(NULL, INSPECTOR_WINDOW_TITLE);
    if (window) ShowWindow(window, SW_HIDE);
}

/* ---------- high contrast, mini monitor mode, always-on-top ---------- */

static UINT window_dpi(HWND window) {
    UINT dpi = 96;
    HMODULE user = GetModuleHandleW(L"user32.dll");
    if (!user) return dpi;
    typedef UINT (WINAPI *GetDpiForWindowFn)(HWND);
    GetDpiForWindowFn for_window = (GetDpiForWindowFn)(void *)GetProcAddress(user, "GetDpiForWindow");
    if (for_window && window) {
        UINT d = for_window(window);
        if (d >= 72) return d;
    }
    typedef UINT (WINAPI *GetDpiForSystemFn)(void);
    GetDpiForSystemFn for_system = (GetDpiForSystemFn)(void *)GetProcAddress(user, "GetDpiForSystem");
    if (for_system) {
        UINT d = for_system();
        if (d >= 72) return d;
    }
    return dpi;
}

int inspector_high_contrast_active(void) {
    HIGHCONTRASTW hc;
    ZeroMemory(&hc, sizeof(hc));
    hc.cbSize = sizeof(hc);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0)) {
        return (hc.dwFlags & HCF_HIGHCONTRASTON) != 0 ? 1 : 0;
    }
    return 0;
}

/* Switches the main window between the full view and a compact always-on-top
   mini monitor. The previous placement is remembered so disabling restores
   the exact size, position, and maximized state. Sizes are logical points
   converted with the window's current DPI and clamped to the monitor work area. */
int inspector_set_mini_mode(int enable) {
    HWND window = FindWindowW(NULL, INSPECTOR_WINDOW_TITLE);
    if (!window) return 0;
    if (enable) {
        if (!g_mini_mode) {
            ZeroMemory(&g_mini_saved_place, sizeof(g_mini_saved_place));
            g_mini_saved_place.length = sizeof(g_mini_saved_place);
            g_mini_saved_valid = GetWindowPlacement(window, &g_mini_saved_place) ? 1 : 0;
            g_mini_mode = 1;
        }
        if (!IsWindowVisible(window)) ShowWindow(window, SW_SHOW);
        if (IsIconic(window)) ShowWindow(window, SW_RESTORE);

        UINT dpi = window_dpi(window);
        int cw = (int)(((long long)INSPECTOR_MINI_W * (long long)dpi) / 96);
        int ch = (int)(((long long)INSPECTOR_MINI_H * (long long)dpi) / 96);
        int margin = (int)(((long long)12 * (long long)dpi) / 96);

        MONITORINFO mi;
        ZeroMemory(&mi, sizeof(mi));
        mi.cbSize = sizeof(mi);
        RECT work;
        HMONITOR mon = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
        if (mon && GetMonitorInfoW(mon, &mi)) {
            work = mi.rcWork;
        } else {
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        }

        DWORD style = (DWORD)GetWindowLongPtrW(window, GWL_STYLE);
        DWORD exstyle = (DWORD)GetWindowLongPtrW(window, GWL_EXSTYLE);
        RECT frame;
        frame.left = 0;
        frame.top = 0;
        frame.right = cw;
        frame.bottom = ch;
        BOOL adjusted = FALSE;
        HMODULE user = GetModuleHandleW(L"user32.dll");
        if (user) {
            typedef BOOL (WINAPI *AdjustForDpiFn)(LPRECT, DWORD, BOOL, DWORD, UINT);
            AdjustForDpiFn adj = (AdjustForDpiFn)(void *)GetProcAddress(user, "AdjustWindowRectExForDpi");
            if (adj) adjusted = adj(&frame, style, FALSE, exstyle, dpi);
        }
        if (!adjusted) AdjustWindowRectEx(&frame, style, FALSE, exstyle);
        int outer_w = frame.right - frame.left;
        int outer_h = frame.bottom - frame.top;
        int work_w = work.right - work.left;
        int work_h = work.bottom - work.top;
        if (outer_w > work_w) outer_w = work_w;
        if (outer_h > work_h) outer_h = work_h;
        int x = work.right - outer_w - margin;
        int y = work.bottom - outer_h - margin;
        if (x < work.left) x = work.left;
        if (y < work.top) y = work.top;
        SetWindowPos(window, HWND_TOPMOST, x, y, outer_w, outer_h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        SetForegroundWindow(window);
        return 1;
    }
    g_mini_mode = 0;
    SetWindowPos(window, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (g_mini_saved_valid) {
        SetWindowPlacement(window, &g_mini_saved_place);
        g_mini_saved_valid = 0;
    }
    return 1;
}

int inspector_mini_mode_active(void) {
    return g_mini_mode ? 1 : 0;
}

/* ---------- tray icon, menu, and balloons ---------- */

static void show_tray_menu(HWND hwnd) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, 1u, L"Open Blood System Inspector");
    AppendMenuW(menu, MF_STRING, 6u, L"Mini monitor (always on top)");
    AppendMenuW(menu, MF_STRING, 3u, L"Hide to tray");
    AppendMenuW(menu, MF_SEPARATOR, 0u, NULL);
    AppendMenuW(menu, MF_STRING, 4u, L"Snooze alerts 15 min");
    AppendMenuW(menu, MF_STRING, 5u, L"Snooze alerts 1 hour");
    AppendMenuW(menu, MF_SEPARATOR, 0u, NULL);
    AppendMenuW(menu, MF_STRING, 2u, L"Exit");
    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);
    int cmd = (int)TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, NULL);
    DestroyMenu(menu);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    if (cmd == 6) {
        InterlockedExchange(&g_tray_mini_requested, 1);
    } else if (cmd == 1) {
        show_main_window();
    } else if (cmd == 2) {
        InterlockedExchange(&g_tray_exit_requested, 1);
    } else if (cmd == 3) {
        hide_main_window();
    } else if (cmd == 4) {
        InterlockedExchange(&g_tray_snooze_minutes, 15);
    } else if (cmd == 5) {
        InterlockedExchange(&g_tray_snooze_minutes, 60);
    }
}

static LRESULT CALLBACK tray_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_taskbar_created_msg != 0 && msg == g_taskbar_created_msg) {
        g_tray_icon_added = 0; /* Explorer restarted; re-add on next opportunity */
        return 0;
    }
    if (msg == INSPECTOR_TRAY_CALLBACK) {
        UINT ev = (UINT)LOWORD(lp);
        if (ev == WM_LBUTTONDBLCLK) {
            show_main_window();
        } else if (ev == WM_RBUTTONUP || ev == WM_CONTEXTMENU) {
            show_tray_menu(hwnd);
        }
        return 0;
    }
    if (msg == WM_COMMAND) {
        int id = (int)LOWORD(wp);
        if (id == 6) {
            InterlockedExchange(&g_tray_mini_requested, 1);
        } else if (id == 1) {
            show_main_window();
        } else if (id == 2) {
            InterlockedExchange(&g_tray_exit_requested, 1);
        } else if (id == 3) {
            hide_main_window();
        } else if (id == 4) {
            InterlockedExchange(&g_tray_snooze_minutes, 15);
        } else if (id == 5) {
            InterlockedExchange(&g_tray_snooze_minutes, 60);
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static int ensure_tray_window_locked(void) {
    if (g_tray_hwnd) return 1;
    ensure_icons_locked();
    if (g_taskbar_created_msg == 0) g_taskbar_created_msg = RegisterWindowMessageW(L"TaskbarCreated");
    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = tray_wndproc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = INSPECTOR_TRAY_CLASS;
    RegisterClassW(&wc);
    g_tray_hwnd = CreateWindowExW(0, INSPECTOR_TRAY_CLASS, L"Blood System Inspector Tray", WS_OVERLAPPED,
                                  0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
    return g_tray_hwnd != NULL;
}

static int add_tray_icon_locked(void) {
    if (g_tray_icon_added) return 1;
    if (!ensure_tray_window_locked()) return 0;
    NOTIFYICONDATAW nid;
    ZeroMemory(&nid, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_tray_hwnd;
    nid.uID = INSPECTOR_TRAY_ID;
    nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    nid.uCallbackMessage = INSPECTOR_TRAY_CALLBACK;
    nid.hIcon = g_icon_small ? g_icon_small : LoadIconW(NULL, IDI_APPLICATION);
    wcsncpy_s(nid.szTip, sizeof(nid.szTip) / sizeof(WCHAR), L"Blood System Inspector - monitoring", _TRUNCATE);
    if (!Shell_NotifyIconW(NIM_ADD, &nid)) return 0;
    g_tray_icon_added = 1;
    return 1;
}

int inspector_tray_init(void) {
    AcquireSRWLockExclusive(&g_shell_lock);
    g_tray_wanted = 1;
    int ok = add_tray_icon_locked();
    ReleaseSRWLockExclusive(&g_shell_lock);
    return ok;
}

int inspector_tray_tip(const char *text_utf8) {
    if (!text_utf8) return 0;
    AcquireSRWLockExclusive(&g_shell_lock);
    int ok = 0;
    if (g_tray_icon_added) {
        WCHAR *wide = utf8_to_wide(text_utf8);
        if (wide) {
            NOTIFYICONDATAW nid;
            ZeroMemory(&nid, sizeof(nid));
            nid.cbSize = sizeof(nid);
            nid.hWnd = g_tray_hwnd;
            nid.uID = INSPECTOR_TRAY_ID;
            nid.uFlags = NIF_TIP;
            wcsncpy_s(nid.szTip, sizeof(nid.szTip) / sizeof(WCHAR), wide, _TRUNCATE);
            ok = Shell_NotifyIconW(NIM_MODIFY, &nid) ? 1 : 0;
            free(wide);
        }
    }
    ReleaseSRWLockExclusive(&g_shell_lock);
    return ok;
}

int inspector_tray_exit_requested(void) {
    return InterlockedExchange(&g_tray_exit_requested, 0) != 0 ? 1 : 0;
}

int inspector_tray_snooze_minutes(void) {
    return (int)InterlockedExchange(&g_tray_snooze_minutes, 0);
}

int inspector_tray_mini_requested(void) {
    return InterlockedExchange(&g_tray_mini_requested, 0) != 0 ? 1 : 0;
}

int inspector_notify(const char *title_utf8, const char *body_utf8, int severity) {
    AcquireSRWLockExclusive(&g_shell_lock);
    int ok = 0;
    if (add_tray_icon_locked()) {
        WCHAR *title = utf8_to_wide(title_utf8);
        WCHAR *body = utf8_to_wide(body_utf8);
        if (title && body) {
            NOTIFYICONDATAW nid;
            ZeroMemory(&nid, sizeof(nid));
            nid.cbSize = sizeof(nid);
            nid.hWnd = g_tray_hwnd;
            nid.uID = INSPECTOR_TRAY_ID;
            nid.uFlags = NIF_INFO;
            nid.dwInfoFlags = severity >= 2 ? NIIF_ERROR : (severity == 1 ? NIIF_WARNING : NIIF_INFO);
            nid.uTimeout = 10000;
            wcsncpy_s(nid.szInfoTitle, sizeof(nid.szInfoTitle) / sizeof(WCHAR), title, _TRUNCATE);
            wcsncpy_s(nid.szInfo, sizeof(nid.szInfo) / sizeof(WCHAR), body, _TRUNCATE);
            ok = Shell_NotifyIconW(NIM_MODIFY, &nid) ? 1 : 0;
        }
        free(title);
        free(body);
    }
    ReleaseSRWLockExclusive(&g_shell_lock);
    return ok;
}

void inspector_notify_shutdown(void) {
    AcquireSRWLockExclusive(&g_shell_lock);
    if (g_tray_hwnd) {
        if (g_tray_icon_added) {
            NOTIFYICONDATAW nid;
            ZeroMemory(&nid, sizeof(nid));
            nid.cbSize = sizeof(nid);
            nid.hWnd = g_tray_hwnd;
            nid.uID = INSPECTOR_TRAY_ID;
            Shell_NotifyIconW(NIM_DELETE, &nid);
            g_tray_icon_added = 0;
        }
        DestroyWindow(g_tray_hwnd);
        g_tray_hwnd = NULL;
        g_tray_wanted = 0;
    }
    if (g_icon_big) {
        DestroyIcon(g_icon_big);
        g_icon_big = NULL;
    }
    if (g_icon_small) {
        DestroyIcon(g_icon_small);
        g_icon_small = NULL;
    }
    ReleaseSRWLockExclusive(&g_shell_lock);
}

void inspector_hide_window(void) {
    hide_main_window();
}

void inspector_apply_icon(void) {
    AcquireSRWLockExclusive(&g_shell_lock);
    ensure_icons_locked();
    HWND window = FindWindowW(NULL, INSPECTOR_WINDOW_TITLE);
    if (window) {
        if (g_icon_big) SendMessageW(window, WM_SETICON, ICON_BIG, (LPARAM)g_icon_big);
        if (g_icon_small) SendMessageW(window, WM_SETICON, ICON_SMALL, (LPARAM)g_icon_small);
    }
    if (g_tray_icon_added && g_icon_small) {
        NOTIFYICONDATAW nid;
        ZeroMemory(&nid, sizeof(nid));
        nid.cbSize = sizeof(nid);
        nid.hWnd = g_tray_hwnd;
        nid.uID = INSPECTOR_TRAY_ID;
        nid.uFlags = NIF_ICON;
        nid.hIcon = g_icon_small;
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
    ReleaseSRWLockExclusive(&g_shell_lock);
}

/* ---------- single instance ---------- */

int inspector_single_instance(void) {
    static HANDLE g_instance_mutex = NULL;
    if (g_instance_mutex) return 1;
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\BloodSystemInspector.SingleInstance");
    if (!mutex) return 1; /* fail open: never block startup over a mutex error */
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        show_main_window();
        return 0;
    }
    g_instance_mutex = mutex;
    return 1;
}

/* ---------- append-only text writes ---------- */

int inspector_append_text(const char *path_utf8, const char *text_utf8) {
    if (!path_utf8 || !text_utf8) return 0;
    WCHAR *wide = utf8_to_wide(path_utf8);
    if (!wide) return 0;
    size_t len = strlen(text_utf8);
    HANDLE h = CreateFileW(wide, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(wide);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD written = 0;
    DWORD total = (DWORD)len;
    int ok = (WriteFile(h, text_utf8, total, &written, NULL) && written == total) ? 1 : 0;
    CloseHandle(h);
    return ok;
}

/* ---------- work area ---------- */

static void ensure_dpi_aware(void) {
    HMODULE user = GetModuleHandleW(L"user32.dll");
    if (!user) return;
    typedef BOOL (WINAPI *SetDpiCtxFn)(HANDLE);
    SetDpiCtxFn fn = (SetDpiCtxFn)(void *)GetProcAddress(user, "SetProcessDpiAwarenessContext");
    if (fn) fn((HANDLE)(INT_PTR)-4); /* PER_MONITOR_AWARE_V2 */
}

int inspector_work_area(uint32_t *out_w, uint32_t *out_h) {
    if (!out_w || !out_h) return 0;
    ensure_dpi_aware();
    RECT wa;
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0)) return 0;
    int px_w = (int)(wa.right - wa.left);
    int px_h = (int)(wa.bottom - wa.top);
    if (px_w <= 0 || px_h <= 0) return 0;

    UINT dpi = 96;
    HMODULE user = GetModuleHandleW(L"user32.dll");
    if (user) {
        typedef UINT (WINAPI *GetDpiForSystemFn)(void);
        GetDpiForSystemFn fn = (GetDpiForSystemFn)(void *)GetProcAddress(user, "GetDpiForSystem");
        if (fn) {
            UINT d = fn();
            if (d >= 72) dpi = d;
        }
    }
    *out_w = (uint32_t)((long long)px_w * 96 / (long long)dpi);
    *out_h = (uint32_t)((long long)px_h * 96 / (long long)dpi);
    return 1;
}

/* ---------- startup registration ---------- */

int inspector_startup_enabled(void) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, INSPECTOR_RUN_KEY, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) return 0;
    WCHAR buf[1024];
    DWORD size = (DWORD)(sizeof(buf) - sizeof(WCHAR));
    DWORD type = 0;
    LONG rc = RegQueryValueExW(key, INSPECTOR_STARTUP_VALUE, NULL, &type, (BYTE *)buf, &size);
    RegCloseKey(key);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return 0;
    size_t chars = size / sizeof(WCHAR);
    if (chars >= 1024) chars = 1023;
    buf[chars] = 0;
    return buf[0] != 0 ? 1 : 0;
}

int inspector_set_startup(int enable) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, INSPECTOR_RUN_KEY, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return 0;
    int ok = 0;
    if (enable) {
        WCHAR exe[MAX_PATH * 2];
        DWORD len = GetModuleFileNameW(NULL, exe, (DWORD)(sizeof(exe) / sizeof(WCHAR)));
        if (len > 0 && len < sizeof(exe) / sizeof(WCHAR)) {
            WCHAR cmd[MAX_PATH * 2 + 32];
            wcscpy_s(cmd, sizeof(cmd) / sizeof(WCHAR), L"\"");
            wcscat_s(cmd, sizeof(cmd) / sizeof(WCHAR), exe);
            wcscat_s(cmd, sizeof(cmd) / sizeof(WCHAR), L"\" --minimized");
            LONG rc = RegSetValueExW(key, INSPECTOR_STARTUP_VALUE, 0, REG_SZ, (const BYTE *)cmd,
                                     (DWORD)((wcslen(cmd) + 1) * sizeof(WCHAR)));
            ok = (rc == ERROR_SUCCESS);
        }
    } else {
        LONG rc = RegDeleteValueW(key, INSPECTOR_STARTUP_VALUE);
        ok = (rc == ERROR_SUCCESS || rc == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(key);
    return ok;
}

int inspector_started_minimized(void) {
    const WCHAR *cmd = GetCommandLineW();
    return (cmd && wcsstr(cmd, L"--minimized")) ? 1 : 0;
}

/* ---------- clipboard, folders, local stamp ---------- */

int inspector_clipboard_set(const char *text_utf8) {
    WCHAR *wide = utf8_to_wide(text_utf8);
    if (!wide) return 0;
    size_t bytes = (wcslen(wide) + 1) * sizeof(WCHAR);
    int ok = 0;
    if (OpenClipboard(NULL)) {
        EmptyClipboard();
        HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (h) {
            void *dst = GlobalLock(h);
            if (dst) {
                memcpy(dst, wide, bytes);
                GlobalUnlock(h);
                if (SetClipboardData(CF_UNICODETEXT, h)) {
                    ok = 1;
                    h = NULL;
                }
            }
            if (h) GlobalFree(h);
        }
        CloseClipboard();
    }
    free(wide);
    return ok;
}

int inspector_open_folder(const char *path_utf8) {
    WCHAR *wide = utf8_to_wide(path_utf8);
    if (!wide) return 0;
    HINSTANCE r = ShellExecuteW(NULL, L"open", wide, NULL, NULL, SW_SHOWNORMAL);
    free(wide);
    return ((INT_PTR)r > 32) ? 1 : 0;
}

int inspector_local_stamp(char *out_utf8, uint32_t cap) {
    if (!out_utf8 || cap == 0) return 0;
    SYSTEMTIME st;
    GetLocalTime(&st);
    int n = snprintf(out_utf8, cap, "%04u%02u%02u-%02u%02u%02u",
                     (unsigned)st.wYear, (unsigned)st.wMonth, (unsigned)st.wDay,
                     (unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond);
    if (n <= 0 || (uint32_t)n >= cap) {
        out_utf8[0] = '\0';
        return 0;
    }
    return 1;
}


