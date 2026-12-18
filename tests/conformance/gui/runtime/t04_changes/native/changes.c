#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

static HWND edit, action;

bool test_begin(int32_t field, int32_t button) {
    edit = GetFocus();
    HWND parent = GetParent(edit);
    action = GetDlgItem(parent, button);
    // SendMessage queues events synchronously. A missing event reaches WM_CLOSE.
    return edit && GetDlgCtrlID(edit) == field && action &&
        PostMessageW(parent, WM_CLOSE, 0, 0);
}

bool test_state(int32_t focus, bool enabled) {
    return GetDlgCtrlID(GetFocus()) == focus && !!IsWindowEnabled(action) == enabled;
}

void test_type(bool erase) {
    SendMessageW(edit, WM_CHAR, erase ? VK_BACK : L'A', 1);
}

void test_click(void) {
    SendMessageW(action, BM_CLICK, 0, 0);
}
