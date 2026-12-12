#ifndef KIRA_WAYLAND_SEAT_H
#define KIRA_WAYLAND_SEAT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * KiraOS v2.6.0 Wayland wl_seat Pointer/Keyboard/Touch Focus Arbiter &
 * FPS Relative-Pointer Lock / Confinement Manager
 *
 * Pure C11, 100% self-contained, zero external dependencies.
 * All public symbols are prefixed with kira_seat_ / KIRA_SEAT_.
 *
 * Implements:
 *   - wl_seat capability bitmask (POINTER | KEYBOARD | TOUCH) and seat naming
 *   - Strictly monotonic uint32_t event serial generator (wrap-safe, non-zero)
 *   - Surface registry with z-order hit-testing and surface-local transforms
 *   - Keyboard focus arbiter with clean LEAVE -> ENTER transitions, pressed
 *     key tracking, and XKB modifier state propagation
 *   - Pointer focus arbiter with global->local coordinate transforms, button
 *     and axis routing
 *   - Gaming pointer-lock (zwp_pointer_constraints_v1 + zwp_relative_pointer_v1)
 *     for active fullscreen surfaces: forwards raw dx/dy relative motion deltas
 *     while clamping/pinning the virtual cursor inside the locked surface
 *   - Pointer confinement: clamps virtual cursor strictly inside a confinement
 *     rectangle
 *   - Multi-touch slot table supporting up to 10 simultaneous fingers with
 *     down / motion / up / cancel / frame lifecycle
 */

#ifdef __cplusplus
extern "C" {
#endif

/* Capacity limits */
#define KIRA_SEAT_MAX_SURFACES      64U
#define KIRA_SEAT_MAX_TOUCH_SLOTS   10U
#define KIRA_SEAT_MAX_PRESSED_KEYS  32U
#define KIRA_SEAT_MAX_EVENTS        256U
#define KIRA_SEAT_NAME_MAX          32U

/* wl_seat capability bitmask (mirrors Wayland wl_seat_capability) */
#define KIRA_SEAT_CAP_NONE          0U
#define KIRA_SEAT_CAP_POINTER       (1U << 0)
#define KIRA_SEAT_CAP_KEYBOARD      (1U << 1)
#define KIRA_SEAT_CAP_TOUCH         (1U << 2)
#define KIRA_SEAT_CAP_ALL           (KIRA_SEAT_CAP_POINTER | \
                                     KIRA_SEAT_CAP_KEYBOARD | \
                                     KIRA_SEAT_CAP_TOUCH)

/* W29 M5: Freeform keyboard host-escape mask bitflags */
#define KIRA_SEAT_ESC_SUPER         (1U << 0)
#define KIRA_SEAT_ESC_ALT_TAB       (1U << 1)
#define KIRA_SEAT_ESC_ALT_F4        (1U << 2)
#define KIRA_SEAT_ESC_CTRL_ALT      (1U << 3)
#define KIRA_SEAT_ESC_DEFAULT       (KIRA_SEAT_ESC_SUPER | \
                                     KIRA_SEAT_ESC_ALT_TAB | \
                                     KIRA_SEAT_ESC_ALT_F4 | \
                                     KIRA_SEAT_ESC_CTRL_ALT)

/* Standard XKB modifier bits for mods_depressed (wl_keyboard::modifiers) */
#define KIRA_SEAT_MOD_SHIFT         (1U << 0)
#define KIRA_SEAT_MOD_CAPS          (1U << 1)
#define KIRA_SEAT_MOD_CTRL          (1U << 2)
#define KIRA_SEAT_MOD_ALT           (1U << 3)
#define KIRA_SEAT_MOD_SUPER         (1U << 6)

/* Return / status codes */
typedef enum {
    KIRA_SEAT_OK                =  0,
    KIRA_SEAT_ERR_INVALID_ARG   = -1,
    KIRA_SEAT_ERR_NO_CAP        = -2,
    KIRA_SEAT_ERR_FULL          = -3,
    KIRA_SEAT_ERR_NOT_FOUND     = -4,
    KIRA_SEAT_ERR_EXISTS        = -5,
    KIRA_SEAT_ERR_STATE         = -6,
    KIRA_SEAT_ERR_NOT_FULLSCREEN = -7,
    KIRA_SEAT_ERR_NO_SURFACE    = -8
} kira_seat_status_t;

