#ifdef __APPLE__

#include "win_abi.h"

#include <CoreGraphics/CoreGraphics.h>
#include <dlfcn.h>
#include <objc/message.h>
#include <objc/runtime.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define WIN_MAX_EVENT_QUEUE 512
#define WIN_MAX_TEXT_BUF    1024

typedef struct NSPoint {
    double x;
    double y;
} NSPoint;

typedef struct NSSize {
    double width;
    double height;
} NSSize;

typedef struct NSRect {
    NSPoint origin;
    NSSize size;
} NSRect;

#define msg_send_id        ((id (*)(id, SEL))objc_msgSend)
#define msg_send_ptr       ((id (*)(id, SEL, void *))objc_msgSend)
#define msg_send_u64       ((id (*)(id, SEL, unsigned long))objc_msgSend)
#define msg_send_bool      ((void (*)(id, SEL, signed char))objc_msgSend)
#define msg_send_double    ((void (*)(id, SEL, double))objc_msgSend)
#define msg_send_get_d     ((double (*)(id, SEL))objc_msgSend)
#define msg_send_get_u64   ((unsigned long (*)(id, SEL))objc_msgSend)
#define msg_send_get_i64   ((long (*)(id, SEL))objc_msgSend)
#define msg_send_get_bool  ((signed char (*)(id, SEL))objc_msgSend)
#define msg_send_cstr      ((const char *(*)(id, SEL))objc_msgSend)
#define msg_send_from_cstr ((id (*)(id, SEL, const char *))objc_msgSend)
#define msg_send_init_win  ((id (*)(id, SEL, NSRect, unsigned long, unsigned long, signed char))objc_msgSend)
#define msg_send_init_rect ((id (*)(id, SEL, NSRect))objc_msgSend)
#define msg_send_set_frame ((void (*)(id, SEL, NSRect, signed char))objc_msgSend)
#define msg_send_post_ev   ((void (*)(id, SEL, id, signed char))objc_msgSend)
#define msg_send_next_ev   ((id (*)(id, SEL, unsigned long, id, id, signed char))objc_msgSend)
#define msg_send_app_ev    ((id (*)(id, SEL, unsigned long, NSPoint, unsigned long, double, long, id, short, long, long))objc_msgSend)

#if defined(__x86_64__)
#define msg_send_get_rect  ((NSRect (*)(id, SEL))objc_msgSend_stret)
#define msg_send_get_pt    ((NSPoint (*)(id, SEL))objc_msgSend)
#else
#define msg_send_get_rect  ((NSRect (*)(id, SEL))objc_msgSend)
#define msg_send_get_pt    ((NSPoint (*)(id, SEL))objc_msgSend)
#endif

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

static void text_buf_append_utf8_filtered(TextBuf *t, const char *s) {
    if (!s) return;
    const uint8_t *p = (const uint8_t *)s;
    while (*p) {
        uint32_t cp = 0;
        size_t step = 1;
        if (*p < 0x80u) {
            cp = *p;
        } else if ((*p & 0xE0u) == 0xC0u && p[1]) {
            cp = ((uint32_t)(*p & 0x1Fu) << 6) | (uint32_t)(p[1] & 0x3Fu);
            step = 2;
        } else if ((*p & 0xF0u) == 0xE0u && p[1] && p[2]) {
            cp = ((uint32_t)(*p & 0x0Fu) << 12) | ((uint32_t)(p[1] & 0x3Fu) << 6) | (uint32_t)(p[2] & 0x3Fu);
            step = 3;
        } else if ((*p & 0xF8u) == 0xF0u && p[1] && p[2] && p[3]) {
            cp = ((uint32_t)(*p & 0x07u) << 18) | ((uint32_t)(p[1] & 0x3Fu) << 12) |
                 ((uint32_t)(p[2] & 0x3Fu) << 6) | (uint32_t)(p[3] & 0x3Fu);
            step = 4;
        } else {
            p++;
            continue;
        }
        if (cp >= 0x20u && cp != 0x7Fu && !(cp >= 0xF700u && cp <= 0xF8FFu)) {
            if (t->len + step <= WIN_MAX_TEXT_BUF) {
                memcpy(t->bytes + t->len, p, step);
                t->len += (uint32_t)step;
            }
        }
        p += step;
    }
}

