#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <uxtheme.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <limits.h>

// Request themed standard controls in the executable built by the Cres compiler.
#ifdef _MSC_VER
#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#endif

// Numeric values shared with Window.cres. Zero means uninitialized/closed.
typedef enum { WIDGET_LABEL = 1, WIDGET_BUTTON = 2, WIDGET_TEXTBOX = 3, WIDGET_BUTTON_BESIDE = 4,
               WIDGET_CHECKBOX = 5, WIDGET_COMBOBOX = 6, WIDGET_TEXTAREA = 7 } WidgetKind;
typedef enum { EVENT_CLICK = 1, EVENT_TEXT_CHANGED = 2, EVENT_CHECKED_CHANGED = 3,
               EVENT_SELECTION_CHANGED = 4 } EventKind;

typedef struct Event {
    uint64_t sequence;
    EventKind kind;
    int32_t id;
    struct Event *next;
} Event;

typedef enum { THEME_SYSTEM, THEME_LIGHT, THEME_DARK } Theme;

typedef struct Window {
    struct Window *next;
    int32_t id;
    DWORD thread;
    HWND hwnd;
    SRWLOCK lifetime;
    LONG references;
    int count;
    UINT dpi;
    HFONT font;
    HANDLE controls_context;
    Theme theme;
    bool dark;
    int margin, gap, row_height;
    int line_height, area_rows, min_client_height;
    bool setting_area;
    SIZE minimum;
    Event *first, *last;
    DWORD event_error;
} Window;

static const wchar_t class_name[] = L"CresGui.Win32.Window";
static __declspec(thread) DWORD last_error;
// Only the owning thread links windows and appends events.
static __declspec(thread) Window *windows;
static __declspec(thread) int32_t last_id;
static __declspec(thread) uint64_t sequence;

int32_t cgw_error(void) {
    return (int32_t)last_error;
}

static int32_t fail(DWORD code) {
    last_error = code ? code : ERROR_GEN_FAILURE;
    return -1;
}

static wchar_t *wide(const char *text) {
    int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);
    if (!size) {
        fail(GetLastError());
        return NULL;
    }
    wchar_t *result = malloc((size_t)size * sizeof(wchar_t));
    if (!result) {
        fail(ERROR_OUTOFMEMORY);
        return NULL;
    }
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, result, size)) {
        fail(GetLastError());
        free(result);
        return NULL;
    }
    return result;
}

// Cres and the HWND each hold a reference until their respective teardown.
static void release_window(Window *window) {
    if (InterlockedDecrement(&window->references) != 0) return;
    while (window->first) {
        Event *item = window->first;
        window->first = item->next;
        free(item);
    }
    if (window->font) DeleteObject(window->font);
    if (window->controls_context) ReleaseActCtx(window->controls_context);
    free(window);
}

static WidgetKind widget_kind(HWND child) {
    return (WidgetKind)GetWindowLongPtrW(child, GWLP_USERDATA);
}

static bool is_button(WidgetKind kind) {
    return kind == WIDGET_BUTTON || kind == WIDGET_BUTTON_BESIDE;
}

static bool is_edit(WidgetKind kind) {
    return kind == WIDGET_TEXTBOX || kind == WIDGET_TEXTAREA;
}

// Multiline EDIT needs CRLF for hard line breaks. Expand only bare LF.
static wchar_t *widget_text(WidgetKind kind, const char *text) {
    wchar_t *caption = wide(text);
    if (!caption || kind != WIDGET_TEXTAREA) return caption;
    size_t length = 0, extra = 0;
    while (caption[length]) {
        if (caption[length] == L'\n' && (!length || caption[length - 1] != L'\r')) ++extra;
        ++length;
    }
    if (!extra) return caption;
    if (length + extra >= INT_MAX) {
        free(caption);
        fail(ERROR_ARITHMETIC_OVERFLOW);
        return NULL;
    }
    wchar_t *expanded = realloc(caption, (length + extra + 1) * sizeof(*caption));
    if (!expanded) {
        free(caption);
        fail(ERROR_OUTOFMEMORY);
        return NULL;
    }
    size_t dest = length + extra;
    expanded[dest] = 0;
    while (extra) {
        wchar_t ch = expanded[--length];
        expanded[--dest] = ch;
        if (ch == L'\n' && (!length || expanded[length - 1] != L'\r')) {
            expanded[--dest] = L'\r';
            --extra;
        }
    }
    return expanded;
}