/* Key / pointer button state */
typedef enum {
    KIRA_SEAT_STATE_RELEASED = 0,
    KIRA_SEAT_STATE_PRESSED  = 1,
    KIRA_SEAT_STATE_REPEAT   = 2
} kira_seat_button_state_t;

/* Pointer scroll axis */
typedef enum {
    KIRA_SEAT_AXIS_VERTICAL   = 0,
    KIRA_SEAT_AXIS_HORIZONTAL = 1
} kira_seat_axis_t;

/* Pointer constraint mode */
typedef enum {
    KIRA_SEAT_PTR_MODE_NORMAL   = 0,
    KIRA_SEAT_PTR_MODE_LOCKED   = 1,
    KIRA_SEAT_PTR_MODE_CONFINED = 2
} kira_seat_ptr_mode_t;

/* zwp_pointer_constraints_v1 lifetime */
typedef enum {
    KIRA_SEAT_CONSTRAINT_ONESHOT    = 1,
    KIRA_SEAT_CONSTRAINT_PERSISTENT = 2
} kira_seat_constraint_lifetime_t;

/* Emitted seat event types */
typedef enum {
    KIRA_SEAT_EVENT_NONE = 0,
    KIRA_SEAT_EVENT_CAPABILITIES,
    KIRA_SEAT_EVENT_KBD_LEAVE,
    KIRA_SEAT_EVENT_KBD_ENTER,
    KIRA_SEAT_EVENT_KBD_KEY,
    KIRA_SEAT_EVENT_KBD_MODIFIERS,
    KIRA_SEAT_EVENT_PTR_LEAVE,
    KIRA_SEAT_EVENT_PTR_ENTER,
    KIRA_SEAT_EVENT_PTR_MOTION,
    KIRA_SEAT_EVENT_PTR_RELATIVE_MOTION,
    KIRA_SEAT_EVENT_PTR_BUTTON,
    KIRA_SEAT_EVENT_PTR_AXIS,
    KIRA_SEAT_EVENT_PTR_LOCKED,
    KIRA_SEAT_EVENT_PTR_UNLOCKED,
    KIRA_SEAT_EVENT_PTR_CONFINED,
    KIRA_SEAT_EVENT_PTR_UNCONFINED,
    KIRA_SEAT_EVENT_TOUCH_DOWN,
    KIRA_SEAT_EVENT_TOUCH_MOTION,
    KIRA_SEAT_EVENT_TOUCH_UP,
    KIRA_SEAT_EVENT_TOUCH_CANCEL,
    KIRA_SEAT_EVENT_TOUCH_FRAME
} kira_seat_event_type_t;

/* Axis-aligned integer rectangle */
typedef struct {
    int32_t x;
    int32_t y;
    int32_t width;
    int32_t height;
} kira_seat_rect_t;

/* Registered compositor surface geometry & flags */
typedef struct {
    uint32_t         id;
    kira_seat_rect_t bounds;          /* Global compositor coordinates */
    int32_t          z_order;         /* Higher z_order is visually on top */
    uint64_t         order_seq;       /* Tie-breaker: higher is newer */
    bool             mapped;          /* Visible & eligible for focus */
    bool             fullscreen;      /* Eligible for gaming pointer-lock */
    bool             accepts_input;   /* False for click-through overlays */
    bool             has_input_region;/* Optional surface-local input rect */
    kira_seat_rect_t input_region;    /* Surface-local coordinates */
} kira_seat_surface_t;

/* XKB modifier state */
typedef struct {
    uint32_t mods_depressed;
    uint32_t mods_latched;
    uint32_t mods_locked;
    uint32_t group;
} kira_seat_modifiers_t;

/* Multi-touch slot state */
typedef struct {
    bool     active;
    int32_t  slot_id;                 /* 0 .. KIRA_SEAT_MAX_TOUCH_SLOTS - 1 */
    uint32_t surface_id;              /* Surface grabbed on touch_down */
    double   global_x;
    double   global_y;
    double   surface_x;
    double   surface_y;
    uint32_t down_serial;
    uint32_t last_time_ms;
} kira_seat_touch_slot_t;