typedef int32_t (*FnVkCreateSurface)(void *instance, const void *info, const void *alloc, uint64_t *surface);
typedef void *(*FnVkGetInstanceProcAddr)(void *instance, const char *name);

typedef struct VkMetalSurfaceCreateInfoEXT {
    uint32_t sType;
    const void *pNext;
    uint32_t flags;
    const void *pLayer;
} VkMetalSurfaceCreateInfoEXT;

typedef struct MacWindow {
    id app;
    id window;
    id view;
    id layer;
    id delegate;

    uint64_t pressed_lo;
    uint64_t pressed_hi;
    EventBuf events;
    TextBuf text;

    float width;
    float height;
    float scale;
    float mouse_x;
    float mouse_y;
    float mouse_dx;
    float mouse_dy;
    float scroll_x;
    float scroll_y;
    int scroll_precise;
    int should_close;
    int pointer_locked;

    uint8_t *clipboard;
    size_t clipboard_len;
} MacWindow;

static signed char win_accepts_first_responder(id self, SEL cmd) {
    (void)self; (void)cmd;
    return 1;
}

static void win_swallow_key(id self, SEL cmd, id event) {
    (void)self; (void)cmd; (void)event;
}

static signed char win_should_close(id self, SEL cmd, id sender) {
    (void)cmd; (void)sender;
    Ivar ivar = class_getInstanceVariable(object_getClass(self), "wb_ptr");
    if (ivar) {
        MacWindow *w = (MacWindow *)((uintptr_t)object_getIvar(self, ivar));
        if (w) {
            w->should_close = 1;
            event_buf_push(&w->events, WIN_BLOOD_EVENT_QUIT, 0);
        }
    }
    return 1;
}

