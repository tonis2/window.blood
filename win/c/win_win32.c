#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "win_abi.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define WIN_MAX_EVENT_QUEUE 512
#define WIN_MAX_TEXT_BUF    1024

typedef struct EventBuf {
    WinBloodEvent items[WIN_MAX_EVENT_QUEUE];
    uint32_t count;
} EventBuf;

static void event_buf_push(EventBuf *b, uint32_t type, uint32_t key) {
    if (type == WIN_BLOOD_EVENT_EMPTY || b->count >= WIN_MAX_EVENT_QUEUE) return;
    b->items[b->count].event_type = type;
    b->items[b->count].key = key;
    b->count++;
}

typedef struct TextBuf {
    uint8_t bytes[WIN_MAX_TEXT_BUF];
    uint32_t len;
} TextBuf;

static void text_buf_append_utf8_cp(TextBuf *t, uint32_t cp) {
    uint8_t enc[4];
    size_t n = 0;
    if (cp < 0x80u) {
        enc[0] = (uint8_t)cp;
        n = 1;
    } else if (cp < 0x800u) {
        enc[0] = (uint8_t)(0xC0u | (cp >> 6));
        enc[1] = (uint8_t)(0x80u | (cp & 0x3Fu));
        n = 2;
    } else if (cp < 0x10000u) {
        enc[0] = (uint8_t)(0xE0u | (cp >> 12));
        enc[1] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        enc[2] = (uint8_t)(0x80u | (cp & 0x3Fu));
        n = 3;
    } else if (cp <= 0x10FFFFu) {
        enc[0] = (uint8_t)(0xF0u | (cp >> 18));
        enc[1] = (uint8_t)(0x80u | ((cp >> 12) & 0x3Fu));
        enc[2] = (uint8_t)(0x80u | ((cp >> 6) & 0x3Fu));
        enc[3] = (uint8_t)(0x80u | (cp & 0x3Fu));
        n = 4;
    } else {
        return;
    }
    if (t->len + n > WIN_MAX_TEXT_BUF) return;
    memcpy(t->bytes + t->len, enc, n);
    t->len += (uint32_t)n;
}

typedef BOOL (WINAPI *FnSetProcessDpiAwarenessContext)(HANDLE value);
typedef UINT (WINAPI *FnGetDpiForWindow)(HWND hwnd);
typedef UINT (WINAPI *FnGetDpiForSystem)(void);

typedef int32_t (*FnVkCreateSurface)(void *instance, const void *info, const void *alloc, uint64_t *surface);
typedef void *(*FnVkGetInstanceProcAddr)(void *instance, const char *name);

typedef struct VkWin32SurfaceCreateInfoKHR {
    uint32_t sType;
    const void *pNext;
    uint32_t flags;
    HINSTANCE hinstance;
    HWND hwnd;
} VkWin32SurfaceCreateInfoKHR;

typedef struct Win32Window {
    HWND hwnd;
    HINSTANCE instance;
    HDC hdc;
    uint64_t pressed_lo;
    uint64_t pressed_hi;
    EventBuf events;
    TextBuf text;
    WCHAR pending_surrogate;

    float width;
    float height;
    float scale;
    float mouse_x;
    float mouse_y;
    float mouse_dx;
    float mouse_dy;
    float last_mouse_x;
    float last_mouse_y;
    int has_last_mouse;
    float scroll_x;
    float scroll_y;
    int should_close;
    int is_fullscreen;
    int pointer_locked;
    WINDOWPLACEMENT saved_placement;
    LONG_PTR saved_style;

    FnGetDpiForWindow get_dpi_for_window;
    FnGetDpiForSystem get_dpi_for_system;
    uint8_t *clipboard_fallback;
    size_t clipboard_fallback_len;
} Win32Window;

static wchar_t *utf8_to_wide(const char *s, size_t len) {
    if (!s) return NULL;
    int needed = MultiByteToWideChar(CP_UTF8, 0, s, (int)len, NULL, 0);
    if (needed < 0) return NULL;
    wchar_t *out = (wchar_t *)calloc((size_t)needed + 1, sizeof(wchar_t));
    if (!out) return NULL;
    if (needed > 0) MultiByteToWideChar(CP_UTF8, 0, s, (int)len, out, needed);
    out[needed] = 0;
    return out;
}

