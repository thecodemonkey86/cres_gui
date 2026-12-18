#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <dlgs.h>
#include <stdbool.h>
#include <stdint.h>

static HWND owner;
static wchar_t path[MAX_PATH];
static char expected[4 * MAX_PATH];
static bool select_file, acted;
static int ticks;
static UINT_PTR timer;

bool test_choices(int32_t box, int32_t list, int32_t button) {
    owner = GetParent(GetFocus());
    HWND combo = GetDlgItem(owner, list);
    if (!owner || combo != GetFocus()) return false;
    SendMessageW(GetDlgItem(owner, box), BM_CLICK, 0, 0);
    SendMessageW(combo, WM_KEYDOWN, VK_DOWN, 1);
    SendMessageW(GetDlgItem(owner, button), BM_CLICK, 0, 0);
    return true;
}

static BOOL CALLBACK fill_name(HWND child, LPARAM data) {
    wchar_t name[64];
    GetClassNameW(child, name, 64);
    if (GetDlgCtrlID(child) == cmb13 && IsWindowVisible(child) && !lstrcmpiW(name, L"Edit")) {
        *(bool *)data = !!SetWindowTextW(child, path);
        return FALSE;
    }
    return TRUE;
}

// Run on the UI thread inside the common dialog's modal message loop.
static void CALLBACK drive_dialog(HWND hwnd, UINT msg, UINT_PTR id, DWORD time) {
    HWND dialog = GetLastActivePopup(owner);
    if (++ticks > 50) {
        KillTimer(NULL, id);
        if (select_file) DeleteFileW(path);
        ExitProcess(90);
    }
    if (acted || !IsWindowVisible(dialog) || GetWindow(dialog, GW_OWNER) != owner ||
        IsWindowEnabled(owner)) return;
    if (select_file) {
        bool filled = false;
        EnumChildWindows(dialog, fill_name, (LPARAM)&filled);
        if (!filled) return;
    }
    acted = true;
    PostMessageW(dialog, WM_COMMAND, select_file ? IDOK : IDCANCEL, 0);
}

bool test_start(bool choose) {
    select_file = choose;
    acted = false;
    ticks = 0;
    if (choose) {
        wchar_t dir[MAX_PATH], long_dir[MAX_PATH];
        DWORD length = GetTempPathW(MAX_PATH, dir);
        if (!length || length >= MAX_PATH) return false;
        length = GetLongPathNameW(dir, long_dir, MAX_PATH);
        if (!length || length >= MAX_PATH ||
            !GetTempFileNameW(long_dir, L"\x00dc\x65e5", 0, path)) return false;
        if (!WideCharToMultiByte(CP_UTF8, 0, path, -1, expected, sizeof(expected), NULL, NULL))
        {
            DeleteFileW(path);
            return false;
        }
    }
    timer = SetTimer(NULL, 0, 200, drive_dialog);
    if (!timer && choose) DeleteFileW(path);
    return timer != 0;
}

bool test_finish(void) {
    KillTimer(NULL, timer);
    if (select_file && !DeleteFileW(path)) return false;
    return acted && IsWindowEnabled(owner);
}

const char *test_expected(void) {
    return expected;
}