static uint32_t mac_keycode_to_key(int keycode) {
    switch (keycode) {
        case 0: return WIN_BLOOD_KEY_A; case 11: return WIN_BLOOD_KEY_B;
        case 8: return WIN_BLOOD_KEY_C; case 2: return WIN_BLOOD_KEY_D;
        case 14: return WIN_BLOOD_KEY_E; case 3: return WIN_BLOOD_KEY_F;
        case 5: return WIN_BLOOD_KEY_G; case 4: return WIN_BLOOD_KEY_H;
        case 34: return WIN_BLOOD_KEY_I; case 38: return WIN_BLOOD_KEY_J;
        case 40: return WIN_BLOOD_KEY_K; case 37: return WIN_BLOOD_KEY_L;
        case 46: return WIN_BLOOD_KEY_M; case 45: return WIN_BLOOD_KEY_N;
        case 31: return WIN_BLOOD_KEY_O; case 35: return WIN_BLOOD_KEY_P;
        case 12: return WIN_BLOOD_KEY_Q; case 15: return WIN_BLOOD_KEY_R;
        case 1: return WIN_BLOOD_KEY_S; case 17: return WIN_BLOOD_KEY_T;
        case 32: return WIN_BLOOD_KEY_U; case 9: return WIN_BLOOD_KEY_V;
        case 13: return WIN_BLOOD_KEY_W; case 7: return WIN_BLOOD_KEY_X;
        case 16: return WIN_BLOOD_KEY_Y; case 6: return WIN_BLOOD_KEY_Z;
        case 29: return WIN_BLOOD_KEY_0; case 18: return WIN_BLOOD_KEY_1;
        case 19: return WIN_BLOOD_KEY_2; case 20: return WIN_BLOOD_KEY_3;
        case 21: return WIN_BLOOD_KEY_4; case 23: return WIN_BLOOD_KEY_5;
        case 22: return WIN_BLOOD_KEY_6; case 26: return WIN_BLOOD_KEY_7;
        case 28: return WIN_BLOOD_KEY_8; case 25: return WIN_BLOOD_KEY_9;
        case 53: return WIN_BLOOD_KEY_ESCAPE; case 36: return WIN_BLOOD_KEY_RETURN;
        case 49: return WIN_BLOOD_KEY_SPACE; case 51: return WIN_BLOOD_KEY_BACKSPACE;
        case 48: return WIN_BLOOD_KEY_TAB; case 117: return WIN_BLOOD_KEY_DELETE;
        case 57: return WIN_BLOOD_KEY_CAPS_LOCK; case 114: return WIN_BLOOD_KEY_INSERT;
        case 56: return WIN_BLOOD_KEY_LEFT_SHIFT; case 60: return WIN_BLOOD_KEY_RIGHT_SHIFT;
        case 59: return WIN_BLOOD_KEY_LEFT_CTRL; case 62: return WIN_BLOOD_KEY_RIGHT_CTRL;
        case 58: return WIN_BLOOD_KEY_LEFT_ALT; case 61: return WIN_BLOOD_KEY_RIGHT_ALT;
        case 55: return WIN_BLOOD_KEY_LEFT_SUPER; case 54: return WIN_BLOOD_KEY_RIGHT_SUPER;
        case 110: return WIN_BLOOD_KEY_MENU;
        case 123: return WIN_BLOOD_KEY_LEFT_ARROW; case 124: return WIN_BLOOD_KEY_RIGHT_ARROW;
        case 125: return WIN_BLOOD_KEY_DOWN_ARROW; case 126: return WIN_BLOOD_KEY_UP_ARROW;
        case 71: return WIN_BLOOD_KEY_NUMLOCK;
        case 82: return WIN_BLOOD_KEY_NUM_0; case 83: return WIN_BLOOD_KEY_NUM_1;
        case 84: return WIN_BLOOD_KEY_NUM_2; case 85: return WIN_BLOOD_KEY_NUM_3;
        case 86: return WIN_BLOOD_KEY_NUM_4; case 87: return WIN_BLOOD_KEY_NUM_5;
        case 88: return WIN_BLOOD_KEY_NUM_6; case 89: return WIN_BLOOD_KEY_NUM_7;
        case 91: return WIN_BLOOD_KEY_NUM_8; case 92: return WIN_BLOOD_KEY_NUM_9;
        case 76: return WIN_BLOOD_KEY_KP_RETURN; case 69: return WIN_BLOOD_KEY_KP_ADD;
        case 78: return WIN_BLOOD_KEY_KP_SUBTRACT; case 67: return WIN_BLOOD_KEY_KP_MULTIPLY;
        case 75: return WIN_BLOOD_KEY_KP_DIVIDE; case 65: return WIN_BLOOD_KEY_KP_DECIMAL;
        case 122: return WIN_BLOOD_KEY_F1; case 120: return WIN_BLOOD_KEY_F2;
        case 99: return WIN_BLOOD_KEY_F3; case 118: return WIN_BLOOD_KEY_F4;
        case 96: return WIN_BLOOD_KEY_F5; case 97: return WIN_BLOOD_KEY_F6;
        case 98: return WIN_BLOOD_KEY_F7; case 100: return WIN_BLOOD_KEY_F8;
        case 101: return WIN_BLOOD_KEY_F9; case 109: return WIN_BLOOD_KEY_F10;
        case 103: return WIN_BLOOD_KEY_F11; case 111: return WIN_BLOOD_KEY_F12;
        case 105: return WIN_BLOOD_KEY_F13; case 107: return WIN_BLOOD_KEY_F14;
        case 113: return WIN_BLOOD_KEY_F15; case 106: return WIN_BLOOD_KEY_F16;
        case 64: return WIN_BLOOD_KEY_F17; case 79: return WIN_BLOOD_KEY_F18;
        case 80: return WIN_BLOOD_KEY_F19; case 90: return WIN_BLOOD_KEY_F20;
        case 115: return WIN_BLOOD_KEY_HOME; case 119: return WIN_BLOOD_KEY_END;
        case 116: return WIN_BLOOD_KEY_PAGE_UP; case 121: return WIN_BLOOD_KEY_PAGE_DOWN;
        case 27: return WIN_BLOOD_KEY_MINUS; case 24: return WIN_BLOOD_KEY_EQUALS;
        case 33: return WIN_BLOOD_KEY_LEFT_BRACKET; case 30: return WIN_BLOOD_KEY_RIGHT_BRACKET;
        case 42: return WIN_BLOOD_KEY_BACKSLASH; case 41: return WIN_BLOOD_KEY_SEMICOLON;
        case 39: return WIN_BLOOD_KEY_APOSTROPHE; case 50: return WIN_BLOOD_KEY_GRAVE;
        case 43: return WIN_BLOOD_KEY_COMMA; case 47: return WIN_BLOOD_KEY_PERIOD;
        case 44: return WIN_BLOOD_KEY_SLASH;
        default: return WIN_BLOOD_KEY_EMPTY;
    }
}

