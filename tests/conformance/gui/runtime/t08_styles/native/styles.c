#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <uxtheme.h>
#include <stdbool.h>

static bool check_sizes(HWND form, HWND edit) {
    RECT rect;
    GetWindowRect(form, &rect);
    for (int dpi = 96; dpi <= 192; dpi += 48) {
        SendMessageW(form, WM_DPICHANGED, MAKEWPARAM(dpi, dpi), (LPARAM)&rect);
        LRESULT margins = SendMessageW(edit, EM_GETMARGINS, 0, 0);
        if (LOWORD(margins) != MulDiv(6, dpi, 96) || HIWORD(margins) != LOWORD(margins))
            return false;
        RECT combo, button;
        GetWindowRect(GetDlgItem(form, 4), &combo);
        GetWindowRect(GetDlgItem(form, 2), &button);
        if (combo.bottom - combo.top < MulDiv(30, dpi, 96) ||
            combo.bottom - combo.top > button.bottom - button.top) return false;
    }
    return true;
}

bool test_styles(void) {
    HWND edit = GetFocus(), form = GetParent(edit);
    if (!form || !(GetWindowLongPtrW(edit, GWL_EXSTYLE) & WS_EX_CLIENTEDGE)) return false;
    HIGHCONTRASTW contrast = {sizeof(contrast)};
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0)) return false;
    if (IsThemeActive() && !(contrast.dwFlags & HCF_HIGHCONTRASTON)) {
        if (!IsAppThemed()) return false;
        for (int id = 1; id <= 4; ++id)
            if (!GetWindowTheme(GetDlgItem(form, id))) return false;
    }
    // Measure physical pixels even when the host uses DPI virtualization.
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(form));
    bool ok = check_sizes(form, edit);
    if (old) SetThreadDpiAwarenessContext(old);
    return ok;
}
