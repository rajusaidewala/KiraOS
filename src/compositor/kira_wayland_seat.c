#include "kira_wayland_seat.h"

#include <errno.h>
#include <string.h>

/* -------------------------------------------------------------------------
 * Internal helpers
 * ------------------------------------------------------------------------- */

static uint32_t kira_seat_popcount64(uint64_t mask) {
    uint32_t count = 0U;
    while (mask != 0ULL) {
        mask &= (mask - 1ULL);
        count++;
    }
    return count;
}

static uint32_t kira_seat_button_bit(uint32_t button) {
    if (button >= 0x110U && button < (0x110U + 64U)) {
        return button - 0x110U;
    }
    return button & 63U;
}

static void kira_seat_emit_event(kira_seat_t *seat,
                                 const kira_seat_event_t *ev) {
    if (seat->event_count < KIRA_SEAT_MAX_EVENTS) {
        seat->events[seat->event_tail] = *ev;
        seat->event_tail = (seat->event_tail + 1U) % KIRA_SEAT_MAX_EVENTS;
        seat->event_count++;
    } else {
        seat->events_dropped++;
    }

    if (seat->event_cb != NULL) {
        seat->event_cb(ev, seat->event_cb_user_data);
    }
}

static kira_seat_surface_t *kira_seat_find_surface_mut(kira_seat_t *seat,
                                                       uint32_t surface_id) {
    if (seat == NULL || surface_id == 0U) {
        return NULL;
    }
    for (size_t i = 0U; i < seat->surface_count; ++i) {
        if (seat->surfaces[i].id == surface_id) {
            return &seat->surfaces[i];
        }
    }
    return NULL;
}

static void kira_seat_clamp_to_rect(const kira_seat_rect_t *rect,
                                    double *x,
                                    double *y) {
    double min_x = (double)rect->x;
    double min_y = (double)rect->y;
    double max_x = (rect->width > 1)
                       ? ((double)rect->x + (double)(rect->width - 1))
                       : min_x;
    double max_y = (rect->height > 1)
                       ? ((double)rect->y + (double)(rect->height - 1))
                       : min_y;

    if (*x < min_x) {
        *x = min_x;
    } else if (*x > max_x) {
        *x = max_x;
    }

    if (*y < min_y) {
        *y = min_y;
    } else if (*y > max_y) {
        *y = max_y;
    }
}

static bool kira_seat_intersect_rect(kira_seat_rect_t a,
                                     kira_seat_rect_t b,
                                     kira_seat_rect_t *out) {
    int32_t x1 = (a.x > b.x) ? a.x : b.x;
    int32_t y1 = (a.y > b.y) ? a.y : b.y;
    int32_t a_x2 = a.x + a.width;
    int32_t b_x2 = b.x + b.width;
    int32_t a_y2 = a.y + a.height;
    int32_t b_y2 = b.y + b.height;
    int32_t x2 = (a_x2 < b_x2) ? a_x2 : b_x2;
    int32_t y2 = (a_y2 < b_y2) ? a_y2 : b_y2;

    if (x2 <= x1 || y2 <= y1) {
        return false;
    }
    out->x = x1;
    out->y = y1;
    out->width = x2 - x1;
    out->height = y2 - y1;
    return true;
}

static void kira_seat_set_pointer_focus_internal(kira_seat_t *seat,
                                                 uint32_t new_surface_id,
                                                 double local_x,
                                                 double local_y,
                                                 uint32_t time_ms) {
    if (seat->ptr_focus_surface == new_surface_id) {
        if (new_surface_id != 0U) {
            seat->ptr_local_x = local_x;
            seat->ptr_local_y = local_y;
        }
        return;
    }

    if (seat->ptr_focus_surface != 0U) {
        kira_seat_event_t leave_ev;
        memset(&leave_ev, 0, sizeof(leave_ev));
        leave_ev.type = KIRA_SEAT_EVENT_PTR_LEAVE;
        leave_ev.serial = kira_seat_next_serial(seat);
        leave_ev.surface_id = seat->ptr_focus_surface;
        leave_ev.time_ms = time_ms;
        kira_seat_emit_event(seat, &leave_ev);
    }

    seat->ptr_focus_surface = new_surface_id;
    if (new_surface_id != 0U) {
        seat->ptr_local_x = local_x;
        seat->ptr_local_y = local_y;

        kira_seat_event_t enter_ev;
        memset(&enter_ev, 0, sizeof(enter_ev));
        enter_ev.type = KIRA_SEAT_EVENT_PTR_ENTER;
        enter_ev.serial = kira_seat_next_serial(seat);
        enter_ev.surface_id = new_surface_id;
        enter_ev.time_ms = time_ms;
        enter_ev.data.ptr_motion.surface_x = local_x;
        enter_ev.data.ptr_motion.surface_y = local_y;
        seat->ptr_enter_serial = enter_ev.serial;
        kira_seat_emit_event(seat, &enter_ev);
    } else {
        seat->ptr_enter_serial = 0U;
        seat->ptr_local_x = 0.0;
        seat->ptr_local_y = 0.0;
    }
}

static void kira_seat_refresh_pointer_focus(kira_seat_t *seat,
                                            uint32_t time_ms) {
    if ((seat->capabilities & KIRA_SEAT_CAP_POINTER) == 0U) {
        kira_seat_set_pointer_focus_internal(seat, 0U, 0.0, 0.0, time_ms);
        return;
    }

    if (seat->ptr_constraint.mode != KIRA_SEAT_PTR_MODE_NORMAL) {
        const kira_seat_surface_t *s =
            kira_seat_find_surface(seat, seat->ptr_constraint.surface_id);
        if (s != NULL && s->mapped && s->accepts_input) {
            double lx = seat->ptr_global_x - (double)s->bounds.x;
            double ly = seat->ptr_global_y - (double)s->bounds.y;
            kira_seat_set_pointer_focus_internal(seat, s->id, lx, ly, time_ms);
            return;
        }
        (void)kira_seat_unlock_pointer(seat);
    }

    double lx = 0.0;
    double ly = 0.0;
    uint32_t hit = kira_seat_hit_test(seat,
                                      seat->ptr_global_x,
                                      seat->ptr_global_y,
                                      &lx,
                                      &ly);
    kira_seat_set_pointer_focus_internal(seat, hit, lx, ly, time_ms);
}

static void kira_seat_release_constraint_internal(kira_seat_t *seat,
                                                  bool apply_hint) {
    kira_seat_ptr_mode_t old_mode = seat->ptr_constraint.mode;
    if (old_mode == KIRA_SEAT_PTR_MODE_NORMAL) {
        return;
    }

    uint32_t surface_id = seat->ptr_constraint.surface_id;
    bool has_hint = seat->ptr_constraint.has_hint;
    double hint_sx = seat->ptr_constraint.hint_sx;
    double hint_sy = seat->ptr_constraint.hint_sy;

    memset(&seat->ptr_constraint, 0, sizeof(seat->ptr_constraint));
    seat->ptr_constraint.mode = KIRA_SEAT_PTR_MODE_NORMAL;

    if (apply_hint && old_mode == KIRA_SEAT_PTR_MODE_LOCKED && has_hint) {
        const kira_seat_surface_t *s = kira_seat_find_surface(seat, surface_id);
        if (s != NULL && s->bounds.width > 0 && s->bounds.height > 0) {
            double gx = (double)s->bounds.x + hint_sx;
            double gy = (double)s->bounds.y + hint_sy;
            kira_seat_clamp_to_rect(&s->bounds, &gx, &gy);
            seat->ptr_global_x = gx;
            seat->ptr_global_y = gy;
            seat->ptr_local_x = gx - (double)s->bounds.x;
            seat->ptr_local_y = gy - (double)s->bounds.y;
        }
    }

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = (old_mode == KIRA_SEAT_PTR_MODE_LOCKED)
                  ? KIRA_SEAT_EVENT_PTR_UNLOCKED
                  : KIRA_SEAT_EVENT_PTR_UNCONFINED;
    ev.serial = kira_seat_next_serial(seat);
    ev.surface_id = surface_id;
    kira_seat_emit_event(seat, &ev);
}

/* -------------------------------------------------------------------------
 * Lifecycle & configuration
 * ------------------------------------------------------------------------- */

kira_seat_status_t kira_seat_init(kira_seat_t *seat,
                                  const char *name,
                                  uint32_t initial_caps) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }

    memset(seat, 0, sizeof(*seat));

    const char *src_name = (name != NULL && name[0] != '\0') ? name : "seat0";
    size_t len = strlen(src_name);
    if (len >= KIRA_SEAT_NAME_MAX) {
        len = KIRA_SEAT_NAME_MAX - 1U;
    }
    memcpy(seat->name, src_name, len);
    seat->name[len] = '\0';

    for (uint32_t i = 0U; i < KIRA_SEAT_MAX_TOUCH_SLOTS; ++i) {
        seat->touch_slots[i].slot_id = (int32_t)i;
    }

    seat->kbd_repeat_rate = 25;
    seat->kbd_repeat_delay = 600;
    seat->host_escape_mask = KIRA_SEAT_ESC_DEFAULT;
    seat->held_keys_bitmap[0] = 0ULL;
    seat->held_keys_bitmap[1] = 0ULL;

    seat->capabilities = initial_caps & KIRA_SEAT_CAP_ALL;

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = KIRA_SEAT_EVENT_CAPABILITIES;
    ev.serial = kira_seat_next_serial(seat);
    ev.data.caps.capabilities = seat->capabilities;
    kira_seat_emit_event(seat, &ev);

    return KIRA_SEAT_OK;
}