static void mac_set_mod(MacWindow *w, uint32_t k, int down) {
    if (win_blood_key_get(w->pressed_lo, w->pressed_hi, k) == down) return;
    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, k, down);
    event_buf_push(&w->events, down ? WIN_BLOOD_EVENT_KEY_PRESSED : WIN_BLOOD_EVENT_KEY_RELEASED, k);
}

static void mac_keep_centred(MacWindow *w, int force) {
    if (!w->pointer_locked) return;
    NSRect frame = msg_send_get_rect(w->window, sel_registerName("frame"));
    if (frame.size.width <= 0.0 || frame.size.height <= 0.0) return;
    if (!force) {
        NSPoint at = msg_send_get_pt(w->window, sel_registerName("mouseLocationOutsideOfEventStream"));
        double mx = frame.size.width * 0.25;
        double my = frame.size.height * 0.25;
        if (at.x > mx && at.x < frame.size.width - mx && at.y > my && at.y < frame.size.height - my) return;
    }
    CGRect bounds = CGDisplayBounds(CGMainDisplayID());
    double cx = frame.origin.x + frame.size.width * 0.5;
    double cy = frame.origin.y + frame.size.height * 0.5;
    CGWarpMouseCursorPosition(CGPointMake(cx, bounds.size.height - cy));
}

static void fill_snapshot(MacWindow *w, WinBloodSnapshot *out) {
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
    out->backend = WIN_BLOOD_BACKEND_COCOA;
    out->event_count = w->events.count;
    out->text_len = w->text.len;
    uint32_t flags = 0u;
    if (w->should_close) flags |= WIN_BLOOD_FLAG_SHOULD_CLOSE;
    unsigned long mask = msg_send_get_u64(w->window, sel_registerName("styleMask"));
    if ((mask & (1ul << 14)) != 0ul) flags |= WIN_BLOOD_FLAG_FULLSCREEN;
    if (w->pointer_locked) flags |= WIN_BLOOD_FLAG_POINTER_LOCKED;
    if (w->scroll_precise) flags |= WIN_BLOOD_FLAG_SCROLL_PRECISE;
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
    if (preferred_backend != WIN_BLOOD_BACKEND_AUTO && preferred_backend != WIN_BLOOD_BACKEND_COCOA) {
        return 0;
    }
    id pool = msg_send_id(msg_send_id((id)objc_getClass("NSAutoreleasePool"), sel_registerName("alloc")), sel_registerName("init"));

    id app = msg_send_id((id)objc_getClass("NSApplication"), sel_registerName("sharedApplication"));
    msg_send_u64(app, sel_registerName("setActivationPolicy:"), 0ul);

    double lw = width > 0 ? (double)width : 640.0;
    double lh = height > 0 ? (double)height : 480.0;
    unsigned long style = (1ul << 0) | (1ul << 1) | (1ul << 2) | (1ul << 3);
    NSRect rect = { { (double)x, (double)y }, { lw, lh } };
    id win = msg_send_init_win(msg_send_id((id)objc_getClass("NSWindow"), sel_registerName("alloc")),
                               sel_registerName("initWithContentRect:styleMask:backing:defer:"),
                               rect, style, 2ul /* buffered */, 0);
    if (!win) {
        msg_send_id(pool, sel_registerName("release"));
        return 0;
    }

    id ns_title = msg_send_from_cstr((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), title ? title : "");
    msg_send_ptr(win, sel_registerName("setTitle:"), ns_title);

    MacWindow *w = (MacWindow *)calloc(1, sizeof(MacWindow));
    if (!w) {
        msg_send_id(win, sel_registerName("release"));
        msg_send_id(pool, sel_registerName("release"));
        return 0;
    }
    w->app = app;
    w->window = win;
    w->width = (float)lw;
    w->height = (float)lh;

    Class del_cls = objc_lookUpClass("WinBloodWindowDelegate");
    if (!del_cls) {
        del_cls = objc_allocateClassPair(objc_getClass("NSObject"), "WinBloodWindowDelegate", 0);
        class_addIvar(del_cls, "wb_ptr", sizeof(void *), 3, "^v");
        class_addMethod(del_cls, sel_registerName("windowShouldClose:"), (IMP)win_should_close, "c@:@");
        objc_registerClassPair(del_cls);
    }
    id delegate = msg_send_id(msg_send_id((id)del_cls, sel_registerName("alloc")), sel_registerName("init"));
    object_setInstanceVariable(delegate, "wb_ptr", (void *)w);
    msg_send_ptr(win, sel_registerName("setDelegate:"), delegate);
    w->delegate = delegate;

    Class view_cls = objc_lookUpClass("WinBloodContentView");
    if (!view_cls) {
        view_cls = objc_allocateClassPair(objc_getClass("NSView"), "WinBloodContentView", 0);
        class_addMethod(view_cls, sel_registerName("acceptsFirstResponder"), (IMP)win_accepts_first_responder, "c@:");
        class_addMethod(view_cls, sel_registerName("keyDown:"), (IMP)win_swallow_key, "v@:@");
        class_addMethod(view_cls, sel_registerName("keyUp:"), (IMP)win_swallow_key, "v@:@");
        objc_registerClassPair(view_cls);
    }
    NSRect vr = { { 0.0, 0.0 }, { lw, lh } };
    id view = msg_send_init_rect(msg_send_id((id)view_cls, sel_registerName("alloc")), sel_registerName("initWithFrame:"), vr);
    msg_send_ptr(win, sel_registerName("setContentView:"), view);
    msg_send_ptr(win, sel_registerName("makeFirstResponder:"), view);
    msg_send_id(view, sel_registerName("release"));
    w->view = view;

    id layer = msg_send_id(msg_send_id((id)objc_getClass("CAMetalLayer"), sel_registerName("alloc")), sel_registerName("init"));
    msg_send_ptr(view, sel_registerName("setLayer:"), layer);
    msg_send_bool(view, sel_registerName("setWantsLayer:"), 1);
    double scale = msg_send_get_d(win, sel_registerName("backingScaleFactor"));
    if (scale <= 0.0) scale = 1.0;
    msg_send_double(layer, sel_registerName("setContentsScale:"), scale);
    w->layer = layer;
    w->scale = (float)scale;

    msg_send_ptr(win, sel_registerName("makeKeyAndOrderFront:"), NULL);
    msg_send_bool(win, sel_registerName("setIsVisible:"), 1);
    msg_send_bool(app, sel_registerName("activateIgnoringOtherApps:"), 1);
    msg_send_id(app, sel_registerName("finishLaunching"));
    msg_send_id(pool, sel_registerName("release"));

    event_buf_push(&w->events, WIN_BLOOD_EVENT_WINDOW_INIT, 0);
    return (uint64_t)(uintptr_t)w;
}

