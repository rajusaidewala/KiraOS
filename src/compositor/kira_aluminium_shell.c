/*
 * N172 Kira-AluminiumShell (RFC-W42)
 * Pure ISO C11 Aluminium-OS / Liquid Glass Shell Layout & Specular Rim Engine.
 *
 * Zero malloc/calloc/realloc, zero libm, zero static mutable globals (0 B .bss),
 * stack-safe <= 4 KiB, GCC 15 -Wall -Wextra -Werror -D_FORTIFY_SOURCE=3 clean.
 */

#include "kira_aluminium_shell.h"

#include <stdbool.h>
#include <stddef.h>

static int32_t kira_alu_clamp_i32(int32_t val, int32_t lo, int32_t hi) {
    if (val < lo) {
        return lo;
    }
    if (val > hi) {
        return hi;
    }
    return val;
}

static bool kira_alu_rect_in_bounds(const kira_alu_rect_t *r,
                                    int32_t fb_w, int32_t fb_h) {
    if (r == NULL) {
        return false;
    }
    if (r->x < 0 || r->y < 0 || r->w <= 0 || r->h <= 0) {
        return false;
    }
    if (r->x > fb_w - r->w || r->y > fb_h - r->h) {
        return false;
    }
    return true;
}

static bool kira_alu_rect_contains(const kira_alu_rect_t *outer,
                                   const kira_alu_rect_t *inner) {
    if (outer == NULL || inner == NULL) {
        return false;
    }
    if (outer->w <= 0 || outer->h <= 0 || inner->w <= 0 || inner->h <= 0) {
        return false;
    }
    return (inner->x >= outer->x) &&
           (inner->y >= outer->y) &&
           ((inner->x + inner->w) <= (outer->x + outer->w)) &&
           ((inner->y + inner->h) <= (outer->y + outer->h));
}

static bool kira_alu_rects_overlap(const kira_alu_rect_t *a,
                                   const kira_alu_rect_t *b) {
    if (a == NULL || b == NULL) {
        return false;
    }
    if (a->w <= 0 || a->h <= 0 || b->w <= 0 || b->h <= 0) {
        return false;
    }
    if ((a->x + a->w) <= b->x || (b->x + b->w) <= a->x) {
        return false;
    }
    if ((a->y + a->h) <= b->y || (b->y + b->h) <= a->y) {
        return false;
    }
    return true;
}

static kira_alu_tier_t kira_alu_select_tier(uint32_t fb_w, uint32_t fb_h,
                                            uint32_t ram_mb,
                                            uint32_t cpu_cores) {
    if (ram_mb < 3072U || cpu_cores < 3U) {
        return KIRA_ALU_TIER_ECO_2G;
    }
    if (ram_mb >= 8192U && cpu_cores >= 6U &&
        fb_w >= 2560U && fb_h >= 1440U) {
        return KIRA_ALU_TIER_FLAGSHIP_HIDPI;
    }
    return KIRA_ALU_TIER_BALANCED_4G;
}

