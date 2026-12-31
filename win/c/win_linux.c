#define _GNU_SOURCE
#include "win_abi.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define WIN_MAX_EVENT_QUEUE 512
#define WIN_MAX_TEXT_BUF    1024
#define WIN_MAX_OUTPUTS     8

/* -------------------------------------------------------------------------- */
/* Common event / text helpers                                                */
/* -------------------------------------------------------------------------- */

typedef struct EventBuf {
    WinBloodEvent items[WIN_MAX_EVENT_QUEUE];
    uint32_t count;
} EventBuf;

static void event_buf_clear(EventBuf *b) {
    b->count = 0;
}

static void event_buf_push(EventBuf *b, uint32_t type, uint32_t key) {
    if (type == WIN_BLOOD_EVENT_EMPTY) return;
    if (b->count >= WIN_MAX_EVENT_QUEUE) return;
    b->items[b->count].event_type = type;
    b->items[b->count].key = key;
    b->count++;
}

typedef struct TextBuf {
    uint8_t bytes[WIN_MAX_TEXT_BUF];
    uint32_t len;
} TextBuf;

static void text_buf_clear(TextBuf *t) {
    t->len = 0;
}

static void text_buf_append(TextBuf *t, const char *s, size_t n) {
    if (!s || n == 0) return;
    if (t->len >= WIN_MAX_TEXT_BUF) return;
    size_t avail = (size_t)(WIN_MAX_TEXT_BUF - t->len);
    if (n > avail) n = avail;
    memcpy(t->bytes + t->len, s, n);
    t->len += (uint32_t)n;
}

static void text_buf_append_char(TextBuf *t, char c) {
    text_buf_append(t, &c, 1);
}

/* -------------------------------------------------------------------------- */
/* Scancode (X11/evdev+8) -> unified key ID & US-QWERTY text fallback         */
/* -------------------------------------------------------------------------- */

static uint32_t linux_scancode_to_key(uint32_t sc) {
    switch (sc) {
        /* Special */
        case 9:   return WIN_BLOOD_KEY_ESCAPE;
        case 36:  return WIN_BLOOD_KEY_RETURN;
        case 65:  return WIN_BLOOD_KEY_SPACE;
        case 119: return WIN_BLOOD_KEY_DELETE;
        case 23:  return WIN_BLOOD_KEY_TAB;
        case 22:  return WIN_BLOOD_KEY_BACKSPACE;
        case 118: return WIN_BLOOD_KEY_INSERT;
        case 66:  return WIN_BLOOD_KEY_CAPS_LOCK;
        /* Modifiers */
        case 50:  return WIN_BLOOD_KEY_LEFT_SHIFT;
        case 62:  return WIN_BLOOD_KEY_RIGHT_SHIFT;
        case 37:  return WIN_BLOOD_KEY_LEFT_CTRL;
        case 105: return WIN_BLOOD_KEY_RIGHT_CTRL;
        case 64:  return WIN_BLOOD_KEY_LEFT_ALT;
        case 108: return WIN_BLOOD_KEY_RIGHT_ALT;
        case 133: return WIN_BLOOD_KEY_LEFT_SUPER;
        case 134: return WIN_BLOOD_KEY_RIGHT_SUPER;
        case 135: return WIN_BLOOD_KEY_MENU;
        /* Numbers */
        case 19:  return WIN_BLOOD_KEY_0;
        case 10:  return WIN_BLOOD_KEY_1;
        case 11:  return WIN_BLOOD_KEY_2;
        case 12:  return WIN_BLOOD_KEY_3;
        case 13:  return WIN_BLOOD_KEY_4;
        case 14:  return WIN_BLOOD_KEY_5;
        case 15:  return WIN_BLOOD_KEY_6;
        case 16:  return WIN_BLOOD_KEY_7;
        case 17:  return WIN_BLOOD_KEY_8;
        case 18:  return WIN_BLOOD_KEY_9;
        /* Letters */
        case 38:  return WIN_BLOOD_KEY_A;
        case 56:  return WIN_BLOOD_KEY_B;
        case 54:  return WIN_BLOOD_KEY_C;
        case 40:  return WIN_BLOOD_KEY_D;
        case 26:  return WIN_BLOOD_KEY_E;
        case 41:  return WIN_BLOOD_KEY_F;
        case 42:  return WIN_BLOOD_KEY_G;
        case 43:  return WIN_BLOOD_KEY_H;
        case 31:  return WIN_BLOOD_KEY_I;
        case 44:  return WIN_BLOOD_KEY_J;
        case 45:  return WIN_BLOOD_KEY_K;
        case 46:  return WIN_BLOOD_KEY_L;
        case 58:  return WIN_BLOOD_KEY_M;
        case 57:  return WIN_BLOOD_KEY_N;
        case 32:  return WIN_BLOOD_KEY_O;
        case 33:  return WIN_BLOOD_KEY_P;
        case 24:  return WIN_BLOOD_KEY_Q;
        case 27:  return WIN_BLOOD_KEY_R;
        case 39:  return WIN_BLOOD_KEY_S;
        case 28:  return WIN_BLOOD_KEY_T;
        case 30:  return WIN_BLOOD_KEY_U;
        case 55:  return WIN_BLOOD_KEY_V;
        case 25:  return WIN_BLOOD_KEY_W;
        case 53:  return WIN_BLOOD_KEY_X;
        case 29:  return WIN_BLOOD_KEY_Y;
        case 52:  return WIN_BLOOD_KEY_Z;
        /* Arrows */
        case 113: return WIN_BLOOD_KEY_LEFT_ARROW;
        case 114: return WIN_BLOOD_KEY_RIGHT_ARROW;
        case 111: return WIN_BLOOD_KEY_UP_ARROW;
        case 116: return WIN_BLOOD_KEY_DOWN_ARROW;
        /* Numpad */
        case 77:  return WIN_BLOOD_KEY_NUMLOCK;
        case 90:  return WIN_BLOOD_KEY_NUM_0;
        case 87:  return WIN_BLOOD_KEY_NUM_1;
        case 88:  return WIN_BLOOD_KEY_NUM_2;
        case 89:  return WIN_BLOOD_KEY_NUM_3;
        case 83:  return WIN_BLOOD_KEY_NUM_4;
        case 84:  return WIN_BLOOD_KEY_NUM_5;
        case 85:  return WIN_BLOOD_KEY_NUM_6;
        case 79:  return WIN_BLOOD_KEY_NUM_7;
        case 80:  return WIN_BLOOD_KEY_NUM_8;
        case 81:  return WIN_BLOOD_KEY_NUM_9;
        case 104: return WIN_BLOOD_KEY_KP_RETURN;
        case 86:  return WIN_BLOOD_KEY_KP_ADD;
        case 82:  return WIN_BLOOD_KEY_KP_SUBTRACT;
        case 63:  return WIN_BLOOD_KEY_KP_MULTIPLY;
        case 106: return WIN_BLOOD_KEY_KP_DIVIDE;
        case 91:  return WIN_BLOOD_KEY_KP_DECIMAL;
        /* Function keys */
        case 67:  return WIN_BLOOD_KEY_F1;
        case 68:  return WIN_BLOOD_KEY_F2;
        case 69:  return WIN_BLOOD_KEY_F3;
        case 70:  return WIN_BLOOD_KEY_F4;
        case 71:  return WIN_BLOOD_KEY_F5;
        case 72:  return WIN_BLOOD_KEY_F6;
        case 73:  return WIN_BLOOD_KEY_F7;
        case 74:  return WIN_BLOOD_KEY_F8;
        case 75:  return WIN_BLOOD_KEY_F9;
        case 76:  return WIN_BLOOD_KEY_F10;
        case 95:  return WIN_BLOOD_KEY_F11;
        case 96:  return WIN_BLOOD_KEY_F12;
        case 191: return WIN_BLOOD_KEY_F13;
        case 192: return WIN_BLOOD_KEY_F14;
        case 193: return WIN_BLOOD_KEY_F15;
        case 194: return WIN_BLOOD_KEY_F16;
        case 195: return WIN_BLOOD_KEY_F17;
        case 196: return WIN_BLOOD_KEY_F18;
        case 197: return WIN_BLOOD_KEY_F19;
        case 198: return WIN_BLOOD_KEY_F20;
        /* Navigation */
        case 110: return WIN_BLOOD_KEY_HOME;
        case 115: return WIN_BLOOD_KEY_END;
        case 112: return WIN_BLOOD_KEY_PAGE_UP;
        case 117: return WIN_BLOOD_KEY_PAGE_DOWN;
        /* Punctuation */
        case 20:  return WIN_BLOOD_KEY_MINUS;
        case 21:  return WIN_BLOOD_KEY_EQUALS;
        case 34:  return WIN_BLOOD_KEY_LEFT_BRACKET;
        case 35:  return WIN_BLOOD_KEY_RIGHT_BRACKET;
        case 51:  return WIN_BLOOD_KEY_BACKSLASH;
        case 47:  return WIN_BLOOD_KEY_SEMICOLON;
        case 48:  return WIN_BLOOD_KEY_APOSTROPHE;
        case 49:  return WIN_BLOOD_KEY_GRAVE;
        case 59:  return WIN_BLOOD_KEY_COMMA;
        case 60:  return WIN_BLOOD_KEY_PERIOD;
        case 61:  return WIN_BLOOD_KEY_SLASH;
        /* Lock / system */
        case 78:  return WIN_BLOOD_KEY_SCROLL_LOCK;
        case 127: return WIN_BLOOD_KEY_PAUSE;
        case 107: return WIN_BLOOD_KEY_PRINT_SCREEN;
        default:  return WIN_BLOOD_KEY_EMPTY;
    }
}

static char linux_scancode_to_text(uint32_t sc, int shift) {
    char c = 0;
    switch (sc) {
        case 10: c = '1'; break; case 11: c = '2'; break; case 12: c = '3'; break;
        case 13: c = '4'; break; case 14: c = '5'; break; case 15: c = '6'; break;
        case 16: c = '7'; break; case 17: c = '8'; break; case 18: c = '9'; break;
        case 19: c = '0'; break;
        case 24: c = 'q'; break; case 25: c = 'w'; break; case 26: c = 'e'; break;
        case 27: c = 'r'; break; case 28: c = 't'; break; case 29: c = 'y'; break;
        case 30: c = 'u'; break; case 31: c = 'i'; break; case 32: c = 'o'; break;
        case 33: c = 'p'; break;
        case 38: c = 'a'; break; case 39: c = 's'; break; case 40: c = 'd'; break;
        case 41: c = 'f'; break; case 42: c = 'g'; break; case 43: c = 'h'; break;
        case 44: c = 'j'; break; case 45: c = 'k'; break; case 46: c = 'l'; break;
        case 52: c = 'z'; break; case 53: c = 'x'; break; case 54: c = 'c'; break;
        case 55: c = 'v'; break; case 56: c = 'b'; break; case 57: c = 'n'; break;
        case 58: c = 'm'; break;
        case 20: c = '-'; break; case 21: c = '='; break; case 34: c = '['; break;
        case 35: c = ']'; break; case 47: c = ';'; break; case 48: c = '\''; break;
        case 49: c = '`'; break; case 51: c = '\\'; break; case 59: c = ','; break;
        case 60: c = '.'; break; case 61: c = '/'; break; case 65: c = ' '; break;
        default: return 0;
    }
    if (!shift) return c;
    if (c >= 'a' && c <= 'z') return (char)(c - ('a' - 'A'));
    switch (c) {
        case '1': return '!'; case '2': return '@'; case '3': return '#';
        case '4': return '$'; case '5': return '%'; case '6': return '^';
        case '7': return '&'; case '8': return '*'; case '9': return '(';
        case '0': return ')'; case '-': return '_'; case '=': return '+';
        case '[': return '{'; case ']': return '}'; case ';': return ':';
        case '\'': return '"'; case '`': return '~'; case '\\': return '|';
        case ',': return '<'; case '.': return '>'; case '/': return '?';
        default: return c;
    }
}

/* -------------------------------------------------------------------------- */
/* Optional libxkbcommon dynamic loader                                       */
/* -------------------------------------------------------------------------- */

typedef void *(*FnXkbContextNew)(uint32_t flags);
typedef void (*FnXkbContextUnref)(void *ctx);
typedef void *(*FnXkbKeymapNewFromString)(void *ctx, const char *str, uint32_t fmt, uint32_t flags);
typedef void (*FnXkbKeymapUnref)(void *km);
typedef void *(*FnXkbStateNew)(void *km);
typedef void (*FnXkbStateUnref)(void *st);
typedef int (*FnXkbStateKeyGetUtf8)(void *st, uint32_t key, char *buf, size_t size);
typedef uint32_t (*FnXkbStateUpdateKey)(void *st, uint32_t key, uint32_t dir);
typedef uint32_t (*FnXkbStateUpdateMask)(void *st, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t dep_l, uint32_t lat_l, uint32_t lock_l);

typedef int (*FnXkbX11SetupExtension)(void *conn, uint16_t maj, uint16_t min, uint32_t flags, uint16_t *maj_out, uint16_t *min_out, uint8_t *base_ev, uint8_t *base_err);
typedef int32_t (*FnXkbX11GetCoreKbdDevice)(void *conn);
typedef void *(*FnXkbX11KeymapNewFromDevice)(void *ctx, void *conn, int32_t dev, uint32_t flags);
typedef void *(*FnXkbX11StateNewFromDevice)(void *km, void *conn, int32_t dev);

static struct {
    void *lib;
    void *x11_lib;
    FnXkbContextNew context_new;
    FnXkbContextUnref context_unref;
    FnXkbKeymapNewFromString keymap_new_from_string;
    FnXkbKeymapUnref keymap_unref;
    FnXkbStateNew state_new;
    FnXkbStateUnref state_unref;
    FnXkbStateKeyGetUtf8 state_key_get_utf8;
    FnXkbStateUpdateKey state_update_key;
    FnXkbStateUpdateMask state_update_mask;
    FnXkbX11SetupExtension x11_setup;
    FnXkbX11GetCoreKbdDevice x11_core_kbd;
    FnXkbX11KeymapNewFromDevice x11_keymap_new;
    FnXkbX11StateNewFromDevice x11_state_new;
} g_xkb;

