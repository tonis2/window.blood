#ifndef WIN_BLOOD_ABI_H
#define WIN_BLOOD_ABI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Backends */
#define WIN_BLOOD_BACKEND_AUTO    0u
#define WIN_BLOOD_BACKEND_WAYLAND 1u
#define WIN_BLOOD_BACKEND_X11     2u
#define WIN_BLOOD_BACKEND_WIN32   3u
#define WIN_BLOOD_BACKEND_COCOA   4u
#define WIN_BLOOD_BACKEND_SIM     5u

/* Cursor shapes */
#define WIN_BLOOD_CURSOR_ARROW         0u
#define WIN_BLOOD_CURSOR_POINTING_HAND 1u
#define WIN_BLOOD_CURSOR_IBEAM         2u
#define WIN_BLOOD_CURSOR_CROSSHAIR     3u
#define WIN_BLOOD_CURSOR_OPEN_HAND     4u
#define WIN_BLOOD_CURSOR_CLOSED_HAND   5u
#define WIN_BLOOD_CURSOR_RESIZE_H      6u
#define WIN_BLOOD_CURSOR_RESIZE_V      7u

/* Event types */
#define WIN_BLOOD_EVENT_EMPTY          0u
#define WIN_BLOOD_EVENT_KEY_PRESSED    1u
#define WIN_BLOOD_EVENT_KEY_RELEASED   2u
#define WIN_BLOOD_EVENT_MOUSE_PRESSED  3u
#define WIN_BLOOD_EVENT_MOUSE_RELEASED 4u
#define WIN_BLOOD_EVENT_MOUSE_MOTION   5u
#define WIN_BLOOD_EVENT_WINDOW_INIT    6u
#define WIN_BLOOD_EVENT_WINDOW_REFRESH 7u
#define WIN_BLOOD_EVENT_QUIT           8u
#define WIN_BLOOD_EVENT_RESIZED        9u

/* Snapshot flags */
#define WIN_BLOOD_FLAG_SHOULD_CLOSE   (1u << 0)
#define WIN_BLOOD_FLAG_FULLSCREEN     (1u << 1)
#define WIN_BLOOD_FLAG_POINTER_LOCKED (1u << 2)
#define WIN_BLOOD_FLAG_SCROLL_PRECISE (1u << 3)

/* Compact sequential key IDs (0..119, fits in 128-bit pressed_lo/pressed_hi) */
#define WIN_BLOOD_KEY_EMPTY             0u

/* Letters: 1..26 */
#define WIN_BLOOD_KEY_A                 1u
#define WIN_BLOOD_KEY_B                 2u
#define WIN_BLOOD_KEY_C                 3u
#define WIN_BLOOD_KEY_D                 4u
#define WIN_BLOOD_KEY_E                 5u
#define WIN_BLOOD_KEY_F                 6u
#define WIN_BLOOD_KEY_G                 7u
#define WIN_BLOOD_KEY_H                 8u
#define WIN_BLOOD_KEY_I                 9u
#define WIN_BLOOD_KEY_J                 10u
#define WIN_BLOOD_KEY_K                 11u
#define WIN_BLOOD_KEY_L                 12u
#define WIN_BLOOD_KEY_M                 13u
#define WIN_BLOOD_KEY_N                 14u
#define WIN_BLOOD_KEY_O                 15u
#define WIN_BLOOD_KEY_P                 16u
#define WIN_BLOOD_KEY_Q                 17u
#define WIN_BLOOD_KEY_R                 18u
#define WIN_BLOOD_KEY_S                 19u
#define WIN_BLOOD_KEY_T                 20u
#define WIN_BLOOD_KEY_U                 21u
#define WIN_BLOOD_KEY_V                 22u
#define WIN_BLOOD_KEY_W                 23u
#define WIN_BLOOD_KEY_X                 24u
#define WIN_BLOOD_KEY_Y                 25u
#define WIN_BLOOD_KEY_Z                 26u

/* Number row: 27..36 */
#define WIN_BLOOD_KEY_0                 27u
#define WIN_BLOOD_KEY_1                 28u
#define WIN_BLOOD_KEY_2                 29u
#define WIN_BLOOD_KEY_3                 30u
#define WIN_BLOOD_KEY_4                 31u
#define WIN_BLOOD_KEY_5                 32u
#define WIN_BLOOD_KEY_6                 33u
#define WIN_BLOOD_KEY_7                 34u
#define WIN_BLOOD_KEY_8                 35u
#define WIN_BLOOD_KEY_9                 36u