static uint32_t win32_vk_to_key(UINT vk) {
    switch (vk) {
        case VK_ESCAPE:   return WIN_BLOOD_KEY_ESCAPE;
        case VK_RETURN:   return WIN_BLOOD_KEY_RETURN;
        case VK_SPACE:    return WIN_BLOOD_KEY_SPACE;
        case VK_DELETE:   return WIN_BLOOD_KEY_DELETE;
        case VK_TAB:      return WIN_BLOOD_KEY_TAB;
        case VK_BACK:     return WIN_BLOOD_KEY_BACKSPACE;
        case VK_INSERT:   return WIN_BLOOD_KEY_INSERT;
        case VK_CAPITAL:  return WIN_BLOOD_KEY_CAPS_LOCK;
        case VK_LSHIFT:   return WIN_BLOOD_KEY_LEFT_SHIFT;
        case VK_RSHIFT:   return WIN_BLOOD_KEY_RIGHT_SHIFT;
        case VK_LCONTROL: return WIN_BLOOD_KEY_LEFT_CTRL;
        case VK_RCONTROL: return WIN_BLOOD_KEY_RIGHT_CTRL;
        case VK_LMENU:    return WIN_BLOOD_KEY_LEFT_ALT;
        case VK_RMENU:    return WIN_BLOOD_KEY_RIGHT_ALT;
        case VK_LWIN:     return WIN_BLOOD_KEY_LEFT_SUPER;
        case VK_RWIN:     return WIN_BLOOD_KEY_RIGHT_SUPER;
        case VK_APPS:     return WIN_BLOOD_KEY_MENU;
        case VK_SHIFT:    return WIN_BLOOD_KEY_LEFT_SHIFT;
        case VK_CONTROL:  return WIN_BLOOD_KEY_LEFT_CTRL;
        case VK_MENU:     return WIN_BLOOD_KEY_LEFT_ALT;
        case '0': return WIN_BLOOD_KEY_0; case '1': return WIN_BLOOD_KEY_1;
        case '2': return WIN_BLOOD_KEY_2; case '3': return WIN_BLOOD_KEY_3;
        case '4': return WIN_BLOOD_KEY_4; case '5': return WIN_BLOOD_KEY_5;
        case '6': return WIN_BLOOD_KEY_6; case '7': return WIN_BLOOD_KEY_7;
        case '8': return WIN_BLOOD_KEY_8; case '9': return WIN_BLOOD_KEY_9;
        case 'A': return WIN_BLOOD_KEY_A; case 'B': return WIN_BLOOD_KEY_B;
        case 'C': return WIN_BLOOD_KEY_C; case 'D': return WIN_BLOOD_KEY_D;
        case 'E': return WIN_BLOOD_KEY_E; case 'F': return WIN_BLOOD_KEY_F;
        case 'G': return WIN_BLOOD_KEY_G; case 'H': return WIN_BLOOD_KEY_H;
        case 'I': return WIN_BLOOD_KEY_I; case 'J': return WIN_BLOOD_KEY_J;
        case 'K': return WIN_BLOOD_KEY_K; case 'L': return WIN_BLOOD_KEY_L;
        case 'M': return WIN_BLOOD_KEY_M; case 'N': return WIN_BLOOD_KEY_N;
        case 'O': return WIN_BLOOD_KEY_O; case 'P': return WIN_BLOOD_KEY_P;
        case 'Q': return WIN_BLOOD_KEY_Q; case 'R': return WIN_BLOOD_KEY_R;
        case 'S': return WIN_BLOOD_KEY_S; case 'T': return WIN_BLOOD_KEY_T;
        case 'U': return WIN_BLOOD_KEY_U; case 'V': return WIN_BLOOD_KEY_V;
        case 'W': return WIN_BLOOD_KEY_W; case 'X': return WIN_BLOOD_KEY_X;
        case 'Y': return WIN_BLOOD_KEY_Y; case 'Z': return WIN_BLOOD_KEY_Z;
        case VK_LEFT:     return WIN_BLOOD_KEY_LEFT_ARROW;
        case VK_RIGHT:    return WIN_BLOOD_KEY_RIGHT_ARROW;
        case VK_UP:       return WIN_BLOOD_KEY_UP_ARROW;
        case VK_DOWN:     return WIN_BLOOD_KEY_DOWN_ARROW;
        case VK_NUMLOCK:  return WIN_BLOOD_KEY_NUMLOCK;
        case VK_NUMPAD0:  return WIN_BLOOD_KEY_NUM_0;
        case VK_NUMPAD1:  return WIN_BLOOD_KEY_NUM_1;
        case VK_NUMPAD2:  return WIN_BLOOD_KEY_NUM_2;
        case VK_NUMPAD3:  return WIN_BLOOD_KEY_NUM_3;
        case VK_NUMPAD4:  return WIN_BLOOD_KEY_NUM_4;
        case VK_NUMPAD5:  return WIN_BLOOD_KEY_NUM_5;
        case VK_NUMPAD6:  return WIN_BLOOD_KEY_NUM_6;
        case VK_NUMPAD7:  return WIN_BLOOD_KEY_NUM_7;
        case VK_NUMPAD8:  return WIN_BLOOD_KEY_NUM_8;
        case VK_NUMPAD9:  return WIN_BLOOD_KEY_NUM_9;
        case VK_ADD:      return WIN_BLOOD_KEY_KP_ADD;
        case VK_SUBTRACT: return WIN_BLOOD_KEY_KP_SUBTRACT;
        case VK_MULTIPLY: return WIN_BLOOD_KEY_KP_MULTIPLY;
        case VK_DIVIDE:   return WIN_BLOOD_KEY_KP_DIVIDE;
        case VK_DECIMAL:  return WIN_BLOOD_KEY_KP_DECIMAL;
        case VK_F1:  return WIN_BLOOD_KEY_F1;  case VK_F2:  return WIN_BLOOD_KEY_F2;
        case VK_F3:  return WIN_BLOOD_KEY_F3;  case VK_F4:  return WIN_BLOOD_KEY_F4;
        case VK_F5:  return WIN_BLOOD_KEY_F5;  case VK_F6:  return WIN_BLOOD_KEY_F6;
        case VK_F7:  return WIN_BLOOD_KEY_F7;  case VK_F8:  return WIN_BLOOD_KEY_F8;
        case VK_F9:  return WIN_BLOOD_KEY_F9;  case VK_F10: return WIN_BLOOD_KEY_F10;
        case VK_F11: return WIN_BLOOD_KEY_F11; case VK_F12: return WIN_BLOOD_KEY_F12;
        case VK_F13: return WIN_BLOOD_KEY_F13; case VK_F14: return WIN_BLOOD_KEY_F14;
        case VK_F15: return WIN_BLOOD_KEY_F15; case VK_F16: return WIN_BLOOD_KEY_F16;
        case VK_F17: return WIN_BLOOD_KEY_F17; case VK_F18: return WIN_BLOOD_KEY_F18;
        case VK_F19: return WIN_BLOOD_KEY_F19; case VK_F20: return WIN_BLOOD_KEY_F20;
        case VK_HOME:     return WIN_BLOOD_KEY_HOME;
        case VK_END:      return WIN_BLOOD_KEY_END;
        case VK_PRIOR:    return WIN_BLOOD_KEY_PAGE_UP;
        case VK_NEXT:     return WIN_BLOOD_KEY_PAGE_DOWN;
        case VK_OEM_MINUS:  return WIN_BLOOD_KEY_MINUS;
        case VK_OEM_PLUS:   return WIN_BLOOD_KEY_EQUALS;
        case VK_OEM_4:      return WIN_BLOOD_KEY_LEFT_BRACKET;
        case VK_OEM_6:      return WIN_BLOOD_KEY_RIGHT_BRACKET;
        case VK_OEM_5:      return WIN_BLOOD_KEY_BACKSLASH;
        case VK_OEM_1:      return WIN_BLOOD_KEY_SEMICOLON;
        case VK_OEM_7:      return WIN_BLOOD_KEY_APOSTROPHE;
        case VK_OEM_3:      return WIN_BLOOD_KEY_GRAVE;
        case VK_OEM_COMMA:  return WIN_BLOOD_KEY_COMMA;
        case VK_OEM_PERIOD: return WIN_BLOOD_KEY_PERIOD;
        case VK_OEM_2:      return WIN_BLOOD_KEY_SLASH;
        case VK_SCROLL:     return WIN_BLOOD_KEY_SCROLL_LOCK;
        case VK_PAUSE:      return WIN_BLOOD_KEY_PAUSE;
        case VK_SNAPSHOT:   return WIN_BLOOD_KEY_PRINT_SCREEN;
        default:            return WIN_BLOOD_KEY_EMPTY;
    }
}