void win_blood_destroy(uint64_t handle) {
    if (!handle) return;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    if (w->pointer_locked) {
        id cursor = (id)objc_getClass("NSCursor");
        if (cursor) msg_send_id(cursor, sel_registerName("unhide"));
    }
    free(w->clipboard);
    if (w->delegate) msg_send_id(w->delegate, sel_registerName("release"));
    if (w->layer) msg_send_id(w->layer, sel_registerName("release"));
    if (w->window) msg_send_id(w->window, sel_registerName("release"));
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
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    id pool = msg_send_id(msg_send_id((id)objc_getClass("NSAutoreleasePool"), sel_registerName("alloc")), sel_registerName("init"));

    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_UP, 0);
    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_DOWN, 0);
    w->scroll_x = 0.0f;
    w->scroll_y = 0.0f;
    w->scroll_precise = 0;
    w->mouse_dx = 0.0f;
    w->mouse_dy = 0.0f;
    w->events.count = 0;
    w->text.len = 0;

    id mode = msg_send_from_cstr((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), "kCFRunLoopDefaultMode");
    id first_until = wait_for_event ? msg_send_id((id)objc_getClass("NSDate"), sel_registerName("distantFuture")) : NULL;
    int first = 1;
    for (;;) {
        id until = first ? first_until : NULL;
        first = 0;
        id ev = msg_send_next_ev(w->app, sel_registerName("nextEventMatchingMask:untilDate:inMode:dequeue:"),
                                ~0ul, until, mode, 1);
        if (!ev) break;
        unsigned long type = msg_send_get_u64(ev, sel_registerName("type"));
        switch (type) {
            case 22: { /* NSScrollWheel */
                double dy = msg_send_get_d(ev, sel_registerName("scrollingDeltaY"));
                double dx = msg_send_get_d(ev, sel_registerName("scrollingDeltaX"));
                w->scroll_y += (float)dy;
                w->scroll_x += (float)dx;
                if (msg_send_get_bool(ev, sel_registerName("hasPreciseScrollingDeltas"))) w->scroll_precise = 1;
                if (dy > 0.0) win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_UP, 1);
                else if (dy < 0.0) win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_DOWN, 1);
                break;
            }
            case 5: case 6: case 7: case 27: { /* Mouse moved / dragged */
                w->mouse_dx += (float)msg_send_get_d(ev, sel_registerName("deltaX"));
                w->mouse_dy -= (float)msg_send_get_d(ev, sel_registerName("deltaY"));
                event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_MOTION, 0);
                break;
            }
            case 1: win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_LEFT_MOUSE, 1); event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_PRESSED, WIN_BLOOD_KEY_LEFT_MOUSE); break;
            case 2: win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_LEFT_MOUSE, 0); event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_RELEASED, WIN_BLOOD_KEY_LEFT_MOUSE); break;
            case 3: win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_RIGHT_MOUSE, 1); event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_PRESSED, WIN_BLOOD_KEY_RIGHT_MOUSE); break;
            case 4: win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_RIGHT_MOUSE, 0); event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_RELEASED, WIN_BLOOD_KEY_RIGHT_MOUSE); break;
            case 25: win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MIDDLE_MOUSE, 1); event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_PRESSED, WIN_BLOOD_KEY_MIDDLE_MOUSE); break;
            case 26: win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MIDDLE_MOUSE, 0); event_buf_push(&w->events, WIN_BLOOD_EVENT_MOUSE_RELEASED, WIN_BLOOD_KEY_MIDDLE_MOUSE); break;
            case 10: { /* KeyDown */
                uint32_t k = mac_keycode_to_key((int)msg_send_get_i64(ev, sel_registerName("keyCode")));
                if (k != WIN_BLOOD_KEY_EMPTY) {
                    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, k, 1);
                    event_buf_push(&w->events, WIN_BLOOD_EVENT_KEY_PRESSED, k);
                }
                unsigned long mods = msg_send_get_u64(ev, sel_registerName("modifierFlags"));
                if ((mods & 0x140000ul) == 0ul) {
                    id chars = msg_send_id(ev, sel_registerName("characters"));
                    if (chars) text_buf_append_utf8_filtered(&w->text, msg_send_cstr(chars, sel_registerName("UTF8String")));
                }
                break;
            }
            case 11: { /* KeyUp */
                uint32_t k = mac_keycode_to_key((int)msg_send_get_i64(ev, sel_registerName("keyCode")));
                if (k != WIN_BLOOD_KEY_EMPTY) {
                    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, k, 0);
                    event_buf_push(&w->events, WIN_BLOOD_EVENT_KEY_RELEASED, k);
                }
                break;
            }
            case 12: { /* FlagsChanged */
                unsigned long mods = msg_send_get_u64(ev, sel_registerName("modifierFlags"));
                mac_set_mod(w, WIN_BLOOD_KEY_LEFT_CTRL,   (mods & 0x0001ul) != 0);
                mac_set_mod(w, WIN_BLOOD_KEY_RIGHT_CTRL,  (mods & 0x2000ul) != 0);
                mac_set_mod(w, WIN_BLOOD_KEY_LEFT_SHIFT,  (mods & 0x0002ul) != 0);
                mac_set_mod(w, WIN_BLOOD_KEY_RIGHT_SHIFT, (mods & 0x0004ul) != 0);
                mac_set_mod(w, WIN_BLOOD_KEY_LEFT_SUPER,  (mods & 0x0008ul) != 0);
                mac_set_mod(w, WIN_BLOOD_KEY_RIGHT_SUPER, (mods & 0x0010ul) != 0);
                mac_set_mod(w, WIN_BLOOD_KEY_LEFT_ALT,    (mods & 0x0020ul) != 0);
                mac_set_mod(w, WIN_BLOOD_KEY_RIGHT_ALT,   (mods & 0x0040ul) != 0);
                mac_set_mod(w, WIN_BLOOD_KEY_CAPS_LOCK,   (mods & 0x10000ul) != 0);
                break;
            }
            default:
                break;
        }
        msg_send_ptr(w->app, sel_registerName("sendEvent:"), ev);
    }

    unsigned long held = msg_send_get_u64((id)objc_getClass("NSEvent"), sel_registerName("pressedMouseButtons"));
    if ((held & 1ul) == 0ul) win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_LEFT_MOUSE, 0);
    if ((held & 2ul) == 0ul) win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_RIGHT_MOUSE, 0);
    if ((held & 4ul) == 0ul) win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MIDDLE_MOUSE, 0);

    NSRect content = msg_send_get_rect(w->view, sel_registerName("frame"));
    if (content.size.width > 0.0 && content.size.height > 0.0) {
        float nw = (float)content.size.width;
        float nh = (float)content.size.height;
        if (nw != w->width || nh != w->height) {
            w->width = nw;
            w->height = nh;
            event_buf_push(&w->events, WIN_BLOOD_EVENT_RESIZED, 0);
        }
    }
    double sc = msg_send_get_d(w->window, sel_registerName("backingScaleFactor"));
    if (sc > 0.0) w->scale = (float)sc;

    NSPoint mp = msg_send_get_pt(w->window, sel_registerName("mouseLocationOutsideOfEventStream"));
    w->mouse_x = (float)mp.x;
    w->mouse_y = (float)mp.y;
    mac_keep_centred(w, 0);

    msg_send_id(w->app, sel_registerName("updateWindows"));
    msg_send_id(pool, sel_registerName("release"));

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
    fill_snapshot((MacWindow *)(uintptr_t)handle, out_snap);
    return 0;
}