static int xkb_load(void) {
    if (g_xkb.lib) {
        return g_xkb.context_new && g_xkb.keymap_new_from_string && g_xkb.state_key_get_utf8;
    }
    g_xkb.lib = dlopen("libxkbcommon.so.0", RTLD_LAZY);
    if (!g_xkb.lib) return 0;
    g_xkb.context_new = (FnXkbContextNew)dlsym(g_xkb.lib, "xkb_context_new");
    g_xkb.context_unref = (FnXkbContextUnref)dlsym(g_xkb.lib, "xkb_context_unref");
    g_xkb.keymap_new_from_string = (FnXkbKeymapNewFromString)dlsym(g_xkb.lib, "xkb_keymap_new_from_string");
    g_xkb.keymap_unref = (FnXkbKeymapUnref)dlsym(g_xkb.lib, "xkb_keymap_unref");
    g_xkb.state_new = (FnXkbStateNew)dlsym(g_xkb.lib, "xkb_state_new");
    g_xkb.state_unref = (FnXkbStateUnref)dlsym(g_xkb.lib, "xkb_state_unref");
    g_xkb.state_key_get_utf8 = (FnXkbStateKeyGetUtf8)dlsym(g_xkb.lib, "xkb_state_key_get_utf8");
    g_xkb.state_update_key = (FnXkbStateUpdateKey)dlsym(g_xkb.lib, "xkb_state_update_key");
    g_xkb.state_update_mask = (FnXkbStateUpdateMask)dlsym(g_xkb.lib, "xkb_state_update_mask");
    return g_xkb.context_new && g_xkb.keymap_new_from_string && g_xkb.state_key_get_utf8;
}

static int xkb_x11_load(void) {
    if (!xkb_load()) return 0;
    if (g_xkb.x11_lib) {
        return g_xkb.x11_setup && g_xkb.x11_core_kbd && g_xkb.x11_keymap_new && g_xkb.x11_state_new;
    }
    g_xkb.x11_lib = dlopen("libxkbcommon-x11.so.0", RTLD_LAZY);
    if (!g_xkb.x11_lib) return 0;
    g_xkb.x11_setup = (FnXkbX11SetupExtension)dlsym(g_xkb.x11_lib, "xkb_x11_setup_xkb_extension");
    g_xkb.x11_core_kbd = (FnXkbX11GetCoreKbdDevice)dlsym(g_xkb.x11_lib, "xkb_x11_get_core_keyboard_device_id");
    g_xkb.x11_keymap_new = (FnXkbX11KeymapNewFromDevice)dlsym(g_xkb.x11_lib, "xkb_x11_keymap_new_from_device");
    g_xkb.x11_state_new = (FnXkbX11StateNewFromDevice)dlsym(g_xkb.x11_lib, "xkb_x11_state_new_from_device");
    return g_xkb.x11_setup && g_xkb.x11_core_kbd && g_xkb.x11_keymap_new && g_xkb.x11_state_new;
}

static void xkb_append_text(void *state, uint32_t scancode, TextBuf *out) {
    char buf[64];
    int n = g_xkb.state_key_get_utf8(state, scancode, buf, sizeof(buf));
    if (n <= 0 || n >= (int)sizeof(buf)) return;
    if (n == 1 && ((uint8_t)buf[0] < 0x20u || (uint8_t)buf[0] == 0x7fu)) return;
    text_buf_append(out, buf, (size_t)n);
}

static void xkb_free_objects(void *ctx, void *km, void *st) {
    if (st && g_xkb.state_unref) g_xkb.state_unref(st);
    if (km && g_xkb.keymap_unref) g_xkb.keymap_unref(km);
    if (ctx && g_xkb.context_unref) g_xkb.context_unref(ctx);
}

/* -------------------------------------------------------------------------- */
/* Vulkan dynamic surface types                                               */
/* -------------------------------------------------------------------------- */

typedef void *(*FnVkGetInstanceProcAddr)(void *instance, const char *name);
typedef int32_t (*FnVkCreateSurface)(void *instance, const void *info, const void *alloc, uint64_t *surface);

typedef struct VkWaylandSurfaceCreateInfoKHR {
    uint32_t sType;
    const void *pNext;
    uint32_t flags;
    void *display;
    void *surface;
} VkWaylandSurfaceCreateInfoKHR;

typedef struct VkXcbSurfaceCreateInfoKHR {
    uint32_t sType;
    const void *pNext;
    uint32_t flags;
    void *connection;
    uint32_t window;
} VkXcbSurfaceCreateInfoKHR;

/* -------------------------------------------------------------------------- */
/* Unified Linux window wrapper                                               */
/* -------------------------------------------------------------------------- */

typedef struct WaylandState WaylandState;
typedef struct X11State X11State;

typedef struct WinLinux {
    uint32_t backend;
    WaylandState *wl;
    X11State *x11;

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
    float last_mouse_x;
    float last_mouse_y;
    int has_last_mouse;
    float scroll_x;
    float scroll_y;
    int scroll_precise;
    int should_close;
    int is_fullscreen;
    int pointer_locked;

    uint8_t *clipboard;
    size_t clipboard_len;
} WinLinux;

/* -------------------------------------------------------------------------- */
/* Wayland backend (dlopen libwayland-client.so.0)                            */
/* -------------------------------------------------------------------------- */

typedef struct WlArray {
    size_t size;
    size_t alloc;
    void *data;
} WlArray;

typedef struct WlInterface WlInterface;

typedef struct WlMessage {
    const char *name;
    const char *signature;
    const WlInterface **types;
} WlMessage;

struct WlInterface {
    const char *name;
    int version;
    int method_count;
    const WlMessage *methods;
    int event_count;
    const WlMessage *events;
};

#define WL_MARSHAL_FLAG_DESTROY (1u << 0)
#define WL_SHM_FORMAT_ARGB8888  0u
#define WL_SEAT_CAP_POINTER     1u
#define WL_SEAT_CAP_KEYBOARD    2u
#define XKB_KEYMAP_FORMAT_TEXT_V1 1u

typedef void *(*FnWlDisplayConnect)(const char *name);
typedef void (*FnWlDisplayDisconnect)(void *display);
typedef void *(*FnWlProxyMarshalFlags)(void *proxy, uint32_t opcode, const WlInterface *iface, uint32_t version, uint32_t flags, ...);
typedef int (*FnWlProxyAddListener)(void *proxy, void (**impl)(void), void *data);
typedef void (*FnWlProxyDestroy)(void *proxy);
typedef uint32_t (*FnWlProxyGetVersion)(void *proxy);
typedef int (*FnWlDisplayRoundtrip)(void *display);
typedef int (*FnWlDisplayDispatchPending)(void *display);
typedef int (*FnWlDisplayFlush)(void *display);
typedef int (*FnWlDisplayPrepareRead)(void *display);
typedef int (*FnWlDisplayReadEvents)(void *display);
typedef void (*FnWlDisplayCancelRead)(void *display);
typedef int (*FnWlDisplayGetFd)(void *display);

static struct {
    void *lib;
    FnWlDisplayConnect connect;
    FnWlDisplayDisconnect disconnect;
    FnWlProxyMarshalFlags marshal;
    FnWlProxyAddListener add_listener;
    FnWlProxyDestroy proxy_destroy;
    FnWlProxyGetVersion proxy_get_version;
    FnWlDisplayRoundtrip roundtrip;
    FnWlDisplayDispatchPending dispatch_pending;
    FnWlDisplayFlush flush;
    FnWlDisplayPrepareRead prepare_read;
    FnWlDisplayReadEvents read_events;
    FnWlDisplayCancelRead cancel_read;
    FnWlDisplayGetFd get_fd;

    const WlInterface *wl_registry;
    const WlInterface *wl_compositor;
    const WlInterface *wl_surface;
    const WlInterface *wl_output;
    const WlInterface *wl_seat;
    const WlInterface *wl_keyboard;
    const WlInterface *wl_pointer;
    const WlInterface *wl_shm;
    const WlInterface *wl_shm_pool;
    const WlInterface *wl_buffer;
} g_wl;

/* xdg-shell protocol definitions */
static const WlInterface *xdg_positioner_types_create[] = { NULL };
static const WlInterface *xdg_wm_base_get_surface_types[] = { NULL, NULL };
static const WlInterface *xdg_surface_get_toplevel_types[] = { NULL };
static const WlInterface *xdg_surface_get_popup_types[] = { NULL, NULL, NULL };
static const WlInterface *xdg_popup_grab_types[] = { NULL, NULL };
static const WlInterface *xdg_toplevel_set_parent_types[] = { NULL };
static const WlInterface *xdg_toplevel_menu_types[] = { NULL, NULL, NULL, NULL };
static const WlInterface *xdg_toplevel_move_types[] = { NULL, NULL };
static const WlInterface *xdg_toplevel_resize_types[] = { NULL, NULL, NULL };
static const WlInterface *xdg_toplevel_fullscreen_types[] = { NULL };

static const WlMessage xdg_wm_base_methods[] = {
    { "destroy", "", NULL },
    { "create_positioner", "n", xdg_positioner_types_create },
    { "get_xdg_surface", "no", xdg_wm_base_get_surface_types },
    { "pong", "u", NULL },
};
static const WlMessage xdg_wm_base_events[] = {
    { "ping", "u", NULL },
};
static const WlInterface xdg_wm_base_iface = {
    "xdg_wm_base", 6, 4, xdg_wm_base_methods, 1, xdg_wm_base_events
};

static const WlMessage xdg_surface_methods[] = {
    { "destroy", "", NULL },
    { "get_toplevel", "n", xdg_surface_get_toplevel_types },
    { "get_popup", "n?oo", xdg_surface_get_popup_types },
    { "set_window_geometry", "iiii", NULL },
    { "ack_configure", "u", NULL },
};
static const WlMessage xdg_surface_events[] = {
    { "configure", "u", NULL },
};
static const WlInterface xdg_surface_iface = {
    "xdg_surface", 6, 5, xdg_surface_methods, 1, xdg_surface_events
};

static const WlMessage xdg_popup_methods[] = {
    { "destroy", "", NULL },
    { "grab", "oi", xdg_popup_grab_types },
    { "repositioned", "u", NULL },
};
static const WlMessage xdg_popup_events[] = {
    { "configure", "iiii", NULL },
    { "popup_done", "", NULL },
};
static const WlInterface xdg_popup_iface = {
    "xdg_popup", 6, 3, xdg_popup_methods, 2, xdg_popup_events
};

static const WlMessage xdg_toplevel_methods[] = {
    { "destroy", "", NULL },
    { "set_parent", "?o", xdg_toplevel_set_parent_types },
    { "set_title", "s", NULL },
    { "set_app_id", "s", NULL },
    { "show_window_menu", "ouii", xdg_toplevel_menu_types },
    { "move", "ou", xdg_toplevel_move_types },
    { "resize", "ouu", xdg_toplevel_resize_types },
    { "set_max_size", "ii", NULL },
    { "set_min_size", "ii", NULL },
    { "set_maximized", "", NULL },
    { "unset_maximized", "", NULL },
    { "set_fullscreen", "?o", xdg_toplevel_fullscreen_types },
    { "unset_fullscreen", "", NULL },
    { "set_minimized", "", NULL },
};
static const WlMessage xdg_toplevel_events[] = {
    { "configure", "iia", NULL },
    { "close", "", NULL },
    { "configure_bounds", "4ii", NULL },
    { "wm_capabilities", "5a", NULL },
};
static const WlInterface xdg_toplevel_iface = {
    "xdg_toplevel", 6, 14, xdg_toplevel_methods, 4, xdg_toplevel_events
};

static const WlMessage xdg_positioner_methods[] = {
    { "destroy", "", NULL },
    { "set_size", "ii", NULL },
    { "set_anchor_rect", "iiii", NULL },
    { "set_anchor", "u", NULL },
    { "set_gravity", "u", NULL },
    { "set_constraint_adjustment", "u", NULL },
    { "set_offset", "ii", NULL },
    { "set_reactive", "", NULL },
    { "set_parent_size", "ii", NULL },
    { "set_parent_configure", "u", NULL },
};
static const WlInterface xdg_positioner_iface = {
    "xdg_positioner", 6, 10, xdg_positioner_methods, 0, NULL
};

/* cursor-shape-v1 */
static const WlInterface *cursor_shape_get_pointer_types[] = { NULL, NULL };
static const WlMessage cursor_shape_manager_methods[] = {
    { "destroy", "", NULL },
    { "get_pointer", "no", cursor_shape_get_pointer_types },
    { "get_tablet_tool_v2", "no", NULL },
};
static const WlInterface wp_cursor_shape_manager_iface = {
    "wp_cursor_shape_manager_v1", 1, 3, cursor_shape_manager_methods, 0, NULL
};
static const WlMessage cursor_shape_device_methods[] = {
    { "destroy", "", NULL },
    { "set_shape", "uu", NULL },
};
static const WlInterface wp_cursor_shape_device_iface = {
    "wp_cursor_shape_device_v1", 1, 2, cursor_shape_device_methods, 0, NULL
};

/* viewporter */
static const WlInterface *viewport_get_types[] = { NULL, NULL };
static const WlMessage viewporter_methods[] = {
    { "destroy", "", NULL },
    { "get_viewport", "no", viewport_get_types },
};
static const WlInterface wp_viewporter_iface = {
    "wp_viewporter", 1, 2, viewporter_methods, 0, NULL
};
static const WlMessage viewport_methods[] = {
    { "destroy", "", NULL },
    { "set_source", "ffff", NULL },
    { "set_destination", "ii", NULL },
};
static const WlInterface wp_viewport_iface = {
    "wp_viewport", 1, 3, viewport_methods, 0, NULL
};

