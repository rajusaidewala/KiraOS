#ifndef KIRA_A11Y_H
#define KIRA_A11Y_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KIRA_A11Y_VERSION         "0.8.0"

/* WCAG 2.1 contrast ratio thresholds */
#define KIRA_WCAG_AA_NORMAL       4.5
#define KIRA_WCAG_AA_LARGE        3.0
#define KIRA_WCAG_AAA_NORMAL      7.0
#define KIRA_WCAG_AAA_LARGE       4.5
#define KIRA_WCAG_UI_COMPONENT    3.0

/* Screen magnifier zoom limits */
#define KIRA_A11Y_ZOOM_MIN        1.0f
#define KIRA_A11Y_ZOOM_MAX        16.0f

/* Pack/unpack 8-bit channels for 0xAARRGGBB */
#define KIRA_A11Y_ARGB(a, r, g, b) \
    (((uint32_t)(a) << 24) | ((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

static inline uint8_t kira_a11y_argb_a(uint32_t c) { return (uint8_t)((c >> 24) & 0xFFU); }
static inline uint8_t kira_a11y_argb_r(uint32_t c) { return (uint8_t)((c >> 16) & 0xFFU); }
static inline uint8_t kira_a11y_argb_g(uint32_t c) { return (uint8_t)((c >> 8)  & 0xFFU); }
static inline uint8_t kira_a11y_argb_b(uint32_t c) { return (uint8_t)(c & 0xFFU); }

/* --------------------------------------------------------------------------
 * WCAG 2.1 Contrast & Luminance
 * -------------------------------------------------------------------------- */

typedef enum {
    KIRA_WCAG_FAIL          = 0,
    KIRA_WCAG_AA_LARGE_ONLY = 1,
    KIRA_WCAG_AA            = 2,
    KIRA_WCAG_AAA           = 3
} kira_wcag_level_t;

typedef struct {
    double            ratio;
    bool              aa_normal;
    bool              aa_large;
    bool              aaa_normal;
    bool              aaa_large;
    bool              ui_component;
    kira_wcag_level_t level;
} kira_wcag_report_t;

/* Exact sRGB 8-bit channel (0..255) to WCAG 2.1 linear intensity [0.0, 1.0]. */
double kira_a11y_channel_linear(uint8_t channel);

/* WCAG 2.1 relative luminance L = 0.2126*R + 0.7152*G + 0.0722*B in [0.0, 1.0]. */
double kira_a11y_relative_luminance(uint32_t argb);

/* Alpha-composite foreground ARGB32 over opaque/semi-transparent background. */
uint32_t kira_a11y_composite_over(uint32_t fg_argb, uint32_t bg_argb);

/* WCAG 2.1 contrast ratio (L1 + 0.05) / (L2 + 0.05) in [1.0, 21.0] (RGB channels). */
double kira_a11y_contrast_ratio(uint32_t fg_argb, uint32_t bg_argb);

/* WCAG 2.1 contrast ratio after alpha-compositing fg over bg. */
double kira_a11y_contrast_ratio_alpha(uint32_t fg_argb, uint32_t bg_argb);

/* Full WCAG 2.1 conformance report for a foreground/background pair. */
kira_wcag_report_t kira_a11y_eval_contrast(uint32_t fg_argb, uint32_t bg_argb);

/* Convenience AA / AAA compliance checks. */
bool kira_a11y_meets_aa(uint32_t fg_argb, uint32_t bg_argb, bool is_large_text);
bool kira_a11y_meets_aaa(uint32_t fg_argb, uint32_t bg_argb, bool is_large_text);

/* Pick opaque black (0xFF000000) or white (0xFFFFFFFF) for max contrast on bg. */
uint32_t kira_a11y_best_text_color(uint32_t bg_argb);

const char *kira_a11y_wcag_level_name(kira_wcag_level_t level);

/* --------------------------------------------------------------------------
 * Color-Vision Deficiency & High-Contrast ARGB32 Pixel Filters
 * -------------------------------------------------------------------------- */

typedef enum {
    KIRA_A11Y_FILTER_NONE = 0,
    KIRA_A11Y_FILTER_PROTANOPIA,
    KIRA_A11Y_FILTER_DEUTERANOPIA,
    KIRA_A11Y_FILTER_TRITANOPIA,
    KIRA_A11Y_FILTER_HIGH_CONTRAST,
    KIRA_A11Y_FILTER_ACHROMATOPSIA,
    KIRA_A11Y_FILTER_INVERT,
    KIRA_A11Y_FILTER_COUNT
} kira_a11y_filter_t;

const char *kira_a11y_filter_name(kira_a11y_filter_t filter);

/* Filter a single ARGB32 pixel at full strength (1.0), preserving alpha. */
uint32_t kira_a11y_filter_pixel(uint32_t argb, kira_a11y_filter_t filter);

/* Filter a single ARGB32 pixel blended by strength in [0.0f, 1.0f], preserving alpha. */
uint32_t kira_a11y_filter_pixel_ex(uint32_t argb, kira_a11y_filter_t filter, float strength);

/* Filter an ARGB32 buffer in-place. Returns 0 on success, -1 on invalid args. */
int kira_a11y_filter_buffer(uint32_t *pixels, size_t count, kira_a11y_filter_t filter);

/* Filter src -> dst (may alias for in-place) with strength in [0.0f, 1.0f]. */
int kira_a11y_filter_buffer_ex(const uint32_t *src,
                               uint32_t *dst,
                               size_t count,
                               kira_a11y_filter_t filter,
                               float strength);

/* --------------------------------------------------------------------------
 * Screen Magnifier Viewport
 * -------------------------------------------------------------------------- */

typedef struct {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} kira_a11y_rect_t;

typedef struct {
    int32_t screen_w;
    int32_t screen_h;
    int32_t focus_x;
    int32_t focus_y;
    float   zoom;
} kira_a11y_magnifier_t;

/* Compute source viewport rect centered on focus and clamped to [0, screen].
 * Returns 0 on success, -1 on invalid arguments. */
int kira_a11y_magnifier_viewport(const kira_a11y_magnifier_t *mag,
                                 kira_a11y_rect_t *out_rect);

/* Map a source coordinate to magnified screen coordinates given a viewport.
 * Returns 0 on success, -1 on invalid arguments. */
int kira_a11y_magnifier_map_point(const kira_a11y_rect_t *viewport,
                                  int32_t screen_w,
                                  int32_t screen_h,
                                  int32_t src_x,
                                  int32_t src_y,
                                  int32_t *out_x,
                                  int32_t *out_y);

/* --------------------------------------------------------------------------
 * Screen-Reader Focus Announcements
 * -------------------------------------------------------------------------- */

typedef enum {
    KIRA_A11Y_ROLE_UNKNOWN = 0,
    KIRA_A11Y_ROLE_BUTTON,
    KIRA_A11Y_ROLE_CHECKBOX,
    KIRA_A11Y_ROLE_TOGGLE,
    KIRA_A11Y_ROLE_TEXTFIELD,
    KIRA_A11Y_ROLE_SLIDER,
    KIRA_A11Y_ROLE_LINK,
    KIRA_A11Y_ROLE_MENUITEM,
    KIRA_A11Y_ROLE_TAB,
    KIRA_A11Y_ROLE_LISTITEM,
    KIRA_A11Y_ROLE_WINDOW,
    KIRA_A11Y_ROLE_DIALOG,
    KIRA_A11Y_ROLE_ALERT,
    KIRA_A11Y_ROLE_HEADING,
    KIRA_A11Y_ROLE_COUNT
} kira_a11y_role_t;

/* Accessibility state flags */
#define KIRA_A11Y_STATE_NONE       0U
#define KIRA_A11Y_STATE_FOCUSED    (1U << 0)
#define KIRA_A11Y_STATE_DISABLED   (1U << 1)
#define KIRA_A11Y_STATE_CHECKED    (1U << 2)
#define KIRA_A11Y_STATE_SELECTED   (1U << 3)
#define KIRA_A11Y_STATE_EXPANDED   (1U << 4)
#define KIRA_A11Y_STATE_COLLAPSED  (1U << 5)
#define KIRA_A11Y_STATE_REQUIRED   (1U << 6)
#define KIRA_A11Y_STATE_READONLY   (1U << 7)
#define KIRA_A11Y_STATE_BUSY       (1U << 8)

typedef struct {
    kira_a11y_role_t role;
    const char      *label;
    const char      *value;
    const char      *hint;
    uint32_t         states;
    int32_t          pos_in_set; /* 1-based index, 0 if unset */
    int32_t          set_size;   /* Total items, 0 if unset */
} kira_a11y_node_t;

const char *kira_a11y_role_name(kira_a11y_role_t role);

/* Format a screen-reader focus announcement into buf (always NUL-terminated).
 * Returns number of bytes written (excluding NUL), or -1 on invalid args. */
int kira_a11y_format_announcement(const kira_a11y_node_t *node,
                                  char *buf,
                                  size_t buf_size);

/* --------------------------------------------------------------------------
 * System Accessibility Configuration
 * -------------------------------------------------------------------------- */

typedef struct {
    kira_a11y_filter_t color_filter;
    float              filter_strength;
    bool               high_contrast_ui;
    bool               screen_reader_enabled;
    bool               reduce_motion;
    float              text_scale;
    float              magnifier_zoom;
} kira_a11y_config_t;

void kira_a11y_config_default(kira_a11y_config_t *cfg);


/* --------------------------------------------------------------------------
 * Unified Cross-OS Accessibility & Semantic UI Tree (Push-Snapshot Ring)
 * -------------------------------------------------------------------------- */

#define KIRA_ACCESS_MAX_NODES       32U
#define KIRA_ACCESS_STALE_MS        1500ULL

#define KIRA_ACCESS_CAP_READ        (1U << 0)
#define KIRA_ACCESS_CAP_ACT         (1U << 1)

#define KIRA_ACCESS_FLAG_SECRET     (1U << 0)
#define KIRA_ACCESS_FLAG_UNTRUSTED  (1U << 1)
#define KIRA_ACCESS_FLAG_OCCLUDED   (1U << 2)
#define KIRA_ACCESS_FLAG_FOCUSABLE  (1U << 3)
#define KIRA_ACCESS_FLAG_SENSITIVE  (1U << 4)

typedef enum {
    KIRA_ACCESS_PROV_NATIVE_WAYLAND = 0,
    KIRA_ACCESS_PROV_MSAA_WINE      = 1,
    KIRA_ACCESS_PROV_ACCESSKIT      = 2,
    KIRA_ACCESS_PROV_ANDROID        = 3
} kira_access_provenance_t;

typedef enum {
    KIRA_ACCESS_READER_APP          = 0,
    KIRA_ACCESS_READER_AI_AGENT     = 1,
    KIRA_ACCESS_READER_SCREEN_READER = 2
} kira_access_reader_role_t;

typedef struct {
    uint32_t node_id;
    uint32_t parent_id;
    uint32_t surface_pid;
    uint16_t role;
    uint16_t flags;
    int16_t  x;
    int16_t  y;
    int16_t  w;
    int16_t  h;
    uint8_t  provenance;
    uint8_t  reserved[3];
    char     label[36];
} kira_access_node_t;

_Static_assert(sizeof(kira_access_node_t) == 64U, "kira_access_node_t must be 64 bytes");

typedef struct {
    kira_access_node_t nodes[KIRA_ACCESS_MAX_NODES];
    uint32_t           count;
    uint32_t           surface_pid;
    int16_t            surf_w;
    int16_t            surf_h;
    uint64_t           timestamp_ms;
} kira_access_snapshot_t;

typedef struct {
    kira_access_snapshot_t slots[2];
    uint32_t               seq;
    uint32_t               active_idx;
    uint64_t               last_push_ms;
    bool                   initialized;
} kira_access_tree_t;

void kira_access_tree_init(kira_access_tree_t *tree);

/* Push an immutable snapshot into the double-buffered ring with compositor
 * occlusion clipping, secret auto-tainting, and UNTRUSTED_DATA provenance. */
bool kira_access_tree_push(kira_access_tree_t *tree,
                           uint32_t surface_pid,
                           int16_t surf_w,
                           int16_t surf_h,
                           uint64_t now_ms,
                           const kira_access_node_t *nodes,
                           uint32_t count);

/* O(1) non-blocking read of the last committed snapshot with capability gating,
 * secret redaction, and stale detection for frozen apps. */
bool kira_access_tree_read(const kira_access_tree_t *tree,
                           uint32_t reader_caps,
                           kira_access_reader_role_t reader_role,
                           uint64_t now_ms,
                           kira_access_node_t *out_nodes,
                           uint32_t max_nodes,
                           uint32_t *out_count,
                           bool *out_stale);

/* Gate mutating AI/automation actions behind capability, visibility, secret,
 * and explicit user-confirmation checks. */
bool kira_access_gate_action(const kira_access_node_t *node,
                             uint32_t actor_caps,
                             kira_access_reader_role_t actor_role,
                             bool user_confirmed);

bool kira_access_tree_selftest(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRA_A11Y_H */