static void style_child(Window *window, HWND child, HFONT font) {
    SendMessageW(child, WM_SETFONT, (WPARAM)font, TRUE);
    if (is_edit(widget_kind(child))) {
        int inset = MulDiv(6, window->dpi, 96);
        SendMessageW(child, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(inset, inset));
    }
}

static void update_font(Window *window, UINT dpi) {
    NONCLIENTMETRICSW metrics = {sizeof(metrics)};
    HFONT font = NULL;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi)) {
        if (metrics.lfMessageFont.lfHeight < 0)
            metrics.lfMessageFont.lfHeight = min(metrics.lfMessageFont.lfHeight, -MulDiv(10, dpi, 72));
        font = CreateFontIndirectW(&metrics.lfMessageFont);
    }
    HFONT old = window->font;
    window->font = font;
    window->dpi = dpi;
    if (!font) font = GetStockObject(DEFAULT_GUI_FONT);
    HDC dc = GetDC(window->hwnd);
    HGDIOBJ previous = SelectObject(dc, font);
    TEXTMETRICW tm = {0};
    GetTextMetricsW(dc, &tm);
    SelectObject(dc, previous);
    ReleaseDC(window->hwnd, dc);
    window->gap = max(MulDiv(8, dpi, 96), tm.tmHeight / 2);
    window->margin = max(MulDiv(20, dpi, 96), 2 * window->gap);
    window->row_height = max(MulDiv(32, dpi, 96), tm.tmHeight + 2 * window->gap);
    window->line_height = max(1, tm.tmHeight);
    for (int id = 1; id <= window->count; ++id)
        style_child(window, GetDlgItem(window->hwnd, id), font);
    if (old) DeleteObject(old);
}

// Each row starts with a regular widget. Only consecutive buttons can join it.
static int row_end(Window *window, int first) {
    int end = first + 1;
    while (end <= window->count &&
           widget_kind(GetDlgItem(window->hwnd, end)) == WIDGET_BUTTON_BESIDE) ++end;
    return end;
}

// Keep the padding of a single-line field and add one font height per extra line.
static int area_height(Window *window) {
    return window->row_height + (window->area_rows - 1) * window->line_height;
}

static void measure(Window *window) {
    HWND hwnd = window->hwnd;
    HDC dc = GetDC(hwnd);
    HGDIOBJ previous = SelectObject(dc, window->font ? window->font : GetStockObject(DEFAULT_GUI_FONT));
    int width = MulDiv(160, window->dpi, 96);
    int height = 2 * window->margin;
    for (int first = 1; first <= window->count;) {
        int end = row_end(window, first);
        if (first > 1) height += window->gap;
        WidgetKind kind = widget_kind(GetDlgItem(hwnd, first));
        height += kind == WIDGET_TEXTAREA ? area_height(window) : window->row_height;
        if (is_button(kind) || kind == WIDGET_CHECKBOX) {
            int cell = MulDiv(80, window->dpi, 96);
            for (int id = first; id < end; ++id) {
                HWND button = GetDlgItem(hwnd, id);
                int len = GetWindowTextLengthW(button);
                if (!len || len == INT_MAX) continue;
                wchar_t *text = malloc(((size_t)len + 1) * sizeof(*text));
                if (!text) continue;
                GetWindowTextW(button, text, len + 1);
                RECT bounds = {0};
                DrawTextW(dc, text, -1, &bounds, DT_SINGLELINE | DT_CALCRECT);
                free(text);
                cell = max(cell, bounds.right + 2 * window->margin);
            }
            int columns = end - first;
            int64_t needed = (int64_t)columns * cell + (columns - 1) * window->gap;
            width = max(width, (int)min(needed, INT_MAX / 2));
        }
        first = end;
    }
    SelectObject(dc, previous);
    ReleaseDC(hwnd, dc);
    window->min_client_height = height;
    RECT frame = {0, 0, width + 2 * window->margin, height};
    AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0, window->dpi);
    window->minimum.cx = frame.right - frame.left;
    window->minimum.cy = frame.bottom - frame.top;
}