void kira_seat_reset(kira_seat_t *seat) {
    if (seat == NULL) {
        return;
    }
    char saved_name[KIRA_SEAT_NAME_MAX];
    memcpy(saved_name, seat->name, sizeof(saved_name));
    uint32_t saved_caps = seat->capabilities;
    (void)kira_seat_init(seat, saved_name, saved_caps);
}

kira_seat_status_t kira_seat_set_capabilities(kira_seat_t *seat,
                                              uint32_t caps) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }

    uint32_t masked = caps & KIRA_SEAT_CAP_ALL;
    if (masked == seat->capabilities) {
        return KIRA_SEAT_OK;
    }

    uint32_t removed = seat->capabilities & ~masked;
    seat->capabilities = masked;

    if ((removed & KIRA_SEAT_CAP_KEYBOARD) != 0U) {
        if (seat->kbd_focus_surface != 0U) {
            uint32_t old_kbd = seat->kbd_focus_surface;
            (void)kira_seat_flush_held_keys(seat, old_kbd, 0U);
            seat->kbd_focus_surface = 0U;
            seat->pressed_key_count = 0U;

            kira_seat_event_t leave_ev;
            memset(&leave_ev, 0, sizeof(leave_ev));
            leave_ev.type = KIRA_SEAT_EVENT_KBD_LEAVE;
            leave_ev.serial = kira_seat_next_serial(seat);
            leave_ev.surface_id = old_kbd;
            kira_seat_emit_event(seat, &leave_ev);
        }
    }

    if ((removed & KIRA_SEAT_CAP_POINTER) != 0U) {
        if (seat->ptr_constraint.mode != KIRA_SEAT_PTR_MODE_NORMAL) {
            kira_seat_release_constraint_internal(seat, false);
        }
        kira_seat_set_pointer_focus_internal(seat, 0U, 0.0, 0.0, 0U);
        seat->ptr_button_mask = 0ULL;
        seat->ptr_pressed_buttons = 0U;
    }

    if ((removed & KIRA_SEAT_CAP_TOUCH) != 0U) {
        if (seat->active_touch_count > 0U) {
            /* Cancel all active touch slots cleanly */
            uint32_t cancelled[KIRA_SEAT_MAX_TOUCH_SLOTS];
            size_t cancelled_count = 0U;
            for (uint32_t i = 0U; i < KIRA_SEAT_MAX_TOUCH_SLOTS; ++i) {
                if (seat->touch_slots[i].active) {
                    uint32_t sid = seat->touch_slots[i].surface_id;
                    bool seen = false;
                    for (size_t j = 0U; j < cancelled_count; ++j) {
                        if (cancelled[j] == sid) {
                            seen = true;
                            break;
                        }
                    }
                    if (!seen && cancelled_count < KIRA_SEAT_MAX_TOUCH_SLOTS) {
                        cancelled[cancelled_count++] = sid;
                    }
                    seat->touch_slots[i].active = false;
                    seat->touch_slots[i].surface_id = 0U;
                }
            }
            seat->active_touch_count = 0U;
            for (size_t j = 0U; j < cancelled_count; ++j) {
                kira_seat_event_t cancel_ev;
                memset(&cancel_ev, 0, sizeof(cancel_ev));
                cancel_ev.type = KIRA_SEAT_EVENT_TOUCH_CANCEL;
                cancel_ev.serial = kira_seat_next_serial(seat);
                cancel_ev.surface_id = cancelled[j];
                kira_seat_emit_event(seat, &cancel_ev);
            }
        }
    }

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = KIRA_SEAT_EVENT_CAPABILITIES;
    ev.serial = kira_seat_next_serial(seat);
    ev.data.caps.capabilities = seat->capabilities;
    kira_seat_emit_event(seat, &ev);

    return KIRA_SEAT_OK;
}

uint32_t kira_seat_get_capabilities(const kira_seat_t *seat) {
    if (seat == NULL) {
        return KIRA_SEAT_CAP_NONE;
    }
    return seat->capabilities;
}

void kira_seat_set_event_callback(kira_seat_t *seat,
                                  kira_seat_event_cb_t cb,
                                  void *user_data) {
    if (seat == NULL) {
        return;
    }
    seat->event_cb = cb;
    seat->event_cb_user_data = user_data;
}

/* -------------------------------------------------------------------------
 * Monotonic serial generator
 * ------------------------------------------------------------------------- */

uint32_t kira_seat_next_serial(kira_seat_t *seat) {
    if (seat == NULL) {
        return 0U;
    }
    seat->serial_counter++;
    if (seat->serial_counter == 0U) {
        seat->serial_counter = 1U;
    }
    return seat->serial_counter;
}

uint32_t kira_seat_last_serial(const kira_seat_t *seat) {
    if (seat == NULL) {
        return 0U;
    }
    return seat->serial_counter;
}

/* -------------------------------------------------------------------------
 * Event queue access
 * ------------------------------------------------------------------------- */

size_t kira_seat_pending_events(const kira_seat_t *seat) {
    if (seat == NULL) {
        return 0U;
    }
    return seat->event_count;
}

bool kira_seat_poll_event(kira_seat_t *seat, kira_seat_event_t *out_event) {
    if (seat == NULL || out_event == NULL || seat->event_count == 0U) {
        return false;
    }
    *out_event = seat->events[seat->event_head];
    seat->event_head = (seat->event_head + 1U) % KIRA_SEAT_MAX_EVENTS;
    seat->event_count--;
    return true;
}

void kira_seat_clear_events(kira_seat_t *seat) {
    if (seat == NULL) {
        return;
    }
    seat->event_head = 0U;
    seat->event_tail = 0U;
    seat->event_count = 0U;
}

/* -------------------------------------------------------------------------
 * Surface registry & hit-testing
 * ------------------------------------------------------------------------- */

