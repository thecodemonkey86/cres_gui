#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

bool test_keyboard(int32_t field, int32_t button) {
    HWND edit = GetFocus();
    HWND parent = GetParent(edit);
    HWND action = GetDlgItem(parent, button);
    if (!edit || GetDlgCtrlID(edit) != field || !action) return false;
    // WM_CLOSE bounds the wait even if keyboard activation fails.
    return PostMessageW(edit, WM_CHAR, L'A', 1) &&
        PostMessageW(edit, WM_KEYDOWN, VK_TAB, 1) &&
        PostMessageW(action, WM_KEYDOWN, VK_SPACE, 1) &&
        PostMessageW(action, WM_KEYUP, VK_SPACE, 0xC0000001) &&
        PostMessageW(parent, WM_CLOSE, 0, 0);
}

bool test_focus(int32_t id) {
    return GetDlgCtrlID(GetFocus()) == id;
}