static void layout(Window *window) {
    RECT rect;
    GetClientRect(window->hwnd, &rect);
    int y = window->margin;
    for (int first = 1; first <= window->count;) {
        int end = row_end(window, first);
        int columns = end - first;
        WidgetKind kind = widget_kind(GetDlgItem(window->hwnd, first));
        int height = window->row_height;
        if (kind == WIDGET_TEXTAREA)
            height = area_height(window) + max(0, rect.bottom - window->min_client_height);
        int available = rect.right - 2 * window->margin - (columns - 1) * window->gap;
        int x = window->margin;
        for (int id = first; id < end; ++id) {
            int width = max(1, available / (end - id));
            HWND child = GetDlgItem(window->hwnd, id);
            // The combo height includes its popup. Only the closed field occupies a row.
            MoveWindow(child, x, y, width, kind == WIDGET_COMBOBOX ? 8 * height : height, TRUE);
            if (kind == WIDGET_COMBOBOX) {
                // Account for the actual theme border around the selection field.
                RECT bounds;
                int field = (int)SendMessageW(child, CB_GETITEMHEIGHT, (WPARAM)-1, 0);
                if (field > 0 && GetWindowRect(child, &bounds)) {
                    int delta = window->row_height - (bounds.bottom - bounds.top);
                    if (delta && field + delta > 0)
                        SendMessageW(child, CB_SETITEMHEIGHT, (WPARAM)-1, field + delta);
                }
            }
            available -= width;
            x += width + window->gap;
        }
        y += height + window->gap;
        first = end;
    }
}

// Cres calls may arrive in the host's DPI context. Keep it unchanged on return.
static void resize_form(Window *window, const RECT *suggested) {
    HWND hwnd = window->hwnd;
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(hwnd));
    measure(window);
    RECT rect;
    if (suggested) rect = *suggested;
    else GetWindowRect(hwnd, &rect);
    int width = rect.right - rect.left, height = rect.bottom - rect.top;
    if (suggested || (!IsIconic(hwnd) && !IsZoomed(hwnd) &&
        (width < window->minimum.cx || height < window->minimum.cy))) {
        SetWindowPos(hwnd, NULL, rect.left, rect.top, max(width, window->minimum.cx),
            max(height, window->minimum.cy), SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (!IsIconic(hwnd)) layout(window);
    if (old) SetThreadDpiAwarenessContext(old);
}

static void enqueue(Window *window, EventKind kind, int32_t id) {
    Event *item = calloc(1, sizeof(Event));
    if (!item) {
        window->event_error = ERROR_OUTOFMEMORY;
        return;
    }
    item->sequence = ++sequence;
    item->kind = kind;
    item->id = id;
    if (window->last) window->last->next = item;
    else window->first = item;
    window->last = item;
}

static bool use_dark(Theme theme) {
    HIGHCONTRASTW contrast = {sizeof(contrast)};
    if (!SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) ||
        (contrast.dwFlags & HCF_HIGHCONTRASTON) || !IsThemeActive()) return false;
    if (theme != THEME_SYSTEM) return theme == THEME_DARK;
    DWORD light = 1, size = sizeof(light);
    return RegGetValueW(HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &size) == ERROR_SUCCESS && !light;
}

static void theme_child(HWND child, bool dark) {
    WidgetKind kind = widget_kind(child);
    if (kind == WIDGET_LABEL) return;
    const wchar_t *name = kind == WIDGET_COMBOBOX || is_edit(kind)
        ? L"DarkMode_CFD" : L"DarkMode_Explorer";
    SetWindowTheme(child, dark ? name : NULL, NULL);
    if (kind == WIDGET_COMBOBOX) {
        COMBOBOXINFO info = {sizeof(info)};
        if (GetComboBoxInfo(child, &info) && info.hwndList)
            SetWindowTheme(info.hwndList, dark ? L"DarkMode_Explorer" : NULL, NULL);
    }
}