kira_seat_status_t kira_seat_register_surface(kira_seat_t *seat,
                                              uint32_t surface_id,
                                              kira_seat_rect_t bounds,
                                              int32_t z_order,
                                              bool fullscreen) {
    if (seat == NULL || surface_id == 0U ||
        bounds.width <= 0 || bounds.height <= 0) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if (kira_seat_find_surface(seat, surface_id) != NULL) {
        return KIRA_SEAT_ERR_EXISTS;
    }
    if (seat->surface_count >= KIRA_SEAT_MAX_SURFACES) {
        return KIRA_SEAT_ERR_FULL;
    }

    kira_seat_surface_t *s = &seat->surfaces[seat->surface_count++];
    memset(s, 0, sizeof(*s));
    s->id = surface_id;
    s->bounds = bounds;
    s->z_order = z_order;
    s->order_seq = ++seat->surface_seq;
    s->mapped = true;
    s->fullscreen = fullscreen;
    s->accepts_input = true;
    s->has_input_region = false;

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_unregister_surface(kira_seat_t *seat,
                                                uint32_t surface_id) {
    if (seat == NULL || surface_id == 0U) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }

    size_t idx = seat->surface_count;
    for (size_t i = 0U; i < seat->surface_count; ++i) {
        if (seat->surfaces[i].id == surface_id) {
            idx = i;
            break;
        }
    }
    if (idx == seat->surface_count) {
        return KIRA_SEAT_ERR_NOT_FOUND;
    }

    /* Cleanly tear down any constraints, focus, or active touch grabs */
    if (seat->ptr_constraint.mode != KIRA_SEAT_PTR_MODE_NORMAL &&
        seat->ptr_constraint.surface_id == surface_id) {
        kira_seat_release_constraint_internal(seat, false);
    }

    if (seat->kbd_focus_surface == surface_id) {
        (void)kira_seat_set_keyboard_focus(seat, 0U);
    }

    if (seat->active_touch_count > 0U) {
        (void)kira_seat_touch_cancel_surface(seat, surface_id);
    }

    /* Remove entry from surface array */
    for (size_t i = idx; i + 1U < seat->surface_count; ++i) {
        seat->surfaces[i] = seat->surfaces[i + 1U];
    }
    seat->surface_count--;

    if (seat->ptr_focus_surface == surface_id) {
        kira_seat_refresh_pointer_focus(seat, 0U);
    }

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_update_surface(kira_seat_t *seat,
                                            uint32_t surface_id,
                                            kira_seat_rect_t bounds,
                                            int32_t z_order,
                                            bool mapped,
                                            bool fullscreen) {
    if (seat == NULL || surface_id == 0U ||
        bounds.width <= 0 || bounds.height <= 0) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }

    kira_seat_surface_t *s = kira_seat_find_surface_mut(seat, surface_id);
    if (s == NULL) {
        return KIRA_SEAT_ERR_NOT_FOUND;
    }

    s->bounds = bounds;
    s->z_order = z_order;
    s->mapped = mapped;
    s->fullscreen = fullscreen;

    /* If a locked surface loses fullscreen or becomes unmapped, unlock */
    if (seat->ptr_constraint.mode == KIRA_SEAT_PTR_MODE_LOCKED &&
        seat->ptr_constraint.surface_id == surface_id) {
        if (!mapped || !fullscreen) {
            kira_seat_release_constraint_internal(seat, false);
        } else {
            seat->ptr_constraint.confine_rect_global = bounds;
            kira_seat_clamp_to_rect(&bounds,
                                    &seat->ptr_global_x,
                                    &seat->ptr_global_y);
            seat->ptr_local_x = seat->ptr_global_x - (double)bounds.x;
            seat->ptr_local_y = seat->ptr_global_y - (double)bounds.y;
        }
    } else if (seat->ptr_constraint.mode == KIRA_SEAT_PTR_MODE_CONFINED &&
               seat->ptr_constraint.surface_id == surface_id) {
        if (!mapped) {
            kira_seat_release_constraint_internal(seat, false);
        } else {
            kira_seat_rect_t new_confine = bounds;
            bool valid_confine = true;
            if (seat->ptr_constraint.has_confine_local) {
                kira_seat_rect_t req_global;
                req_global.x = bounds.x + seat->ptr_constraint.confine_rect_local.x;
                req_global.y = bounds.y + seat->ptr_constraint.confine_rect_local.y;
                req_global.width = seat->ptr_constraint.confine_rect_local.width;
                req_global.height = seat->ptr_constraint.confine_rect_local.height;
                if (!kira_seat_intersect_rect(bounds, req_global, &new_confine)) {
                    valid_confine = false;
                }
            }
            if (!valid_confine) {
                kira_seat_release_constraint_internal(seat, false);
            } else {
                seat->ptr_constraint.confine_rect_global = new_confine;
                kira_seat_clamp_to_rect(&seat->ptr_constraint.confine_rect_global,
                                        &seat->ptr_global_x,
                                        &seat->ptr_global_y);
                seat->ptr_local_x = seat->ptr_global_x - (double)bounds.x;
                seat->ptr_local_y = seat->ptr_global_y - (double)bounds.y;
            }
        }
    }

    if (!mapped) {
        if (seat->kbd_focus_surface == surface_id) {
            (void)kira_seat_set_keyboard_focus(seat, 0U);
        }
        if (seat->active_touch_count > 0U) {
            (void)kira_seat_touch_cancel_surface(seat, surface_id);
        }
    }

    if (seat->ptr_focus_surface == surface_id || !mapped) {
        kira_seat_refresh_pointer_focus(seat, 0U);
    }

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_set_surface_input_region(
    kira_seat_t *seat,
    uint32_t surface_id,
    const kira_seat_rect_t *local_region) {
    if (seat == NULL || surface_id == 0U) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    kira_seat_surface_t *s = kira_seat_find_surface_mut(seat, surface_id);
    if (s == NULL) {
        return KIRA_SEAT_ERR_NOT_FOUND;
    }

    if (local_region == NULL) {
        s->has_input_region = false;
        memset(&s->input_region, 0, sizeof(s->input_region));
    } else {
        if (local_region->width <= 0 || local_region->height <= 0) {
            return KIRA_SEAT_ERR_INVALID_ARG;
        }
        s->has_input_region = true;
        s->input_region = *local_region;
    }
    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_set_surface_accepts_input(kira_seat_t *seat,
                                                       uint32_t surface_id,
                                                       bool accepts_input) {
    if (seat == NULL || surface_id == 0U) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    kira_seat_surface_t *s = kira_seat_find_surface_mut(seat, surface_id);
    if (s == NULL) {
        return KIRA_SEAT_ERR_NOT_FOUND;
    }
    s->accepts_input = accepts_input;
    if (!accepts_input) {
        bool constraint_released = false;
        if (seat->ptr_constraint.mode != KIRA_SEAT_PTR_MODE_NORMAL &&
            seat->ptr_constraint.surface_id == surface_id) {
            kira_seat_release_constraint_internal(seat, false);
            constraint_released = true;
        }
        if (seat->kbd_focus_surface == surface_id) {
            (void)kira_seat_set_keyboard_focus(seat, 0U);
        }
        if (seat->active_touch_count > 0U) {
            (void)kira_seat_touch_cancel_surface(seat, surface_id);
        }
        if (seat->ptr_focus_surface == surface_id || constraint_released) {
            kira_seat_refresh_pointer_focus(seat, 0U);
        }
    }
    return KIRA_SEAT_OK;
}

const kira_seat_surface_t *kira_seat_find_surface(const kira_seat_t *seat,
                                                  uint32_t surface_id) {
    if (seat == NULL || surface_id == 0U) {
        return NULL;
    }
    for (size_t i = 0U; i < seat->surface_count; ++i) {
        if (seat->surfaces[i].id == surface_id) {
            return &seat->surfaces[i];
        }
    }
    return NULL;
}

uint32_t kira_seat_hit_test(const kira_seat_t *seat,
                            double global_x,
                            double global_y,
                            double *out_local_x,
                            double *out_local_y) {
    if (seat == NULL) {
        return 0U;
    }

    const kira_seat_surface_t *best = NULL;

    for (size_t i = 0U; i < seat->surface_count; ++i) {
        const kira_seat_surface_t *s = &seat->surfaces[i];
        if (!s->mapped || !s->accepts_input ||
            s->bounds.width <= 0 || s->bounds.height <= 0) {
            continue;
        }

        double sx0 = (double)s->bounds.x;
        double sy0 = (double)s->bounds.y;
        double sx1 = sx0 + (double)s->bounds.width;
        double sy1 = sy0 + (double)s->bounds.height;

        if (global_x < sx0 || global_x >= sx1 ||
            global_y < sy0 || global_y >= sy1) {
            continue;
        }

        double lx = global_x - sx0;
        double ly = global_y - sy0;

        if (s->has_input_region) {
            double rx0 = (double)s->input_region.x;
            double ry0 = (double)s->input_region.y;
            double rx1 = rx0 + (double)s->input_region.width;
            double ry1 = ry0 + (double)s->input_region.height;
            if (lx < rx0 || lx >= rx1 || ly < ry0 || ly >= ry1) {
                continue;
            }
        }

        if (best == NULL ||
            s->z_order > best->z_order ||
            (s->z_order == best->z_order && s->order_seq > best->order_seq)) {
            best = s;
        }
    }

    if (best == NULL) {
        if (out_local_x != NULL) {
            *out_local_x = 0.0;
        }
        if (out_local_y != NULL) {
            *out_local_y = 0.0;
        }
        return 0U;
    }

    if (out_local_x != NULL) {
        *out_local_x = global_x - (double)best->bounds.x;
    }
    if (out_local_y != NULL) {
        *out_local_y = global_y - (double)best->bounds.y;
    }
    return best->id;
}

/* -------------------------------------------------------------------------
 * Keyboard focus & input
 * ------------------------------------------------------------------------- */

kira_seat_status_t kira_seat_set_keyboard_focus(kira_seat_t *seat,
                                                uint32_t surface_id) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_KEYBOARD) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }
    if (surface_id == seat->kbd_focus_surface) {
        return KIRA_SEAT_OK;
    }

    if (surface_id != 0U) {
        const kira_seat_surface_t *target =
            kira_seat_find_surface(seat, surface_id);
        if (target == NULL) {
            return KIRA_SEAT_ERR_NOT_FOUND;
        }
        if (!target->mapped || !target->accepts_input) {
            return KIRA_SEAT_ERR_STATE;
        }
    }

    uint32_t prev_surface = seat->kbd_focus_surface;

    /* Leaving a pointer-locked or confined surface releases its constraint */
    if (prev_surface != 0U &&
        seat->ptr_constraint.mode != KIRA_SEAT_PTR_MODE_NORMAL &&
        seat->ptr_constraint.surface_id == prev_surface) {
        kira_seat_release_constraint_internal(seat, true);
    }

    if (prev_surface != 0U) {
        (void)kira_seat_flush_held_keys(seat, prev_surface, 0U);

        kira_seat_event_t leave_ev;
        memset(&leave_ev, 0, sizeof(leave_ev));
        leave_ev.type = KIRA_SEAT_EVENT_KBD_LEAVE;
        leave_ev.serial = kira_seat_next_serial(seat);
        leave_ev.surface_id = prev_surface;
        kira_seat_emit_event(seat, &leave_ev);
    }

    seat->kbd_focus_surface = surface_id;

    if (surface_id != 0U) {
        kira_seat_event_t enter_ev;
        memset(&enter_ev, 0, sizeof(enter_ev));
        enter_ev.type = KIRA_SEAT_EVENT_KBD_ENTER;
        enter_ev.serial = kira_seat_next_serial(seat);
        enter_ev.surface_id = surface_id;
        enter_ev.data.kbd_enter.key_count = seat->pressed_key_count;
        if (seat->pressed_key_count > 0U) {
            memcpy(enter_ev.data.kbd_enter.keys,
                   seat->pressed_keys,
                   seat->pressed_key_count * sizeof(uint32_t));
        }
        kira_seat_emit_event(seat, &enter_ev);

        kira_seat_event_t mod_ev;
        memset(&mod_ev, 0, sizeof(mod_ev));
        mod_ev.type = KIRA_SEAT_EVENT_KBD_MODIFIERS;
        mod_ev.serial = kira_seat_next_serial(seat);
        mod_ev.surface_id = surface_id;
        mod_ev.data.kbd_mods = seat->modifiers;
        kira_seat_emit_event(seat, &mod_ev);
    }

    return KIRA_SEAT_OK;
}