/* zxdg_decoration_manager_v1 */
static const WlInterface *decoration_get_toplevel_types[] = { NULL, NULL };
static const WlMessage decoration_manager_methods[] = {
    { "destroy", "", NULL },
    { "get_toplevel_decoration", "no", decoration_get_toplevel_types },
};
static const WlInterface zxdg_decoration_manager_iface = {
    "zxdg_decoration_manager_v1", 1, 2, decoration_manager_methods, 0, NULL
};
static const WlMessage toplevel_decoration_methods[] = {
    { "destroy", "", NULL },
    { "set_mode", "u", NULL },
    { "unset_mode", "", NULL },
};
static const WlMessage toplevel_decoration_events[] = {
    { "configure", "u", NULL },
};
static const WlInterface zxdg_toplevel_decoration_iface = {
    "zxdg_toplevel_decoration_v1", 1, 3, toplevel_decoration_methods, 1, toplevel_decoration_events
};

/* pointer-constraints-v1 & relative-pointer-v1 */
static const WlInterface *constraints_lock_types[] = { NULL, NULL, NULL, NULL };
static const WlInterface *constraints_confine_types[] = { NULL, NULL, NULL, NULL };
static const WlMessage pointer_constraints_methods[] = {
    { "destroy", "", NULL },
    { "lock_pointer", "noo?ou", constraints_lock_types },
    { "confine_pointer", "noo?ou", constraints_confine_types },
};
static const WlInterface zwp_pointer_constraints_iface = {
    "zwp_pointer_constraints_v1", 1, 3, pointer_constraints_methods, 0, NULL
};
static const WlMessage locked_pointer_methods[] = {
    { "destroy", "", NULL },
    { "set_cursor_position_hint", "ff", NULL },
    { "set_region", "?o", NULL },
};
static const WlMessage locked_pointer_events[] = {
    { "locked", "", NULL },
    { "unlocked", "", NULL },
};
static const WlInterface zwp_locked_pointer_iface = {
    "zwp_locked_pointer_v1", 1, 3, locked_pointer_methods, 2, locked_pointer_events
};
static const WlInterface *relative_get_pointer_types[] = { NULL, NULL };
static const WlMessage relative_manager_methods[] = {
    { "destroy", "", NULL },
    { "get_relative_pointer", "no", relative_get_pointer_types },
};
static const WlInterface zwp_relative_pointer_manager_iface = {
    "zwp_relative_pointer_manager_v1", 1, 2, relative_manager_methods, 0, NULL
};
static const WlMessage relative_pointer_methods[] = {
    { "destroy", "", NULL },
};
static const WlMessage relative_pointer_events[] = {
    { "relative_motion", "uuffff", NULL },
};
static const WlInterface zwp_relative_pointer_iface = {
    "zwp_relative_pointer_v1", 1, 1, relative_pointer_methods, 1, relative_pointer_events
};

static void wl_init_type_arrays(void) {
    xdg_positioner_types_create[0] = &xdg_positioner_iface;
    xdg_wm_base_get_surface_types[0] = &xdg_surface_iface;
    xdg_wm_base_get_surface_types[1] = g_wl.wl_surface;
    xdg_surface_get_toplevel_types[0] = &xdg_toplevel_iface;
    xdg_surface_get_popup_types[0] = &xdg_popup_iface;
    xdg_surface_get_popup_types[1] = NULL;
    xdg_surface_get_popup_types[2] = &xdg_positioner_iface;
    xdg_toplevel_set_parent_types[0] = &xdg_toplevel_iface;

    cursor_shape_get_pointer_types[0] = &wp_cursor_shape_device_iface;
    cursor_shape_get_pointer_types[1] = g_wl.wl_pointer;

    viewport_get_types[0] = &wp_viewport_iface;
    viewport_get_types[1] = g_wl.wl_surface;

    decoration_get_toplevel_types[0] = &zxdg_toplevel_decoration_iface;
    decoration_get_toplevel_types[1] = &xdg_toplevel_iface;

    constraints_lock_types[0] = &zwp_locked_pointer_iface;
    constraints_lock_types[1] = g_wl.wl_surface;
    constraints_lock_types[2] = g_wl.wl_pointer;
    constraints_lock_types[3] = NULL;

    constraints_confine_types[0] = NULL;
    constraints_confine_types[1] = g_wl.wl_surface;
    constraints_confine_types[2] = g_wl.wl_pointer;
    constraints_confine_types[3] = NULL;

    relative_get_pointer_types[0] = &zwp_relative_pointer_iface;
    relative_get_pointer_types[1] = g_wl.wl_pointer;
}

static int wl_load(void) {
    if (g_wl.lib) return 1;
    void *lib = dlopen("libwayland-client.so.0", RTLD_LAZY);
    if (!lib) return 0;

    g_wl.lib = lib;
    g_wl.connect = (FnWlDisplayConnect)dlsym(lib, "wl_display_connect");
    g_wl.disconnect = (FnWlDisplayDisconnect)dlsym(lib, "wl_display_disconnect");
    g_wl.marshal = (FnWlProxyMarshalFlags)dlsym(lib, "wl_proxy_marshal_flags");
    g_wl.add_listener = (FnWlProxyAddListener)dlsym(lib, "wl_proxy_add_listener");
    g_wl.proxy_destroy = (FnWlProxyDestroy)dlsym(lib, "wl_proxy_destroy");
    g_wl.proxy_get_version = (FnWlProxyGetVersion)dlsym(lib, "wl_proxy_get_version");
    g_wl.roundtrip = (FnWlDisplayRoundtrip)dlsym(lib, "wl_display_roundtrip");
    g_wl.dispatch_pending = (FnWlDisplayDispatchPending)dlsym(lib, "wl_display_dispatch_pending");
    g_wl.flush = (FnWlDisplayFlush)dlsym(lib, "wl_display_flush");
    g_wl.prepare_read = (FnWlDisplayPrepareRead)dlsym(lib, "wl_display_prepare_read");
    g_wl.read_events = (FnWlDisplayReadEvents)dlsym(lib, "wl_display_read_events");
    g_wl.cancel_read = (FnWlDisplayCancelRead)dlsym(lib, "wl_display_cancel_read");
    g_wl.get_fd = (FnWlDisplayGetFd)dlsym(lib, "wl_display_get_fd");

    g_wl.wl_registry = (const WlInterface *)dlsym(lib, "wl_registry_interface");
    g_wl.wl_compositor = (const WlInterface *)dlsym(lib, "wl_compositor_interface");
    g_wl.wl_surface = (const WlInterface *)dlsym(lib, "wl_surface_interface");
    g_wl.wl_output = (const WlInterface *)dlsym(lib, "wl_output_interface");
    g_wl.wl_seat = (const WlInterface *)dlsym(lib, "wl_seat_interface");
    g_wl.wl_keyboard = (const WlInterface *)dlsym(lib, "wl_keyboard_interface");
    g_wl.wl_pointer = (const WlInterface *)dlsym(lib, "wl_pointer_interface");
    g_wl.wl_shm = (const WlInterface *)dlsym(lib, "wl_shm_interface");
    g_wl.wl_shm_pool = (const WlInterface *)dlsym(lib, "wl_shm_pool_interface");
    g_wl.wl_buffer = (const WlInterface *)dlsym(lib, "wl_buffer_interface");

    if (!g_wl.connect || !g_wl.disconnect || !g_wl.marshal || !g_wl.add_listener ||
        !g_wl.proxy_destroy || !g_wl.proxy_get_version || !g_wl.roundtrip ||
        !g_wl.dispatch_pending || !g_wl.flush || !g_wl.prepare_read ||
        !g_wl.read_events || !g_wl.cancel_read || !g_wl.get_fd ||
        !g_wl.wl_registry || !g_wl.wl_compositor || !g_wl.wl_surface ||
        !g_wl.wl_seat || !g_wl.wl_keyboard || !g_wl.wl_pointer) {
        dlclose(lib);
        memset(&g_wl, 0, sizeof(g_wl));
        return 0;
    }

    wl_init_type_arrays();
    return 1;
}

static int wl_available(void) {
    if (!wl_load()) return 0;
    void *dpy = g_wl.connect(NULL);
    if (!dpy) return 0;
    g_wl.disconnect(dpy);
    return 1;
}

struct WaylandState {
    WinLinux *owner;
    void *display;
    void *registry;
    void *compositor;
    void *surface;
    void *wm_base;
    void *seat;
    void *keyboard;
    void *pointer;
    void *shm;
    void *buffer;
    void *xdg_surface;
    void *xdg_toplevel;
    void *decoration_manager;
    void *toplevel_decoration;
    void *viewporter;
    void *viewport;
    void *cursor_shape_manager;
    void *cursor_shape_device;
    void *pointer_constraints;
    void *relative_pointer_manager;
    void *locked_pointer;
    void *relative_pointer;
    void *outputs[WIN_MAX_OUTPUTS];
    int output_count;

    void *xkb_ctx;
    void *xkb_keymap;
    void *xkb_state;

    int wake_read;
    int wake_write;

    int32_t width;
    int32_t height;
    int32_t surface_width;
    int32_t surface_height;
    int32_t buffer_scale;
    int resize_preview;
    uint32_t pointer_serial;
    double raw_mouse_x;
    double raw_mouse_y;
    double rel_dx;
    double rel_dy;
};

static double wl_fixed_to_double(int32_t f) {
    return (double)f / 256.0;
}

static void wl_surface_commit(void *surface) {
    if (!surface) return;
    g_wl.marshal(surface, 6, NULL, g_wl.proxy_get_version(surface), 0);
}

static void *wl_registry_bind(void *registry, uint32_t name, const WlInterface *iface, uint32_t ver) {
    return g_wl.marshal(registry, 0, iface, ver, 0, name, iface->name, ver, NULL);
}

static void wl_noop(void) {}

static void wl_wm_base_ping(void *data, void *wm_base, uint32_t serial) {
    (void)data;
    g_wl.marshal(wm_base, 3, NULL, g_wl.proxy_get_version(wm_base), 0, serial);
}

static void (*wl_wm_base_listener[])(void) = {
    (void (*)(void))wl_wm_base_ping
};

static void wl_xdg_surface_configure(void *data, void *xdg_surface, uint32_t serial) {
    WaylandState *ws = (WaylandState *)data;
    g_wl.marshal(xdg_surface, 4, NULL, g_wl.proxy_get_version(xdg_surface), 0, serial);
    if (ws->resize_preview && ws->surface) {
        wl_surface_commit(ws->surface);
    }
}

static void (*wl_xdg_surface_listener[])(void) = {
    (void (*)(void))wl_xdg_surface_configure
};

static void wl_xdg_toplevel_configure(void *data, void *toplevel, int32_t w, int32_t h, WlArray *states) {
    (void)toplevel;
    WaylandState *ws = (WaylandState *)data;
    int dragging = 0;
    if (states && states->data) {
        const uint32_t *entries = (const uint32_t *)states->data;
        size_t n = states->size / 4;
        for (size_t i = 0; i < n; i++) {
            if (entries[i] == 3u) dragging = 1; /* resizing */
        }
    }
    if (w > 0) ws->surface_width = w;
    if (h > 0) ws->surface_height = h;
    ws->resize_preview = dragging && (ws->viewport != NULL);
    if (!ws->resize_preview) {
        int resized = (ws->width != ws->surface_width || ws->height != ws->surface_height);
        ws->width = ws->surface_width;
        ws->height = ws->surface_height;
        ws->owner->width = (float)ws->width;
        ws->owner->height = (float)ws->height;
        if (resized) {
            event_buf_push(&ws->owner->events, WIN_BLOOD_EVENT_RESIZED, 0);
        }
    }
    if (ws->viewport && ws->surface_width > 0 && ws->surface_height > 0) {
        g_wl.marshal(ws->viewport, 2, NULL, 1, 0, ws->surface_width, ws->surface_height);
    }
    if (ws->xdg_surface && ws->surface_width > 0 && ws->surface_height > 0) {
        g_wl.marshal(ws->xdg_surface, 3, NULL, g_wl.proxy_get_version(ws->xdg_surface),
                     0, 0, 0, ws->surface_width, ws->surface_height);
    }
}

static void wl_xdg_toplevel_close(void *data, void *toplevel) {
    (void)toplevel;
    WaylandState *ws = (WaylandState *)data;
    ws->owner->should_close = 1;
    event_buf_push(&ws->owner->events, WIN_BLOOD_EVENT_QUIT, 0);
}

static void wl_xdg_toplevel_bounds(void *data, void *toplevel, int32_t w, int32_t h) {
    (void)data; (void)toplevel; (void)w; (void)h;
}

static void wl_xdg_toplevel_caps(void *data, void *toplevel, WlArray *caps) {
    (void)data; (void)toplevel; (void)caps;
}

static void (*wl_xdg_toplevel_listener[])(void) = {
    (void (*)(void))wl_xdg_toplevel_configure,
    (void (*)(void))wl_xdg_toplevel_close,
    (void (*)(void))wl_xdg_toplevel_bounds,
    (void (*)(void))wl_xdg_toplevel_caps
};

static void wl_decoration_configure(void *data, void *deco, uint32_t mode) {
    (void)data; (void)deco; (void)mode;
}

static void (*wl_decoration_listener[])(void) = {
    (void (*)(void))wl_decoration_configure
};