/* Special keys: 37..44 */
#define WIN_BLOOD_KEY_ESCAPE            37u
#define WIN_BLOOD_KEY_RETURN            38u
#define WIN_BLOOD_KEY_SPACE             39u
#define WIN_BLOOD_KEY_DELETE            40u
#define WIN_BLOOD_KEY_TAB               41u
#define WIN_BLOOD_KEY_BACKSPACE         42u
#define WIN_BLOOD_KEY_INSERT            43u
#define WIN_BLOOD_KEY_CAPS_LOCK         44u

/* Modifiers: 45..53 */
#define WIN_BLOOD_KEY_LEFT_SHIFT        45u
#define WIN_BLOOD_KEY_RIGHT_SHIFT       46u
#define WIN_BLOOD_KEY_LEFT_CTRL         47u
#define WIN_BLOOD_KEY_RIGHT_CTRL        48u
#define WIN_BLOOD_KEY_LEFT_ALT          49u
#define WIN_BLOOD_KEY_RIGHT_ALT         50u
#define WIN_BLOOD_KEY_LEFT_SUPER        51u
#define WIN_BLOOD_KEY_RIGHT_SUPER       52u
#define WIN_BLOOD_KEY_MENU              53u

/* Arrows: 54..57 */
#define WIN_BLOOD_KEY_LEFT_ARROW        54u
#define WIN_BLOOD_KEY_RIGHT_ARROW       55u
#define WIN_BLOOD_KEY_UP_ARROW          56u
#define WIN_BLOOD_KEY_DOWN_ARROW        57u

/* Numpad: 58..74 */
#define WIN_BLOOD_KEY_NUMLOCK           58u
#define WIN_BLOOD_KEY_NUM_0             59u
#define WIN_BLOOD_KEY_NUM_1             60u
#define WIN_BLOOD_KEY_NUM_2             61u
#define WIN_BLOOD_KEY_NUM_3             62u
#define WIN_BLOOD_KEY_NUM_4             63u
#define WIN_BLOOD_KEY_NUM_5             64u
#define WIN_BLOOD_KEY_NUM_6             65u
#define WIN_BLOOD_KEY_NUM_7             66u
#define WIN_BLOOD_KEY_NUM_8             67u
#define WIN_BLOOD_KEY_NUM_9             68u
#define WIN_BLOOD_KEY_KP_RETURN         69u
#define WIN_BLOOD_KEY_KP_ADD            70u
#define WIN_BLOOD_KEY_KP_SUBTRACT       71u
#define WIN_BLOOD_KEY_KP_MULTIPLY       72u
#define WIN_BLOOD_KEY_KP_DIVIDE         73u
#define WIN_BLOOD_KEY_KP_DECIMAL        74u

/* Function keys: 75..94 */
#define WIN_BLOOD_KEY_F1                75u
#define WIN_BLOOD_KEY_F2                76u
#define WIN_BLOOD_KEY_F3                77u
#define WIN_BLOOD_KEY_F4                78u
#define WIN_BLOOD_KEY_F5                79u
#define WIN_BLOOD_KEY_F6                80u
#define WIN_BLOOD_KEY_F7                81u
#define WIN_BLOOD_KEY_F8                82u
#define WIN_BLOOD_KEY_F9                83u
#define WIN_BLOOD_KEY_F10               84u
#define WIN_BLOOD_KEY_F11               85u
#define WIN_BLOOD_KEY_F12               86u
#define WIN_BLOOD_KEY_F13               87u
#define WIN_BLOOD_KEY_F14               88u
#define WIN_BLOOD_KEY_F15               89u
#define WIN_BLOOD_KEY_F16               90u
#define WIN_BLOOD_KEY_F17               91u
#define WIN_BLOOD_KEY_F18               92u
#define WIN_BLOOD_KEY_F19               93u
#define WIN_BLOOD_KEY_F20               94u

/* Navigation: 95..98 */
#define WIN_BLOOD_KEY_HOME              95u
#define WIN_BLOOD_KEY_END               96u
#define WIN_BLOOD_KEY_PAGE_UP           97u
#define WIN_BLOOD_KEY_PAGE_DOWN         98u

/* Punctuation: 99..109 */
#define WIN_BLOOD_KEY_MINUS             99u
#define WIN_BLOOD_KEY_EQUALS            100u
#define WIN_BLOOD_KEY_LEFT_BRACKET      101u
#define WIN_BLOOD_KEY_RIGHT_BRACKET     102u
#define WIN_BLOOD_KEY_BACKSLASH         103u
#define WIN_BLOOD_KEY_SEMICOLON         104u
#define WIN_BLOOD_KEY_APOSTROPHE        105u
#define WIN_BLOOD_KEY_GRAVE             106u
#define WIN_BLOOD_KEY_COMMA             107u
#define WIN_BLOOD_KEY_PERIOD            108u
#define WIN_BLOOD_KEY_SLASH             109u