uint32_t kira_seat_get_keyboard_focus(const kira_seat_t *seat) {
    if (seat == NULL) {
        return 0U;
    }
    return seat->kbd_focus_surface;
}

kira_seat_status_t kira_seat_keyboard_key(kira_seat_t *seat,
                                          uint32_t keycode,
                                          kira_seat_button_state_t state,
                                          uint32_t time_ms) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_KEYBOARD) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }
    if (state != KIRA_SEAT_STATE_RELEASED &&
        state != KIRA_SEAT_STATE_PRESSED &&
        state != KIRA_SEAT_STATE_REPEAT) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }

    if (state == KIRA_SEAT_STATE_PRESSED || state == KIRA_SEAT_STATE_REPEAT) {
        bool already = false;
        for (uint32_t i = 0U; i < seat->pressed_key_count; ++i) {
            if (seat->pressed_keys[i] == keycode) {
                already = true;
                break;
            }
        }
        if (!already && seat->pressed_key_count < KIRA_SEAT_MAX_PRESSED_KEYS) {
            seat->pressed_keys[seat->pressed_key_count++] = keycode;
        }
        if (keycode < 128U) {
            seat->held_keys_bitmap[keycode >> 6] |= (1ULL << (keycode & 63U));
        }
    } else {
        for (uint32_t i = 0U; i < seat->pressed_key_count; ++i) {
            if (seat->pressed_keys[i] == keycode) {
                for (uint32_t j = i; j + 1U < seat->pressed_key_count; ++j) {
                    seat->pressed_keys[j] = seat->pressed_keys[j + 1U];
                }
                seat->pressed_key_count--;
                break;
            }
        }
        if (keycode < 128U) {
            seat->held_keys_bitmap[keycode >> 6] &= ~(1ULL << (keycode & 63U));
        }
    }

    if (seat->kbd_focus_surface != 0U) {
        kira_seat_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = KIRA_SEAT_EVENT_KBD_KEY;
        ev.serial = kira_seat_next_serial(seat);
        ev.surface_id = seat->kbd_focus_surface;
        ev.time_ms = time_ms;
        ev.data.kbd_key.keycode = keycode;
        ev.data.kbd_key.state = state;
        kira_seat_emit_event(seat, &ev);
    }

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_keyboard_modifiers(kira_seat_t *seat,
                                                uint32_t depressed,
                                                uint32_t latched,
                                                uint32_t locked,
                                                uint32_t group) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_KEYBOARD) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    seat->modifiers.mods_depressed = depressed;
    seat->modifiers.mods_latched = latched;
    seat->modifiers.mods_locked = locked;
    seat->modifiers.group = group;

    if (seat->kbd_focus_surface != 0U) {
        kira_seat_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = KIRA_SEAT_EVENT_KBD_MODIFIERS;
        ev.serial = kira_seat_next_serial(seat);
        ev.surface_id = seat->kbd_focus_surface;
        ev.data.kbd_mods = seat->modifiers;
        kira_seat_emit_event(seat, &ev);
    }

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_set_repeat_info(kira_seat_t *seat,
                                             int32_t rate_hz,
                                             int32_t delay_ms) {
    if (seat == NULL || rate_hz < 0 || delay_ms < 0) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_KEYBOARD) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    seat->kbd_repeat_rate = rate_hz;
    seat->kbd_repeat_delay = delay_ms;
    return KIRA_SEAT_OK;
}

/* -------------------------------------------------------------------------
 * Pointer focus, motion & input
 * ------------------------------------------------------------------------- */

uint32_t kira_seat_get_pointer_focus(const kira_seat_t *seat) {
    if (seat == NULL) {
        return 0U;
    }
    return seat->ptr_focus_surface;
}

void kira_seat_get_pointer_pos(const kira_seat_t *seat,
                               double *out_global_x,
                               double *out_global_y,
                               double *out_local_x,
                               double *out_local_y) {
    if (seat == NULL) {
        return;
    }
    if (out_global_x != NULL) {
        *out_global_x = seat->ptr_global_x;
    }
    if (out_global_y != NULL) {
        *out_global_y = seat->ptr_global_y;
    }
    if (out_local_x != NULL) {
        *out_local_x = seat->ptr_local_x;
    }
    if (out_local_y != NULL) {
        *out_local_y = seat->ptr_local_y;
    }
}

kira_seat_status_t kira_seat_pointer_motion_abs(kira_seat_t *seat,
                                                double global_x,
                                                double global_y,
                                                uint32_t time_ms) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_POINTER) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    if (seat->ptr_constraint.mode == KIRA_SEAT_PTR_MODE_LOCKED) {
        /* Keep virtual cursor clamped inside locked surface; do not leave */
        kira_seat_clamp_to_rect(&seat->ptr_constraint.confine_rect_global,
                                &seat->ptr_global_x,
                                &seat->ptr_global_y);
        const kira_seat_surface_t *s =
            kira_seat_find_surface(seat, seat->ptr_constraint.surface_id);
        if (s != NULL) {
            seat->ptr_local_x = seat->ptr_global_x - (double)s->bounds.x;
            seat->ptr_local_y = seat->ptr_global_y - (double)s->bounds.y;
        }
        return KIRA_SEAT_OK;
    }

    if (seat->ptr_constraint.mode == KIRA_SEAT_PTR_MODE_CONFINED) {
        double cx = global_x;
        double cy = global_y;
        kira_seat_clamp_to_rect(&seat->ptr_constraint.confine_rect_global,
                                &cx,
                                &cy);
        seat->ptr_global_x = cx;
        seat->ptr_global_y = cy;

        const kira_seat_surface_t *s =
            kira_seat_find_surface(seat, seat->ptr_constraint.surface_id);
        if (s != NULL) {
            double lx = cx - (double)s->bounds.x;
            double ly = cy - (double)s->bounds.y;
            kira_seat_set_pointer_focus_internal(seat, s->id, lx, ly, time_ms);

            kira_seat_event_t ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = KIRA_SEAT_EVENT_PTR_MOTION;
            ev.surface_id = s->id;
            ev.time_ms = time_ms;
            ev.data.ptr_motion.surface_x = lx;
            ev.data.ptr_motion.surface_y = ly;
            kira_seat_emit_event(seat, &ev);
        }
        return KIRA_SEAT_OK;
    }

    /* Normal mode: update global coordinates, hit-test, emit enter/leave + motion */
    seat->ptr_global_x = global_x;
    seat->ptr_global_y = global_y;

    double lx = 0.0;
    double ly = 0.0;
    uint32_t hit = kira_seat_hit_test(seat, global_x, global_y, &lx, &ly);
    uint32_t prev_focus = seat->ptr_focus_surface;

    kira_seat_set_pointer_focus_internal(seat, hit, lx, ly, time_ms);

    if (hit != 0U && hit == prev_focus) {
        kira_seat_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = KIRA_SEAT_EVENT_PTR_MOTION;
        ev.surface_id = hit;
        ev.time_ms = time_ms;
        ev.data.ptr_motion.surface_x = lx;
        ev.data.ptr_motion.surface_y = ly;
        kira_seat_emit_event(seat, &ev);
    }

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_pointer_motion_rel(kira_seat_t *seat,
                                                double dx,
                                                double dy,
                                                double dx_unaccel,
                                                double dy_unaccel,
                                                uint64_t time_usec) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_POINTER) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    uint32_t time_ms = (uint32_t)(time_usec / 1000ULL);

    if (seat->ptr_constraint.mode == KIRA_SEAT_PTR_MODE_LOCKED) {
        /*
         * Locked FPS game surface: keep virtual cursor strictly clamped inside
         * the locked surface and forward raw dx/dy relative motion deltas.
         */
        kira_seat_clamp_to_rect(&seat->ptr_constraint.confine_rect_global,
                                &seat->ptr_global_x,
                                &seat->ptr_global_y);
        const kira_seat_surface_t *s =
            kira_seat_find_surface(seat, seat->ptr_constraint.surface_id);
        if (s != NULL) {
            seat->ptr_local_x = seat->ptr_global_x - (double)s->bounds.x;
            seat->ptr_local_y = seat->ptr_global_y - (double)s->bounds.y;
        }

        kira_seat_event_t rel_ev;
        memset(&rel_ev, 0, sizeof(rel_ev));
        rel_ev.type = KIRA_SEAT_EVENT_PTR_RELATIVE_MOTION;
        rel_ev.surface_id = seat->ptr_constraint.surface_id;
        rel_ev.time_ms = time_ms;
        rel_ev.time_usec = time_usec;
        rel_ev.data.ptr_rel.dx = dx;
        rel_ev.data.ptr_rel.dy = dy;
        rel_ev.data.ptr_rel.dx_unaccel = dx_unaccel;
        rel_ev.data.ptr_rel.dy_unaccel = dy_unaccel;
        kira_seat_emit_event(seat, &rel_ev);

        return KIRA_SEAT_OK;
    }

    return kira_seat_pointer_motion_abs(seat,
                                        seat->ptr_global_x + dx,
                                        seat->ptr_global_y + dy,
                                        time_ms);
}