uint32_t win_blood_backend(uint64_t handle) {
    return handle ? WIN_BLOOD_BACKEND_COCOA : WIN_BLOOD_BACKEND_AUTO;
}

void win_blood_wake(uint64_t handle) {
    if (!handle) return;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    id pool = msg_send_id(msg_send_id((id)objc_getClass("NSAutoreleasePool"), sel_registerName("alloc")), sel_registerName("init"));
    NSPoint zero = { 0.0, 0.0 };
    id ev = msg_send_app_ev((id)objc_getClass("NSEvent"),
                            sel_registerName("otherEventWithType:location:modifierFlags:timestamp:windowNumber:context:subtype:data1:data2:"),
                            15ul /* NSApplicationDefined */, zero, 0ul, 0.0, 0L, NULL, 0, 0L, 0L);
    if (ev) msg_send_post_ev(w->app, sel_registerName("postEvent:atStart:"), ev, 1);
    msg_send_id(pool, sel_registerName("release"));
}

void win_blood_set_title(uint64_t handle, const char *title) {
    if (!handle) return;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    id pool = msg_send_id(msg_send_id((id)objc_getClass("NSAutoreleasePool"), sel_registerName("alloc")), sel_registerName("init"));
    id s = msg_send_from_cstr((id)objc_getClass("NSString"), sel_registerName("stringWithUTF8String:"), title ? title : "");
    msg_send_ptr(w->window, sel_registerName("setTitle:"), s);
    msg_send_id(pool, sel_registerName("release"));
}

