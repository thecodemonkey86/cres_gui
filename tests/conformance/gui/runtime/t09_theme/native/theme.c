#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <uxtheme.h>
#include <stdbool.h>

bool test_can_dark(void) {
    HIGHCONTRASTW contrast = {sizeof(contrast)};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
        !(contrast.dwFlags & HCF_HIGHCONTRASTON) && IsThemeActive();
}

bool test_system_dark(void) {
    DWORD light = 1, size = sizeof(light);
    return test_can_dark() && RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size) == ERROR_SUCCESS && !light;
}

bool test_colors(bool dark) {
    HWND edit = GetFocus(), form = GetParent(edit);
    if (!form || GetDlgCtrlID(edit) != 1) return false;
    SendMessageW(form, WM_SETTINGCHANGE, 0, (LPARAM)L"ImmersiveColorSet");
    SendMessageW(form, WM_THEMECHANGED, 0, 0);
    if (GetFocus() != edit) return false;
    HDC dc = GetDC(edit);
    if (!dc) return false;
    SendMessageW(form, WM_CTLCOLOREDIT, (WPARAM)dc, (LPARAM)edit);
    COLORREF bg = GetBkColor(dc), fg = GetTextColor(dc);
    ReleaseDC(edit, dc);
    if (dark) return GetRValue(bg) < 80 && GetRValue(fg) > 200;
    return bg == GetSysColor(COLOR_WINDOW) && fg == GetSysColor(COLOR_WINDOWTEXT);
}