kira_seat_status_t kira_seat_pointer_button(kira_seat_t *seat,
                                            uint32_t button,
                                            kira_seat_button_state_t state,
                                            uint32_t time_ms) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_POINTER) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }
    if (state != KIRA_SEAT_STATE_RELEASED &&
        state != KIRA_SEAT_STATE_PRESSED) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }

    uint64_t bit = 1ULL << kira_seat_button_bit(button);
    if (state == KIRA_SEAT_STATE_PRESSED) {
        seat->ptr_button_mask |= bit;
    } else {
        seat->ptr_button_mask &= ~bit;
    }
    seat->ptr_pressed_buttons = kira_seat_popcount64(seat->ptr_button_mask);

    if (seat->ptr_focus_surface != 0U) {
        kira_seat_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = KIRA_SEAT_EVENT_PTR_BUTTON;
        ev.serial = kira_seat_next_serial(seat);
        ev.surface_id = seat->ptr_focus_surface;
        ev.time_ms = time_ms;
        ev.data.ptr_button.button = button;
        ev.data.ptr_button.state = state;
        kira_seat_emit_event(seat, &ev);
    }

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_pointer_axis(kira_seat_t *seat,
                                          kira_seat_axis_t axis,
                                          double value,
                                          uint32_t time_ms) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_POINTER) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    if (seat->ptr_focus_surface != 0U) {
        kira_seat_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = KIRA_SEAT_EVENT_PTR_AXIS;
        ev.surface_id = seat->ptr_focus_surface;
        ev.time_ms = time_ms;
        ev.data.ptr_axis.axis = axis;
        ev.data.ptr_axis.value = value;
        kira_seat_emit_event(seat, &ev);
    }

    return KIRA_SEAT_OK;
}

/* -------------------------------------------------------------------------
 * Gaming pointer-lock & pointer-confinement
 * ------------------------------------------------------------------------- */

kira_seat_status_t kira_seat_lock_pointer(
    kira_seat_t *seat,
    uint32_t surface_id,
    kira_seat_constraint_lifetime_t lifetime) {
    if (seat == NULL || surface_id == 0U) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_POINTER) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }
    if (seat->ptr_constraint.mode != KIRA_SEAT_PTR_MODE_NORMAL) {
        return KIRA_SEAT_ERR_STATE;
    }

    const kira_seat_surface_t *s = kira_seat_find_surface(seat, surface_id);
    if (s == NULL) {
        return KIRA_SEAT_ERR_NOT_FOUND;
    }
    if (!s->mapped || !s->accepts_input) {
        return KIRA_SEAT_ERR_STATE;
    }
    if (!s->fullscreen) {
        return KIRA_SEAT_ERR_NOT_FULLSCREEN;
    }
    /* Must be the active surface (keyboard or pointer focused) */
    if (seat->kbd_focus_surface != surface_id &&
        seat->ptr_focus_surface != surface_id) {
        return KIRA_SEAT_ERR_STATE;
    }

    /* Clamp virtual cursor inside the locked surface */
    kira_seat_clamp_to_rect(&s->bounds,
                            &seat->ptr_global_x,
                            &seat->ptr_global_y);
    double lx = seat->ptr_global_x - (double)s->bounds.x;
    double ly = seat->ptr_global_y - (double)s->bounds.y;

    kira_seat_set_pointer_focus_internal(seat, surface_id, lx, ly, 0U);

    seat->ptr_constraint.mode = KIRA_SEAT_PTR_MODE_LOCKED;
    seat->ptr_constraint.lifetime = lifetime;
    seat->ptr_constraint.surface_id = surface_id;
    seat->ptr_constraint.confine_rect_global = s->bounds;
    seat->ptr_constraint.has_hint = false;
    seat->ptr_constraint.hint_sx = 0.0;
    seat->ptr_constraint.hint_sy = 0.0;
    seat->ptr_constraint.serial = kira_seat_next_serial(seat);

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = KIRA_SEAT_EVENT_PTR_LOCKED;
    ev.serial = seat->ptr_constraint.serial;
    ev.surface_id = surface_id;
    ev.data.ptr_constraint.region_global = s->bounds;
    kira_seat_emit_event(seat, &ev);

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_set_cursor_position_hint(kira_seat_t *seat,
                                                      uint32_t surface_id,
                                                      double surface_x,
                                                      double surface_y) {
    if (seat == NULL || surface_id == 0U) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if (seat->ptr_constraint.mode != KIRA_SEAT_PTR_MODE_LOCKED ||
        seat->ptr_constraint.surface_id != surface_id) {
        return KIRA_SEAT_ERR_STATE;
    }

    seat->ptr_constraint.has_hint = true;
    seat->ptr_constraint.hint_sx = surface_x;
    seat->ptr_constraint.hint_sy = surface_y;
    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_confine_pointer(
    kira_seat_t *seat,
    uint32_t surface_id,
    const kira_seat_rect_t *local_region,
    kira_seat_constraint_lifetime_t lifetime) {
    if (seat == NULL || surface_id == 0U) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_POINTER) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }
    if (seat->ptr_constraint.mode != KIRA_SEAT_PTR_MODE_NORMAL) {
        return KIRA_SEAT_ERR_STATE;
    }

    const kira_seat_surface_t *s = kira_seat_find_surface(seat, surface_id);
    if (s == NULL) {
        return KIRA_SEAT_ERR_NOT_FOUND;
    }
    if (!s->mapped || !s->accepts_input) {
        return KIRA_SEAT_ERR_STATE;
    }

    kira_seat_rect_t confine_global = s->bounds;
    if (local_region != NULL) {
        if (local_region->width <= 0 || local_region->height <= 0) {
            return KIRA_SEAT_ERR_INVALID_ARG;
        }
        kira_seat_rect_t req_global;
        req_global.x = s->bounds.x + local_region->x;
        req_global.y = s->bounds.y + local_region->y;
        req_global.width = local_region->width;
        req_global.height = local_region->height;

        if (!kira_seat_intersect_rect(s->bounds, req_global, &confine_global)) {
            return KIRA_SEAT_ERR_INVALID_ARG;
        }
    }

    /* Immediately clamp virtual cursor strictly inside the confinement rect */
    kira_seat_clamp_to_rect(&confine_global,
                            &seat->ptr_global_x,
                            &seat->ptr_global_y);
    double lx = seat->ptr_global_x - (double)s->bounds.x;
    double ly = seat->ptr_global_y - (double)s->bounds.y;

    kira_seat_set_pointer_focus_internal(seat, surface_id, lx, ly, 0U);

    seat->ptr_constraint.mode = KIRA_SEAT_PTR_MODE_CONFINED;
    seat->ptr_constraint.lifetime = lifetime;
    seat->ptr_constraint.surface_id = surface_id;
    seat->ptr_constraint.confine_rect_global = confine_global;
    seat->ptr_constraint.has_hint = false;
    seat->ptr_constraint.serial = kira_seat_next_serial(seat);
    if (local_region != NULL) {
        seat->ptr_constraint.has_confine_local = true;
        seat->ptr_constraint.confine_rect_local = *local_region;
    } else {
        seat->ptr_constraint.has_confine_local = false;
        memset(&seat->ptr_constraint.confine_rect_local, 0,
               sizeof(seat->ptr_constraint.confine_rect_local));
    }

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = KIRA_SEAT_EVENT_PTR_CONFINED;
    ev.serial = seat->ptr_constraint.serial;
    ev.surface_id = surface_id;
    ev.data.ptr_constraint.region_global = confine_global;
    kira_seat_emit_event(seat, &ev);

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_unlock_pointer(kira_seat_t *seat) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if (seat->ptr_constraint.mode == KIRA_SEAT_PTR_MODE_NORMAL) {
        return KIRA_SEAT_ERR_STATE;
    }

    kira_seat_release_constraint_internal(seat, true);
    kira_seat_refresh_pointer_focus(seat, 0U);
    return KIRA_SEAT_OK;
}

kira_seat_ptr_mode_t kira_seat_get_pointer_mode(const kira_seat_t *seat) {
    if (seat == NULL) {
        return KIRA_SEAT_PTR_MODE_NORMAL;
    }
    return seat->ptr_constraint.mode;
}

/* -------------------------------------------------------------------------
 * Multi-touch slot table (up to 10 simultaneous fingers)
 * ------------------------------------------------------------------------- */

