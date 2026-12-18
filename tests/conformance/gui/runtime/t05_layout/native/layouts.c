#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdlib.h>

static bool check_controls(HWND hwnd, int dpi) {
    RECT client, r[6];
    GetClientRect(hwnd, &client);
    HFONT font = (HFONT)SendMessageW(GetDlgItem(hwnd, 1), WM_GETFONT, 0, 0);
    if (!font) return false;
    HDC dc = GetDC(hwnd);
    HGDIOBJ old = SelectObject(dc, font);
    SIZE text;
    GetTextExtentPoint32W(dc, L"Apply all changes", 17, &text);
    SelectObject(dc, old);
    ReleaseDC(hwnd, dc);
    for (int id = 1; id <= 5; ++id) {
        HWND child = GetDlgItem(hwnd, id);
        if (!IsWindowVisible(child) || !GetWindowRect(child, &r[id]) ||
            (HFONT)SendMessageW(child, WM_GETFONT, 0, 0) != font) return false;
        MapWindowPoints(NULL, hwnd, (POINT *)&r[id], 2);
        if (r[id].left < 0 || r[id].right > client.right || r[id].top < 0 ||
            r[id].bottom > client.bottom || r[id].bottom - r[id].top <= text.cy ||
            r[id].bottom - r[id].top < MulDiv(30, dpi, 96)) return false;
    }
    int gap = r[2].top - r[1].bottom;
    return gap >= MulDiv(8, dpi, 96) && r[1].left >= 2 * gap &&
        r[1].left == client.right - r[1].right && r[2].left == r[1].left &&
        r[2].right - r[2].left > text.cx && r[2].right + gap == r[3].left &&
        r[3].right + gap == r[4].left && r[4].right == r[1].right &&
        r[2].top == r[3].top && r[3].top == r[4].top &&
        r[5].top == r[4].bottom + gap && r[5].left == r[1].left && r[5].right == r[1].right;
}

static bool check_sizes(HWND hwnd) {
    if (!check_controls(hwnd, GetDpiForWindow(hwnd))) return false;
    RECT outer, client;
    GetWindowRect(hwnd, &outer);
    GetClientRect(hwnd, &client);
    int border_x = outer.right - outer.left - client.right;
    int border_y = outer.bottom - outer.top - client.bottom;
    int previous_height = 0;
    for (int dpi = 96; dpi <= 192; dpi += 48) {
        RECT suggested = {outer.left, outer.top, outer.left + 100, outer.top + 80};
        SendMessageW(hwnd, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), (LPARAM)&suggested);
        HFONT font = (HFONT)SendMessageW(GetDlgItem(hwnd, 1), WM_GETFONT, 0, 0);
        LOGFONTW spec;
        if (!GetObjectW(font, sizeof(spec), &spec) || abs(spec.lfHeight) <= previous_height)
            return false;
        previous_height = abs(spec.lfHeight);
        MINMAXINFO info = {0};
        SendMessageW(hwnd, WM_GETMINMAXINFO, 0, (LPARAM)&info);
        // Synthetic DPI changes leave the real non-client frame at the monitor DPI.
        RECT frame = {0};
        AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
        int width = info.ptMinTrackSize.x - (frame.right - frame.left) + border_x;
        int height = info.ptMinTrackSize.y - (frame.bottom - frame.top) + border_y;
        for (int extra = 101; extra >= 0; extra -= 101) {
            if (!SetWindowPos(hwnd, NULL, 0, 0, width + extra, height + extra,
                    SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE) || !check_controls(hwnd, dpi))
                return false;
        }
    }
    return true;
}

bool test_layout(void) {
    HWND hwnd = GetParent(GetFocus());
    if (!hwnd) return false;
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(hwnd));
    bool ok = check_sizes(hwnd);
    if (old) SetThreadDpiAwarenessContext(old);
    return ok;
}

bool test_tab(void) {
    HWND edit = GetFocus(), hwnd = GetParent(edit);
    HWND first = GetDlgItem(hwnd, 2), second = GetDlgItem(hwnd, 3);
    return GetDlgCtrlID(edit) == 1 && GetNextDlgTabItem(hwnd, edit, FALSE) == first &&
        GetNextDlgTabItem(hwnd, first, FALSE) == second &&
        GetNextDlgTabItem(hwnd, second, FALSE) == GetDlgItem(hwnd, 4) &&
        GetNextDlgTabItem(hwnd, GetDlgItem(hwnd, 4), FALSE) == GetDlgItem(hwnd, 5) &&
        GetNextDlgTabItem(hwnd, GetDlgItem(hwnd, 5), FALSE) == edit &&
        PostMessageW(edit, WM_KEYDOWN, VK_TAB, 1) &&
        PostMessageW(first, WM_KEYDOWN, VK_TAB, 1) &&
        PostMessageW(second, WM_KEYDOWN, VK_SPACE, 1) &&
        PostMessageW(second, WM_KEYUP, VK_SPACE, 0xC0000001) &&
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
}
