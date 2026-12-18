#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>

static BOOL CALLBACK find_window(HWND hwnd, LPARAM data) {
    wchar_t title[64];
    if (GetWindowTextW(hwnd, title, 64) && wcscmp(title, L"Cres Event Test") == 0) {
        *(HWND *)data = hwnd;
        return FALSE;
    }
    return TRUE;
}

bool test_queue_events(int32_t first, int32_t label, int32_t second) {
    HWND hwnd = NULL;
    EnumThreadWindows(GetCurrentThreadId(), find_window, (LPARAM)&hwnd);
    if (!hwnd) return false;
    HWND a = GetDlgItem(hwnd, first);
    HWND text = GetDlgItem(hwnd, label);
    HWND b = GetDlgItem(hwnd, second);
    if (!a || !text || !b) return false;

    // Queue both clicks before Cres starts draining the FIFO.
    SendMessageW(a, BM_CLICK, 0, 0);
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(label, STN_CLICKED), (LPARAM)text);
    SendMessageW(b, BM_CLICK, 0, 0);
    return PostMessageW(hwnd, WM_CLOSE, 0, 0) != 0;
}