kira_seat_status_t kira_seat_touch_down(kira_seat_t *seat,
                                        int32_t slot_id,
                                        double global_x,
                                        double global_y,
                                        uint32_t time_ms) {
    if (seat == NULL || slot_id < 0 ||
        (uint32_t)slot_id >= KIRA_SEAT_MAX_TOUCH_SLOTS) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_TOUCH) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    kira_seat_touch_slot_t *slot = &seat->touch_slots[slot_id];
    if (slot->active) {
        return KIRA_SEAT_ERR_EXISTS;
    }

    double lx = 0.0;
    double ly = 0.0;
    uint32_t hit = kira_seat_hit_test(seat, global_x, global_y, &lx, &ly);
    if (hit == 0U) {
        return KIRA_SEAT_ERR_NO_SURFACE;
    }

    uint32_t serial = kira_seat_next_serial(seat);
    slot->active = true;
    slot->slot_id = slot_id;
    slot->surface_id = hit;
    slot->global_x = global_x;
    slot->global_y = global_y;
    slot->surface_x = lx;
    slot->surface_y = ly;
    slot->down_serial = serial;
    slot->last_time_ms = time_ms;
    seat->active_touch_count++;

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = KIRA_SEAT_EVENT_TOUCH_DOWN;
    ev.serial = serial;
    ev.surface_id = hit;
    ev.time_ms = time_ms;
    ev.data.touch.slot_id = slot_id;
    ev.data.touch.surface_x = lx;
    ev.data.touch.surface_y = ly;
    kira_seat_emit_event(seat, &ev);

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_touch_motion(kira_seat_t *seat,
                                          int32_t slot_id,
                                          double global_x,
                                          double global_y,
                                          uint32_t time_ms) {
    if (seat == NULL || slot_id < 0 ||
        (uint32_t)slot_id >= KIRA_SEAT_MAX_TOUCH_SLOTS) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_TOUCH) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    kira_seat_touch_slot_t *slot = &seat->touch_slots[slot_id];
    if (!slot->active) {
        return KIRA_SEAT_ERR_NOT_FOUND;
    }

    const kira_seat_surface_t *s =
        kira_seat_find_surface(seat, slot->surface_id);
    if (s == NULL) {
        return KIRA_SEAT_ERR_NO_SURFACE;
    }

    double lx = global_x - (double)s->bounds.x;
    double ly = global_y - (double)s->bounds.y;

    slot->global_x = global_x;
    slot->global_y = global_y;
    slot->surface_x = lx;
    slot->surface_y = ly;
    slot->last_time_ms = time_ms;

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = KIRA_SEAT_EVENT_TOUCH_MOTION;
    ev.surface_id = slot->surface_id;
    ev.time_ms = time_ms;
    ev.data.touch.slot_id = slot_id;
    ev.data.touch.surface_x = lx;
    ev.data.touch.surface_y = ly;
    kira_seat_emit_event(seat, &ev);

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_touch_up(kira_seat_t *seat,
                                      int32_t slot_id,
                                      uint32_t time_ms) {
    if (seat == NULL || slot_id < 0 ||
        (uint32_t)slot_id >= KIRA_SEAT_MAX_TOUCH_SLOTS) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_TOUCH) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    kira_seat_touch_slot_t *slot = &seat->touch_slots[slot_id];
    if (!slot->active) {
        return KIRA_SEAT_ERR_NOT_FOUND;
    }

    uint32_t sid = slot->surface_id;
    double lx = slot->surface_x;
    double ly = slot->surface_y;

    slot->active = false;
    slot->surface_id = 0U;
    slot->global_x = 0.0;
    slot->global_y = 0.0;
    slot->surface_x = 0.0;
    slot->surface_y = 0.0;
    slot->down_serial = 0U;
    slot->last_time_ms = time_ms;
    if (seat->active_touch_count > 0U) {
        seat->active_touch_count--;
    }

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = KIRA_SEAT_EVENT_TOUCH_UP;
    ev.serial = kira_seat_next_serial(seat);
    ev.surface_id = sid;
    ev.time_ms = time_ms;
    ev.data.touch.slot_id = slot_id;
    ev.data.touch.surface_x = lx;
    ev.data.touch.surface_y = ly;
    kira_seat_emit_event(seat, &ev);

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_touch_cancel_surface(kira_seat_t *seat,
                                                  uint32_t surface_id) {
    if (seat == NULL || surface_id == 0U) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_TOUCH) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    bool any_cancelled = false;
    for (uint32_t i = 0U; i < KIRA_SEAT_MAX_TOUCH_SLOTS; ++i) {
        kira_seat_touch_slot_t *slot = &seat->touch_slots[i];
        if (slot->active && slot->surface_id == surface_id) {
            slot->active = false;
            slot->surface_id = 0U;
            slot->global_x = 0.0;
            slot->global_y = 0.0;
            slot->surface_x = 0.0;
            slot->surface_y = 0.0;
            slot->down_serial = 0U;
            if (seat->active_touch_count > 0U) {
                seat->active_touch_count--;
            }
            any_cancelled = true;
        }
    }

    if (any_cancelled) {
        kira_seat_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = KIRA_SEAT_EVENT_TOUCH_CANCEL;
        ev.serial = kira_seat_next_serial(seat);
        ev.surface_id = surface_id;
        kira_seat_emit_event(seat, &ev);
    }

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_touch_cancel(kira_seat_t *seat) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_TOUCH) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    uint32_t surfaces[KIRA_SEAT_MAX_TOUCH_SLOTS];
    size_t surf_count = 0U;

    for (uint32_t i = 0U; i < KIRA_SEAT_MAX_TOUCH_SLOTS; ++i) {
        if (seat->touch_slots[i].active) {
            uint32_t sid = seat->touch_slots[i].surface_id;
            bool seen = false;
            for (size_t j = 0U; j < surf_count; ++j) {
                if (surfaces[j] == sid) {
                    seen = true;
                    break;
                }
            }
            if (!seen && surf_count < KIRA_SEAT_MAX_TOUCH_SLOTS) {
                surfaces[surf_count++] = sid;
            }
            seat->touch_slots[i].active = false;
            seat->touch_slots[i].surface_id = 0U;
            seat->touch_slots[i].global_x = 0.0;
            seat->touch_slots[i].global_y = 0.0;
            seat->touch_slots[i].surface_x = 0.0;
            seat->touch_slots[i].surface_y = 0.0;
            seat->touch_slots[i].down_serial = 0U;
        }
    }
    seat->active_touch_count = 0U;

    for (size_t j = 0U; j < surf_count; ++j) {
        kira_seat_event_t ev;
        memset(&ev, 0, sizeof(ev));
        ev.type = KIRA_SEAT_EVENT_TOUCH_CANCEL;
        ev.serial = kira_seat_next_serial(seat);
        ev.surface_id = surfaces[j];
        kira_seat_emit_event(seat, &ev);
    }

    return KIRA_SEAT_OK;
}

kira_seat_status_t kira_seat_touch_frame(kira_seat_t *seat) {
    if (seat == NULL) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    if ((seat->capabilities & KIRA_SEAT_CAP_TOUCH) == 0U) {
        return KIRA_SEAT_ERR_NO_CAP;
    }

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = KIRA_SEAT_EVENT_TOUCH_FRAME;
    kira_seat_emit_event(seat, &ev);

    return KIRA_SEAT_OK;
}

uint32_t kira_seat_touch_active_count(const kira_seat_t *seat) {
    if (seat == NULL) {
        return 0U;
    }
    return seat->active_touch_count;
}

kira_seat_status_t kira_seat_touch_get_slot(const kira_seat_t *seat,
                                            int32_t slot_id,
                                            kira_seat_touch_slot_t *out_slot) {
    if (seat == NULL || out_slot == NULL || slot_id < 0 ||
        (uint32_t)slot_id >= KIRA_SEAT_MAX_TOUCH_SLOTS) {
        return KIRA_SEAT_ERR_INVALID_ARG;
    }
    *out_slot = seat->touch_slots[slot_id];
    return KIRA_SEAT_OK;
}


/* -------------------------------------------------------------------------
 * W29 M2: wp-pointer-warp-v1
 * ------------------------------------------------------------------------- */

int kira_seat_warp_pointer(kira_seat_t *seat,
                           uint32_t surface_id,
                           int32_t fixed_x,
                           int32_t fixed_y,
                           uint32_t enter_serial,
                           bool system_modal_active) {
    if (seat == NULL || surface_id == 0U) {
        return -EINVAL;
    }
    if (system_modal_active) {
        return -EACCES;
    }
    if (seat->ptr_focus_surface != surface_id ||
        enter_serial == 0U ||
        enter_serial != seat->ptr_enter_serial) {
        return -EINVAL;
    }

    const kira_seat_surface_t *surf = kira_seat_find_surface(seat, surface_id);
    if (surf == NULL || !surf->mapped || !surf->accepts_input ||
        surf->bounds.width <= 0 || surf->bounds.height <= 0) {
        return -EINVAL;
    }

    if (fixed_x < 0 || fixed_y < 0) {
        return -EINVAL;
    }

    int32_t px = fixed_x >> 8;
    int32_t py = fixed_y >> 8;
    if (px < 0 || px >= surf->bounds.width ||
        py < 0 || py >= surf->bounds.height) {
        return -EINVAL;
    }

    double local_x = (double)fixed_x / 256.0;
    double local_y = (double)fixed_y / 256.0;

    seat->ptr_local_x = local_x;
    seat->ptr_local_y = local_y;
    seat->ptr_global_x = (double)surf->bounds.x + local_x;
    seat->ptr_global_y = (double)surf->bounds.y + local_y;

    kira_seat_event_t ev;
    memset(&ev, 0, sizeof(ev));
    ev.type = KIRA_SEAT_EVENT_PTR_MOTION;
    ev.surface_id = surface_id;
    ev.data.ptr_motion.surface_x = local_x;
    ev.data.ptr_motion.surface_y = local_y;
    kira_seat_emit_event(seat, &ev);

    return 0;
}