int kira_aluminium_shell_compute_layout(uint32_t fb_w, uint32_t fb_h,
                                        uint32_t ram_mb, uint32_t cpu_cores,
                                        kira_alu_layout_t *out) {
    if (out == NULL) {
        return -1;
    }

    const kira_alu_rect_t zero_rect = {0, 0, 0, 0};
    out->fb_w = 0U;
    out->fb_h = 0U;
    out->tier = KIRA_ALU_TIER_ECO_2G;
    out->blur_radius_px = 0U;
    out->specular_alpha = 0U;
    out->topbar = zero_rect;
    out->dynamic_island = zero_rect;
    out->stage_strip = zero_rect;
    out->dock = zero_rect;
    out->work_area = zero_rect;

    if (fb_w < KIRA_ALU_MIN_FB_W || fb_h < KIRA_ALU_MIN_FB_H ||
        fb_w > KIRA_ALU_MAX_FB_W || fb_h > KIRA_ALU_MAX_FB_H) {
        return -1;
    }

    const int32_t w = (int32_t)fb_w;
    const int32_t h = (int32_t)fb_h;
    const int32_t scale = (fb_w >= 2560U && fb_h >= 1440U) ? 2 : 1;

    const kira_alu_tier_t tier =
        kira_alu_select_tier(fb_w, fb_h, ram_mb, cpu_cores);

    uint8_t blur_px = KIRA_ALU_ECO_BLUR_PX;
    uint8_t spec_alpha = KIRA_ALU_ECO_SPECULAR_ALPHA;
    switch (tier) {
    case KIRA_ALU_TIER_FLAGSHIP_HIDPI:
        blur_px = KIRA_ALU_FLAGSHIP_BLUR_PX;
        spec_alpha = KIRA_ALU_FLAGSHIP_SPECULAR_ALPHA;
        break;
    case KIRA_ALU_TIER_BALANCED_4G:
        blur_px = KIRA_ALU_BALANCED_BLUR_PX;
        spec_alpha = KIRA_ALU_BALANCED_SPECULAR_ALPHA;
        break;
    case KIRA_ALU_TIER_ECO_2G:
    default:
        blur_px = KIRA_ALU_ECO_BLUR_PX;
        spec_alpha = KIRA_ALU_ECO_SPECULAR_ALPHA;
        break;
    }

    const int32_t margin = 12 * scale;
    const int32_t gap = 12 * scale;

    /* 1. Topbar: full width across the top edge. */
    const int32_t topbar_h = 36 * scale;
    const kira_alu_rect_t topbar = {0, 0, w, topbar_h};

    /* 2. Dynamic Island: centered pill strictly inside topbar. */
    const int32_t island_pad_y = 4 * scale;
    const int32_t island_h = topbar_h - (2 * island_pad_y);
    const int32_t island_max_w = w / 3;
    const int32_t island_w =
        kira_alu_clamp_i32(180 * scale, 120 * scale, island_max_w);
    const int32_t island_x = (w - island_w) / 2;
    const int32_t island_y = topbar.y + ((topbar.h - island_h) / 2);
    const kira_alu_rect_t dynamic_island = {
        island_x, island_y, island_w, island_h
    };

    /* 3. Floating Liquid Glass Dock: centered along the bottom edge. */
    const int32_t dock_h = 56 * scale;
    const int32_t dock_y = h - margin - dock_h;
    const int32_t dock_max_w_cap = w - (2 * margin);
    int32_t dock_max_w = 960 * scale;
    if (dock_max_w > dock_max_w_cap) {
        dock_max_w = dock_max_w_cap;
    }
    int32_t dock_min_w = 320 * scale;
    if (dock_min_w > dock_max_w) {
        dock_min_w = dock_max_w;
    }
    const int32_t dock_pref_w = (w * 45) / 100;
    const int32_t dock_w =
        kira_alu_clamp_i32(dock_pref_w, dock_min_w, dock_max_w);
    const int32_t dock_x = (w - dock_w) / 2;
    const kira_alu_rect_t dock = {dock_x, dock_y, dock_w, dock_h};

    /* 4. Stage Manager Strip: left column strictly between topbar and dock. */
    const int32_t content_y = topbar.y + topbar.h + gap;
    const int32_t content_h = dock.y - gap - content_y;
    const int32_t stage_w = 84 * scale;
    const kira_alu_rect_t stage_strip = {margin, content_y, stage_w, content_h};

    /* 5. Safe Work Area: to the right of stage_strip, between topbar & dock. */
    const int32_t work_x = stage_strip.x + stage_strip.w + gap;
    const int32_t work_w = w - margin - work_x;
    const kira_alu_rect_t work_area = {work_x, content_y, work_w, content_h};

    /* Strict bounds and non-overlap invariant checks before committing. */
    if (!kira_alu_rect_in_bounds(&topbar, w, h) ||
        !kira_alu_rect_in_bounds(&dynamic_island, w, h) ||
        !kira_alu_rect_in_bounds(&stage_strip, w, h) ||
        !kira_alu_rect_in_bounds(&dock, w, h) ||
        !kira_alu_rect_in_bounds(&work_area, w, h)) {
        return -2;
    }

    if (!kira_alu_rect_contains(&topbar, &dynamic_island)) {
        return -3;
    }

    if (kira_alu_rects_overlap(&topbar, &stage_strip) ||
        kira_alu_rects_overlap(&topbar, &dock) ||
        kira_alu_rects_overlap(&topbar, &work_area) ||
        kira_alu_rects_overlap(&stage_strip, &dock) ||
        kira_alu_rects_overlap(&stage_strip, &work_area) ||
        kira_alu_rects_overlap(&dock, &work_area)) {
        return -4;
    }

    out->fb_w = fb_w;
    out->fb_h = fb_h;
    out->tier = tier;
    out->blur_radius_px = blur_px;
    out->specular_alpha = spec_alpha;
    out->topbar = topbar;
    out->dynamic_island = dynamic_island;
    out->stage_strip = stage_strip;
    out->dock = dock;
    out->work_area = work_area;
    return 0;
}