void win_blood_set_size(uint64_t handle, int32_t width, int32_t height) {
    if (!handle || width <= 0 || height <= 0) return;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    NSRect frame = msg_send_get_rect(w->window, sel_registerName("frame"));
    NSRect content = msg_send_get_rect(w->view, sel_registerName("frame"));
    double cw = frame.size.width - content.size.width;
    double ch = frame.size.height - content.size.height;
    double nh = (double)height + ch;
    frame.origin.y += frame.size.height - nh;
    frame.size.width = (double)width + cw;
    frame.size.height = nh;
    msg_send_set_frame(w->window, sel_registerName("setFrame:display:"), frame, 1);
}

void win_blood_set_fullscreen(uint64_t handle, uint32_t on) {
    if (!handle) return;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    unsigned long mask = msg_send_get_u64(w->window, sel_registerName("styleMask"));
    int cur = (mask & (1ul << 14)) != 0ul;
    if (cur != (on != 0u)) {
        msg_send_ptr(w->window, sel_registerName("toggleFullScreen:"), NULL);
    }
}

void win_blood_maximize(uint64_t handle) {
    if (!handle) return;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    if (msg_send_get_bool(w->window, sel_registerName("isZoomed")) == 0) {
        msg_send_ptr(w->window, sel_registerName("zoom:"), NULL);
    }
}