int kira_seat_warp_w29_selftest(void) {
    kira_seat_t seat;
    if (kira_seat_init(&seat, "seat0", KIRA_SEAT_CAP_ALL) != KIRA_SEAT_OK) {
        return -1;
    }

    kira_seat_rect_t r1 = {100, 200, 800, 600};
    kira_seat_rect_t r2 = {1000, 200, 400, 300};
    if (kira_seat_register_surface(&seat, 11U, r1, 1, false) != KIRA_SEAT_OK ||
        kira_seat_register_surface(&seat, 22U, r2, 1, false) != KIRA_SEAT_OK) {
        return -2;
    }

    /* NULL seat and zero surface_id must return -EINVAL */
    if (kira_seat_warp_pointer(NULL, 11U, 0, 0, 1U, false) != -EINVAL) {
        return -3;
    }
    if (kira_seat_warp_pointer(&seat, 0U, 0, 0, 1U, false) != -EINVAL) {
        return -4;
    }

    /* Enter surface 11 and capture ptr_enter_serial */
    if (kira_seat_pointer_motion_abs(&seat, 150.0, 250.0, 10U) != KIRA_SEAT_OK) {
        return -5;
    }
    if (seat.ptr_focus_surface != 11U || seat.ptr_enter_serial == 0U) {
        return -6;
    }
    uint32_t serial11 = seat.ptr_enter_serial;

    /* System modal active must block warp with -EACCES */
    if (kira_seat_warp_pointer(&seat, 11U, 200 << 8, 150 << 8,
                               serial11, true) != -EACCES) {
        return -7;
    }

    /* Wrong surface or wrong/zero serial must return -EINVAL */
    if (kira_seat_warp_pointer(&seat, 22U, 10 << 8, 10 << 8,
                               serial11, false) != -EINVAL) {
        return -8;
    }
    if (kira_seat_warp_pointer(&seat, 11U, 10 << 8, 10 << 8,
                               0U, false) != -EINVAL) {
        return -9;
    }
    if (kira_seat_warp_pointer(&seat, 11U, 10 << 8, 10 << 8,
                               serial11 + 1U, false) != -EINVAL) {
        return -10;
    }

    /* Out-of-bounds wl_fixed_t coordinates must return -EINVAL */
    if (kira_seat_warp_pointer(&seat, 11U, -1, 10 << 8,
                               serial11, false) != -EINVAL ||
        kira_seat_warp_pointer(&seat, 11U, 10 << 8, -(1 << 8),
                               serial11, false) != -EINVAL ||
        kira_seat_warp_pointer(&seat, 11U, 800 << 8, 10 << 8,
                               serial11, false) != -EINVAL ||
        kira_seat_warp_pointer(&seat, 11U, 10 << 8, 600 << 8,
                               serial11, false) != -EINVAL) {
        return -11;
    }

    /* Valid warp with fractional 24.8 wl_fixed_t coordinates */
    int32_t fx = (320 << 8) + 128; /* 320.5 */
    int32_t fy = (240 << 8) + 64;  /* 240.25 */
    if (kira_seat_warp_pointer(&seat, 11U, fx, fy, serial11, false) != 0) {
        return -12;
    }
    if (seat.ptr_local_x != 320.5 || seat.ptr_local_y != 240.25 ||
        seat.ptr_global_x != 420.5 || seat.ptr_global_y != 440.25) {
        return -13;
    }

    /* Switching focus updates ptr_enter_serial and invalidates old serial */
    if (kira_seat_pointer_motion_abs(&seat, 1050.0, 250.0, 20U) != KIRA_SEAT_OK) {
        return -14;
    }
    if (seat.ptr_focus_surface != 22U ||
        seat.ptr_enter_serial == 0U ||
        seat.ptr_enter_serial == serial11) {
        return -15;
    }
    if (kira_seat_warp_pointer(&seat, 11U, 10 << 8, 10 << 8,
                               serial11, false) != -EINVAL) {
        return -16;
    }
    if (kira_seat_warp_pointer(&seat, 22U, 399 << 8, 299 << 8,
                               seat.ptr_enter_serial, false) != 0) {
        return -17;
    }
    if (seat.ptr_local_x != 399.0 || seat.ptr_local_y != 299.0 ||
        seat.ptr_global_x != 1399.0 || seat.ptr_global_y != 499.0) {
        return -18;
    }

    return 0;
}


/* -------------------------------------------------------------------------
 * W29 M5: Freeform keyboard host-escape mask & held-keys release flush
 * ------------------------------------------------------------------------- */

void kira_seat_set_host_escape_mask(kira_seat_t *seat, uint32_t mask) {
    if (seat == NULL) {
        return;
    }
    seat->host_escape_mask = mask & KIRA_SEAT_ESC_DEFAULT;
}

bool kira_seat_is_host_escape(const kira_seat_t *seat,
                              uint32_t keycode,
                              uint32_t mods_depressed) {
    if (seat == NULL || seat->host_escape_mask == 0U) {
        return false;
    }

    uint32_t mask = seat->host_escape_mask;
    bool has_ctrl  = (mods_depressed & KIRA_SEAT_MOD_CTRL) != 0U;
    bool has_alt   = (mods_depressed & KIRA_SEAT_MOD_ALT) != 0U;
    bool has_super = (mods_depressed & KIRA_SEAT_MOD_SUPER) != 0U;

    if ((mask & KIRA_SEAT_ESC_SUPER) != 0U) {
        if (keycode == 125U || keycode == 126U || has_super) {
            return true;
        }
    }
    if ((mask & KIRA_SEAT_ESC_ALT_TAB) != 0U) {
        if (keycode == 15U && has_alt) {
            return true;
        }
    }
    if ((mask & KIRA_SEAT_ESC_ALT_F4) != 0U) {
        if (keycode == 62U && has_alt) {
            return true;
        }
    }
    if ((mask & KIRA_SEAT_ESC_CTRL_ALT) != 0U) {
        if (has_ctrl && has_alt) {
            return true;
        }
    }

    return false;
}

size_t kira_seat_flush_held_keys(kira_seat_t *seat,
                                 uint32_t surface_id,
                                 uint32_t time_ms) {
    if (seat == NULL) {
        return 0U;
    }

    size_t flushed = 0U;
    for (uint32_t word = 0U; word < 2U; ++word) {
        uint64_t bits = seat->held_keys_bitmap[word];
        if (bits == 0ULL) {
            continue;
        }
        for (uint32_t bit = 0U; bit < 64U; ++bit) {
            if ((bits & (1ULL << bit)) != 0ULL) {
                uint32_t keycode = (word << 6) | bit;
                if (surface_id != 0U) {
                    kira_seat_event_t ev;
                    memset(&ev, 0, sizeof(ev));
                    ev.type = KIRA_SEAT_EVENT_KBD_KEY;
                    ev.serial = kira_seat_next_serial(seat);
                    ev.surface_id = surface_id;
                    ev.time_ms = time_ms;
                    ev.data.kbd_key.keycode = keycode;
                    ev.data.kbd_key.state = KIRA_SEAT_STATE_RELEASED;
                    kira_seat_emit_event(seat, &ev);
                }
                flushed++;
            }
        }
        seat->held_keys_bitmap[word] = 0ULL;
    }

    return flushed;
}