uint32_t kira_aluminium_shell_specular_rim(uint32_t base_argb,
                                           uint8_t specular_alpha) {
    const uint32_t sa = (uint32_t)specular_alpha;
    if (sa == 0U) {
        return base_argb;
    }
    if (sa == 255U) {
        return 0xFFFFFFFFU;
    }

    const uint32_t inv_sa = 255U - sa;
    const uint32_t base_a = (base_argb >> 24) & 0xFFU;
    const uint32_t base_r = (base_argb >> 16) & 0xFFU;
    const uint32_t base_g = (base_argb >> 8) & 0xFFU;
    const uint32_t base_b = base_argb & 0xFFU;

    uint32_t out_a = sa + (((base_a * inv_sa) + 127U) / 255U);
    if (out_a > 255U) {
        out_a = 255U;
    }

    const uint32_t out_r = (((base_r * inv_sa) + (255U * sa)) + 127U) / 255U;
    const uint32_t out_g = (((base_g * inv_sa) + (255U * sa)) + 127U) / 255U;
    const uint32_t out_b = (((base_b * inv_sa) + (255U * sa)) + 127U) / 255U;

    return ((out_a & 0xFFU) << 24) |
           ((out_r & 0xFFU) << 16) |
           ((out_g & 0xFFU) << 8) |
           (out_b & 0xFFU);
}

static int kira_alu_verify_layout(uint32_t fb_w, uint32_t fb_h,
                                  uint32_t ram_mb, uint32_t cpu_cores,
                                  kira_alu_tier_t expected_tier,
                                  uint8_t expected_blur) {
    kira_alu_layout_t lay;
    if (kira_aluminium_shell_compute_layout(fb_w, fb_h, ram_mb, cpu_cores,
                                            &lay) != 0) {
        return 1;
    }
    if (lay.fb_w != fb_w || lay.fb_h != fb_h) {
        return 2;
    }
    if (lay.tier != expected_tier || lay.blur_radius_px != expected_blur) {
        return 3;
    }

    const int32_t w = (int32_t)fb_w;
    const int32_t h = (int32_t)fb_h;
    const kira_alu_rect_t primaries[4] = {
        lay.topbar, lay.stage_strip, lay.dock, lay.work_area
    };

    for (size_t i = 0U; i < 4U; ++i) {
        if (!kira_alu_rect_in_bounds(&primaries[i], w, h)) {
            return 4;
        }
        for (size_t j = i + 1U; j < 4U; ++j) {
            if (kira_alu_rects_overlap(&primaries[i], &primaries[j])) {
                return 5;
            }
        }
    }

    if (!kira_alu_rect_contains(&lay.topbar, &lay.dynamic_island)) {
        return 6;
    }
    if (kira_alu_rects_overlap(&lay.dynamic_island, &lay.stage_strip) ||
        kira_alu_rects_overlap(&lay.dynamic_island, &lay.dock) ||
        kira_alu_rects_overlap(&lay.dynamic_island, &lay.work_area)) {
        return 7;
    }

    const int32_t left_gap = lay.dynamic_island.x;
    const int32_t right_gap =
        w - (lay.dynamic_island.x + lay.dynamic_island.w);
    const int32_t diff =
        (left_gap >= right_gap) ? (left_gap - right_gap)
                                : (right_gap - left_gap);
    if (diff > 1) {
        return 8;
    }

    return 0;
}


static char kira_ascii_tolower(char c) {
    if (c >= 'A' && c <= 'Z') {
        return (char)(c + ('a' - 'A'));
    }
    return c;
}

static size_t kira_bounded_strlen(const char *s, size_t max_len) {
    size_t n = 0U;
    if (s == NULL) {
        return 0U;
    }
    while (n < max_len && s[n] != '\0') {
        n++;
    }
    return n;
}