static void refresh_theme(Window *window) {
    bool dark = use_dark(window->theme);
    if (dark == window->dark) return;
    window->dark = dark;
    BOOL value = dark;
    // DWMWA_USE_IMMERSIVE_DARK_MODE, also build with older Windows SDKs.
    DwmSetWindowAttribute(window->hwnd, 20, &value, sizeof(value));
    for (int id = 1; id <= window->count; ++id)
        theme_child(GetDlgItem(window->hwnd, id), dark);
    layout(window);
    RedrawWindow(window->hwnd, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

static HBRUSH dark_brush(HDC dc, bool field) {
    COLORREF color = field ? RGB(50, 50, 50) : RGB(32, 32, 32);
    SetBkColor(dc, color);
    SetDCBrushColor(dc, color);
    return GetStockObject(DC_BRUSH);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Window *window = (Window *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        window = ((CREATESTRUCTW *)lp)->lpCreateParams;
        window->hwnd = hwnd;
        window->next = windows;
        windows = window;
        InterlockedIncrement(&window->references);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)window);
    }
    if (!window) return DefWindowProcW(hwnd, msg, wp, lp);
    switch (msg) {
    case WM_GETMINMAXINFO: {
        MINMAXINFO *info = (MINMAXINFO *)lp;
        info->ptMinTrackSize.x = max(info->ptMinTrackSize.x, window->minimum.cx);
        info->ptMinTrackSize.y = max(info->ptMinTrackSize.y, window->minimum.cy);
        return 0;
    }
    case WM_DPICHANGED:
        update_font(window, HIWORD(wp));
        resize_form(window, (RECT *)lp);
        return 0;
    case WM_SETTINGCHANGE:
        refresh_theme(window);
        if (wp == SPI_SETNONCLIENTMETRICS && window->dpi) {
            update_font(window, window->dpi);
            resize_form(window, NULL);
        }
        break;
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
        refresh_theme(window);
        break;
    case WM_ERASEBKGND:
        if (window->dark) {
            RECT client;
            GetClientRect(hwnd, &client);
            FillRect((HDC)wp, &client, dark_brush((HDC)wp, false));
            return 1;
        }
        break;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        if (window->dark) {
            WidgetKind kind = widget_kind((HWND)lp);
            SetTextColor((HDC)wp, IsWindowEnabled((HWND)lp) ? RGB(245,245,245) : RGB(170,170,170));
            return (LRESULT)dark_brush((HDC)wp, msg == WM_CTLCOLORLISTBOX ||
                is_edit(kind) || kind == WIDGET_COMBOBOX);
        }
        break;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) layout(window);
        return 0;
    case WM_COMMAND:
        // BN_CLICKED and STN_CLICKED share the same notification code.
        if (lp && LOWORD(wp) && LOWORD(wp) <= window->count &&
            GetDlgItem(hwnd, LOWORD(wp)) == (HWND)lp) {
            HWND child = (HWND)lp;
            WidgetKind kind = widget_kind(child);
            if (is_button(kind) && HIWORD(wp) == BN_CLICKED && IsWindowEnabled(child)) {
                enqueue(window, EVENT_CLICK, LOWORD(wp));
            } else if (is_edit(kind) && HIWORD(wp) == EN_CHANGE &&
                       !(kind == WIDGET_TEXTAREA && window->setting_area)) {
                enqueue(window, EVENT_TEXT_CHANGED, LOWORD(wp));
            } else if (kind == WIDGET_CHECKBOX && HIWORD(wp) == BN_CLICKED && IsWindowEnabled(child)) {
                enqueue(window, EVENT_CHECKED_CHANGED, LOWORD(wp));
            } else if (kind == WIDGET_COMBOBOX && HIWORD(wp) == CBN_SELCHANGE && IsWindowEnabled(child)) {
                enqueue(window, EVENT_SELECTION_CHANGED, LOWORD(wp));
            }
            return 0;
        }
        break;
    case WM_NCDESTROY: {
        Window **link = &windows;
        while (*link != window) link = &(*link)->next;
        *link = window->next;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        AcquireSRWLockExclusive(&window->lifetime);
        window->hwnd = NULL;
        ReleaseSRWLockExclusive(&window->lifetime);
        release_window(window);
        break;
    }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void *cgw_open(const char *title, int32_t width, int32_t height) {
    if (width <= 0 || height <= 0) {
        fail(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    if (last_id == INT32_MAX) {
        fail(ERROR_ARITHMETIC_OVERFLOW);
        return NULL;
    }
    WNDCLASSW cls = {0};
    cls.lpfnWndProc = window_proc;
    cls.hInstance = GetModuleHandleW(NULL);
    cls.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));
    cls.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    cls.lpszClassName = class_name;
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        fail(GetLastError());
        return NULL;
    }
    wchar_t *caption = wide(title);
    if (!caption) return NULL;
    Window *window = calloc(1, sizeof(Window));
    if (!window) {
        free(caption);
        fail(ERROR_OUTOFMEMORY);
        return NULL;
    }
    window->id = ++last_id;
    window->references = 1;
    InitializeSRWLock(&window->lifetime);
    window->thread = GetCurrentThreadId();
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND hwnd = CreateWindowExW(0, class_name, caption, WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, width, height, NULL, NULL, cls.hInstance, window);
    if (!hwnd) {
        fail(GetLastError());
        release_window(window);
        window = NULL;
    }
    if (hwnd) {
        update_font(window, GetDpiForWindow(hwnd));
        refresh_theme(window);
        measure(window);
        SetWindowPos(hwnd, NULL, 0, 0, max(window->minimum.cx, MulDiv(width, window->dpi, 96)),
            max(window->minimum.cy, MulDiv(height, window->dpi, 96)),
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (old) SetThreadDpiAwarenessContext(old);
    free(caption);
    return window;
}

static bool valid(Window *window) {
    if (window->thread != GetCurrentThreadId()) {
        fail(ERROR_INVALID_THREAD_ID);
        return false;
    }
    if (!window->hwnd) {
        fail(ERROR_INVALID_WINDOW_HANDLE);
        return false;
    }
    return true;
}

int32_t cgw_set_theme(void *handle, int32_t theme) {
    Window *window = handle;
    if (!valid(window)) return -1;
    if (theme < THEME_SYSTEM || theme > THEME_DARK) return fail(ERROR_INVALID_PARAMETER);
    window->theme = (Theme)theme;
    refresh_theme(window);
    return 0;
}

int32_t cgw_dark(void *handle) {
    Window *window = handle;
    return valid(window) ? window->dark : -1;
}

// A DLL loaded by the interpreter cannot set the executable manifest.
// Scope the shell visual-styles context to control creation. Resource 124
// is optional, so keep the default controls if Windows does not provide it.
static HANDLE controls_context(void) {
    wchar_t path[MAX_PATH];
    UINT length = GetSystemDirectoryW(path, MAX_PATH);
    if (!length || length >= MAX_PATH - 12) return NULL;
    lstrcatW(path, L"\\shell32.dll");
    ACTCTXW context = {sizeof(context)};
    context.dwFlags = ACTCTX_FLAG_RESOURCE_NAME_VALID;
    context.lpSource = path;
    context.lpResourceName = MAKEINTRESOURCEW(124);
    HANDLE handle = CreateActCtxW(&context);
    return handle == INVALID_HANDLE_VALUE ? NULL : handle;
}

static int32_t add_widget(Window *window, const char *text, WidgetKind kind, int32_t min_rows) {
    if (!valid(window)) return -1;
    if (window->count >= 65535) return fail(ERROR_TOO_MANY_CMDS);
    const wchar_t *className;
    DWORD style = WS_CHILD | WS_VISIBLE;
    switch (kind) {
    case WIDGET_LABEL:
        className = L"STATIC";
        style |= SS_CENTERIMAGE | SS_NOPREFIX;
        break;
    case WIDGET_BUTTON_BESIDE:
        if (!window->count || !is_button(widget_kind(GetDlgItem(window->hwnd, window->count))))
            return fail(ERROR_INVALID_PARAMETER);
        // fall through
    case WIDGET_BUTTON:
        className = L"BUTTON";
        style |= WS_TABSTOP | BS_PUSHBUTTON;
        break;
    case WIDGET_CHECKBOX:
        className = L"BUTTON";
        style |= WS_TABSTOP | BS_AUTOCHECKBOX;
        break;
    case WIDGET_COMBOBOX:
        className = L"COMBOBOX";
        style |= WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST | CBS_HASSTRINGS;
        break;
    case WIDGET_TEXTBOX:
        className = L"EDIT";
        style |= WS_TABSTOP | ES_AUTOHSCROLL;
        break;
    case WIDGET_TEXTAREA:
        if (window->area_rows || min_rows < 1 || min_rows > SHRT_MAX / window->line_height)
            return fail(ERROR_INVALID_PARAMETER);
        className = L"EDIT";
        style |= WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN;
        break;
    default:
        return fail(ERROR_INVALID_PARAMETER);
    }
    wchar_t *caption = widget_text(kind, text);
    if (!caption) return -1;
    int id = window->count + 1;
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(window->hwnd));
    DWORD exStyle = is_edit(kind) ? WS_EX_CLIENTEDGE : 0;
    if (!window->count && !window->controls_context) window->controls_context = controls_context();
    ULONG_PTR cookie;
    BOOL active = window->controls_context && ActivateActCtx(window->controls_context, &cookie);
    HWND child = CreateWindowExW(exStyle, className, caption, style,
        0, 0, 0, 0, window->hwnd, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    if (!child) fail(GetLastError());
    if (active) DeactivateActCtx(0, cookie);
    if (old) SetThreadDpiAwarenessContext(old);
    free(caption);
    if (!child) return -1;
    SetLastError(ERROR_SUCCESS);
    DWORD error = SetWindowLongPtrW(child, GWLP_USERDATA, kind) ? ERROR_SUCCESS : GetLastError();
    if (error) {
        DestroyWindow(child);
        return fail(error);
    }
    if (kind == WIDGET_TEXTAREA) {
        window->area_rows = min_rows;
        SendMessageW(child, EM_SETLIMITTEXT, INT_MAX - 1, 0);
    }
    window->count = id;
    if (window->dark) theme_child(child, true);
    HFONT font = window->font ? window->font : GetStockObject(DEFAULT_GUI_FONT);
    style_child(window, child, font);
    resize_form(window, NULL);
    return id;
}

int32_t cgw_add(void *handle, const char *text, int32_t kind) {
    return add_widget(handle, text, (WidgetKind)kind, 0);
}

int32_t cgw_add_text_area(void *handle, const char *text, int32_t min_rows) {
    return add_widget(handle, text, WIDGET_TEXTAREA, min_rows);
}

static HWND checked_widget(Window *window, int32_t id, WidgetKind expected) {
    if (!valid(window)) return NULL;
    HWND child = id > 0 && id <= window->count ? GetDlgItem(window->hwnd, id) : NULL;
    if (!child || widget_kind(child) != expected) {
        fail(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    return child;
}

int32_t cgw_checked(void *handle, int32_t id) {
    HWND child = checked_widget(handle, id, WIDGET_CHECKBOX);
    if (!child) return -1;
    return SendMessageW(child, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

int32_t cgw_set_checked(void *handle, int32_t id, bool value) {
    int32_t previous = cgw_checked(handle, id);
    if (previous < 0) return -1;
    if (previous == value) return 0;
    Window *window = handle;
    SendMessageW(GetDlgItem(window->hwnd, id), BM_SETCHECK, value ? BST_CHECKED : BST_UNCHECKED, 0);
    enqueue(window, EVENT_CHECKED_CHANGED, id);
    return 0;
}

int32_t cgw_add_item(void *handle, int32_t id, const char *text) {
    HWND child = checked_widget(handle, id, WIDGET_COMBOBOX);
    if (!child) return -1;
    wchar_t *item = wide(text);
    if (!item) return -1;
    LRESULT index = SendMessageW(child, CB_ADDSTRING, 0, (LPARAM)item);
    free(item);
    if (index < 0) return fail(index == CB_ERRSPACE ? ERROR_OUTOFMEMORY : ERROR_INVALID_PARAMETER);
    return (int32_t)index;
}

// Reserve negative results for errors at the FFI boundary.
int32_t cgw_selection(void *handle, int32_t id) {
    HWND child = checked_widget(handle, id, WIDGET_COMBOBOX);
    if (!child) return -1;
    return (int32_t)SendMessageW(child, CB_GETCURSEL, 0, 0) + 1;
}

int32_t cgw_select(void *handle, int32_t id, int32_t index) {
    HWND child = checked_widget(handle, id, WIDGET_COMBOBOX);
    if (!child) return -1;
    if (index < -1 || index >= SendMessageW(child, CB_GETCOUNT, 0, 0))
        return fail(ERROR_INVALID_PARAMETER);
    if (index == SendMessageW(child, CB_GETCURSEL, 0, 0)) return 0;
    // CB_SETCURSEL does not notify the owner and returns CB_ERR when clearing.
    if (SendMessageW(child, CB_SETCURSEL, (WPARAM)index, 0) == CB_ERR && index != -1)
        return fail(ERROR_INVALID_PARAMETER);
    enqueue(handle, EVENT_SELECTION_CHANGED, id);
    return 0;
}

int32_t cgw_set_enabled(void *handle, int32_t id, bool enabled) {
    Window *window = handle;
    if (!valid(window)) return -1;
    if (id < 1 || id > window->count) return fail(ERROR_INVALID_PARAMETER);
    HWND child = GetDlgItem(window->hwnd, id);
    if (!enabled && GetFocus() == child) {
        HWND next = GetNextDlgTabItem(window->hwnd, child, FALSE);
        SetFocus(next && next != child ? next : window->hwnd);
    }
    // EnableWindow returns the previous disabled state.
    EnableWindow(child, enabled);
    return 0;
}

int32_t cgw_set_focus(void *handle, int32_t id) {
    Window *window = handle;
    if (!valid(window)) return -1;
    if (id < 1 || id > window->count) return fail(ERROR_INVALID_PARAMETER);
    HWND child = GetDlgItem(window->hwnd, id);
    if (!(GetWindowLongPtrW(child, GWL_STYLE) & WS_TABSTOP) ||
        !IsWindowEnabled(child) || !IsWindowVisible(child)) {
        return fail(ERROR_INVALID_PARAMETER);
    }
    SetLastError(ERROR_SUCCESS);
    SetFocus(child);
    return GetFocus() == child ? 0 : fail(GetLastError());
}

int32_t cgw_set_text(void *handle, int32_t id, const char *text) {
    Window *window = handle;
    if (!valid(window)) return -1;
    if (id < 1 || id > window->count) return fail(ERROR_INVALID_PARAMETER);
    HWND child = GetDlgItem(window->hwnd, id);
    WidgetKind kind = widget_kind(child);
    if (kind == WIDGET_COMBOBOX) return fail(ERROR_INVALID_PARAMETER);
    wchar_t *caption = widget_text(kind, text);
    if (!caption) return -1;
    // Multiline EDIT can omit EN_CHANGE for WM_SETTEXT. Notify once on success.
    window->setting_area = kind == WIDGET_TEXTAREA;
    BOOL ok = SetWindowTextW(child, caption);
    window->setting_area = false;
    if (!ok) fail(GetLastError());
    free(caption);
    if (ok && kind == WIDGET_TEXTAREA) enqueue(window, EVENT_TEXT_CHANGED, id);
    if (ok && (is_button(kind) || kind == WIDGET_CHECKBOX)) resize_form(window, NULL);
    return ok ? 0 : -1;
}

static char *take_utf8(wchar_t *buffer) {
    int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, buffer, -1, NULL, 0, NULL, NULL);
    char *result = NULL;
    if (!size) {
        fail(GetLastError());
    } else if (!(result = malloc((size_t)size))) {
        fail(ERROR_OUTOFMEMORY);
    } else if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, buffer, -1, result, size, NULL, NULL)) {
        fail(GetLastError());
        free(result);
        result = NULL;
    }
    free(buffer);
    return result;
}

// NativeText owns the UTF-8 bytes until Cres has copied cgw_text_value.
void *cgw_get_text(void *handle, int32_t id) {
    Window *window = handle;
    if (!valid(window)) return NULL;
    if (id < 1 || id > window->count) {
        fail(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    HWND child = GetDlgItem(window->hwnd, id);
    SetLastError(ERROR_SUCCESS);
    int length = GetWindowTextLengthW(child);
    if (!length && GetLastError()) {
        fail(GetLastError());
        return NULL;
    }
    if (length == INT_MAX) {
        fail(ERROR_ARITHMETIC_OVERFLOW);
        return NULL;
    }
    wchar_t *buffer = malloc((size_t)(length + 1) * sizeof(wchar_t));
    if (!buffer) {
        fail(ERROR_OUTOFMEMORY);
        return NULL;
    }
    SetLastError(ERROR_SUCCESS);
    int copied = GetWindowTextW(child, buffer, length + 1);
    if (!copied && GetLastError()) {
        fail(GetLastError());
        free(buffer);
        return NULL;
    }
    buffer[copied] = 0;
    if (widget_kind(child) == WIDGET_TEXTAREA) {
        int dest = 0;
        for (int i = 0; i < copied; ++i) {
            if (buffer[i] == L'\r' && buffer[i + 1] == L'\n') continue;
            buffer[dest++] = buffer[i];
        }
        buffer[dest] = 0;
    }
    return take_utf8(buffer);
}

void *cgw_open_file(void *handle) {
    Window *window = handle;
    if (!valid(window)) return NULL;
    OPENFILENAMEW dialog = {0};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window->hwnd;
    dialog.nMaxFile = 32768;
    dialog.lpstrFile = calloc(dialog.nMaxFile, sizeof(wchar_t));
    if (!dialog.lpstrFile) {
        fail(ERROR_OUTOFMEMORY);
        return NULL;
    }
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST |
                   OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_DONTADDTORECENT;
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(window->hwnd));
    BOOL selected = GetOpenFileNameW(&dialog);
    DWORD error = selected ? 0 : CommDlgExtendedError();
    if (old) SetThreadDpiAwarenessContext(old);
    if (selected) return take_utf8(dialog.lpstrFile);
    free(dialog.lpstrFile);
    last_error = error; // Zero uniquely identifies cancellation for a null result.
    return NULL;
}

const char *cgw_text_value(void *text) {
    return text;
}

void cgw_text_free(void *text) {
    free(text);
}

int32_t cgw_show(void *handle) {
    Window *window = handle;
    if (!valid(window)) return -1;
    ShowWindow(window->hwnd, SW_SHOW);
    if (GetFocus() == window->hwnd) {
        HWND first = GetNextDlgTabItem(window->hwnd, NULL, FALSE);
        if (first) SetFocus(first);
    }
    return 0;
}

int32_t cgw_window_id(void *handle) {
    return ((Window *)handle)->id;
}

// Merge the heads of the per-window queues without consuming other windows'
// events when a caller waits for a specific window.
static Window *pending(Window *target) {
    if (target) return target->first || target->event_error ? target : NULL;
    Window *oldest = NULL;
    for (Window *w = windows; w; w = w->next) {
        if (w->event_error) return w;
        if (w->first && (!oldest || w->first->sequence < oldest->first->sequence))
            oldest = w;
    }
    return oldest;
}

static int64_t wait_event(Window *target) {
    while (target ? target->hwnd != NULL : windows != NULL) {
        Window *source = pending(target);
        if (source) {
            if (source->event_error) return fail(source->event_error);
            Event *item = source->first;
            int64_t result = ((int64_t)source->id << 32) | (item->kind << 16) | item->id;
            source->first = item->next;
            if (!source->first) source->last = NULL;
            free(item);
            return result;
        }
        // PeekMessage can dispatch synchronous messages, including WM_CLOSE.
        MSG msg;
        if (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                PostQuitMessage((int)msg.wParam);
                return 0;
            }
            HWND root = msg.hwnd ? GetAncestor(msg.hwnd, GA_ROOT) : NULL;
            Window *owner = windows;
            while (owner && owner->hwnd != root) owner = owner->next;
            // Multiline EDIT requests all keys, including Tab, from IsDialogMessage.
            if (owner && msg.message == WM_KEYDOWN && msg.wParam == VK_TAB &&
                GetParent(msg.hwnd) == root && widget_kind(msg.hwnd) == WIDGET_TEXTAREA &&
                !(GetKeyState(VK_CONTROL) & 0x8000)) {
                HWND next = GetNextDlgTabItem(root, msg.hwnd, GetKeyState(VK_SHIFT) < 0);
                if (next) SetFocus(next);
                continue;
            }
            if (owner && IsDialogMessageW(root, &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        } else if ((target ? target->hwnd != NULL : windows != NULL) && !pending(target)) {
            if (MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE)
                == WAIT_FAILED) return fail(GetLastError());
        }
    }
    return 0;
}

int64_t cgw_wait(void *handle) {
    Window *window = handle;
    if (window->thread != GetCurrentThreadId()) return fail(ERROR_INVALID_THREAD_ID);
    return wait_event(window);
}

int64_t cgw_wait_any(void) {
    return wait_event(NULL);
}

int32_t cgw_close(void *handle) {
    Window *window = handle;
    if (window->thread != GetCurrentThreadId()) return fail(ERROR_INVALID_THREAD_ID);
    if (window->hwnd && !DestroyWindow(window->hwnd)) return fail(GetLastError());
    return 0;
}

void cgw_free(void *handle) {
    Window *window = handle;
    if (!window) return;
    if (window->thread == GetCurrentThreadId()) {
        cgw_close(window);
    } else {
        // Only the creating thread may destroy an HWND. Keep it valid while posting.
        AcquireSRWLockShared(&window->lifetime);
        if (window->hwnd) PostMessageW(window->hwnd, WM_CLOSE, 0, 0);
        ReleaseSRWLockShared(&window->lifetime);
    }
    release_window(window);
}