/* Lock/system keys: 110..112 */
#define WIN_BLOOD_KEY_SCROLL_LOCK       110u
#define WIN_BLOOD_KEY_PAUSE             111u
#define WIN_BLOOD_KEY_PRINT_SCREEN      112u

/* Mouse buttons & wheel: 113..119 */
#define WIN_BLOOD_KEY_LEFT_MOUSE        113u
#define WIN_BLOOD_KEY_RIGHT_MOUSE       114u
#define WIN_BLOOD_KEY_MIDDLE_MOUSE      115u
#define WIN_BLOOD_KEY_MOUSE_SCROLL_UP   116u
#define WIN_BLOOD_KEY_MOUSE_SCROLL_DOWN 117u
#define WIN_BLOOD_KEY_MOUSE_4           118u
#define WIN_BLOOD_KEY_MOUSE_5           119u

#define WIN_BLOOD_KEY_MAX               120u

static inline void win_blood_key_set(uint64_t *lo, uint64_t *hi, uint32_t key, int down) {
    if (key == WIN_BLOOD_KEY_EMPTY || key >= WIN_BLOOD_KEY_MAX) return;
    if (key < 64u) {
        uint64_t mask = 1ULL << key;
        if (down) *lo |= mask;
        else *lo &= ~mask;
    } else {
        uint64_t mask = 1ULL << (key - 64u);
        if (down) *hi |= mask;
        else *hi &= ~mask;
    }
}

static inline int win_blood_key_get(uint64_t lo, uint64_t hi, uint32_t key) {
    if (key == WIN_BLOOD_KEY_EMPTY || key >= WIN_BLOOD_KEY_MAX) return 0;
    if (key < 64u) return (int)((lo >> key) & 1ULL);
    return (int)((hi >> (key - 64u)) & 1ULL);
}

typedef struct WinBloodEvent {
    uint32_t event_type;
    uint32_t key;
} WinBloodEvent;

_Static_assert(sizeof(WinBloodEvent) == 8, "WinBloodEvent size");

typedef struct WinBloodSnapshot {
    uint64_t pressed_lo;
    uint64_t pressed_hi;
    float width;
    float height;
    float scale;
    float mouse_x;
    float mouse_y;
    float mouse_dx;
    float mouse_dy;
    float scroll_x;
    float scroll_y;
    uint32_t backend;
    uint32_t event_count;
    uint32_t text_len;
    uint32_t flags;
    uint32_t reserved;
} WinBloodSnapshot;

_Static_assert(sizeof(WinBloodSnapshot) == 72, "WinBloodSnapshot size");

uint64_t win_blood_create(
    int32_t x,
    int32_t y,
    int32_t width,
    int32_t height,
    const char *title,
    uint32_t preferred_backend
);
void win_blood_destroy(uint64_t handle);
int32_t win_blood_poll(
    uint64_t handle,
    uint32_t wait_for_event,
    WinBloodSnapshot *out_snap,
    WinBloodEvent *out_events,
    size_t max_events,
    uint8_t *out_text,
    size_t max_text
);
int32_t win_blood_get_snapshot(uint64_t handle, WinBloodSnapshot *out_snap);
uint32_t win_blood_backend(uint64_t handle);
void win_blood_wake(uint64_t handle);
void win_blood_set_title(uint64_t handle, const char *title);
void win_blood_set_size(uint64_t handle, int32_t width, int32_t height);
void win_blood_set_fullscreen(uint64_t handle, uint32_t on);
void win_blood_maximize(uint64_t handle);
void win_blood_set_minimized(uint64_t handle, uint32_t minimized);
void win_blood_set_cursor(uint64_t handle, uint32_t shape);
void win_blood_set_pointer_lock(uint64_t handle, uint32_t locked);
uint64_t win_blood_create_vk_surface(
    uint64_t handle,
    uint64_t vk_instance,
    uint64_t get_instance_proc_addr
);
void win_blood_set_clipboard(uint64_t handle, const uint8_t *text, size_t len);
uint64_t win_blood_get_clipboard(uint64_t handle, uint8_t *out, size_t max_len);

#ifdef __cplusplus
}
#endif

#endif /* WIN_BLOOD_ABI_H */
