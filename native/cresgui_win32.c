#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <limits.h>

// Numeric values shared with Window.cres. Zero means uninitialized/closed.
typedef enum { WIDGET_LABEL = 1, WIDGET_BUTTON = 2, WIDGET_TEXTBOX = 3, WIDGET_BUTTON_BESIDE = 4 } WidgetKind;
typedef enum { EVENT_CLICK = 1, EVENT_TEXT_CHANGED = 2 } EventKind;

typedef struct Event {
    EventKind kind;
    int32_t id;
    struct Event *next;
} Event;

typedef struct {
    DWORD thread;
    HWND hwnd;
    SRWLOCK lifetime;
    LONG references;
    int count;
    UINT dpi;
    HFONT font;
    int margin, gap, row_height;
    SIZE minimum;
    Event *first, *last;
    DWORD event_error;
} Window;

static const wchar_t class_name[] = L"CresGui.Win32.Window";
static __declspec(thread) DWORD last_error;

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
    free(window);
}

static WidgetKind widget_kind(HWND child) {
    return (WidgetKind)GetWindowLongPtrW(child, GWLP_USERDATA);
}

static bool is_button(WidgetKind kind) {
    return kind == WIDGET_BUTTON || kind == WIDGET_BUTTON_BESIDE;
}

static void update_font(Window *window, UINT dpi) {
    NONCLIENTMETRICSW metrics = {sizeof(metrics)};
    HFONT font = NULL;
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi))
        font = CreateFontIndirectW(&metrics.lfMessageFont);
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
    window->margin = 2 * window->gap;
    window->row_height = max(MulDiv(30, dpi, 96), tm.tmHeight + 2 * window->gap);
    for (int id = 1; id <= window->count; ++id)
        SendMessageW(GetDlgItem(window->hwnd, id), WM_SETFONT, (WPARAM)font, TRUE);
    if (old) DeleteObject(old);
}

// Each row starts with a regular widget. Only consecutive buttons can join it.
static int row_end(Window *window, int first) {
    int end = first + 1;
    while (end <= window->count &&
           widget_kind(GetDlgItem(window->hwnd, end)) == WIDGET_BUTTON_BESIDE) ++end;
    return end;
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
        height += window->row_height;
        if (is_button(widget_kind(GetDlgItem(hwnd, first)))) {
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
        int available = rect.right - 2 * window->margin - (columns - 1) * window->gap;
        int x = window->margin;
        for (int id = first; id < end; ++id) {
            int width = max(1, available / (end - id));
            MoveWindow(GetDlgItem(window->hwnd, id), x, y, width, window->row_height, TRUE);
            available -= width;
            x += width + window->gap;
        }
        y += window->row_height + window->gap;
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
    item->kind = kind;
    item->id = id;
    if (window->last) window->last->next = item;
    else window->first = item;
    window->last = item;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Window *window = (Window *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (msg == WM_NCCREATE) {
        window = ((CREATESTRUCTW *)lp)->lpCreateParams;
        window->hwnd = hwnd;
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
        if (wp == SPI_SETNONCLIENTMETRICS && window->dpi) {
            update_font(window, window->dpi);
            resize_form(window, NULL);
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
            LONG_PTR kind = GetWindowLongPtrW(child, GWLP_USERDATA);
            if (is_button((WidgetKind)kind) && HIWORD(wp) == BN_CLICKED && IsWindowEnabled(child)) {
                enqueue(window, EVENT_CLICK, LOWORD(wp));
            } else if (kind == WIDGET_TEXTBOX && HIWORD(wp) == EN_CHANGE) {
                // Single-line EDIT also sends this for SetWindowTextW.
                enqueue(window, EVENT_TEXT_CHANGED, LOWORD(wp));
            }
            return 0;
        }
        break;
    case WM_NCDESTROY:
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        AcquireSRWLockExclusive(&window->lifetime);
        window->hwnd = NULL;
        ReleaseSRWLockExclusive(&window->lifetime);
        release_window(window);
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void *cgw_open(const char *title, int32_t width, int32_t height) {
    if (width <= 0 || height <= 0) {
        fail(ERROR_INVALID_PARAMETER);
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

int32_t cgw_add(void *handle, const char *text, int32_t kind) {
    Window *window = handle;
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
    case WIDGET_TEXTBOX:
        className = L"EDIT";
        style |= WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL;
        break;
    default:
        return fail(ERROR_INVALID_PARAMETER);
    }
    wchar_t *caption = wide(text);
    if (!caption) return -1;
    int id = window->count + 1;
    DPI_AWARENESS_CONTEXT old = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(window->hwnd));
    HWND child = CreateWindowExW(0, className, caption, style,
        0, 0, 0, 0, window->hwnd, (HMENU)(INT_PTR)id, GetModuleHandleW(NULL), NULL);
    if (!child) fail(GetLastError());
    if (old) SetThreadDpiAwarenessContext(old);
    free(caption);
    if (!child) return -1;
    SetLastError(ERROR_SUCCESS);
    DWORD error = SetWindowLongPtrW(child, GWLP_USERDATA, kind) ? ERROR_SUCCESS : GetLastError();
    if (error) {
        DestroyWindow(child);
        return fail(error);
    }
    window->count = id;
    HFONT font = window->font ? window->font : GetStockObject(DEFAULT_GUI_FONT);
    SendMessageW(child, WM_SETFONT, (WPARAM)font, TRUE);
    resize_form(window, NULL);
    return id;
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
    wchar_t *caption = wide(text);
    if (!caption) return -1;
    BOOL ok = SetWindowTextW(GetDlgItem(window->hwnd, id), caption);
    if (!ok) fail(GetLastError());
    free(caption);
    if (ok && is_button(widget_kind(GetDlgItem(window->hwnd, id)))) resize_form(window, NULL);
    return ok ? 0 : -1;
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

int32_t cgw_wait(void *handle) {
    Window *window = handle;
    if (window->thread != GetCurrentThreadId()) return fail(ERROR_INVALID_THREAD_ID);
    while (window->hwnd) {
        if (window->event_error) return fail(window->event_error);
        if (window->first) {
            Event *item = window->first;
            // Low 16 bits: widget ID. Next 15 bits: kind. Negative: error.
            int32_t result = (item->kind << 16) | item->id;
            window->first = item->next;
            if (!window->first) window->last = NULL;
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
            if (window->hwnd && IsDialogMessageW(window->hwnd, &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        } else if (window->hwnd && !window->first && !window->event_error) {
            if (MsgWaitForMultipleObjectsEx(0, NULL, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE)
                == WAIT_FAILED) return fail(GetLastError());
        }
    }
    return 0;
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