static float win32_compute_scale(Win32Window *w) {
    if (w->hwnd && w->get_dpi_for_window) {
        UINT dpi = w->get_dpi_for_window(w->hwnd);
        if (dpi > 0) return (float)dpi / 96.0f;
    }
    return 1.0f;
}

static LRESULT CALLBACK win32_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    Win32Window *w = (Win32Window *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    switch (msg) {
        case WM_CLOSE:
            if (w) {
                w->should_close = 1;
                event_buf_push(&w->events, WIN_BLOOD_EVENT_QUIT, 0);
            }
            return 0;
        case WM_SIZE:
            if (w) {
                float sc = win32_compute_scale(w);
                w->scale = sc;
                w->width = (float)LOWORD(lp) / sc;
                w->height = (float)HIWORD(lp) / sc;
                event_buf_push(&w->events, WIN_BLOOD_EVENT_RESIZED, 0);
            }
            return 0;
        case WM_DESTROY:
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

static void win32_append_char(Win32Window *w, WCHAR unit) {
    if (unit >= 0xD800u && unit <= 0xDBFFu) {
        w->pending_surrogate = unit;
        return;
    }
    uint32_t cp = (uint32_t)unit;
    if (unit >= 0xDC00u && unit <= 0xDFFFu) {
        if (w->pending_surrogate == 0) return;
        cp = 0x10000u + (((uint32_t)w->pending_surrogate - 0xD800u) << 10) + ((uint32_t)unit - 0xDC00u);
    }
    w->pending_surrogate = 0;
    if (cp < 0x20u || cp == 0x7Fu) return;
    text_buf_append_utf8_cp(&w->text, cp);
}

static void win32_clip_to_client(Win32Window *w) {
    RECT rc;
    if (!GetClientRect(w->hwnd, &rc)) return;
    POINT tl = { rc.left, rc.top };
    POINT br = { rc.right, rc.bottom };
    if (!ClientToScreen(w->hwnd, &tl) || !ClientToScreen(w->hwnd, &br)) return;
    RECT screen = { tl.x, tl.y, br.x, br.y };
    ClipCursor(&screen);
}

static void win32_keep_centred(Win32Window *w, int force) {
    if (!w->pointer_locked) return;
    RECT rc;
    if (!GetClientRect(w->hwnd, &rc)) return;
    int cw = rc.right - rc.left;
    int ch = rc.bottom - rc.top;
    if (cw <= 0 || ch <= 0) return;
    POINT pt;
    if (!GetCursorPos(&pt) || !ScreenToClient(w->hwnd, &pt)) return;
    if (!force) {
        int mx = cw / 4, my = ch / 4;
        if (pt.x > mx && pt.x < cw - mx && pt.y > my && pt.y < ch - my) return;
    }
    POINT center = { cw / 2, ch / 2 };
    if (!ClientToScreen(w->hwnd, &center)) return;
    SetCursorPos(center.x, center.y);
    w->has_last_mouse = 0;
}

static void fill_snapshot(Win32Window *w, WinBloodSnapshot *out) {
    memset(out, 0, sizeof(*out));
    out->pressed_lo = w->pressed_lo;
    out->pressed_hi = w->pressed_hi;
    out->width = w->width;
    out->height = w->height;
    out->scale = w->scale > 0.0f ? w->scale : 1.0f;
    out->mouse_x = w->mouse_x;
    out->mouse_y = w->mouse_y;
    out->mouse_dx = w->mouse_dx;
    out->mouse_dy = w->mouse_dy;
    out->scroll_x = w->scroll_x;
    out->scroll_y = w->scroll_y;
    out->backend = WIN_BLOOD_BACKEND_WIN32;
    out->event_count = w->events.count;
    out->text_len = w->text.len;
    uint32_t flags = 0u;
    if (w->should_close) flags |= WIN_BLOOD_FLAG_SHOULD_CLOSE;
    if (w->is_fullscreen) flags |= WIN_BLOOD_FLAG_FULLSCREEN;
    if (w->pointer_locked) flags |= WIN_BLOOD_FLAG_POINTER_LOCKED;
    out->flags = flags;
}

uint64_t win_blood_create(
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t height,
    const char *title,
    uint32_t preferred_backend
) {
    if (preferred_backend != WIN_BLOOD_BACKEND_AUTO && preferred_backend != WIN_BLOOD_BACKEND_WIN32) {
        return 0;
    }
    HMODULE user32 = GetModuleHandleA("user32.dll");
    FnSetProcessDpiAwarenessContext set_dpi = user32
        ? (FnSetProcessDpiAwarenessContext)GetProcAddress(user32, "SetProcessDpiAwarenessContext")
        : NULL;
    FnGetDpiForWindow get_dpi_win = user32
        ? (FnGetDpiForWindow)GetProcAddress(user32, "GetDpiForWindow")
        : NULL;
    FnGetDpiForSystem get_dpi_sys = user32
        ? (FnGetDpiForSystem)GetProcAddress(user32, "GetDpiForSystem")
        : NULL;

    if (set_dpi) set_dpi((HANDLE)(intptr_t)-4); /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */

    UINT dpi = get_dpi_sys ? get_dpi_sys() : 96u;
    if (dpi == 0) dpi = 96u;
    int lw = width > 0 ? width : 640;
    int lh = height > 0 ? height : 480;
    int sw = (int)((float)lw * (float)dpi / 96.0f);
    int sh = (int)((float)lh * (float)dpi / 96.0f);

    HINSTANCE inst = GetModuleHandleW(NULL);
    static const wchar_t *CLASS_NAME = L"win_blood_window_class";
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_OWNDC;
    wc.lpfnWndProc = win32_wnd_proc;
    wc.hInstance = inst;
    wc.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = CLASS_NAME;
    RegisterClassExW(&wc);

    const char *safe_title = title ? title : "";
    wchar_t *wtitle = utf8_to_wide(safe_title, strlen(safe_title));
    HWND hwnd = CreateWindowExW(
        0, CLASS_NAME, wtitle ? wtitle : L"",
        WS_OVERLAPPEDWINDOW,
        x, y, sw, sh,
        NULL, NULL, inst, NULL
    );
    free(wtitle);
    if (!hwnd) return 0;

    Win32Window *w = (Win32Window *)calloc(1, sizeof(Win32Window));
    if (!w) {
        DestroyWindow(hwnd);
        return 0;
    }
    w->hwnd = hwnd;
    w->instance = inst;
    w->hdc = GetDC(hwnd);
    w->width = (float)lw;
    w->height = (float)lh;
    w->scale = (float)dpi / 96.0f;
    w->get_dpi_for_window = get_dpi_win;
    w->get_dpi_for_system = get_dpi_sys;

    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)w);
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    event_buf_push(&w->events, WIN_BLOOD_EVENT_WINDOW_INIT, 0);
    return (uint64_t)(uintptr_t)w;
}