/* Pointer lock / confinement state */
typedef struct {
    kira_seat_ptr_mode_t            mode;
    kira_seat_constraint_lifetime_t lifetime;
    uint32_t                        surface_id;
    kira_seat_rect_t                confine_rect_global; /* Global clamp rect */
    bool                            has_hint;
    double                          hint_sx;
    double                          hint_sy;
    uint32_t                        serial;
    bool                            has_confine_local;
    kira_seat_rect_t                confine_rect_local;
} kira_seat_ptr_constraint_t;

/* Unified seat event payload */
typedef struct {
    kira_seat_event_type_t type;
    uint32_t               serial;
    uint32_t               surface_id;
    uint32_t               time_ms;
    uint64_t               time_usec;

    union {
        struct {
            uint32_t capabilities;
        } caps;

        struct {
            uint32_t key_count;
            uint32_t keys[KIRA_SEAT_MAX_PRESSED_KEYS];
        } kbd_enter;

        struct {
            uint32_t                 keycode;
            kira_seat_button_state_t state;
        } kbd_key;

        kira_seat_modifiers_t kbd_mods;

        struct {
            double surface_x;
            double surface_y;
        } ptr_motion;

        struct {
            double dx;
            double dy;
            double dx_unaccel;
            double dy_unaccel;
        } ptr_rel;

        struct {
            uint32_t                 button;
            kira_seat_button_state_t state;
        } ptr_button;

        struct {
            kira_seat_axis_t axis;
            double           value;
        } ptr_axis;

        struct {
            kira_seat_rect_t region_global;
        } ptr_constraint;

        struct {
            int32_t slot_id;
            double  surface_x;
            double  surface_y;
        } touch;
    } data;
} kira_seat_event_t;

/* Optional synchronous event observer callback */
typedef void (*kira_seat_event_cb_t)(const kira_seat_event_t *event,
                                     void *user_data);

/* Main wl_seat arbiter state */
typedef struct {
    char                       name[KIRA_SEAT_NAME_MAX];
    uint32_t                   capabilities;
    uint32_t                   serial_counter;
    uint64_t                   surface_seq;

    /* Surface registry */
    kira_seat_surface_t        surfaces[KIRA_SEAT_MAX_SURFACES];
    size_t                     surface_count;

    /* Keyboard focus & state */
    uint32_t                   kbd_focus_surface;
    uint32_t                   pressed_keys[KIRA_SEAT_MAX_PRESSED_KEYS];
    uint32_t                   pressed_key_count;
    kira_seat_modifiers_t      modifiers;
    int32_t                    kbd_repeat_rate;
    int32_t                    kbd_repeat_delay;
    uint32_t                   host_escape_mask;
    uint64_t                   held_keys_bitmap[2];

    /* Pointer focus & state */
    uint32_t                   ptr_focus_surface;
    uint32_t                   ptr_enter_serial;
    double                     ptr_global_x;
    double                     ptr_global_y;
    double                     ptr_local_x;
    double                     ptr_local_y;
    uint64_t                   ptr_button_mask;
    uint32_t                   ptr_pressed_buttons;
    kira_seat_ptr_constraint_t ptr_constraint;

    /* Multi-touch slot table (up to 10 simultaneous fingers) */
    kira_seat_touch_slot_t     touch_slots[KIRA_SEAT_MAX_TOUCH_SLOTS];
    uint32_t                   active_touch_count;

    /* Event ring buffer */
    kira_seat_event_t          events[KIRA_SEAT_MAX_EVENTS];
    size_t                     event_head;
    size_t                     event_tail;
    size_t                     event_count;
    uint64_t                   events_dropped;

    /* Optional callback */
    kira_seat_event_cb_t       event_cb;
    void                      *event_cb_user_data;
} kira_seat_t;

/* Lifecycle & configuration */
kira_seat_status_t kira_seat_init(kira_seat_t *seat,
                                  const char *name,
                                  uint32_t initial_caps);