void win_blood_set_minimized(uint64_t handle, uint32_t minimized) {
    if (!handle) return;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    if (minimized) msg_send_ptr(w->window, sel_registerName("miniaturize:"), NULL);
    else msg_send_ptr(w->window, sel_registerName("deminiaturize:"), NULL);
}

void win_blood_set_cursor(uint64_t handle, uint32_t shape) {
    (void)handle;
    id cls = (id)objc_getClass("NSCursor");
    if (!cls) return;
    const char *sel = "arrowCursor";
    switch (shape) {
        case WIN_BLOOD_CURSOR_POINTING_HAND: sel = "pointingHandCursor"; break;
        case WIN_BLOOD_CURSOR_IBEAM:         sel = "IBeamCursor"; break;
        case WIN_BLOOD_CURSOR_CROSSHAIR:     sel = "crosshairCursor"; break;
        case WIN_BLOOD_CURSOR_OPEN_HAND:     sel = "openHandCursor"; break;
        case WIN_BLOOD_CURSOR_CLOSED_HAND:   sel = "closedHandCursor"; break;
        case WIN_BLOOD_CURSOR_RESIZE_H:      sel = "resizeLeftRightCursor"; break;
        case WIN_BLOOD_CURSOR_RESIZE_V:      sel = "resizeUpDownCursor"; break;
        default: break;
    }
    id cur = msg_send_id(cls, sel_registerName(sel));
    if (cur) msg_send_id(cur, sel_registerName("set"));
}

void win_blood_set_pointer_lock(uint64_t handle, uint32_t locked) {
    if (!handle) return;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    int want = (locked != 0u);
    if (want == w->pointer_locked) return;
    w->pointer_locked = want;
    id cursor = (id)objc_getClass("NSCursor");
    if (want) {
        CGSetLocalEventsSuppressionInterval(0.0);
        if (cursor) msg_send_id(cursor, sel_registerName("hide"));
        mac_keep_centred(w, 1);
    } else {
        if (cursor) msg_send_id(cursor, sel_registerName("unhide"));
    }
}

uint64_t win_blood_create_vk_surface(
    uint64_t handle,
    uint64_t vk_instance,
    uint64_t get_instance_proc_addr
) {
    if (!handle || !vk_instance) return 0;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    FnVkGetInstanceProcAddr gipa = (FnVkGetInstanceProcAddr)(uintptr_t)get_instance_proc_addr;
    void *vk_inst = (void *)(uintptr_t)vk_instance;
    void *vk_lib = NULL;
    FnVkCreateSurface create_fn = NULL;
    if (gipa) create_fn = (FnVkCreateSurface)gipa(vk_inst, "vkCreateMetalSurfaceEXT");
    if (!create_fn) {
        vk_lib = dlopen("libvulkan.1.dylib", RTLD_LAZY);
        if (!vk_lib) return 0;
        create_fn = (FnVkCreateSurface)dlsym(vk_lib, "vkCreateMetalSurfaceEXT");
    }
    uint64_t surface = 0;
    if (create_fn) {
        VkMetalSurfaceCreateInfoEXT ci;
        memset(&ci, 0, sizeof(ci));
        ci.sType = 1000217000u; /* VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT */
        ci.pLayer = w->layer;
        if (create_fn(vk_inst, &ci, NULL, &surface) != 0) surface = 0;
    }
    if (vk_lib) dlclose(vk_lib);
    return surface;
}

void win_blood_set_clipboard(uint64_t handle, const uint8_t *text, size_t len) {
    if (!handle) return;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    free(w->clipboard);
    w->clipboard = NULL;
    w->clipboard_len = 0;
    if (!text || len == 0) return;
    w->clipboard = (uint8_t *)malloc(len);
    if (!w->clipboard) return;
    memcpy(w->clipboard, text, len);
    w->clipboard_len = len;
}

uint64_t win_blood_get_clipboard(uint64_t handle, uint8_t *out, size_t max_len) {
    if (!handle) return 0;
    MacWindow *w = (MacWindow *)(uintptr_t)handle;
    if (!out || max_len == 0 || !w->clipboard || w->clipboard_len == 0) {
        return (uint64_t)w->clipboard_len;
    }
    size_t n = w->clipboard_len;
    if (n > max_len) n = max_len;
    memcpy(out, w->clipboard, n);
    return (uint64_t)n;
}

#endif /* __APPLE__ */
