#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>

// Only interact with the test window on this thread.
static BOOL CALLBACK find_test(HWND hwnd, LPARAM data) {
    wchar_t title[64];
    if (GetWindowTextW(hwnd, title, 64) && wcscmp(title, L"Cres GUI Test") == 0) {
        *(HWND *)data = hwnd;
        return FALSE;
    }
    return TRUE;
}

static HWND test_window(void) {
    HWND hwnd = NULL;
    EnumThreadWindows(GetCurrentThreadId(), find_test, (LPARAM)&hwnd);
    return hwnd;
}

bool test_post_events(int32_t id) {
    HWND hwnd = test_window();
    if (!hwnd) return false;
    HWND button = GetDlgItem(hwnd, id);
    return button && PostMessageW(button, BM_CLICK, 0, 0)
        && PostMessageW(button, BM_CLICK, 0, 0)
        && PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

bool test_label(int32_t id) {
    wchar_t text[64];
    HWND hwnd = test_window();
    return hwnd && GetDlgItemTextW(hwnd, id, text, 64)
        && wcscmp(text, L"Gr\u00fc\u00dfe") == 0;
}