static bool kira_ascii_starts_with_ci(const char *s, size_t slen,
                                      const char *prefix, size_t plen) {
    if (slen < plen) {
        return false;
    }
    for (size_t i = 0U; i < plen; ++i) {
        if (kira_ascii_tolower(s[i]) != kira_ascii_tolower(prefix[i])) {
            return false;
        }
    }
    return true;
}

static bool kira_ascii_ends_with_ci(const char *s, size_t slen,
                                    const char *suffix, size_t suflen) {
    if (slen < suflen) {
        return false;
    }
    const size_t off = slen - suflen;
    for (size_t i = 0U; i < suflen; ++i) {
        if (kira_ascii_tolower(s[off + i]) != kira_ascii_tolower(suffix[i])) {
            return false;
        }
    }
    return true;
}

int kira_aluminium_shell_compute_adaptive_layout(
    uint32_t fb_w, uint32_t fb_h, uint32_t ram_mb, uint32_t cpu_cores,
    kira_alu_island_mode_t island_mode, kira_alu_adaptive_layout_t *out) {
    if (out == NULL) {
        return -1;
    }
    if (island_mode != KIRA_ALU_ISLAND_COMPACT &&
        island_mode != KIRA_ALU_ISLAND_MEDIA &&
        island_mode != KIRA_ALU_ISLAND_CONTINUITY) {
        return -1;
    }

    kira_alu_layout_t base;
    if (kira_aluminium_shell_compute_layout(fb_w, fb_h, ram_mb, cpu_cores,
                                            &base) != 0) {
        return -2;
    }

    const int32_t w = (int32_t)fb_w;
    const int32_t h = (int32_t)fb_h;
    const int32_t scale = (fb_w >= 2560U && fb_h >= 1440U) ? 2 : 1;
    const int32_t margin = 12 * scale;
    const int32_t gap = 12 * scale;

    kira_alu_form_factor_t ff = KIRA_ALU_FORM_DESKTOP;
    uint8_t stage_collapsed = 0U;
    uint8_t safe_inset = (uint8_t)(12 * scale);

    if (fb_w < 960U) {
        ff = KIRA_ALU_FORM_COMPACT_HANDHELD;
        stage_collapsed = 1U;
        base.stage_strip.x = 0;
        base.stage_strip.y = 0;
        base.stage_strip.w = 0;
        base.stage_strip.h = 0;
        base.work_area.x = margin;
        base.work_area.w = w - (2 * margin);
    } else if (fb_w < 1366U) {
        ff = KIRA_ALU_FORM_TABLET_SPLIT;
        const int32_t narrow_stage_w = 64 * scale;
        base.stage_strip.w = narrow_stage_w;
        base.work_area.x = base.stage_strip.x + narrow_stage_w + gap;
        base.work_area.w = w - margin - base.work_area.x;
    }

    int32_t target_island_w = 180 * scale;
    if (island_mode == KIRA_ALU_ISLAND_MEDIA) {
        target_island_w = 240 * scale;
    } else if (island_mode == KIRA_ALU_ISLAND_CONTINUITY) {
        target_island_w = 288 * scale;
    }
    const int32_t max_island_w = (base.topbar.w * 48) / 100;
    const int32_t min_island_w = 120 * scale;
    int32_t clamped_w = kira_alu_clamp_i32(target_island_w, min_island_w,
                                           max_island_w);
    base.dynamic_island.w = clamped_w;
    base.dynamic_island.x = (w - clamped_w) / 2;

    if (!kira_alu_rect_in_bounds(&base.topbar, w, h) ||
        !kira_alu_rect_contains(&base.topbar, &base.dynamic_island) ||
        !kira_alu_rect_in_bounds(&base.dock, w, h) ||
        !kira_alu_rect_in_bounds(&base.work_area, w, h)) {
        return -3;
    }
    if (kira_alu_rects_overlap(&base.topbar, &base.work_area) ||
        kira_alu_rects_overlap(&base.dock, &base.work_area)) {
        return -4;
    }
    if (stage_collapsed == 0U) {
        if (!kira_alu_rect_in_bounds(&base.stage_strip, w, h) ||
            kira_alu_rects_overlap(&base.stage_strip, &base.work_area) ||
            kira_alu_rects_overlap(&base.stage_strip, &base.dock) ||
            kira_alu_rects_overlap(&base.stage_strip, &base.topbar)) {
            return -5;
        }
    }

    out->base = base;
    out->form_factor = ff;
    out->island_mode = island_mode;
    out->stage_collapsed = stage_collapsed;
    out->safe_inset_px = safe_inset;
    out->reserved[0] = 0U;
    out->reserved[1] = 0U;
    return 0;
}