static void wl_kb_keymap(void *data, void *kb, uint32_t fmt, int32_t fd, uint32_t size) {
    (void)kb;
    WaylandState *ws = (WaylandState *)data;
    if (fmt != XKB_KEYMAP_FORMAT_TEXT_V1 || !xkb_load() || size == 0) {
        close(fd);
        return;
    }
    char *map = (char *)mmap(NULL, (size_t)size, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return;

    if (!ws->xkb_ctx) ws->xkb_ctx = g_xkb.context_new(0);
    void *km = ws->xkb_ctx ? g_xkb.keymap_new_from_string(ws->xkb_ctx, map, XKB_KEYMAP_FORMAT_TEXT_V1, 0) : NULL;
    munmap(map, (size_t)size);
    if (!km) return;

    if (ws->xkb_state && g_xkb.state_unref) g_xkb.state_unref(ws->xkb_state);
    if (ws->xkb_keymap && g_xkb.keymap_unref) g_xkb.keymap_unref(ws->xkb_keymap);
    ws->xkb_keymap = km;
    ws->xkb_state = g_xkb.state_new(km);
}

static void wl_kb_enter(void *data, void *kb, uint32_t serial, void *surface, WlArray *keys) {
    (void)data; (void)kb; (void)serial; (void)surface; (void)keys;
}

static void wl_kb_leave(void *data, void *kb, uint32_t serial, void *surface) {
    (void)data; (void)kb; (void)serial; (void)surface;
}

static void wl_kb_key(void *data, void *kb, uint32_t serial, uint32_t time, uint32_t key, uint32_t state) {
    (void)kb; (void)serial; (void)time;
    WaylandState *ws = (WaylandState *)data;
    uint32_t sc = key + 8u;
    uint32_t k = linux_scancode_to_key(sc);
    int down = (state != 0u);
    if (k != WIN_BLOOD_KEY_EMPTY) {
        win_blood_key_set(&ws->owner->pressed_lo, &ws->owner->pressed_hi, k, down);
        event_buf_push(&ws->owner->events,
                       down ? WIN_BLOOD_EVENT_KEY_PRESSED : WIN_BLOOD_EVENT_KEY_RELEASED,
                       k);
    }
    if (down) {
        if (ws->xkb_state) {
            xkb_append_text(ws->xkb_state, sc, &ws->owner->text);
        } else {
            int shift = win_blood_key_get(ws->owner->pressed_lo, ws->owner->pressed_hi, WIN_BLOOD_KEY_LEFT_SHIFT) ||
                        win_blood_key_get(ws->owner->pressed_lo, ws->owner->pressed_hi, WIN_BLOOD_KEY_RIGHT_SHIFT);
            char c = linux_scancode_to_text(sc, shift);
            if (c != 0) text_buf_append_char(&ws->owner->text, c);
        }
    }
}

static void wl_kb_mods(void *data, void *kb, uint32_t serial, uint32_t dep, uint32_t lat, uint32_t lock, uint32_t group) {
    (void)kb; (void)serial;
    WaylandState *ws = (WaylandState *)data;
    if (ws->xkb_state && g_xkb.state_update_mask) {
        g_xkb.state_update_mask(ws->xkb_state, dep, lat, lock, 0, 0, group);
    }
}

static void wl_kb_repeat(void *data, void *kb, int32_t rate, int32_t delay) {
    (void)data; (void)kb; (void)rate; (void)delay;
}

static void (*wl_keyboard_listener[])(void) = {
    (void (*)(void))wl_kb_keymap,
    (void (*)(void))wl_kb_enter,
    (void (*)(void))wl_kb_leave,
    (void (*)(void))wl_kb_key,
    (void (*)(void))wl_kb_mods,
    (void (*)(void))wl_kb_repeat
};

static void wl_ptr_enter(void *data, void *ptr, uint32_t serial, void *surface, int32_t x, int32_t y) {
    (void)ptr; (void)surface;
    WaylandState *ws = (WaylandState *)data;
    ws->pointer_serial = serial;
    ws->raw_mouse_x = wl_fixed_to_double(x);
    ws->raw_mouse_y = wl_fixed_to_double(y);
}

static void wl_ptr_leave(void *data, void *ptr, uint32_t serial, void *surface) {
    (void)data; (void)ptr; (void)serial; (void)surface;
}

static void wl_ptr_motion(void *data, void *ptr, uint32_t time, int32_t x, int32_t y) {
    (void)ptr; (void)time;
    WaylandState *ws = (WaylandState *)data;
    ws->raw_mouse_x = wl_fixed_to_double(x);
    ws->raw_mouse_y = wl_fixed_to_double(y);
    event_buf_push(&ws->owner->events, WIN_BLOOD_EVENT_MOUSE_MOTION, 0);
}

static void wl_ptr_button(void *data, void *ptr, uint32_t serial, uint32_t time, uint32_t button, uint32_t state) {
    (void)ptr; (void)serial; (void)time;
    WaylandState *ws = (WaylandState *)data;
    uint32_t k = WIN_BLOOD_KEY_EMPTY;
    switch (button) {
        case 272: k = WIN_BLOOD_KEY_LEFT_MOUSE; break;
        case 273: k = WIN_BLOOD_KEY_RIGHT_MOUSE; break;
        case 274: k = WIN_BLOOD_KEY_MIDDLE_MOUSE; break;
        case 275: k = WIN_BLOOD_KEY_MOUSE_4; break;
        case 276: k = WIN_BLOOD_KEY_MOUSE_5; break;
        default: return;
    }
    int down = (state != 0u);
    win_blood_key_set(&ws->owner->pressed_lo, &ws->owner->pressed_hi, k, down);
    event_buf_push(&ws->owner->events,
                   down ? WIN_BLOOD_EVENT_MOUSE_PRESSED : WIN_BLOOD_EVENT_MOUSE_RELEASED,
                   k);
}

static void wl_ptr_axis(void *data, void *ptr, uint32_t time, uint32_t axis, int32_t value) {
    (void)ptr; (void)time;
    if (value == 0) return;
    WaylandState *ws = (WaylandState *)data;
    double amount = wl_fixed_to_double(value);
    if (axis == 1u) {
        ws->owner->scroll_x += (float)amount;
    } else {
        ws->owner->scroll_y -= (float)amount;
        win_blood_key_set(&ws->owner->pressed_lo, &ws->owner->pressed_hi,
                          amount < 0.0 ? WIN_BLOOD_KEY_MOUSE_SCROLL_UP : WIN_BLOOD_KEY_MOUSE_SCROLL_DOWN,
                          1);
    }
}

static void wl_ptr_axis_source(void *data, void *ptr, uint32_t source) {
    (void)ptr;
    WaylandState *ws = (WaylandState *)data;
    if (source == 1u || source == 2u) ws->owner->scroll_precise = 1;
}

static void (*wl_pointer_listener[])(void) = {
    (void (*)(void))wl_ptr_enter,
    (void (*)(void))wl_ptr_leave,
    (void (*)(void))wl_ptr_motion,
    (void (*)(void))wl_ptr_button,
    (void (*)(void))wl_ptr_axis,
    wl_noop,
    (void (*)(void))wl_ptr_axis_source,
    wl_noop,
    wl_noop,
    wl_noop,
    wl_noop
};

static void wl_seat_caps(void *data, void *seat, uint32_t caps) {
    WaylandState *ws = (WaylandState *)data;
    uint32_t ver = g_wl.proxy_get_version(seat);
    if ((caps & WL_SEAT_CAP_KEYBOARD) && !ws->keyboard) {
        ws->keyboard = g_wl.marshal(seat, 1, g_wl.wl_keyboard, ver, 0, NULL);
        if (ws->keyboard) g_wl.add_listener(ws->keyboard, wl_keyboard_listener, ws);
    }
    if ((caps & WL_SEAT_CAP_POINTER) && !ws->pointer) {
        ws->pointer = g_wl.marshal(seat, 0, g_wl.wl_pointer, ver, 0, NULL);
        if (ws->pointer) g_wl.add_listener(ws->pointer, wl_pointer_listener, ws);
    }
}

static void wl_seat_name(void *data, void *seat, const char *name) {
    (void)data; (void)seat; (void)name;
}

static void (*wl_seat_listener[])(void) = {
    (void (*)(void))wl_seat_caps,
    (void (*)(void))wl_seat_name
};

static void wl_output_scale(void *data, void *output, int32_t factor) {
    (void)output;
    WaylandState *ws = (WaylandState *)data;
    if (factor > ws->buffer_scale) ws->buffer_scale = factor;
}

static void (*wl_output_listener[])(void) = {
    wl_noop,
    wl_noop,
    wl_noop,
    (void (*)(void))wl_output_scale,
    wl_noop,
    wl_noop
};

static void wl_locked_cb(void *data, void *lp) {
    (void)lp;
    WaylandState *ws = (WaylandState *)data;
    ws->owner->pointer_locked = 1;
}

static void wl_unlocked_cb(void *data, void *lp) {
    (void)lp;
    WaylandState *ws = (WaylandState *)data;
    ws->owner->pointer_locked = 0;
}

static void (*wl_locked_listener[])(void) = {
    (void (*)(void))wl_locked_cb,
    (void (*)(void))wl_unlocked_cb
};

static void wl_rel_motion_cb(void *data, void *rp, uint32_t hi, uint32_t lo, int32_t dx, int32_t dy, int32_t dx_raw, int32_t dy_raw) {
    (void)rp; (void)hi; (void)lo; (void)dx_raw; (void)dy_raw;
    WaylandState *ws = (WaylandState *)data;
    ws->rel_dx += wl_fixed_to_double(dx);
    ws->rel_dy += wl_fixed_to_double(dy);
}

static void (*wl_rel_listener[])(void) = {
    (void (*)(void))wl_rel_motion_cb
};

static void wl_registry_global(void *data, void *registry, uint32_t name, const char *iface, uint32_t ver) {
    WaylandState *ws = (WaylandState *)data;
    if (strcmp(iface, "wl_compositor") == 0) {
        uint32_t v = ver > 4u ? 4u : ver;
        ws->compositor = wl_registry_bind(registry, name, g_wl.wl_compositor, v);
        if (ws->compositor) {
            ws->surface = g_wl.marshal(ws->compositor, 0, g_wl.wl_surface, v, 0, NULL);
        }
    } else if (strcmp(iface, "xdg_wm_base") == 0) {
        uint32_t v = ver > 6u ? 6u : ver;
        ws->wm_base = wl_registry_bind(registry, name, &xdg_wm_base_iface, v);
        if (ws->wm_base) g_wl.add_listener(ws->wm_base, wl_wm_base_listener, ws);
    } else if (strcmp(iface, "wl_shm") == 0 && g_wl.wl_shm) {
        ws->shm = wl_registry_bind(registry, name, g_wl.wl_shm, 1u);
    } else if (strcmp(iface, "wl_seat") == 0) {
        uint32_t v = ver > 7u ? 7u : ver;
        ws->seat = wl_registry_bind(registry, name, g_wl.wl_seat, v);
        if (ws->seat) g_wl.add_listener(ws->seat, wl_seat_listener, ws);
    } else if (strcmp(iface, "wp_cursor_shape_manager_v1") == 0) {
        ws->cursor_shape_manager = wl_registry_bind(registry, name, &wp_cursor_shape_manager_iface, 1u);
    } else if (strcmp(iface, "zxdg_decoration_manager_v1") == 0) {
        ws->decoration_manager = wl_registry_bind(registry, name, &zxdg_decoration_manager_iface, 1u);
    } else if (strcmp(iface, "wp_viewporter") == 0) {
        ws->viewporter = wl_registry_bind(registry, name, &wp_viewporter_iface, 1u);
    } else if (strcmp(iface, "zwp_pointer_constraints_v1") == 0) {
        ws->pointer_constraints = wl_registry_bind(registry, name, &zwp_pointer_constraints_iface, 1u);
    } else if (strcmp(iface, "zwp_relative_pointer_manager_v1") == 0) {
        ws->relative_pointer_manager = wl_registry_bind(registry, name, &zwp_relative_pointer_manager_iface, 1u);
    } else if (strcmp(iface, "wl_output") == 0 && g_wl.wl_output) {
        uint32_t v = ver > 4u ? 4u : ver;
        void *out = wl_registry_bind(registry, name, g_wl.wl_output, v);
        if (out) {
            g_wl.add_listener(out, wl_output_listener, ws);
            if (ws->output_count < WIN_MAX_OUTPUTS) {
                ws->outputs[ws->output_count++] = out;
            } else {
                g_wl.proxy_destroy(out);
            }
        }
    }
}

static void wl_registry_remove(void *data, void *registry, uint32_t name) {
    (void)data; (void)registry; (void)name;
}

static void (*wl_registry_listener[])(void) = {
    (void (*)(void))wl_registry_global,
    (void (*)(void))wl_registry_remove
};

static uint32_t wl_cursor_shape_id(uint32_t shape) {
    switch (shape) {
        case WIN_BLOOD_CURSOR_ARROW:         return 1u;
        case WIN_BLOOD_CURSOR_POINTING_HAND: return 4u;
        case WIN_BLOOD_CURSOR_IBEAM:         return 9u;
        case WIN_BLOOD_CURSOR_CROSSHAIR:     return 8u;
        case WIN_BLOOD_CURSOR_OPEN_HAND:     return 16u;
        case WIN_BLOOD_CURSOR_CLOSED_HAND:   return 17u;
        case WIN_BLOOD_CURSOR_RESIZE_H:      return 26u;
        case WIN_BLOOD_CURSOR_RESIZE_V:      return 27u;
        default:                             return 1u;
    }
}

static void wl_set_pointer_lock(WaylandState *ws, int locked) {
    if (!locked) {
        if (ws->relative_pointer) {
            g_wl.marshal(ws->relative_pointer, 0, NULL, g_wl.proxy_get_version(ws->relative_pointer), WL_MARSHAL_FLAG_DESTROY);
            ws->relative_pointer = NULL;
        }
        if (ws->locked_pointer) {
            g_wl.marshal(ws->locked_pointer, 0, NULL, g_wl.proxy_get_version(ws->locked_pointer), WL_MARSHAL_FLAG_DESTROY);
            ws->locked_pointer = NULL;
        }
        ws->owner->pointer_locked = 0;
        ws->rel_dx = 0.0;
        ws->rel_dy = 0.0;
        return;
    }
    if (ws->locked_pointer || !ws->pointer_constraints || !ws->relative_pointer_manager || !ws->pointer || !ws->surface) {
        return;
    }
    ws->locked_pointer = g_wl.marshal(ws->pointer_constraints, 1, &zwp_locked_pointer_iface,
                                      g_wl.proxy_get_version(ws->pointer_constraints), 0,
                                      NULL, ws->surface, ws->pointer, NULL, 1u);
    if (!ws->locked_pointer) return;
    g_wl.add_listener(ws->locked_pointer, wl_locked_listener, ws);

    ws->relative_pointer = g_wl.marshal(ws->relative_pointer_manager, 1, &zwp_relative_pointer_iface,
                                        g_wl.proxy_get_version(ws->relative_pointer_manager), 0,
                                        NULL, ws->pointer);
    if (!ws->relative_pointer) {
        wl_set_pointer_lock(ws, 0);
        return;
    }
    g_wl.add_listener(ws->relative_pointer, wl_rel_listener, ws);
    g_wl.flush(ws->display);
}

static void wl_destroy(WaylandState *ws) {
    if (!ws) return;
    wl_set_pointer_lock(ws, 0);
    if (ws->viewport) g_wl.marshal(ws->viewport, 0, NULL, 1, WL_MARSHAL_FLAG_DESTROY);
    if (ws->viewporter) g_wl.marshal(ws->viewporter, 0, NULL, 1, WL_MARSHAL_FLAG_DESTROY);
    if (ws->relative_pointer_manager) {
        g_wl.marshal(ws->relative_pointer_manager, 0, NULL, g_wl.proxy_get_version(ws->relative_pointer_manager), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->pointer_constraints) {
        g_wl.marshal(ws->pointer_constraints, 0, NULL, g_wl.proxy_get_version(ws->pointer_constraints), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->cursor_shape_device) {
        g_wl.marshal(ws->cursor_shape_device, 0, NULL, g_wl.proxy_get_version(ws->cursor_shape_device), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->cursor_shape_manager) {
        g_wl.marshal(ws->cursor_shape_manager, 0, NULL, g_wl.proxy_get_version(ws->cursor_shape_manager), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->toplevel_decoration) {
        g_wl.marshal(ws->toplevel_decoration, 0, NULL, g_wl.proxy_get_version(ws->toplevel_decoration), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->decoration_manager) {
        g_wl.marshal(ws->decoration_manager, 0, NULL, g_wl.proxy_get_version(ws->decoration_manager), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->buffer) {
        g_wl.marshal(ws->buffer, 0, NULL, g_wl.proxy_get_version(ws->buffer), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->xdg_toplevel) {
        g_wl.marshal(ws->xdg_toplevel, 0, NULL, g_wl.proxy_get_version(ws->xdg_toplevel), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->xdg_surface) {
        g_wl.marshal(ws->xdg_surface, 0, NULL, g_wl.proxy_get_version(ws->xdg_surface), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->surface) {
        g_wl.marshal(ws->surface, 0, NULL, g_wl.proxy_get_version(ws->surface), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->keyboard) {
        if (g_wl.proxy_get_version(ws->keyboard) >= 3u) {
            g_wl.marshal(ws->keyboard, 0, NULL, g_wl.proxy_get_version(ws->keyboard), WL_MARSHAL_FLAG_DESTROY);
        } else {
            g_wl.proxy_destroy(ws->keyboard);
        }
    }
    if (ws->pointer) {
        if (g_wl.proxy_get_version(ws->pointer) >= 3u) {
            g_wl.marshal(ws->pointer, 1, NULL, g_wl.proxy_get_version(ws->pointer), WL_MARSHAL_FLAG_DESTROY);
        } else {
            g_wl.proxy_destroy(ws->pointer);
        }
    }
    if (ws->seat) {
        if (g_wl.proxy_get_version(ws->seat) >= 5u) {
            g_wl.marshal(ws->seat, 3, NULL, g_wl.proxy_get_version(ws->seat), WL_MARSHAL_FLAG_DESTROY);
        } else {
            g_wl.proxy_destroy(ws->seat);
        }
    }
    for (int i = 0; i < ws->output_count; i++) {
        if (!ws->outputs[i]) continue;
        if (g_wl.proxy_get_version(ws->outputs[i]) >= 3u) {
            g_wl.marshal(ws->outputs[i], 0, NULL, g_wl.proxy_get_version(ws->outputs[i]), WL_MARSHAL_FLAG_DESTROY);
        } else {
            g_wl.proxy_destroy(ws->outputs[i]);
        }
    }
    if (ws->shm) g_wl.proxy_destroy(ws->shm);
    if (ws->wm_base) {
        g_wl.marshal(ws->wm_base, 0, NULL, g_wl.proxy_get_version(ws->wm_base), WL_MARSHAL_FLAG_DESTROY);
    }
    if (ws->compositor) g_wl.proxy_destroy(ws->compositor);
    if (ws->registry) g_wl.proxy_destroy(ws->registry);
    xkb_free_objects(ws->xkb_ctx, ws->xkb_keymap, ws->xkb_state);
    if (ws->wake_read >= 0) close(ws->wake_read);
    if (ws->wake_write >= 0) close(ws->wake_write);
    if (ws->display) g_wl.disconnect(ws->display);
    free(ws);
}

static WaylandState *wl_create(WinLinux *owner, int32_t width, int32_t height, const char *title) {
    if (!wl_load()) return NULL;
    void *dpy = g_wl.connect(NULL);
    if (!dpy) return NULL;

    WaylandState *ws = (WaylandState *)calloc(1, sizeof(WaylandState));
    if (!ws) {
        g_wl.disconnect(dpy);
        return NULL;
    }
    ws->owner = owner;
    ws->display = dpy;
    ws->wake_read = -1;
    ws->wake_write = -1;
    ws->buffer_scale = 1;
    ws->width = width > 0 ? width : 640;
    ws->height = height > 0 ? height : 480;
    ws->surface_width = ws->width;
    ws->surface_height = ws->height;

    int wake_fds[2] = { -1, -1 };
    if (pipe2(wake_fds, O_NONBLOCK | O_CLOEXEC) == 0) {
        ws->wake_read = wake_fds[0];
        ws->wake_write = wake_fds[1];
    }

    ws->registry = g_wl.marshal(dpy, 1, g_wl.wl_registry, 1, 0, NULL);
    if (!ws->registry) {
        wl_destroy(ws);
        return NULL;
    }
    g_wl.add_listener(ws->registry, wl_registry_listener, ws);
    g_wl.roundtrip(dpy);

    if (!ws->surface || !ws->wm_base) {
        wl_destroy(ws);
        return NULL;
    }

    if (ws->viewporter) {
        ws->viewport = g_wl.marshal(ws->viewporter, 1, &wp_viewport_iface, 1, 0, NULL, ws->surface);
    }

    /* Second roundtrip collects wl_output scale events. */
    g_wl.roundtrip(dpy);

    if (ws->buffer_scale > 1 && g_wl.proxy_get_version(ws->surface) >= 3u) {
        g_wl.marshal(ws->surface, 8, NULL, g_wl.proxy_get_version(ws->surface), 0, ws->buffer_scale);
    } else {
        ws->buffer_scale = 1;
    }
    owner->scale = (float)ws->buffer_scale;
    owner->width = (float)ws->width;
    owner->height = (float)ws->height;

    ws->xdg_surface = g_wl.marshal(ws->wm_base, 2, &xdg_surface_iface,
                                   g_wl.proxy_get_version(ws->wm_base), 0, NULL, ws->surface);
    if (!ws->xdg_surface) {
        wl_destroy(ws);
        return NULL;
    }
    g_wl.add_listener(ws->xdg_surface, wl_xdg_surface_listener, ws);

    ws->xdg_toplevel = g_wl.marshal(ws->xdg_surface, 1, &xdg_toplevel_iface,
                                    g_wl.proxy_get_version(ws->xdg_surface), 0, NULL);
    if (!ws->xdg_toplevel) {
        wl_destroy(ws);
        return NULL;
    }
    g_wl.add_listener(ws->xdg_toplevel, wl_xdg_toplevel_listener, ws);

    const char *safe_title = title ? title : "";
    g_wl.marshal(ws->xdg_toplevel, 2, NULL, g_wl.proxy_get_version(ws->xdg_toplevel), 0, safe_title);
    g_wl.marshal(ws->xdg_toplevel, 3, NULL, g_wl.proxy_get_version(ws->xdg_toplevel), 0, safe_title);

    if (ws->decoration_manager) {
        ws->toplevel_decoration = g_wl.marshal(ws->decoration_manager, 1, &zxdg_toplevel_decoration_iface,
                                               g_wl.proxy_get_version(ws->decoration_manager), 0,
                                               NULL, ws->xdg_toplevel);
        if (ws->toplevel_decoration) {
            g_wl.add_listener(ws->toplevel_decoration, wl_decoration_listener, ws);
            g_wl.marshal(ws->toplevel_decoration, 1, NULL,
                         g_wl.proxy_get_version(ws->toplevel_decoration), 0, 2u /* server-side */);
        }
    }

    wl_surface_commit(ws->surface);
    g_wl.roundtrip(dpy);

    /* Attach an opaque black shm buffer so standalone windows map visibly immediately. */
    if (ws->shm && g_wl.wl_shm_pool && g_wl.wl_buffer) {
        int32_t bw = ws->width * ws->buffer_scale;
        int32_t bh = ws->height * ws->buffer_scale;
        int32_t stride = bw * 4;
        size_t sz = (size_t)stride * (size_t)bh;
        int fd = memfd_create("win_blood_shm", 0);
        if (fd >= 0) {
            if (ftruncate(fd, (off_t)sz) == 0) {
                void *data = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
                if (data != MAP_FAILED) {
                    uint8_t *px = (uint8_t *)data;
                    for (size_t i = 0; i < sz; i += 4) {
                        px[i] = 0;
                        px[i + 1] = 0;
                        px[i + 2] = 0;
                        px[i + 3] = 255;
                    }
                    void *pool = g_wl.marshal(ws->shm, 0, g_wl.wl_shm_pool,
                                              g_wl.proxy_get_version(ws->shm), 0, NULL, fd, (int32_t)sz);
                    if (pool) {
                        ws->buffer = g_wl.marshal(pool, 0, g_wl.wl_buffer,
                                                  g_wl.proxy_get_version(pool), 0, NULL,
                                                  0, bw, bh, stride, WL_SHM_FORMAT_ARGB8888);
                        g_wl.marshal(pool, 1, NULL, g_wl.proxy_get_version(pool), WL_MARSHAL_FLAG_DESTROY);
                    }
                    munmap(data, sz);
                }
            }
            close(fd);
            if (ws->buffer) {
                g_wl.marshal(ws->surface, 1, NULL, g_wl.proxy_get_version(ws->surface), 0, ws->buffer, 0, 0);
                g_wl.marshal(ws->surface, 2, NULL, g_wl.proxy_get_version(ws->surface), 0, 0, 0, ws->width, ws->height);
            }
        }
    }

    wl_surface_commit(ws->surface);
    g_wl.flush(dpy);
    event_buf_push(&owner->events, WIN_BLOOD_EVENT_WINDOW_INIT, 0);
    return ws;
}

static void wl_poll(WaylandState *ws, uint32_t wait_for_event) {
    ws->rel_dx = 0.0;
    ws->rel_dy = 0.0;

    while (g_wl.prepare_read(ws->display) != 0) {
        g_wl.dispatch_pending(ws->display);
    }
    g_wl.flush(ws->display);

    struct pollfd fds[2];
    fds[0].fd = g_wl.get_fd(ws->display);
    fds[0].events = POLLIN;
    fds[0].revents = 0;
    fds[1].fd = ws->wake_read;
    fds[1].events = POLLIN;
    fds[1].revents = 0;
    nfds_t nfds = (ws->wake_read >= 0) ? 2 : 1;

    int ready = poll(fds, nfds, wait_for_event ? -1 : 0);
    if (ready > 0 && (fds[0].revents & POLLIN) != 0) {
        g_wl.read_events(ws->display);
    } else {
        g_wl.cancel_read(ws->display);
    }

    if (ws->wake_read >= 0) {
        uint8_t drain[64];
        while (read(ws->wake_read, drain, sizeof(drain)) > 0) {}
    }

    g_wl.dispatch_pending(ws->display);

    double mx = ws->raw_mouse_x;
    double my = ws->raw_mouse_y;
    if (ws->resize_preview && ws->surface_width > 0 && ws->surface_height > 0) {
        mx *= (double)ws->width / (double)ws->surface_width;
        my *= (double)ws->height / (double)ws->surface_height;
    }
    ws->owner->mouse_x = (float)mx;
    ws->owner->mouse_y = ws->owner->height - (float)my;
    ws->owner->scale = (float)ws->buffer_scale;
}

static void wl_wake(WaylandState *ws) {
    if (ws->wake_write < 0) return;
    uint8_t one = 1;
    ssize_t ignored = write(ws->wake_write, &one, 1);
    (void)ignored;
}

static void wl_set_title(WaylandState *ws, const char *title) {
    if (!ws->xdg_toplevel) return;
    g_wl.marshal(ws->xdg_toplevel, 2, NULL, g_wl.proxy_get_version(ws->xdg_toplevel), 0, title ? title : "");
    wl_surface_commit(ws->surface);
    g_wl.flush(ws->display);
}

static void wl_set_size(WaylandState *ws, int32_t width, int32_t height) {
    if (!ws->xdg_toplevel || width <= 0 || height <= 0) return;
    if (ws->xdg_surface) {
        g_wl.marshal(ws->xdg_surface, 3, NULL, g_wl.proxy_get_version(ws->xdg_surface),
                     0, 0, 0, width, height);
    }
    ws->width = width;
    ws->height = height;
    ws->surface_width = width;
    ws->surface_height = height;
    ws->owner->width = (float)width;
    ws->owner->height = (float)height;
    if (ws->viewport) {
        g_wl.marshal(ws->viewport, 2, NULL, 1, 0, width, height);
    }
    wl_surface_commit(ws->surface);
    g_wl.flush(ws->display);
}

static void wl_set_fullscreen(WaylandState *ws, int on) {
    if (!ws->xdg_toplevel) return;
    if (on) {
        g_wl.marshal(ws->xdg_toplevel, 11, NULL, g_wl.proxy_get_version(ws->xdg_toplevel), 0, NULL);
    } else {
        g_wl.marshal(ws->xdg_toplevel, 12, NULL, g_wl.proxy_get_version(ws->xdg_toplevel), 0);
    }
    wl_surface_commit(ws->surface);
    g_wl.flush(ws->display);
    ws->owner->is_fullscreen = on ? 1 : 0;
}

static void wl_maximize(WaylandState *ws) {
    if (!ws->xdg_toplevel) return;
    g_wl.marshal(ws->xdg_toplevel, 9, NULL, g_wl.proxy_get_version(ws->xdg_toplevel), 0);
    wl_surface_commit(ws->surface);
    g_wl.flush(ws->display);
}

static void wl_set_minimized(WaylandState *ws, int minimized) {
    if (!minimized || !ws->xdg_toplevel) return;
    g_wl.marshal(ws->xdg_toplevel, 13, NULL, g_wl.proxy_get_version(ws->xdg_toplevel), 0);
    wl_surface_commit(ws->surface);
    g_wl.flush(ws->display);
}

static void wl_set_cursor(WaylandState *ws, uint32_t shape) {
    if (!ws->cursor_shape_manager || !ws->pointer || ws->pointer_serial == 0) return;
    if (!ws->cursor_shape_device) {
        ws->cursor_shape_device = g_wl.marshal(ws->cursor_shape_manager, 1, &wp_cursor_shape_device_iface,
                                               g_wl.proxy_get_version(ws->cursor_shape_manager), 0,
                                               NULL, ws->pointer);
    }
    if (!ws->cursor_shape_device) return;
    g_wl.marshal(ws->cursor_shape_device, 1, NULL, g_wl.proxy_get_version(ws->cursor_shape_device), 0,
                 ws->pointer_serial, wl_cursor_shape_id(shape));
    g_wl.flush(ws->display);
}

/* -------------------------------------------------------------------------- */
/* X11 / XCB backend (dlopen libX11.so.6 + libxcb.so.1)                       */
/* -------------------------------------------------------------------------- */

typedef struct XcbScreen {
    uint32_t root;
    uint32_t default_colormap;
    uint32_t white_pixel;
    uint32_t black_pixel;
    uint32_t current_input_masks;
    uint16_t width_in_pixels;
    uint16_t height_in_pixels;
    uint16_t width_in_millimeters;
    uint16_t height_in_millimeters;
    uint16_t min_installed_maps;
    uint16_t max_installed_maps;
    uint32_t root_visual;
    uint8_t backing_stores;
    uint8_t save_unders;
    uint8_t root_depth;
    uint8_t allowed_depths_len;
} XcbScreen;

typedef struct XcbScreenIterator {
    XcbScreen *data;
    int rem;
    int index;
} XcbScreenIterator;

typedef struct XcbGenericEvent {
    uint8_t response_type;
    uint8_t detail;
    uint16_t sequence;
    uint32_t pad[7];
} XcbGenericEvent;

typedef struct XcbKeyPressEvent {
    uint8_t response_type;
    uint8_t detail;
    uint16_t sequence;
    uint32_t time;
    uint32_t root;
    uint32_t event;
    uint32_t child;
    int16_t root_x;
    int16_t root_y;
    int16_t event_x;
    int16_t event_y;
    uint16_t state;
    uint8_t same_screen;
    uint8_t pad0;
} XcbKeyPressEvent;

typedef struct XcbConfigureNotifyEvent {
    uint8_t response_type;
    uint8_t pad0;
    uint16_t sequence;
    uint32_t event;
    uint32_t window;
    uint32_t above_sibling;
    int16_t x;
    int16_t y;
    uint16_t width;
    uint16_t height;
    uint16_t border_width;
    uint8_t override_redirect;
    uint8_t pad1;
} XcbConfigureNotifyEvent;

typedef struct XcbClientMessageEvent {
    uint8_t response_type;
    uint8_t format;
    uint16_t sequence;
    uint32_t window;
    uint32_t type;
    uint32_t data[5];
} XcbClientMessageEvent;

typedef struct XcbInternAtomReply {
    uint8_t response_type;
    uint8_t pad0;
    uint16_t sequence;
    uint32_t length;
    uint32_t atom;
} XcbInternAtomReply;

typedef struct XcbQueryPointerReply {
    uint8_t response_type;
    uint8_t same_screen;
    uint16_t sequence;
    uint32_t length;
    uint32_t root;
    uint32_t child;
    int16_t root_x;
    int16_t root_y;
    int16_t win_x;
    int16_t win_y;
    uint16_t mask;
    uint8_t pad0[2];
} XcbQueryPointerReply;

typedef struct XlibColor {
    unsigned long pixel;
    unsigned short red;
    unsigned short green;
    unsigned short blue;
    char flags;
    char pad;
} XlibColor;

typedef void *(*FnXOpenDisplay)(const char *name);
typedef int (*FnXCloseDisplay)(void *dpy);
typedef unsigned long (*FnXCreateFontCursor)(void *dpy, unsigned int shape);
typedef int (*FnXDefineCursor)(void *dpy, unsigned long win, unsigned long cur);
typedef int (*FnXFreeCursor)(void *dpy, unsigned long cur);
typedef int (*FnXFlush)(void *dpy);
typedef int (*FnXIconifyWindow)(void *dpy, unsigned long win, int screen);
typedef unsigned long (*FnXCreateBitmapFromData)(void *dpy, unsigned long d, const char *data, unsigned int w, unsigned int h);
typedef unsigned long (*FnXCreatePixmapCursor)(void *dpy, unsigned long src, unsigned long mask, XlibColor *fg, XlibColor *bg, unsigned int x, unsigned int y);
typedef int (*FnXFreePixmap)(void *dpy, unsigned long pm);
typedef int (*FnXWarpPointer)(void *dpy, unsigned long src, unsigned long dst, int sx, int sy, unsigned int sw, unsigned int sh, int dx, int dy);

typedef void *(*FnXcbConnect)(const char *name, int *screenp);
typedef int (*FnXcbConnectionHasError)(void *conn);
typedef void (*FnXcbDisconnect)(void *conn);
typedef const void *(*FnXcbGetSetup)(void *conn);
typedef XcbScreenIterator (*FnXcbSetupRootsIterator)(const void *setup);
typedef uint32_t (*FnXcbGenerateId)(void *conn);
typedef uint32_t (*FnXcbCreateWindow)(void *conn, uint8_t depth, uint32_t wid, uint32_t parent, int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t bw, uint16_t cls, uint32_t visual, uint32_t mask, const uint32_t *values);
typedef uint32_t (*FnXcbDestroyWindow)(void *conn, uint32_t wid);
typedef uint32_t (*FnXcbMapWindow)(void *conn, uint32_t wid);
typedef int (*FnXcbFlush)(void *conn);
typedef XcbGenericEvent *(*FnXcbPollForEvent)(void *conn);
typedef XcbGenericEvent *(*FnXcbWaitForEvent)(void *conn);
typedef uint32_t (*FnXcbChangeProperty)(void *conn, uint8_t mode, uint32_t wid, uint32_t prop, uint32_t type, uint8_t format, uint32_t data_len, const void *data);
typedef uint32_t (*FnXcbConfigureWindow)(void *conn, uint32_t wid, uint16_t mask, const void *values);
typedef uint32_t (*FnXcbSendEvent)(void *conn, uint8_t propagate, uint32_t dst, uint32_t mask, const char *event);
typedef uint32_t (*FnXcbQueryPointer)(void *conn, uint32_t wid);
typedef XcbQueryPointerReply *(*FnXcbQueryPointerReply)(void *conn, uint32_t cookie, void **err);
typedef uint32_t (*FnXcbInternAtom)(void *conn, uint8_t only_if_exists, uint16_t len, const char *name);
typedef XcbInternAtomReply *(*FnXcbInternAtomReply)(void *conn, uint32_t cookie, void **err);

static struct {
    void *x11_lib;
    void *xcb_lib;
    FnXOpenDisplay x_open_display;
    FnXCloseDisplay x_close_display;
    FnXCreateFontCursor x_create_font_cursor;
    FnXDefineCursor x_define_cursor;
    FnXFreeCursor x_free_cursor;
    FnXFlush x_flush;
    FnXIconifyWindow x_iconify_window;
    FnXCreateBitmapFromData x_create_bitmap;
    FnXCreatePixmapCursor x_create_pixmap_cursor;
    FnXFreePixmap x_free_pixmap;
    FnXWarpPointer x_warp_pointer;

    FnXcbConnect xcb_connect;
    FnXcbConnectionHasError xcb_has_error;
    FnXcbDisconnect xcb_disconnect;
    FnXcbGetSetup xcb_get_setup;
    FnXcbSetupRootsIterator xcb_roots_iterator;
    FnXcbGenerateId xcb_generate_id;
    FnXcbCreateWindow xcb_create_window;
    FnXcbDestroyWindow xcb_destroy_window;
    FnXcbMapWindow xcb_map_window;
    FnXcbFlush xcb_flush;
    FnXcbPollForEvent xcb_poll_event;
    FnXcbWaitForEvent xcb_wait_event;
    FnXcbChangeProperty xcb_change_property;
    FnXcbConfigureWindow xcb_configure_window;
    FnXcbSendEvent xcb_send_event;
    FnXcbQueryPointer xcb_query_pointer;
    FnXcbQueryPointerReply xcb_query_pointer_reply;
    FnXcbInternAtom xcb_intern_atom;
    FnXcbInternAtomReply xcb_intern_atom_reply;
} g_x11;

static int x11_load(void) {
    if (g_x11.x11_lib && g_x11.xcb_lib) return 1;
    void *xlib = dlopen("libX11.so.6", RTLD_LAZY);
    if (!xlib) return 0;
    void *xcb = dlopen("libxcb.so.1", RTLD_LAZY);
    if (!xcb) {
        dlclose(xlib);
        return 0;
    }
    g_x11.x11_lib = xlib;
    g_x11.xcb_lib = xcb;

    g_x11.x_open_display = (FnXOpenDisplay)dlsym(xlib, "XOpenDisplay");
    g_x11.x_close_display = (FnXCloseDisplay)dlsym(xlib, "XCloseDisplay");
    g_x11.x_create_font_cursor = (FnXCreateFontCursor)dlsym(xlib, "XCreateFontCursor");
    g_x11.x_define_cursor = (FnXDefineCursor)dlsym(xlib, "XDefineCursor");
    g_x11.x_free_cursor = (FnXFreeCursor)dlsym(xlib, "XFreeCursor");
    g_x11.x_flush = (FnXFlush)dlsym(xlib, "XFlush");
    g_x11.x_iconify_window = (FnXIconifyWindow)dlsym(xlib, "XIconifyWindow");
    g_x11.x_create_bitmap = (FnXCreateBitmapFromData)dlsym(xlib, "XCreateBitmapFromData");
    g_x11.x_create_pixmap_cursor = (FnXCreatePixmapCursor)dlsym(xlib, "XCreatePixmapCursor");
    g_x11.x_free_pixmap = (FnXFreePixmap)dlsym(xlib, "XFreePixmap");
    g_x11.x_warp_pointer = (FnXWarpPointer)dlsym(xlib, "XWarpPointer");

    g_x11.xcb_connect = (FnXcbConnect)dlsym(xcb, "xcb_connect");
    g_x11.xcb_has_error = (FnXcbConnectionHasError)dlsym(xcb, "xcb_connection_has_error");
    g_x11.xcb_disconnect = (FnXcbDisconnect)dlsym(xcb, "xcb_disconnect");
    g_x11.xcb_get_setup = (FnXcbGetSetup)dlsym(xcb, "xcb_get_setup");
    g_x11.xcb_roots_iterator = (FnXcbSetupRootsIterator)dlsym(xcb, "xcb_setup_roots_iterator");
    g_x11.xcb_generate_id = (FnXcbGenerateId)dlsym(xcb, "xcb_generate_id");
    g_x11.xcb_create_window = (FnXcbCreateWindow)dlsym(xcb, "xcb_create_window");
    g_x11.xcb_destroy_window = (FnXcbDestroyWindow)dlsym(xcb, "xcb_destroy_window");
    g_x11.xcb_map_window = (FnXcbMapWindow)dlsym(xcb, "xcb_map_window");
    g_x11.xcb_flush = (FnXcbFlush)dlsym(xcb, "xcb_flush");
    g_x11.xcb_poll_event = (FnXcbPollForEvent)dlsym(xcb, "xcb_poll_for_event");
    g_x11.xcb_wait_event = (FnXcbWaitForEvent)dlsym(xcb, "xcb_wait_for_event");
    g_x11.xcb_change_property = (FnXcbChangeProperty)dlsym(xcb, "xcb_change_property");
    g_x11.xcb_configure_window = (FnXcbConfigureWindow)dlsym(xcb, "xcb_configure_window");
    g_x11.xcb_send_event = (FnXcbSendEvent)dlsym(xcb, "xcb_send_event");
    g_x11.xcb_query_pointer = (FnXcbQueryPointer)dlsym(xcb, "xcb_query_pointer");
    g_x11.xcb_query_pointer_reply = (FnXcbQueryPointerReply)dlsym(xcb, "xcb_query_pointer_reply");
    g_x11.xcb_intern_atom = (FnXcbInternAtom)dlsym(xcb, "xcb_intern_atom");
    g_x11.xcb_intern_atom_reply = (FnXcbInternAtomReply)dlsym(xcb, "xcb_intern_atom_reply");

    if (!g_x11.x_open_display || !g_x11.x_close_display || !g_x11.xcb_connect ||
        !g_x11.xcb_has_error || !g_x11.xcb_disconnect || !g_x11.xcb_get_setup ||
        !g_x11.xcb_roots_iterator || !g_x11.xcb_generate_id || !g_x11.xcb_create_window ||
        !g_x11.xcb_destroy_window || !g_x11.xcb_map_window || !g_x11.xcb_flush ||
        !g_x11.xcb_poll_event || !g_x11.xcb_wait_event || !g_x11.xcb_change_property ||
        !g_x11.xcb_intern_atom || !g_x11.xcb_intern_atom_reply) {
        dlclose(xcb);
        dlclose(xlib);
        memset(&g_x11, 0, sizeof(g_x11));
        return 0;
    }
    return 1;
}

static int x11_available(void) {
    if (!x11_load()) return 0;
    void *dpy = g_x11.x_open_display(NULL);
    if (!dpy) return 0;
    g_x11.x_close_display(dpy);
    return 1;
}

struct X11State {
    WinLinux *owner;
    void *display;
    void *connection;
    uint32_t window;
    uint32_t root;
    uint32_t wm_delete_window;
    uint32_t wake_atom;
    uint32_t width;
    uint32_t height;
    unsigned long current_cursor;
    unsigned long blank_cursor;
    uint32_t shape_cursor;
    void *xkb_ctx;
    void *xkb_keymap;
    void *xkb_state;
};

static uint32_t x11_intern_atom(void *conn, const char *name) {
    uint32_t cookie = g_x11.xcb_intern_atom(conn, 0, (uint16_t)strlen(name), name);
    XcbInternAtomReply *reply = g_x11.xcb_intern_atom_reply(conn, cookie, NULL);
    if (!reply) return 0;
    uint32_t atom = reply->atom;
    free(reply);
    return atom;
}

static unsigned int x11_cursor_font(uint32_t shape) {
    switch (shape) {
        case WIN_BLOOD_CURSOR_ARROW:         return 68u;
        case WIN_BLOOD_CURSOR_POINTING_HAND: return 60u;
        case WIN_BLOOD_CURSOR_IBEAM:         return 152u;
        case WIN_BLOOD_CURSOR_CROSSHAIR:     return 34u;
        case WIN_BLOOD_CURSOR_OPEN_HAND:     return 58u;
        case WIN_BLOOD_CURSOR_CLOSED_HAND:   return 60u;
        case WIN_BLOOD_CURSOR_RESIZE_H:      return 108u;
        case WIN_BLOOD_CURSOR_RESIZE_V:      return 116u;
        default:                             return 68u;
    }
}

static void x11_set_title(X11State *xs, const char *title) {
    const char *safe = title ? title : "";
    uint32_t len = (uint32_t)strlen(safe);
    uint32_t net_wm_name = x11_intern_atom(xs->connection, "_NET_WM_NAME");
    uint32_t utf8_string = x11_intern_atom(xs->connection, "UTF8_STRING");
    if (net_wm_name && utf8_string) {
        g_x11.xcb_change_property(xs->connection, 0, xs->window, net_wm_name, utf8_string, 8, len, safe);
    }
    g_x11.xcb_change_property(xs->connection, 0, xs->window, 39u /* WM_NAME */, 31u /* STRING */, 8, len, safe);
    g_x11.xcb_flush(xs->connection);
}

static void x11_destroy(X11State *xs) {
    if (!xs) return;
    if (xs->display && g_x11.x_free_cursor) {
        if (xs->blank_cursor) g_x11.x_free_cursor(xs->display, xs->blank_cursor);
        if (xs->current_cursor) g_x11.x_free_cursor(xs->display, xs->current_cursor);
    }
    xkb_free_objects(xs->xkb_ctx, xs->xkb_keymap, xs->xkb_state);
    if (xs->connection && xs->window) g_x11.xcb_destroy_window(xs->connection, xs->window);
    if (xs->display) g_x11.x_close_display(xs->display);
    if (xs->connection) g_x11.xcb_disconnect(xs->connection);
    free(xs);
}

static X11State *x11_create(WinLinux *owner, int32_t x, int32_t y, int32_t width, int32_t height, const char *title) {
    if (!x11_load()) return NULL;
    void *dpy = g_x11.x_open_display(NULL);
    if (!dpy) return NULL;
    void *conn = g_x11.xcb_connect(NULL, NULL);
    if (!conn || g_x11.xcb_has_error(conn) != 0) {
        if (conn) g_x11.xcb_disconnect(conn);
        g_x11.x_close_display(dpy);
        return NULL;
    }

    const void *setup = g_x11.xcb_get_setup(conn);
    XcbScreenIterator it = g_x11.xcb_roots_iterator(setup);
    if (!it.data) {
        g_x11.xcb_disconnect(conn);
        g_x11.x_close_display(dpy);
        return NULL;
    }

    uint32_t w = width > 0 ? (uint32_t)width : 640u;
    uint32_t h = height > 0 ? (uint32_t)height : 480u;
    uint32_t wid = g_x11.xcb_generate_id(conn);
    uint32_t value_mask = 2u /* BACK_PIXEL */ | 2048u /* CW_EVENT_MASK */;
    uint32_t values[2];
    values[0] = it.data->black_pixel;
    values[1] = 32768u /* EXPOSURE */ | 1u /* KEY_PRESS */ | 2u /* KEY_RELEASE */ |
                4u /* BUTTON_PRESS */ | 8u /* BUTTON_RELEASE */ |
                64u /* POINTER_MOTION */ | 131072u /* STRUCTURE_NOTIFY */;

    g_x11.xcb_create_window(conn, 0, wid, it.data->root,
                            (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h,
                            1, 1 /* InputOutput */, it.data->root_visual,
                            value_mask, values);

    X11State *xs = (X11State *)calloc(1, sizeof(X11State));
    if (!xs) {
        g_x11.xcb_destroy_window(conn, wid);
        g_x11.xcb_disconnect(conn);
        g_x11.x_close_display(dpy);
        return NULL;
    }
    xs->owner = owner;
    xs->display = dpy;
    xs->connection = conn;
    xs->window = wid;
    xs->root = it.data->root;
    xs->width = w;
    xs->height = h;
    xs->shape_cursor = WIN_BLOOD_CURSOR_ARROW;

    uint32_t wm_protocols = x11_intern_atom(conn, "WM_PROTOCOLS");
    xs->wm_delete_window = x11_intern_atom(conn, "WM_DELETE_WINDOW");
    xs->wake_atom = x11_intern_atom(conn, "_WIN_BLOOD_WAKE");
    if (wm_protocols && xs->wm_delete_window) {
        g_x11.xcb_change_property(conn, 0, wid, wm_protocols, 4u /* ATOM */, 32, 1, &xs->wm_delete_window);
    }

    x11_set_title(xs, title);
    g_x11.xcb_map_window(conn, wid);
    g_x11.xcb_flush(conn);

    if (xkb_x11_load()) {
        uint16_t maj = 0, min = 0;
        uint8_t base_ev = 0, base_err = 0;
        if (g_xkb.x11_setup(conn, 1, 0, 0, &maj, &min, &base_ev, &base_err) != 0) {
            int32_t dev = g_xkb.x11_core_kbd(conn);
            if (dev != -1) {
                xs->xkb_ctx = g_xkb.context_new(0);
                if (xs->xkb_ctx) {
                    xs->xkb_keymap = g_xkb.x11_keymap_new(xs->xkb_ctx, conn, dev, 0);
                    if (xs->xkb_keymap) {
                        xs->xkb_state = g_xkb.x11_state_new(xs->xkb_keymap, conn, dev);
                    }
                }
            }
        }
    }

    owner->width = (float)w;
    owner->height = (float)h;
    owner->scale = 1.0f;
    event_buf_push(&owner->events, WIN_BLOOD_EVENT_WINDOW_INIT, 0);
    return xs;
}

static void x11_warp_to_centre(X11State *xs) {
    if (!xs->owner->pointer_locked || !g_x11.x_warp_pointer) return;
    if (xs->width == 0 || xs->height == 0) return;
    g_x11.x_warp_pointer(xs->display, 0, (unsigned long)xs->window,
                         0, 0, 0, 0, (int)(xs->width / 2u), (int)(xs->height / 2u));
    if (g_x11.x_flush) g_x11.x_flush(xs->display);
}

static void x11_handle_button(X11State *xs, uint32_t button, int pressed) {
    uint32_t k = WIN_BLOOD_KEY_EMPTY;
    switch (button) {
        case 1: k = WIN_BLOOD_KEY_LEFT_MOUSE; break;
        case 2: k = WIN_BLOOD_KEY_MIDDLE_MOUSE; break;
        case 3: k = WIN_BLOOD_KEY_RIGHT_MOUSE; break;
        case 4:
            if (pressed) {
                xs->owner->scroll_y += 1.0f;
                win_blood_key_set(&xs->owner->pressed_lo, &xs->owner->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_UP, 1);
            }
            return;
        case 5:
            if (pressed) {
                xs->owner->scroll_y -= 1.0f;
                win_blood_key_set(&xs->owner->pressed_lo, &xs->owner->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_DOWN, 1);
            }
            return;
        case 6: if (pressed) xs->owner->scroll_x -= 1.0f; return;
        case 7: if (pressed) xs->owner->scroll_x += 1.0f; return;
        case 8: k = WIN_BLOOD_KEY_MOUSE_4; break;
        case 9: k = WIN_BLOOD_KEY_MOUSE_5; break;
        default: return;
    }
    win_blood_key_set(&xs->owner->pressed_lo, &xs->owner->pressed_hi, k, pressed);
    event_buf_push(&xs->owner->events,
                   pressed ? WIN_BLOOD_EVENT_MOUSE_PRESSED : WIN_BLOOD_EVENT_MOUSE_RELEASED,
                   k);
}

static void x11_poll(X11State *xs, uint32_t wait_for_event) {
    g_x11.xcb_flush(xs->connection);

    int first = 1;
    for (;;) {
        XcbGenericEvent *ev = (first && wait_for_event)
            ? g_x11.xcb_wait_event(xs->connection)
            : g_x11.xcb_poll_event(xs->connection);
        first = 0;
        if (!ev) break;

        uint32_t type = (uint32_t)(ev->response_type & 0x7fu);
        switch (type) {
            case 2: { /* KeyPress */
                XcbKeyPressEvent *ke = (XcbKeyPressEvent *)ev;
                uint32_t sc = (uint32_t)ke->detail;
                uint32_t k = linux_scancode_to_key(sc);
                if (k != WIN_BLOOD_KEY_EMPTY) {
                    win_blood_key_set(&xs->owner->pressed_lo, &xs->owner->pressed_hi, k, 1);
                    event_buf_push(&xs->owner->events, WIN_BLOOD_EVENT_KEY_PRESSED, k);
                }
                if (xs->xkb_state) {
                    xkb_append_text(xs->xkb_state, sc, &xs->owner->text);
                    if (g_xkb.state_update_key) g_xkb.state_update_key(xs->xkb_state, sc, 1u);
                } else {
                    int shift = (ke->state & 1u) != 0;
                    char c = linux_scancode_to_text(sc, shift);
                    if (c != 0) text_buf_append_char(&xs->owner->text, c);
                }
                break;
            }
            case 3: { /* KeyRelease */
                XcbKeyPressEvent *ke = (XcbKeyPressEvent *)ev;
                uint32_t sc = (uint32_t)ke->detail;
                uint32_t k = linux_scancode_to_key(sc);
                if (k != WIN_BLOOD_KEY_EMPTY) {
                    win_blood_key_set(&xs->owner->pressed_lo, &xs->owner->pressed_hi, k, 0);
                    event_buf_push(&xs->owner->events, WIN_BLOOD_EVENT_KEY_RELEASED, k);
                }
                if (xs->xkb_state && g_xkb.state_update_key) {
                    g_xkb.state_update_key(xs->xkb_state, sc, 0u);
                }
                break;
            }
            case 4: { /* ButtonPress */
                XcbKeyPressEvent *be = (XcbKeyPressEvent *)ev;
                x11_handle_button(xs, (uint32_t)be->detail, 1);
                break;
            }
            case 5: { /* ButtonRelease */
                XcbKeyPressEvent *be = (XcbKeyPressEvent *)ev;
                x11_handle_button(xs, (uint32_t)be->detail, 0);
                break;
            }
            case 6: { /* MotionNotify */
                event_buf_push(&xs->owner->events, WIN_BLOOD_EVENT_MOUSE_MOTION, 0);
                break;
            }
            case 22: { /* ConfigureNotify */
                XcbConfigureNotifyEvent *ce = (XcbConfigureNotifyEvent *)ev;
                if (ce->window == xs->window && ce->width > 0 && ce->height > 0) {
                    int resized = (xs->width != ce->width || xs->height != ce->height);
                    xs->width = ce->width;
                    xs->height = ce->height;
                    xs->owner->width = (float)ce->width;
                    xs->owner->height = (float)ce->height;
                    if (resized) event_buf_push(&xs->owner->events, WIN_BLOOD_EVENT_RESIZED, 0);
                }
                break;
            }
            case 33: { /* ClientMessage */
                XcbClientMessageEvent *cm = (XcbClientMessageEvent *)ev;
                if (xs->wake_atom && cm->type == xs->wake_atom) break;
                if (xs->wm_delete_window && cm->data[0] == xs->wm_delete_window) {
                    xs->owner->should_close = 1;
                    event_buf_push(&xs->owner->events, WIN_BLOOD_EVENT_QUIT, 0);
                }
                break;
            }
            default:
                break;
        }
        free(ev);
    }

    if (g_x11.xcb_query_pointer && g_x11.xcb_query_pointer_reply) {
        void *err = NULL;
        XcbQueryPointerReply *reply = g_x11.xcb_query_pointer_reply(
            xs->connection, g_x11.xcb_query_pointer(xs->connection, xs->window), &err);
        if (reply) {
            xs->owner->mouse_x = (float)reply->win_x;
            xs->owner->mouse_y = xs->owner->height - (float)reply->win_y;
            free(reply);
        }
        if (err) free(err);
    }
}

static void x11_wake(X11State *xs) {
    if (!g_x11.xcb_send_event || !xs->wake_atom) return;
    char msg[32];
    memset(msg, 0, sizeof(msg));
    XcbClientMessageEvent *cm = (XcbClientMessageEvent *)msg;
    cm->response_type = 33;
    cm->format = 32;
    cm->window = xs->window;
    cm->type = xs->wake_atom;
    g_x11.xcb_send_event(xs->connection, 0, xs->window, 0, msg);
    g_x11.xcb_flush(xs->connection);
}

static void x11_set_size(X11State *xs, int32_t width, int32_t height) {
    if (!g_x11.xcb_configure_window || width <= 0 || height <= 0) return;
    uint32_t values[2] = { (uint32_t)width, (uint32_t)height };
    g_x11.xcb_configure_window(xs->connection, xs->window, (uint16_t)((1u << 2) | (1u << 3)), values);
    g_x11.xcb_flush(xs->connection);
}

static void x11_set_fullscreen(X11State *xs, int on) {
    if (!g_x11.xcb_send_event || !xs->root) return;
    uint32_t state = x11_intern_atom(xs->connection, "_NET_WM_STATE");
    uint32_t fs = x11_intern_atom(xs->connection, "_NET_WM_STATE_FULLSCREEN");
    if (!state || !fs) return;
    char msg[32];
    memset(msg, 0, sizeof(msg));
    XcbClientMessageEvent *cm = (XcbClientMessageEvent *)msg;
    cm->response_type = 33;
    cm->format = 32;
    cm->window = xs->window;
    cm->type = state;
    cm->data[0] = on ? 1u : 0u;
    cm->data[1] = fs;
    cm->data[3] = 1u;
    g_x11.xcb_send_event(xs->connection, 0, xs->root, 524288u | 1048576u, msg);
    g_x11.xcb_flush(xs->connection);
    xs->owner->is_fullscreen = on ? 1 : 0;
}

static void x11_maximize(X11State *xs) {
    if (!g_x11.xcb_send_event || !xs->root) return;
    uint32_t state = x11_intern_atom(xs->connection, "_NET_WM_STATE");
    uint32_t vert = x11_intern_atom(xs->connection, "_NET_WM_STATE_MAXIMIZED_VERT");
    uint32_t horz = x11_intern_atom(xs->connection, "_NET_WM_STATE_MAXIMIZED_HORZ");
    if (!state || !vert || !horz) return;
    char msg[32];
    memset(msg, 0, sizeof(msg));
    XcbClientMessageEvent *cm = (XcbClientMessageEvent *)msg;
    cm->response_type = 33;
    cm->format = 32;
    cm->window = xs->window;
    cm->type = state;
    cm->data[0] = 1u;
    cm->data[1] = vert;
    cm->data[2] = horz;
    cm->data[3] = 1u;
    g_x11.xcb_send_event(xs->connection, 0, xs->root, 524288u | 1048576u, msg);
    g_x11.xcb_flush(xs->connection);
}

static void x11_set_minimized(X11State *xs, int minimized) {
    if (minimized) {
        if (g_x11.x_iconify_window) {
            g_x11.x_iconify_window(xs->display, (unsigned long)xs->window, 0);
            if (g_x11.x_flush) g_x11.x_flush(xs->display);
        }
    } else {
        g_x11.xcb_map_window(xs->connection, xs->window);
        g_x11.xcb_flush(xs->connection);
    }
}

static void x11_set_cursor(X11State *xs, uint32_t shape) {
    xs->shape_cursor = shape;
    if (xs->owner->pointer_locked) return;
    if (!g_x11.x_create_font_cursor || !g_x11.x_define_cursor) return;
    unsigned long cur = g_x11.x_create_font_cursor(xs->display, x11_cursor_font(shape));
    g_x11.x_define_cursor(xs->display, (unsigned long)xs->window, cur);
    if (g_x11.x_flush) g_x11.x_flush(xs->display);
    if (xs->current_cursor && g_x11.x_free_cursor) {
        g_x11.x_free_cursor(xs->display, xs->current_cursor);
    }
    xs->current_cursor = cur;
}

static unsigned long x11_get_blank_cursor(X11State *xs) {
    if (xs->blank_cursor) return xs->blank_cursor;
    if (!g_x11.x_create_bitmap || !g_x11.x_create_pixmap_cursor) return 0;
    const char zero = 0;
    unsigned long pm = g_x11.x_create_bitmap(xs->display, (unsigned long)xs->window, &zero, 1, 1);
    if (!pm) return 0;
    XlibColor c;
    memset(&c, 0, sizeof(c));
    xs->blank_cursor = g_x11.x_create_pixmap_cursor(xs->display, pm, pm, &c, &c, 0, 0);
    if (g_x11.x_free_pixmap) g_x11.x_free_pixmap(xs->display, pm);
    return xs->blank_cursor;
}

static void x11_set_pointer_lock(X11State *xs, int locked) {
    if (locked == xs->owner->pointer_locked) return;
    if (!locked) {
        xs->owner->pointer_locked = 0;
        x11_set_cursor(xs, xs->shape_cursor);
        return;
    }
    if (!g_x11.x_define_cursor) return;
    unsigned long blank = x11_get_blank_cursor(xs);
    if (!blank) return;
    g_x11.x_define_cursor(xs->display, (unsigned long)xs->window, blank);
    if (g_x11.x_flush) g_x11.x_flush(xs->display);
    xs->owner->pointer_locked = 1;
    x11_warp_to_centre(xs);
}

/* -------------------------------------------------------------------------- */
/* Snapshot helper & backend selection                                        */
/* -------------------------------------------------------------------------- */

static void fill_snapshot(const WinLinux *w, WinBloodSnapshot *out) {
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
    out->backend = w->backend;
    out->event_count = w->events.count;
    out->text_len = w->text.len;
    uint32_t flags = 0u;
    if (w->should_close) flags |= WIN_BLOOD_FLAG_SHOULD_CLOSE;
    if (w->is_fullscreen) flags |= WIN_BLOOD_FLAG_FULLSCREEN;
    if (w->pointer_locked) flags |= WIN_BLOOD_FLAG_POINTER_LOCKED;
    if (w->scroll_precise) flags |= WIN_BLOOD_FLAG_SCROLL_PRECISE;
    out->flags = flags;
}

static uint32_t detect_backend(uint32_t preferred) {
    if (preferred == WIN_BLOOD_BACKEND_WAYLAND) {
        return wl_available() ? WIN_BLOOD_BACKEND_WAYLAND : WIN_BLOOD_BACKEND_AUTO;
    }
    if (preferred == WIN_BLOOD_BACKEND_X11) {
        return x11_available() ? WIN_BLOOD_BACKEND_X11 : WIN_BLOOD_BACKEND_AUTO;
    }
    if (preferred != WIN_BLOOD_BACKEND_AUTO) {
        return WIN_BLOOD_BACKEND_AUTO;
    }

    const char *session = getenv("XDG_SESSION_TYPE");
    if (session && strcmp(session, "wayland") == 0) {
        if (wl_available()) return WIN_BLOOD_BACKEND_WAYLAND;
        if (x11_available()) return WIN_BLOOD_BACKEND_X11;
    } else if (session && strcmp(session, "x11") == 0) {
        if (x11_available()) return WIN_BLOOD_BACKEND_X11;
        if (wl_available()) return WIN_BLOOD_BACKEND_WAYLAND;
    }
    if (wl_available()) return WIN_BLOOD_BACKEND_WAYLAND;
    if (x11_available()) return WIN_BLOOD_BACKEND_X11;
    return WIN_BLOOD_BACKEND_AUTO;
}

/* -------------------------------------------------------------------------- */
/* Exported C ABI                                                             */
/* -------------------------------------------------------------------------- */

uint64_t win_blood_create(
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t height,
    const char *title,
    uint32_t preferred_backend
) {
    uint32_t backend = detect_backend(preferred_backend);
    if (backend == WIN_BLOOD_BACKEND_AUTO) return 0;

    WinLinux *w = (WinLinux *)calloc(1, sizeof(WinLinux));
    if (!w) return 0;
    w->backend = backend;
    w->width = (float)(width > 0 ? width : 640);
    w->height = (float)(height > 0 ? height : 480);
    w->scale = 1.0f;

    if (backend == WIN_BLOOD_BACKEND_WAYLAND) {
        w->wl = wl_create(w, width, height, title);
        if (!w->wl) {
            free(w);
            return 0;
        }
    } else if (backend == WIN_BLOOD_BACKEND_X11) {
        w->x11 = x11_create(w, x, y, width, height, title);
        if (!w->x11) {
            free(w);
            return 0;
        }
    } else {
        free(w);
        return 0;
    }
    return (uint64_t)(uintptr_t)w;
}

void win_blood_destroy(uint64_t handle) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (w->wl) wl_destroy(w->wl);
    if (w->x11) x11_destroy(w->x11);
    free(w->clipboard);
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
    WinLinux *w = (WinLinux *)(uintptr_t)handle;

    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_UP, 0);
    win_blood_key_set(&w->pressed_lo, &w->pressed_hi, WIN_BLOOD_KEY_MOUSE_SCROLL_DOWN, 0);
    w->scroll_x = 0.0f;
    w->scroll_y = 0.0f;
    w->scroll_precise = 0;
    event_buf_clear(&w->events);
    text_buf_clear(&w->text);

    if (w->backend == WIN_BLOOD_BACKEND_WAYLAND && w->wl) {
        wl_poll(w->wl, wait_for_event);
    } else if (w->backend == WIN_BLOOD_BACKEND_X11 && w->x11) {
        x11_poll(w->x11, wait_for_event);
    } else {
        return -1;
    }

    if (w->pointer_locked) {
        if (w->backend == WIN_BLOOD_BACKEND_WAYLAND && w->wl) {
            w->mouse_dx = (float)w->wl->rel_dx;
            w->mouse_dy = (float)(-w->wl->rel_dy);
        } else if (w->backend == WIN_BLOOD_BACKEND_X11 && w->x11) {
            float cx = w->width * 0.5f;
            float cy = w->height * 0.5f;
            w->mouse_dx = w->mouse_x - cx;
            w->mouse_dy = w->mouse_y - cy;
            x11_warp_to_centre(w->x11);
        }
        w->last_mouse_x = w->mouse_x;
        w->last_mouse_y = w->mouse_y;
        w->has_last_mouse = 1;
    } else {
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
    }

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
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    fill_snapshot(w, out_snap);
    return 0;
}

uint32_t win_blood_backend(uint64_t handle) {
    if (!handle) return WIN_BLOOD_BACKEND_AUTO;
    return ((WinLinux *)(uintptr_t)handle)->backend;
}

void win_blood_wake(uint64_t handle) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (w->wl) wl_wake(w->wl);
    else if (w->x11) x11_wake(w->x11);
}

void win_blood_set_title(uint64_t handle, const char *title) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (w->wl) wl_set_title(w->wl, title);
    else if (w->x11) x11_set_title(w->x11, title);
}

void win_blood_set_size(uint64_t handle, int32_t width, int32_t height) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (w->wl) wl_set_size(w->wl, width, height);
    else if (w->x11) x11_set_size(w->x11, width, height);
}

void win_blood_set_fullscreen(uint64_t handle, uint32_t on) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (w->wl) wl_set_fullscreen(w->wl, on != 0u);
    else if (w->x11) x11_set_fullscreen(w->x11, on != 0u);
}

void win_blood_maximize(uint64_t handle) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (w->wl) wl_maximize(w->wl);
    else if (w->x11) x11_maximize(w->x11);
}

void win_blood_set_minimized(uint64_t handle, uint32_t minimized) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (w->wl) wl_set_minimized(w->wl, minimized != 0u);
    else if (w->x11) x11_set_minimized(w->x11, minimized != 0u);
}

void win_blood_set_cursor(uint64_t handle, uint32_t shape) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (w->wl) wl_set_cursor(w->wl, shape);
    else if (w->x11) x11_set_cursor(w->x11, shape);
}

void win_blood_set_pointer_lock(uint64_t handle, uint32_t locked) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (w->wl) wl_set_pointer_lock(w->wl, locked != 0u);
    else if (w->x11) x11_set_pointer_lock(w->x11, locked != 0u);
}

uint64_t win_blood_create_vk_surface(
    uint64_t handle,
    uint64_t vk_instance,
    uint64_t get_instance_proc_addr
) {
    if (!handle || !vk_instance) return 0;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    FnVkGetInstanceProcAddr gipa = (FnVkGetInstanceProcAddr)(uintptr_t)get_instance_proc_addr;
    void *vk_inst = (void *)(uintptr_t)vk_instance;
    void *vk_lib = NULL;
    if (!gipa) {
        vk_lib = dlopen("libvulkan.so.1", RTLD_LAZY);
        if (!vk_lib) return 0;
    }

    uint64_t surface = 0;
    if (w->backend == WIN_BLOOD_BACKEND_WAYLAND && w->wl) {
        FnVkCreateSurface create_fn = (FnVkCreateSurface)(
            gipa ? (void *)gipa(vk_inst, "vkCreateWaylandSurfaceKHR")
                 : dlsym(vk_lib, "vkCreateWaylandSurfaceKHR")
        );
        if (create_fn) {
            VkWaylandSurfaceCreateInfoKHR ci;
            memset(&ci, 0, sizeof(ci));
            ci.sType = 1000006000u; /* VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR */
            ci.display = w->wl->display;
            ci.surface = w->wl->surface;
            if (create_fn(vk_inst, &ci, NULL, &surface) != 0) surface = 0;
        }
    } else if (w->backend == WIN_BLOOD_BACKEND_X11 && w->x11) {
        FnVkCreateSurface create_fn = (FnVkCreateSurface)(
            gipa ? (void *)gipa(vk_inst, "vkCreateXcbSurfaceKHR")
                 : dlsym(vk_lib, "vkCreateXcbSurfaceKHR")
        );
        if (create_fn) {
            VkXcbSurfaceCreateInfoKHR ci;
            memset(&ci, 0, sizeof(ci));
            ci.sType = 1000005000u; /* VK_STRUCTURE_TYPE_XCB_SURFACE_CREATE_INFO_KHR */
            ci.connection = w->x11->connection;
            ci.window = w->x11->window;
            if (create_fn(vk_inst, &ci, NULL, &surface) != 0) surface = 0;
        }
    }

    if (vk_lib) dlclose(vk_lib);
    return surface;
}

void win_blood_set_clipboard(uint64_t handle, const uint8_t *text, size_t len) {
    if (!handle) return;
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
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
    WinLinux *w = (WinLinux *)(uintptr_t)handle;
    if (!out || max_len == 0 || !w->clipboard || w->clipboard_len == 0) {
        return (uint64_t)w->clipboard_len;
    }
    size_t n = w->clipboard_len;
    if (n > max_len) n = max_len;
    memcpy(out, w->clipboard, n);
    return (uint64_t)n;
}