void win_blood_destroy(uint64_t handle) {
    if (!handle) return;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;
    if (w->pointer_locked) {
        ClipCursor(NULL);
        ShowCursor(TRUE);
    }
    free(w->clipboard_fallback);
    if (w->hdc && w->hwnd) ReleaseDC(w->hwnd, w->hdc);
    if (w->hwnd) DestroyWindow(w->hwnd);
    free(w);
}

int32_t win_blood_poll(
    uint64_t handle,
    uint32_t wait_for_event,
    WinBloodSnapshot *out_snap,
    WinBloodEvent *out_events,
    size_t max_events,
    uint8_t *out_text,
    size_t max_text
) {
    if (!handle || !out_snap) return -1;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;

    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_UP, 0);
    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_DOWN, 0);
    w->scroll_x = 0.0f;
    w->scroll_y = 0.0f;
    w->events.count = 0;
    w->text.len = 0;

    MSG msg;
    if (wait_for_event && !PeekMessageW(&msg, NULL, 0, 0, PM_NOREMOVE)) {
        WaitMessage();
    }
    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE) != 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
        switch (msg.message) {
            case WM_QUIT:
                w->should_close = 1;
                event_buf_push(&w->events, WIN_BLOOD_EVENT_QUIT, 0);
                break;
            case WM_KEYDOWN: {
                uint32_t k = win32_vk_to_key((UINT)msg.wParam);
                if (k != WIN_BLOOD_KEY_EMPTY) {
                    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, k, 1);
                    event_buf_push(&w->events, WIN_BLOOD_EVENT_KEY_PRESSED, k);
                }
                break;
            }
            case WM_KEYUP: {
                uint32_t k = win32_vk_to_key((UINT)msg.wParam);
                if (k != WIN_BLOOD_KEY_EMPTY) {
                    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, k, 0);
                    event_buf_push(&w->events, WIN_BLOOD_EVENT_KEY_RELEASED, k);
                }
                break;
            }
            case WM_CHAR:
                win32_append_char(w, (WCHAR)(msg.wParam & 0xFFFFu));
                break;
            case WM_LBUTTONDOWN:
                win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_LEFT_MOUSE, 1);
                event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_PRESSED, WIN_BLOOD_KEY_LEFT_MOUSE);
                break;
            case WM_LBUTTONUP:
                win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_LEFT_MOUSE, 0);
                event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_RELEASED, WIN_BLOOD_KEY_LEFT_MOUSE);
                break;
            case WM_RBUTTONDOWN:
                win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_RIGHT_MOUSE, 1);
                event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_PRESSED, WIN_BLOOD_KEY_RIGHT_MOUSE);
                break;
            case WM_RBUTTONUP:
                win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_RIGHT_MOUSE, 0);
                event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_RELEASED, WIN_BLOOD_KEY_RIGHT_MOUSE);
                break;
            case WM_MBUTTONDOWN:
                win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MIDDLE_MOUSE, 1);
                event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_PRESSED, WIN_BLOOD_KEY_MIDDLE_MOUSE);
                break;
            case WM_MBUTTONUP:
                win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MIDDLE_MOUSE, 0);
                event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_RELEASED, WIN_BLOOD_KEY_MIDDLE_MOUSE);
                break;
            case WM_XBUTTONDOWN:
            case WM_XBUTTONUP: {
                int down = (msg.message == WM_XBUTTONDOWN);
                uint32_t xb = (HIWORD(msg.wParam) == XBUTTON1) ? WIN_BLOOD_KEY_MOUSE_4 : WIN_BLOOD_KEY_MOUSE_5;
                win_blood_key_set(&w->pressed_lo, &w->pressed_hi, xb, down);
                event_buf_push(&w->events, down ? WIN_BLOOD_EVENT_MOUSE_PRESSED : WIN_BLOOD_EVENT_MOUSE_RELEASED, xb);
                break;
            }
            case WM_MOUSEWHEEL: {
                short d = (short)HIWORD(msg.wParam);
                w->scroll_y += (float)d / 120.0f;
                win_blood_key_set(&w->pressed_lo, &w->pressed_hi,
                                  d > 0 ? WIN_BLOOD_KEY_MOUSE_SCROLL_UP : WIN_BLOOD_KEY_MOUSE_SCROLL_DOWN, 1);
                break;
            }
            case WM_MOUSEHWHEEL: {
                short d = (short)HIWORD(msg.wParam);
                w->scroll_x += (float)d / 120.0f;
                break;
            }
            case WM_MOUSEMOVE:
                event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_MOTION, 0);
                break;
            default:
                break;
        }
    }

    POINT pt;
    RECT client;
    w->scale = win32_compute_scale(w);
    if (GetCursorPos(&pt) && ScreenToClient(w->hwnd, &pt) && GetClientRect(w->hwnd, &client)) {
        float bottom_up = (float)(client.bottom - client.top) - (float)pt.y;
        w->mouse_x = (float)pt.x / w->scale;
        w->mouse_y = bottom_up / w->scale;
    }

    if (w->has_last_mouse) {
        w->mouse_dx = w->mouse_x - w->last_mouse_x;
        w->mouse_dy = w->mouse_y - w->last_mouse_y;
    } else {
        w->mouse_dx = 0.0f;
        w->mouse_dy = 0.0f;
    }
    w->last_mouse_x = w->mouse_x;
    w->last_mouse_y = w->mouse_y;
    w->has_last_mouse = 1;
    win32_keep_centred(w, 0);

    size_t ev_copy = w->events.count;
    if (out_events && max_events > 0) {
        if (ev_copy > max_events) ev_copy = max_events;
        if (ev_copy > 0) memcpy(out_events, w->events.items, ev_copy * sizeof(WinBloodEvent));
    } else {
        ev_copy = 0;
    }
    size_t txt_copy = w->text.len;
    if (out_text && max_text > 0) {
        if (txt_copy > max_text) txt_copy = max_text;
        if (txt_copy > 0) memcpy(out_text, w->text.bytes, txt_copy);
    } else {
        txt_copy = 0;
    }
    fill_snapshot(w, out_snap);
    out_snap->event_count = (uint32_t)ev_copy;
    out_snap->text_len = (uint32_t)txt_copy;
    return 0;
}