typedef struct {
    const char *ext;
    size_t ext_len;
    kira_shell_assoc_kind_t kind;
    const char *handler_bin;
    const char *mime_type;
    uint8_t sandbox_required;
} kira_assoc_rule_t;

int kira_shell_assoc_resolve(const char *path_or_uri,
                             kira_shell_assoc_t *out) {
    if (path_or_uri == NULL || out == NULL) {
        return -1;
    }
    const size_t len = kira_bounded_strlen(path_or_uri, 4097U);
    if (len == 0U || len > 4096U) {
        return -1;
    }

    out->kind = KIRA_ASSOC_UNKNOWN;
    out->handler_bin = "kira-ctl";
    out->mime_type = "application/octet-stream";
    out->sandbox_required = 1U;
    out->reserved[0] = 0U;
    out->reserved[1] = 0U;
    out->reserved[2] = 0U;

    if (kira_ascii_starts_with_ci(path_or_uri, len, "kira://", 7U)) {
        out->kind = KIRA_ASSOC_KIRA_URI;
        out->handler_bin = "kira-compositor";
        out->mime_type = "x-scheme-handler/kira";
        out->sandbox_required = 0U;
        return 0;
    }

    static const kira_assoc_rule_t rules[] = {
        {".app",  4U, KIRA_ASSOC_MACOS_APP,   "kira-run",        "application/x-apple-app",         1U},
        {".dmg",  4U, KIRA_ASSOC_MACOS_APP,   "kira-run",        "application/x-apple-diskimage",   1U},
        {".ipa",  4U, KIRA_ASSOC_IOS_IPA,     "kira-run",        "application/x-ios-ipa",           1U},
        {".apk",  4U, KIRA_ASSOC_ANDROID_APK, "kira-run",        "application/vnd.android.package-archive", 1U},
        {".aab",  4U, KIRA_ASSOC_ANDROID_APK, "kira-run",        "application/x-android-aab",       1U},
        {".exe",  4U, KIRA_ASSOC_WIN32_PE,    "kira-run",        "application/vnd.microsoft.portable-executable", 1U},
        {".msi",  4U, KIRA_ASSOC_WIN32_PE,    "kira-run",        "application/x-msi",               1U},
        {".gguf", 5U, KIRA_ASSOC_AI_GGUF,     "kira-ai",         "application/x-gguf-model",        1U},
        {".pdf",  4U, KIRA_ASSOC_DOC_PDF,     "kira-compositor", "application/pdf",                 0U},
        {".png",  4U, KIRA_ASSOC_IMAGE,       "kira-compositor", "image/png",                       0U},
        {".jpg",  4U, KIRA_ASSOC_IMAGE,       "kira-compositor", "image/jpeg",                      0U},
        {".jpeg", 5U, KIRA_ASSOC_IMAGE,       "kira-compositor", "image/jpeg",                      0U},
        {".webp", 5U, KIRA_ASSOC_IMAGE,       "kira-compositor", "image/webp",                      0U},
        {".svg",  4U, KIRA_ASSOC_IMAGE,       "kira-compositor", "image/svg+xml",                   1U},
        {".mp4",  4U, KIRA_ASSOC_MEDIA,       "kira-compositor", "video/mp4",                       0U},
        {".wav",  4U, KIRA_ASSOC_MEDIA,       "kira-compositor", "audio/wav",                       0U},
        {".flac", 5U, KIRA_ASSOC_MEDIA,       "kira-compositor", "audio/flac",                      0U},
    };

    for (size_t i = 0U; i < sizeof(rules) / sizeof(rules[0]); ++i) {
        if (kira_ascii_ends_with_ci(path_or_uri, len,
                                    rules[i].ext, rules[i].ext_len)) {
            out->kind = rules[i].kind;
            out->handler_bin = rules[i].handler_bin;
            out->mime_type = rules[i].mime_type;
            out->sandbox_required = rules[i].sandbox_required;
            return 0;
        }
    }

    return -1;
}