void               kira_seat_reset(kira_seat_t *seat);
kira_seat_status_t kira_seat_set_capabilities(kira_seat_t *seat,
                                              uint32_t caps);
uint32_t           kira_seat_get_capabilities(const kira_seat_t *seat);
void               kira_seat_set_event_callback(kira_seat_t *seat,
                                                kira_seat_event_cb_t cb,
                                                void *user_data);

/* Monotonic serial generator */
uint32_t kira_seat_next_serial(kira_seat_t *seat);
uint32_t kira_seat_last_serial(const kira_seat_t *seat);

/* Event queue access */
size_t kira_seat_pending_events(const kira_seat_t *seat);
bool   kira_seat_poll_event(kira_seat_t *seat, kira_seat_event_t *out_event);
void   kira_seat_clear_events(kira_seat_t *seat);

/* Surface registry & hit-testing */
kira_seat_status_t kira_seat_register_surface(kira_seat_t *seat,
                                              uint32_t surface_id,
                                              kira_seat_rect_t bounds,
                                              int32_t z_order,
                                              bool fullscreen);
kira_seat_status_t kira_seat_unregister_surface(kira_seat_t *seat,
                                                uint32_t surface_id);
kira_seat_status_t kira_seat_update_surface(kira_seat_t *seat,
                                            uint32_t surface_id,
                                            kira_seat_rect_t bounds,
                                            int32_t z_order,
                                            bool mapped,
                                            bool fullscreen);
kira_seat_status_t kira_seat_set_surface_input_region(
    kira_seat_t *seat,
    uint32_t surface_id,
    const kira_seat_rect_t *local_region);
kira_seat_status_t kira_seat_set_surface_accepts_input(kira_seat_t *seat,
                                                       uint32_t surface_id,
                                                       bool accepts_input);
const kira_seat_surface_t *kira_seat_find_surface(const kira_seat_t *seat,
                                                  uint32_t surface_id);
uint32_t kira_seat_hit_test(const kira_seat_t *seat,
                            double global_x,
                            double global_y,
                            double *out_local_x,
                            double *out_local_y);

/* Keyboard focus & input */
kira_seat_status_t kira_seat_set_keyboard_focus(kira_seat_t *seat,
                                                uint32_t surface_id);
uint32_t           kira_seat_get_keyboard_focus(const kira_seat_t *seat);
kira_seat_status_t kira_seat_keyboard_key(kira_seat_t *seat,
                                          uint32_t keycode,
                                          kira_seat_button_state_t state,
                                          uint32_t time_ms);
kira_seat_status_t kira_seat_keyboard_modifiers(kira_seat_t *seat,
                                                uint32_t depressed,
                                                uint32_t latched,
                                                uint32_t locked,
                                                uint32_t group);
kira_seat_status_t kira_seat_set_repeat_info(kira_seat_t *seat,
                                             int32_t rate_hz,
                                             int32_t delay_ms);

/* Pointer focus, motion & input */
uint32_t           kira_seat_get_pointer_focus(const kira_seat_t *seat);
void               kira_seat_get_pointer_pos(const kira_seat_t *seat,
                                             double *out_global_x,
                                             double *out_global_y,
                                             double *out_local_x,
                                             double *out_local_y);
kira_seat_status_t kira_seat_pointer_motion_abs(kira_seat_t *seat,
                                                double global_x,
                                                double global_y,
                                                uint32_t time_ms);
kira_seat_status_t kira_seat_pointer_motion_rel(kira_seat_t *seat,
                                                double dx,
                                                double dy,
                                                double dx_unaccel,
                                                double dy_unaccel,
                                                uint64_t time_usec);
kira_seat_status_t kira_seat_pointer_button(kira_seat_t *seat,
                                            uint32_t button,
                                            kira_seat_button_state_t state,
                                            uint32_t time_ms);
kira_seat_status_t kira_seat_pointer_axis(kira_seat_t *seat,
                                          kira_seat_axis_t axis,
                                          double value,
                                          uint32_t time_ms);

