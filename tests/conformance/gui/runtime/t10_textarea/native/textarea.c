#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

static HWND form, area;
static BYTE keys[256];

static int height(RECT rect) {
    return rect.bottom - rect.top;
}

static bool sizes(int dpi) {
    RECT outer, client;
    GetWindowRect(form, &outer);
    GetClientRect(form, &client);
    int border = height(outer) - client.bottom;
    SendMessageW(form, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), (LPARAM)&outer);
    MINMAXINFO info = {0};
    SendMessageW(form, WM_GETMINMAXINFO, 0, (LPARAM)&info);
    // The real non-client frame does not change during simulated DPI changes.
    RECT frame = {0};
    AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
    int width = info.ptMinTrackSize.x - (frame.right - frame.left)
        + outer.right - outer.left - client.right;
    int minimum = info.ptMinTrackSize.y - height(frame) + border;
    int fixed = 0, flexible = 0;
    for (int extra = 0; extra <= 103; extra += 103) {
        if (!SetWindowPos(form, NULL, 0, 0, width, minimum + extra,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING)) return false;
        GetClientRect(form, &client);
        if (client.bottom != minimum - border + extra) return false;
        RECT r[6];
        for (int id = 1; id <= 5; ++id) {
            HWND child = GetDlgItem(form, id);
            if (!IsWindowVisible(child) || !GetWindowRect(child, &r[id])) return false;
            MapWindowPoints(NULL, form, (POINT *)&r[id], 2);
            if (r[id].top < 0 || r[id].bottom > client.bottom || height(r[id]) <= 0 ||
                r[id].left < 0 || r[id].right > client.right || r[id].left >= r[id].right)
                return false;
        }
        if (!extra) {
            fixed = height(r[1]);
            flexible = height(r[2]);
            HDC dc = GetDC(area);
            HGDIOBJ old = SelectObject(dc, (HFONT)SendMessageW(area, WM_GETFONT, 0, 0));
            TEXTMETRICW tm = {0};
            GetTextMetricsW(dc, &tm);
            SelectObject(dc, old);
            ReleaseDC(area, dc);
            RECT text;
            SendMessageW(area, EM_GETRECT, 0, (LPARAM)&text);
            if (!tm.tmHeight || height(text) < 4 * tm.tmHeight) return false;
        }
        if (height(r[2]) != flexible + extra || height(r[1]) != fixed ||
            height(r[3]) != fixed || height(r[4]) != fixed || height(r[5]) != fixed ||
            r[1].bottom >= r[2].top || r[2].bottom >= r[3].top ||
            r[3].top != r[4].top || r[3].right >= r[4].left ||
            r[4].bottom >= r[5].top || client.bottom - r[5].bottom != r[1].top) return false;
    }
    return true;
}

// Bound waitEvent even when a keyboard message generates no event.
static void CALLBACK timeout(HWND hwnd, UINT msg, UINT_PTR id, DWORD time) {
    KillTimer(hwnd, id);
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

bool test_area(bool dark) {
    area = GetFocus();
    form = GetParent(area);
    if (!form || GetDlgCtrlID(area) != 2 || SendMessageW(area, EM_GETLINECOUNT, 0, 0) != 4)
        return false;
    HDC dc = GetDC(area);
    SendMessageW(form, WM_CTLCOLOREDIT, (WPARAM)dc, (LPARAM)area);
    COLORREF bg = GetBkColor(dc);
    ReleaseDC(area, dc);
    if (dark ? bg != RGB(50, 50, 50) : bg != GetSysColor(COLOR_WINDOW)) return false;
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(form));
    bool ok = sizes(96) && sizes(144) && sizes(192);
    if (old) SetThreadDpiAwarenessContext(old);
    return ok && SetTimer(form, 1, 10000, timeout);
}

bool test_scroll(void) {
    if (GetFocus() != area || SendMessageW(area, EM_GETLIMITTEXT, 0, 0) <= 65536) return false;
    SendMessageW(area, EM_LINESCROLL, 0, 20);
    return SendMessageW(area, EM_GETFIRSTVISIBLELINE, 0, 0) > 0;
}

void test_click(void) {
    SendMessageW(form, WM_COMMAND, MAKEWPARAM(3, BN_CLICKED), (LPARAM)GetDlgItem(form, 3));
}

bool test_enter(void) {
    int end = GetWindowTextLengthW(area);
    SendMessageW(area, EM_SETSEL, end, end);
    return PostMessageW(area, WM_KEYDOWN, VK_RETURN, 1);
}

bool test_tab(bool reverse) {
    if (!GetKeyboardState(keys)) return false;
    BYTE state[256];
    CopyMemory(state, keys, sizeof(state));
    state[VK_SHIFT] = reverse ? 0x80 : 0;
    // The click marks the end of Tab processing without moving focus.
    return SetKeyboardState(state) && PostMessageW(area, WM_KEYDOWN, VK_TAB, 1) &&
        PostMessageW(form, WM_COMMAND, MAKEWPARAM(3, BN_CLICKED), (LPARAM)GetDlgItem(form, 3));
}

bool test_focus(int32_t id) {
    return GetFocus() == GetDlgItem(form, id);
}

bool test_after_tab(int32_t id) {
    return SetKeyboardState(keys) && test_focus(id);
}