int kira_aluminium_shell_selftest(void) {
    /* 1. Null-pointer and out-of-bounds guards. */
    if (kira_aluminium_shell_compute_layout(1920U, 1080U, 4096U, 4U,
                                            NULL) == 0) {
        return 1;
    }

    kira_alu_layout_t bad;
    if (kira_aluminium_shell_compute_layout(0U, 0U, 4096U, 4U, &bad) == 0) {
        return 2;
    }
    if (kira_aluminium_shell_compute_layout(320U, 240U, 4096U, 4U, &bad) == 0) {
        return 3;
    }
    if (kira_aluminium_shell_compute_layout(20000U, 1080U, 8192U, 8U,
                                            &bad) == 0) {
        return 4;
    }

    /* 2. 1024x768 Eco 2G layout. */
    if (kira_alu_verify_layout(1024U, 768U, 2048U, 2U,
                               KIRA_ALU_TIER_ECO_2G,
                               KIRA_ALU_ECO_BLUR_PX) != 0) {
        return 5;
    }

    /* 3. 1920x1080 Balanced 4G layout. */
    if (kira_alu_verify_layout(1920U, 1080U, 4096U, 4U,
                               KIRA_ALU_TIER_BALANCED_4G,
                               KIRA_ALU_BALANCED_BLUR_PX) != 0) {
        return 6;
    }

    /* 4. 3840x2160 Flagship HiDPI layout. */
    if (kira_alu_verify_layout(3840U, 2160U, 8192U, 8U,
                               KIRA_ALU_TIER_FLAGSHIP_HIDPI,
                               KIRA_ALU_FLAGSHIP_BLUR_PX) != 0) {
        return 7;
    }

    /* 5. Pure integer specular rim blend verification. */
    const uint32_t dark_base = 0xFF204060U;
    if (kira_aluminium_shell_specular_rim(dark_base, 0U) != dark_base) {
        return 8;
    }
    if (kira_aluminium_shell_specular_rim(dark_base, 255U) != 0xFFFFFFFFU) {
        return 9;
    }

    const uint32_t mid = kira_aluminium_shell_specular_rim(dark_base, 128U);
    const uint32_t mid_a = (mid >> 24) & 0xFFU;
    const uint32_t mid_r = (mid >> 16) & 0xFFU;
    const uint32_t mid_g = (mid >> 8) & 0xFFU;
    const uint32_t mid_b = mid & 0xFFU;
    if (mid_a != 0xFFU || mid_r <= 0x20U || mid_g <= 0x40U || mid_b <= 0x60U) {
        return 10;
    }

    /* 6. Adaptive Shell & File/URI Association selftest. */
    kira_alu_adaptive_layout_t adap;
    if (kira_aluminium_shell_compute_adaptive_layout(
            800U, 600U, 2048U, 2U, KIRA_ALU_ISLAND_COMPACT, &adap) != 0 ||
        adap.form_factor != KIRA_ALU_FORM_COMPACT_HANDHELD ||
        adap.stage_collapsed != 1U) {
        return 11;
    }
    if (kira_aluminium_shell_compute_adaptive_layout(
            1280U, 720U, 4096U, 4U, KIRA_ALU_ISLAND_MEDIA, &adap) != 0 ||
        adap.form_factor != KIRA_ALU_FORM_TABLET_SPLIT ||
        adap.stage_collapsed != 0U) {
        return 12;
    }
    if (kira_aluminium_shell_compute_adaptive_layout(
            1920U, 1080U, 8192U, 8U, KIRA_ALU_ISLAND_CONTINUITY, &adap) != 0 ||
        adap.form_factor != KIRA_ALU_FORM_DESKTOP ||
        adap.base.dynamic_island.w < 240) {
        return 13;
    }

    kira_shell_assoc_t assoc;
    if (kira_shell_assoc_resolve("Notes.APP", &assoc) != 0 ||
        assoc.kind != KIRA_ASSOC_MACOS_APP) {
        return 14;
    }
    if (kira_shell_assoc_resolve("kira://dock/launch", &assoc) != 0 ||
        assoc.kind != KIRA_ASSOC_KIRA_URI) {
        return 15;
    }
    if (kira_shell_assoc_resolve("bad.unknown", &assoc) == 0) {
        return 16;
    }

    return 0;
}