int kira_seat_freeform_w29_selftest(void) {
    kira_seat_t seat;
    if (kira_seat_init(&seat, "seat0", KIRA_SEAT_CAP_ALL) != KIRA_SEAT_OK) {
        return -1;
    }
    if (seat.host_escape_mask != KIRA_SEAT_ESC_DEFAULT ||
        seat.held_keys_bitmap[0] != 0ULL ||
        seat.held_keys_bitmap[1] != 0ULL) {
        return -2;
    }

    /* NULL safety */
    kira_seat_set_host_escape_mask(NULL, 0U);
    if (kira_seat_is_host_escape(NULL, 125U, 0U)) {
        return -3;
    }
    if (kira_seat_flush_held_keys(NULL, 1U, 0U) != 0U) {
        return -4;
    }

    /* Default escape mask checks */
    if (!kira_seat_is_host_escape(&seat, 125U, 0U) ||
        !kira_seat_is_host_escape(&seat, 126U, 0U) ||
        !kira_seat_is_host_escape(&seat, 30U, KIRA_SEAT_MOD_SUPER)) {
        return -5;
    }
    if (!kira_seat_is_host_escape(&seat, 15U, KIRA_SEAT_MOD_ALT) ||
        kira_seat_is_host_escape(&seat, 15U, 0U)) {
        return -6;
    }
    if (!kira_seat_is_host_escape(&seat, 62U, KIRA_SEAT_MOD_ALT) ||
        kira_seat_is_host_escape(&seat, 62U, 0U)) {
        return -7;
    }
    if (!kira_seat_is_host_escape(&seat, 17U, KIRA_SEAT_MOD_CTRL | KIRA_SEAT_MOD_ALT) ||
        kira_seat_is_host_escape(&seat, 17U, KIRA_SEAT_MOD_CTRL) ||
        kira_seat_is_host_escape(&seat, 17U, KIRA_SEAT_MOD_ALT) ||
        kira_seat_is_host_escape(&seat, 17U, 0U)) {
        return -8;
    }

    /* Custom mask filtering */
    kira_seat_set_host_escape_mask(&seat, KIRA_SEAT_ESC_ALT_F4);
    if (kira_seat_is_host_escape(&seat, 125U, 0U) ||
        kira_seat_is_host_escape(&seat, 15U, KIRA_SEAT_MOD_ALT) ||
        kira_seat_is_host_escape(&seat, 17U, KIRA_SEAT_MOD_CTRL | KIRA_SEAT_MOD_ALT) ||
        !kira_seat_is_host_escape(&seat, 62U, KIRA_SEAT_MOD_ALT)) {
        return -9;
    }
    kira_seat_set_host_escape_mask(&seat, 0U);
    if (kira_seat_is_host_escape(&seat, 62U, KIRA_SEAT_MOD_ALT)) {
        return -10;
    }
    kira_seat_set_host_escape_mask(&seat, KIRA_SEAT_ESC_DEFAULT);

    /* Held-keys bitmap tracking & synthetic release flush on focus change */
    kira_seat_rect_t r1 = {0, 0, 800, 600};
    kira_seat_rect_t r2 = {800, 0, 800, 600};
    if (kira_seat_register_surface(&seat, 41U, r1, 1, false) != KIRA_SEAT_OK ||
        kira_seat_register_surface(&seat, 42U, r2, 2, false) != KIRA_SEAT_OK) {
        return -11;
    }
    if (kira_seat_set_keyboard_focus(&seat, 41U) != KIRA_SEAT_OK) {
        return -12;
    }
    if (kira_seat_keyboard_key(&seat, 17U, KIRA_SEAT_STATE_PRESSED, 100U) != KIRA_SEAT_OK ||
        kira_seat_keyboard_key(&seat, 103U, KIRA_SEAT_STATE_PRESSED, 101U) != KIRA_SEAT_OK ||
        kira_seat_keyboard_key(&seat, 200U, KIRA_SEAT_STATE_PRESSED, 102U) != KIRA_SEAT_OK) {
        return -13;
    }
    if ((seat.held_keys_bitmap[0] & (1ULL << 17U)) == 0ULL ||
        (seat.held_keys_bitmap[1] & (1ULL << (103U - 64U))) == 0ULL) {
        return -14;
    }

    kira_seat_clear_events(&seat);
    if (kira_seat_set_keyboard_focus(&seat, 42U) != KIRA_SEAT_OK) {
        return -15;
    }
    if (seat.held_keys_bitmap[0] != 0ULL || seat.held_keys_bitmap[1] != 0ULL) {
        return -16;
    }

    kira_seat_event_t ev;
    if (!kira_seat_poll_event(&seat, &ev) ||
        ev.type != KIRA_SEAT_EVENT_KBD_KEY ||
        ev.surface_id != 41U ||
        ev.data.kbd_key.keycode != 17U ||
        ev.data.kbd_key.state != KIRA_SEAT_STATE_RELEASED) {
        return -17;
    }
    if (!kira_seat_poll_event(&seat, &ev) ||
        ev.type != KIRA_SEAT_EVENT_KBD_KEY ||
        ev.surface_id != 41U ||
        ev.data.kbd_key.keycode != 103U ||
        ev.data.kbd_key.state != KIRA_SEAT_STATE_RELEASED) {
        return -18;
    }
    if (!kira_seat_poll_event(&seat, &ev) ||
        ev.type != KIRA_SEAT_EVENT_KBD_LEAVE ||
        ev.surface_id != 41U) {
        return -19;
    }
    if (!kira_seat_poll_event(&seat, &ev) ||
        ev.type != KIRA_SEAT_EVENT_KBD_ENTER ||
        ev.surface_id != 42U) {
        return -20;
    }

    /* Surface destroy flushes held keys before KBD_LEAVE */
    if (kira_seat_keyboard_key(&seat, 30U, KIRA_SEAT_STATE_PRESSED, 200U) != KIRA_SEAT_OK) {
        return -21;
    }
    kira_seat_clear_events(&seat);
    if (kira_seat_unregister_surface(&seat, 42U) != KIRA_SEAT_OK) {
        return -22;
    }
    if (!kira_seat_poll_event(&seat, &ev) ||
        ev.type != KIRA_SEAT_EVENT_KBD_KEY ||
        ev.surface_id != 42U ||
        ev.data.kbd_key.keycode != 30U ||
        ev.data.kbd_key.state != KIRA_SEAT_STATE_RELEASED) {
        return -23;
    }
    if (!kira_seat_poll_event(&seat, &ev) ||
        ev.type != KIRA_SEAT_EVENT_KBD_LEAVE ||
        ev.surface_id != 42U) {
        return -24;
    }

    if (kira_desk_iso_selftest() != 0) {
        return -25;
    }
    return 0;
}

/* Desktop Station & Secure Input Isolation */
void kira_desk_iso_init(kira_desk_iso_t *iso) {
    if (iso == NULL) {
        return;
    }
    iso->active_tier = KIRA_DESK_DEFAULT;
    iso->locker_pid = 0U;
    iso->secure_input_pid = 0U;
    iso->clip_epoch[0] = 1U;
    iso->clip_epoch[1] = 1U;
    iso->clip_epoch[2] = 1U;
    iso->active_integrity_level = 1U;
    iso->fail_closed_blanked = 0U;
    iso->reserved[0] = 0U;
    iso->reserved[1] = 0U;
}

int kira_desk_iso_switch_tier(kira_desk_iso_t *iso,
                              kira_desk_tier_t tier,
                              uint32_t locker_pid,
                              uint8_t integrity_level) {
    if (iso == NULL) {
        return -1;
    }
    if (tier != KIRA_DESK_DEFAULT && tier != KIRA_DESK_SECURE &&
        tier != KIRA_DESK_NOIO) {
        return -1;
    }
    if (tier == KIRA_DESK_SECURE && locker_pid == 0U) {
        return -2;
    }
    iso->active_tier = tier;
    iso->locker_pid = locker_pid;
    iso->active_integrity_level = integrity_level;
    iso->clip_epoch[(size_t)tier]++;
    iso->fail_closed_blanked = (tier == KIRA_DESK_NOIO) ? 1U : 0U;
    return 0;
}

int kira_desk_iso_check_uipi(const kira_desk_iso_t *iso,
                             uint8_t client_integrity_level) {
    if (iso == NULL) {
        return -1;
    }
    return (client_integrity_level >= iso->active_integrity_level) ? 0 : -1;
}

int kira_desk_iso_acquire_secure_input(kira_desk_iso_t *iso,
                                       uint32_t client_pid,
                                       uint8_t client_integrity_level) {
    if (iso == NULL || client_pid == 0U) {
        return -1;
    }
    if (kira_desk_iso_check_uipi(iso, client_integrity_level) != 0) {
        return -2;
    }
    if (iso->secure_input_pid != 0U && iso->secure_input_pid != client_pid) {
        return -3;
    }
    iso->secure_input_pid = client_pid;
    return 0;
}

int kira_desk_iso_reclaim_dead_pid(kira_desk_iso_t *iso, uint32_t dead_pid) {
    if (iso == NULL || dead_pid == 0U) {
        return -1;
    }
    if (iso->secure_input_pid == dead_pid) {
        iso->secure_input_pid = 0U;
    }
    if (iso->locker_pid == dead_pid) {
        iso->locker_pid = 0U;
        iso->active_tier = KIRA_DESK_NOIO;
        iso->fail_closed_blanked = 1U;
        iso->clip_epoch[KIRA_DESK_NOIO]++;
    }
    return 0;
}

int kira_desk_iso_selftest(void) {
    kira_desk_iso_t iso;
    kira_desk_iso_init(&iso);
    if (iso.clip_epoch[KIRA_DESK_DEFAULT] == iso.clip_epoch[KIRA_DESK_SECURE]) {
        /* Both start at 1; switching to SECURE must bump only SECURE epoch */
    }
    if (kira_desk_iso_switch_tier(&iso, KIRA_DESK_SECURE, 0U, 3U) == 0) {
        return -1;
    }
    if (kira_desk_iso_switch_tier(&iso, KIRA_DESK_SECURE, 4242U, 3U) != 0) {
        return -2;
    }
    if (iso.clip_epoch[KIRA_DESK_SECURE] != 2U ||
        iso.clip_epoch[KIRA_DESK_DEFAULT] != 1U) {
        return -3;
    }
    if (kira_desk_iso_check_uipi(&iso, 1U) == 0) {
        return -4;
    }
    if (kira_desk_iso_acquire_secure_input(&iso, 555U, 1U) == 0) {
        return -5;
    }
    if (kira_desk_iso_acquire_secure_input(&iso, 4242U, 3U) != 0) {
        return -6;
    }
    if (kira_desk_iso_reclaim_dead_pid(&iso, 4242U) != 0 ||
        iso.secure_input_pid != 0U ||
        iso.fail_closed_blanked != 1U ||
        iso.active_tier != KIRA_DESK_NOIO) {
        return -7;
    }
    return 0;
}