/* Gaming pointer-lock & pointer-confinement */
kira_seat_status_t kira_seat_lock_pointer(
    kira_seat_t *seat,
    uint32_t surface_id,
    kira_seat_constraint_lifetime_t lifetime);
kira_seat_status_t kira_seat_set_cursor_position_hint(kira_seat_t *seat,
                                                      uint32_t surface_id,
                                                      double surface_x,
                                                      double surface_y);
kira_seat_status_t kira_seat_confine_pointer(
    kira_seat_t *seat,
    uint32_t surface_id,
    const kira_seat_rect_t *local_region,
    kira_seat_constraint_lifetime_t lifetime);
kira_seat_status_t kira_seat_unlock_pointer(kira_seat_t *seat);
kira_seat_ptr_mode_t kira_seat_get_pointer_mode(const kira_seat_t *seat);

/* W29 M2: wp-pointer-warp-v1 */
int kira_seat_warp_pointer(kira_seat_t *seat,
                           uint32_t surface_id,
                           int32_t fixed_x,
                           int32_t fixed_y,
                           uint32_t enter_serial,
                           bool system_modal_active);
int kira_seat_warp_w29_selftest(void);

/* W29 M5: Freeform keyboard host-escape mask & held-keys release flush */
void   kira_seat_set_host_escape_mask(kira_seat_t *seat, uint32_t mask);
bool   kira_seat_is_host_escape(const kira_seat_t *seat,
                                uint32_t keycode,
                                uint32_t mods_depressed);
size_t kira_seat_flush_held_keys(kira_seat_t *seat,
                                 uint32_t surface_id,
                                 uint32_t time_ms);
int    kira_seat_freeform_w29_selftest(void);

/* Multi-touch slot table (up to 10 simultaneous fingers) */
kira_seat_status_t kira_seat_touch_down(kira_seat_t *seat,
                                        int32_t slot_id,
                                        double global_x,
                                        double global_y,
                                        uint32_t time_ms);
kira_seat_status_t kira_seat_touch_motion(kira_seat_t *seat,
                                          int32_t slot_id,
                                          double global_x,
                                          double global_y,
                                          uint32_t time_ms);
kira_seat_status_t kira_seat_touch_up(kira_seat_t *seat,
                                      int32_t slot_id,
                                      uint32_t time_ms);
kira_seat_status_t kira_seat_touch_cancel(kira_seat_t *seat);
kira_seat_status_t kira_seat_touch_cancel_surface(kira_seat_t *seat,
                                                  uint32_t surface_id);
kira_seat_status_t kira_seat_touch_frame(kira_seat_t *seat);
uint32_t           kira_seat_touch_active_count(const kira_seat_t *seat);
kira_seat_status_t kira_seat_touch_get_slot(const kira_seat_t *seat,
                                            int32_t slot_id,
                                            kira_seat_touch_slot_t *out_slot);


/* Desktop Station & Secure Input Isolation */
typedef enum {
    KIRA_DESK_DEFAULT = 0,
    KIRA_DESK_SECURE  = 1,
    KIRA_DESK_NOIO    = 2
} kira_desk_tier_t;

typedef struct {
    kira_desk_tier_t active_tier;
    uint32_t         locker_pid;
    uint32_t         secure_input_pid;
    uint32_t         clip_epoch[3];
    uint8_t          active_integrity_level;
    uint8_t          fail_closed_blanked;
    uint8_t          reserved[2];
} kira_desk_iso_t;

void kira_desk_iso_init(kira_desk_iso_t *iso);
int  kira_desk_iso_switch_tier(kira_desk_iso_t *iso,
                               kira_desk_tier_t tier,
                               uint32_t locker_pid,
                               uint8_t integrity_level);
int  kira_desk_iso_check_uipi(const kira_desk_iso_t *iso,
                              uint8_t client_integrity_level);
int  kira_desk_iso_acquire_secure_input(kira_desk_iso_t *iso,
                                        uint32_t client_pid,
                                        uint8_t client_integrity_level);
int  kira_desk_iso_reclaim_dead_pid(kira_desk_iso_t *iso, uint32_t dead_pid);
int  kira_desk_iso_selftest(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRA_WAYLAND_SEAT_H */
