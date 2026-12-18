#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>

typedef struct { HWND a, b; } Pair;

static BOOL CALLBACK find_pair(HWND hwnd, LPARAM data) {
    Pair *pair = (Pair *)data;
    wchar_t title[64];
    if (GetWindowTextW(hwnd, title, 64)) {
        if (!wcscmp(title, L"Cres M6 A")) pair->a = hwnd;
        if (!wcscmp(title, L"Cres M6 B")) pair->b = hwnd;
    }
    return TRUE;
}

bool test_windows(int32_t id) {
    Pair pair = {0};
    EnumThreadWindows(GetCurrentThreadId(), find_pair, (LPARAM)&pair);
    if (!pair.a || !pair.b) return false;
    HWND a = GetDlgItem(pair.a, id);
    HWND b = GetDlgItem(pair.b, id);
    if (!a || !b) return false;
    // Populate both queues before the first wait.
    SendMessageW(a, BM_CLICK, 0, 0);
    SendMessageW(b, BM_CLICK, 0, 0);
    SendMessageW(a, BM_CLICK, 0, 0);
    return PostMessageW(pair.a, WM_CLOSE, 0, 0) &&
           PostMessageW(b, BM_CLICK, 0, 0) &&
           PostMessageW(pair.b, WM_CLOSE, 0, 0);
}
