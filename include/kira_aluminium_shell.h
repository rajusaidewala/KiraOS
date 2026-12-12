#ifndef KIRA_ALUMINIUM_SHELL_H
#define KIRA_ALUMINIUM_SHELL_H

/*
 * N172 Kira-AluminiumShell (RFC-W42) + Adaptive Shell Layout & File/URI Association Resolver
 * Pure ISO C11 Aluminium-OS / Liquid Glass Shell Geometry, Adaptive Form-Factor
 * Layout, Specular Rim, and File/URI Association Resolver for KiraOS v0.1.0-alpha.
 *
 * Constraints:
 *   - Clean-room pure ISO C11, 0 B static .bss, zero malloc/calloc/realloc,
 *     zero libm / floating-point math.
 *   - Stack-safe (<= 4 KiB), GCC 15 -Wall -Wextra -Werror -D_FORTIFY_SOURCE=3
 *     -Wvla clean.
 *   - Computes strictly bounded, non-overlapping topbar, centered Dynamic
 *     Island pill inside topbar, left Stage Manager strip, bottom floating
 *     Liquid Glass dock, and safe work_area.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KIRA_ALU_MIN_FB_W            640U
#define KIRA_ALU_MIN_FB_H            480U
#define KIRA_ALU_MAX_FB_W            16384U
#define KIRA_ALU_MAX_FB_H            16384U

#define KIRA_ALU_ECO_BLUR_PX         0U
#define KIRA_ALU_BALANCED_BLUR_PX    12U
#define KIRA_ALU_FLAGSHIP_BLUR_PX    24U

#define KIRA_ALU_ECO_SPECULAR_ALPHA      24U
#define KIRA_ALU_BALANCED_SPECULAR_ALPHA 48U
#define KIRA_ALU_FLAGSHIP_SPECULAR_ALPHA 72U

typedef struct {
    int32_t x, y, w, h;
} kira_alu_rect_t;

typedef enum {
    KIRA_ALU_TIER_ECO_2G = 0,
    KIRA_ALU_TIER_BALANCED_4G = 1,
    KIRA_ALU_TIER_FLAGSHIP_HIDPI = 2
} kira_alu_tier_t;

typedef enum {
    KIRA_ALU_FORM_DESKTOP = 0,
    KIRA_ALU_FORM_TABLET_SPLIT = 1,
    KIRA_ALU_FORM_COMPACT_HANDHELD = 2
} kira_alu_form_factor_t;

typedef enum {
    KIRA_ALU_ISLAND_COMPACT = 0,
    KIRA_ALU_ISLAND_MEDIA = 1,
    KIRA_ALU_ISLAND_CONTINUITY = 2
} kira_alu_island_mode_t;

typedef struct {
    uint32_t fb_w, fb_h;
    kira_alu_tier_t tier;
    uint8_t blur_radius_px;
    uint8_t specular_alpha;
    kira_alu_rect_t topbar;
    kira_alu_rect_t dynamic_island;
    kira_alu_rect_t stage_strip;
    kira_alu_rect_t dock;
    kira_alu_rect_t work_area;
} kira_alu_layout_t;

typedef struct {
    kira_alu_layout_t base;
    kira_alu_form_factor_t form_factor;
    kira_alu_island_mode_t island_mode;
    uint8_t stage_collapsed;
    uint8_t safe_inset_px;
    uint8_t reserved[2];
} kira_alu_adaptive_layout_t;

typedef enum {
    KIRA_ASSOC_UNKNOWN = 0,
    KIRA_ASSOC_MACOS_APP = 1,
    KIRA_ASSOC_IOS_IPA = 2,
    KIRA_ASSOC_ANDROID_APK = 3,
    KIRA_ASSOC_WIN32_PE = 4,
    KIRA_ASSOC_AI_GGUF = 5,
    KIRA_ASSOC_DOC_PDF = 6,
    KIRA_ASSOC_IMAGE = 7,
    KIRA_ASSOC_MEDIA = 8,
    KIRA_ASSOC_KIRA_URI = 9
} kira_shell_assoc_kind_t;

typedef struct {
    kira_shell_assoc_kind_t kind;
    const char *handler_bin;
    const char *mime_type;
    uint8_t sandbox_required;
    uint8_t reserved[3];
} kira_shell_assoc_t;

_Static_assert(sizeof(kira_alu_rect_t) == 16U,
               "kira_alu_rect_t must be 16 bytes");
_Static_assert(sizeof(kira_alu_layout_t) <= 128U,
               "kira_alu_layout_t must remain compact (<= 128 B)");
_Static_assert(sizeof(kira_alu_adaptive_layout_t) <= 160U,
               "kira_alu_adaptive_layout_t must remain compact (<= 160 B)");

/*
 * Compute non-overlapping Aluminium Shell layout geometry and visual tier.
 */
int kira_aluminium_shell_compute_layout(uint32_t fb_w, uint32_t fb_h,
                                        uint32_t ram_mb, uint32_t cpu_cores,
                                        kira_alu_layout_t *out);

/*
 * Adaptive Shell Layout:
 * Compute form-factor-adaptive, non-overlapping layout across Desktop,
 * Tablet-Split, and Compact-Handheld viewports with Dynamic Island state
 * sizing (compact / media / continuity).
 * Returns 0 on success, non-zero on invalid args/bounds/mode.
 */
int kira_aluminium_shell_compute_adaptive_layout(
    uint32_t fb_w, uint32_t fb_h, uint32_t ram_mb, uint32_t cpu_cores,
    kira_alu_island_mode_t island_mode, kira_alu_adaptive_layout_t *out);

/*
 * Shell File & URI Association Resolver:
 * Pure ISO C11 case-insensitive ASCII file-extension & URI-scheme resolver
 * for kira-shell / kira-compositor.
 * Returns 0 on recognized association, -1 on unknown/invalid/empty input.
 */
int kira_shell_assoc_resolve(const char *path_or_uri,
                             kira_shell_assoc_t *out);

/*
 * Pure integer ARGB8888 Liquid Glass specular rim highlight blend.
 */
uint32_t kira_aluminium_shell_specular_rim(uint32_t base_argb,
                                           uint8_t specular_alpha);

/*
 * Self-contained deterministic selftest verifying shell geometry, adaptive layout, and URI/file associations.
 * Returns 0 on PASS, non-zero on FAIL.
 */
int kira_aluminium_shell_selftest(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRA_ALUMINIUM_SHELL_H */