int32_t win_blood_get_snapshot(uint64_t handle, WinBloodSnapshot *out_snap) {
    if (!handle || !out_snap) return -1;
    fill_snapshot((Win32Window *)(uintptr_t)handle, out_snap);
    return 0;
}

uint32_t win_blood_backend(uint64_t handle) {
    return handle ? WIN_BLOOD_BACKEND_WIN32 : WIN_BLOOD_BACKEND_AUTO;
}

void win_blood_wake(uint64_t handle) {
    if (!handle) return;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;
    if (w->hwnd) PostMessageW(w->hwnd, WM_NULL, 0, 0);
}

void win_blood_set_title(uint64_t handle, const char *title) {
    if (!handle) return;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;
    const char *safe = title ? title : "";
    wchar_t *wtitle = utf8_to_wide(safe, strlen(safe));
    if (wtitle) {
        SetWindowTextW(w->hwnd, wtitle);
        free(wtitle);
    }
}

void win_blood_set_size(uint64_t handle, int32_t width, int32_t height) {
    if (!handle || width <= 0 || height <= 0) return;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;
    RECT frame, client;
    if (!GetWindowRect(w->hwnd, &frame) || !GetClientRect(w->hwnd, &client)) return;
    int chrome_w = (frame.right - frame.left) - (client.right - client.left);
    int chrome_h = (frame.bottom - frame.top) - (client.bottom - client.top);
    float sc = win32_compute_scale(w);
    SetWindowPos(w->hwnd, NULL, 0, 0,
                 (int)((float)width * sc) + chrome_w,
                 (int)((float)height * sc) + chrome_h,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}

void win_blood_set_fullscreen(uint64_t handle, uint32_t on) {
    if (!handle) return;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;
    int want = (on != 0u);
    if (want == w->is_fullscreen) return;
    if (want) {
        w->saved_placement.length = sizeof(w->saved_placement);
        if (!GetWindowPlacement(w->hwnd, &w->saved_placement)) return;
        MONITORINFO info;
        info.cbSize = sizeof(info);
        HMONITOR mon = MonitorFromWindow(w->hwnd, MONITOR_DEFAULTTONEAREST);
        if (!GetMonitorInfoW(mon, &info)) return;
        w->saved_style = GetWindowLongPtrW(w->hwnd, GWL_STYLE);
        SetWindowLongPtrW(w->hwnd, GWL_STYLE, w->saved_style & ~(LONG_PTR)WS_OVERLAPPEDWINDOW);
        SetWindowPos(w->hwnd, NULL,
                     info.rcMonitor.left, info.rcMonitor.top,
                     info.rcMonitor.right - info.rcMonitor.left,
                     info.rcMonitor.bottom - info.rcMonitor.top,
                     SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        w->is_fullscreen = 1;
    } else {
        SetWindowLongPtrW(w->hwnd, GWL_STYLE, w->saved_style);
        SetWindowPlacement(w->hwnd, &w->saved_placement);
        SetWindowPos(w->hwnd, NULL, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
        w->is_fullscreen = 0;
    }
}

void win_blood_maximize(uint64_t handle) {
    if (!handle) return;
    ShowWindow(((Win32Window *)(uintptr_t)handle)->hwnd, SW_MAXIMIZE);
}

void win_blood_set_minimized(uint64_t handle, uint32_t minimized) {
    if (!handle) return;
    ShowWindow(((Win32Window *)(uintptr_t)handle)->hwnd, minimized ? SW_MINIMIZE : SW_RESTORE);
}

void win_blood_set_cursor(uint64_t handle, uint32_t shape) {
    if (!handle) return;
    LPCWSTR id = IDC_ARROW;
    switch (shape) {
        case WIN_BLOOD_CURSOR_POINTING_HAND: id = IDC_HAND; break;
        case WIN_BLOOD_CURSOR_IBEAM:         id = IDC_IBEAM; break;
        case WIN_BLOOD_CURSOR_CROSSHAIR:     id = IDC_CROSS; break;
        case WIN_BLOOD_CURSOR_OPEN_HAND:
        case WIN_BLOOD_CURSOR_CLOSED_HAND:   id = IDC_SIZEALL; break;
        case WIN_BLOOD_CURSOR_RESIZE_H:      id = IDC_SIZEWE; break;
        case WIN_BLOOD_CURSOR_RESIZE_V:      id = IDC_SIZENS; break;
        default:                             id = IDC_ARROW; break;
    }
    SetCursor(LoadCursorW(NULL, id));
}

void win_blood_set_pointer_lock(uint64_t handle, uint32_t locked) {
    if (!handle) return;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;
    int want = (locked != 0u);
    if (want == w->pointer_locked) return;
    w->pointer_locked = want;
    if (!want) {
        ClipCursor(NULL);
        ShowCursor(TRUE);
    } else {
        ShowCursor(FALSE);
        win32_clip_to_client(w);
        win32_keep_centred(w, 1);
    }
}

uint64_t win_blood_create_vk_surface(
    uint64_t handle,
    uint64_t vk_instance,
    uint64_t get_instance_proc_addr
) {
    if (!handle || !vk_instance) return 0;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;
    FnVkGetInstanceProcAddr gipa = (FnVkGetInstanceProcAddr)(uintptr_t)get_instance_proc_addr;
    void *vk_inst = (void *)(uintptr_t)vk_instance;
    HMODULE vk_lib = NULL;
    FnVkCreateSurface create_fn = NULL;
    if (gipa) {
        create_fn = (FnVkCreateSurface)gipa(vk_inst, "vkCreateWin32SurfaceKHR");
    }
    if (!create_fn) {
        vk_lib = LoadLibraryA("vulkan-1.dll");
        if (!vk_lib) return 0;
        create_fn = (FnVkCreateSurface)GetProcAddress(vk_lib, "vkCreateWin32SurfaceKHR");
    }
    uint64_t surface = 0;
    if (create_fn) {
        VkWin32SurfaceCreateInfoKHR ci;
        memset(&ci, 0, sizeof(ci));
        ci.sType = 1000009000u; /* VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR */
        ci.hinstance = w->instance;
        ci.hwnd = w->hwnd;
        if (create_fn(vk_inst, &ci, NULL, &surface) != 0) surface = 0;
    }
    if (vk_lib) FreeLibrary(vk_lib);
    return surface;
}

void win_blood_set_clipboard(uint64_t handle, const uint8_t *text, size_t len) {
    if (!handle) return;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;
    if (!OpenClipboard(w->hwnd)) return;
    EmptyClipboard();
    if (text && len > 0) {
        wchar_t *wt = utf8_to_wide((const char *)text, len);
        if (wt) {
            size_t bytes = (wcslen(wt) + 1) * sizeof(wchar_t);
            HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
            if (mem) {
                void *dst = GlobalLock(mem);
                if (dst) {
                    memcpy(dst, wt, bytes);
                    GlobalUnlock(mem);
                    SetClipboardData(CF_UNICODETEXT, mem);
                } else {
                    GlobalFree(mem);
                }
            }
            free(wt);
        }
    }
    CloseClipboard();
}

uint64_t win_blood_get_clipboard(uint64_t handle, uint8_t *out, size_t max_len) {
    if (!handle || !out || max_len == 0) return 0;
    Win32Window *w = (Win32Window *)(uintptr_t)handle;
    if (!OpenClipboard(w->hwnd)) return 0;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    uint64_t written = 0;
    if (data) {
        const wchar_t *ws = (const wchar_t *)GlobalLock(data);
        if (ws) {
            int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, (char *)out, (int)max_len, NULL, NULL);
            if (n > 1) written = (uint64_t)(n - 1);
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return written;
}

#endif /* _WIN32 */
