#include "kira_surface_scaler.h"

#include <string.h>

static bool safe_mul_size(size_t a, size_t b, size_t *out) {
    if (a != 0 && b > SIZE_MAX / a) {
        return false;
    }
    *out = a * b;
    return true;
}

static bool safe_add_size(size_t a, size_t b, size_t *out) {
    if (b > SIZE_MAX - a) {
        return false;
    }
    *out = a + b;
    return true;
}

static uint32_t gcd_u32(uint32_t a, uint32_t b) {
    while (b != 0U) {
        uint32_t t = a % b;
        a = b;
        b = t;
    }
    return (a == 0U) ? 1U : a;
}

bool kira_scaler_classify_surface(const kira_scaler_input_t *in,
                                  kira_scaler_policy_t *out) {
    if (!in || !out || in->surface_scale_120 == 0U || in->output_scale_120 == 0U) {
        return false;
    }

    uint32_t g = gcd_u32(in->output_scale_120, in->surface_scale_120);
    out->ratio_num = in->output_scale_120 / g;
    out->ratio_den = in->surface_scale_120 / g;
    out->oversample_rejected = false;
    out->dirty_rect_only = false;

    if (in->surface_scale_120 == in->output_scale_120) {
        out->filter = KIRA_SCALER_NATIVE_1TO1;
        return true;
    }

    /* Integer scale multiple (e.g. 1.0x -> 2.0x) stays razor sharp with nearest */
    if ((in->output_scale_120 % in->surface_scale_120) == 0U) {
        out->filter = KIRA_SCALER_INTEGER_NEAREST;
        return true;
    }

    /* Legacy 1x apps on software or Haswell crocus avoid 2x oversampling */
    if (!in->is_fractional_aware && in->gpu_tier != KIRA_GPU_MODERN_IRIS_VK) {
        out->oversample_rejected = true;
        out->filter = in->is_text_or_pixel_ui
            ? KIRA_SCALER_INTEGER_NEAREST
            : KIRA_SCALER_SHARP_BILINEAR;
        return true;
    }

    if (!in->is_fractional_aware) {
        out->filter = KIRA_SCALER_SHARP_BILINEAR;
        out->dirty_rect_only = true;
        return true;
    }

    /* Fractional-aware surface on modern GPU gets dirty-rect Lanczos-2 */
    if (in->gpu_tier == KIRA_GPU_MODERN_IRIS_VK) {
        out->filter = KIRA_SCALER_LANCZOS2_DIRTY;
        out->dirty_rect_only = true;
    } else {
        out->oversample_rejected = true;
        out->filter = KIRA_SCALER_SHARP_BILINEAR;
        out->dirty_rect_only = true;
    }
    return true;
}

bool kira_scaler_validate_geom(const kira_surface_geom_t *geom) {
    if (!geom || geom->width == 0U || geom->height == 0U) {
        return false;
    }
    if (geom->bpp != 1U && geom->bpp != 2U && geom->bpp != 4U) {
        return false;
    }

    size_t row_bytes = 0U;
    if (!safe_mul_size((size_t)geom->width, (size_t)geom->bpp, &row_bytes)) {
        return false;
    }
    if (geom->abs_stride < row_bytes) {
        return false;
    }

    size_t tail_rows_bytes = 0U;
    if (!safe_mul_size((size_t)(geom->height - 1U), geom->abs_stride, &tail_rows_bytes)) {
        return false;
    }

    size_t min_bytes = 0U;
    if (!safe_add_size(tail_rows_bytes, row_bytes, &min_bytes)) {
        return false;
    }

    return geom->buffer_bytes >= min_bytes;
}

bool kira_dirty_clip_rect(const kira_surface_geom_t *geom,
                          const kira_rect_i32_t *dirty,
                          kira_clipped_span_t *out) {
    if (!geom || !dirty || !out || !kira_scaler_validate_geom(geom)) {
        return false;
    }

    memset(out, 0, sizeof(*out));
    if (dirty->w <= 0 || dirty->h <= 0) {
        out->empty = true;
        return true;
    }

    int64_t x0 = (int64_t)dirty->x;
    int64_t y0 = (int64_t)dirty->y;
    int64_t x1 = x0 + (int64_t)dirty->w;
    int64_t y1 = y0 + (int64_t)dirty->h;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int64_t)geom->width) x1 = (int64_t)geom->width;
    if (y1 > (int64_t)geom->height) y1 = (int64_t)geom->height;

    if (x1 <= x0 || y1 <= y0) {
        out->empty = true;
        return true;
    }

    out->x = (uint32_t)x0;
    out->y = (uint32_t)y0;
    out->w = (uint32_t)(x1 - x0);
    out->h = (uint32_t)(y1 - y0);
    out->empty = false;

    uint32_t row_idx = geom->bottom_up ? (geom->height - 1U - out->y) : out->y;
    size_t row_off = 0U;
    size_t col_off = 0U;
    if (!safe_mul_size((size_t)row_idx, geom->abs_stride, &row_off) ||
        !safe_mul_size((size_t)out->x, (size_t)geom->bpp, &col_off) ||
        !safe_add_size(row_off, col_off, &out->first_row_offset)) {
        return false;
    }

    return true;
}

static kira_blur_mode_t max_allowed_blur(kira_gpu_tier_t tier, bool fast_graphics) {
    if (fast_graphics || tier == KIRA_GPU_SOFTWARE) {
        return KIRA_BLUR_FLAT_TRANSLUCENT;
    }
    if (tier == KIRA_GPU_LEGACY_CROCUS) {
        return KIRA_BLUR_CACHED_QUARTER_RES;
    }
    return KIRA_BLUR_FULL_DUAL_KAWASE;
}

void kira_gpu_budget_init(kira_gpu_budget_t *gov,
                          kira_gpu_tier_t gpu_tier,
                          bool fast_graphics_mode) {
    if (!gov) {
        return;
    }
    memset(gov, 0, sizeof(*gov));
    gov->gpu_tier = gpu_tier;
    gov->fast_graphics_mode = fast_graphics_mode;
    gov->active_blur = max_allowed_blur(gpu_tier, fast_graphics_mode);
}

void kira_gpu_budget_set_fast_mode(kira_gpu_budget_t *gov, bool fast_graphics_mode) {
    if (!gov) {
        return;
    }
    gov->fast_graphics_mode = fast_graphics_mode;
    kira_blur_mode_t cap = max_allowed_blur(gov->gpu_tier, fast_graphics_mode);
    if (gov->active_blur > cap) {
        gov->active_blur = cap;
        gov->under_budget_streak = 0U;
    }
}

kira_blur_mode_t kira_gpu_budget_record_frame(kira_gpu_budget_t *gov,
                                              uint32_t gpu_pass_us,
                                              uint32_t frame_total_us) {
    if (!gov) {
        return KIRA_BLUR_FLAT_TRANSLUCENT;
    }

    /* Exponential moving average (3/4 old + 1/4 new) */
    if (gov->rolling_gpu_us == 0U && gov->rolling_frame_us == 0U) {
        gov->rolling_gpu_us = gpu_pass_us;
        gov->rolling_frame_us = frame_total_us;
    } else {
        gov->rolling_gpu_us = (gov->rolling_gpu_us * 3U + gpu_pass_us) / 4U;
        gov->rolling_frame_us = (gov->rolling_frame_us * 3U + frame_total_us) / 4U;
    }

    kira_blur_mode_t cap = max_allowed_blur(gov->gpu_tier, gov->fast_graphics_mode);
    if (gov->active_blur > cap) {
        gov->active_blur = cap;
    }

    bool over_budget = (gpu_pass_us > KIRA_SCALER_GPU_BUDGET_US) ||
                       (frame_total_us > KIRA_SCALER_FRAME_BUDGET_US);

    if (over_budget) {
        gov->under_budget_streak = 0U;
        if (gov->active_blur > KIRA_BLUR_FLAT_TRANSLUCENT) {
            gov->active_blur = (kira_blur_mode_t)((int)gov->active_blur - 1);
        }
        return gov->active_blur;
    }

    if (gpu_pass_us <= (KIRA_SCALER_GPU_BUDGET_US * 3U) / 4U &&
        frame_total_us <= (KIRA_SCALER_FRAME_BUDGET_US * 3U) / 4U) {
        gov->under_budget_streak++;
        if (gov->under_budget_streak >= KIRA_SCALER_RECOVERY_FRAMES &&
            gov->rolling_gpu_us <= (KIRA_SCALER_GPU_BUDGET_US * 3U) / 4U &&
            gov->rolling_frame_us <= (KIRA_SCALER_FRAME_BUDGET_US * 3U) / 4U &&
            gov->active_blur < cap) {
            gov->active_blur = (kira_blur_mode_t)((int)gov->active_blur + 1);
            gov->under_budget_streak = 0U;
        }
    } else {
        gov->under_budget_streak = 0U;
    }

    return gov->active_blur;
}

static uint32_t read_px32(const kira_surface_geom_t *g, const uint8_t *buf,
                          uint32_t x, uint32_t y) {
    if (x >= g->width) x = g->width - 1U;
    if (y >= g->height) y = g->height - 1U;
    uint32_t row = g->bottom_up ? (g->height - 1U - y) : y;
    const uint8_t *p = buf + (size_t)row * g->abs_stride + (size_t)x * 4U;
    uint32_t px = 0U;
    memcpy(&px, p, sizeof(px));
    return px;
}

static void write_px32(const kira_surface_geom_t *g, uint8_t *buf,
                       uint32_t x, uint32_t y, uint32_t px) {
    uint32_t row = g->bottom_up ? (g->height - 1U - y) : y;
    uint8_t *p = buf + (size_t)row * g->abs_stride + (size_t)x * 4U;
    memcpy(p, &px, sizeof(px));
}

static uint32_t bilerp_argb8888(uint32_t p00, uint32_t p10,
                                uint32_t p01, uint32_t p11,
                                uint32_t fx8, uint32_t fy8) {
    uint32_t inv_x = 256U - fx8;
    uint32_t inv_y = 256U - fy8;
    uint32_t out = 0U;

    for (uint32_t shift = 0U; shift < 32U; shift += 8U) {
        uint32_t c00 = (p00 >> shift) & 0xFFU;
        uint32_t c10 = (p10 >> shift) & 0xFFU;
        uint32_t c01 = (p01 >> shift) & 0xFFU;
        uint32_t c11 = (p11 >> shift) & 0xFFU;
        uint32_t top = (c00 * inv_x + c10 * fx8) >> 8U;
        uint32_t bot = (c01 * inv_x + c11 * fx8) >> 8U;
        uint32_t val = (top * inv_y + bot * fy8) >> 8U;
        out |= ((val & 0xFFU) << shift);
    }
    return out;
}

bool kira_surface_blit_scaled_32(const kira_surface_geom_t *src_geom,
                                 const uint8_t *src_buf,
                                 const kira_surface_geom_t *dst_geom,
                                 uint8_t *dst_buf,
                                 const kira_rect_i32_t *dst_dirty,
                                 kira_scaler_filter_t filter) {
    if (!src_geom || !src_buf || !dst_geom || !dst_buf || !dst_dirty) {
        return false;
    }
    if (src_geom->bpp != 4U || dst_geom->bpp != 4U) {
        return false;
    }
    if (!kira_scaler_validate_geom(src_geom)) {
        return false;
    }

    kira_clipped_span_t clip;
    if (!kira_dirty_clip_rect(dst_geom, dst_dirty, &clip)) {
        return false;
    }
    if (clip.empty) {
        return true;
    }

    /* Fixed-point 16.16 DDA step across source dimensions */
    uint64_t step_x_fp = ((uint64_t)src_geom->width << 16U) / (uint64_t)dst_geom->width;
    uint64_t step_y_fp = ((uint64_t)src_geom->height << 16U) / (uint64_t)dst_geom->height;

    for (uint32_t dy = 0U; dy < clip.h; dy++) {
        uint32_t dst_y = clip.y + dy;
        uint64_t sy_fp = (uint64_t)dst_y * step_y_fp;
        uint32_t sy = (uint32_t)(sy_fp >> 16U);
        uint32_t fy8 = (uint32_t)((sy_fp >> 8U) & 0xFFU);

        for (uint32_t dx = 0U; dx < clip.w; dx++) {
            uint32_t dst_x = clip.x + dx;
            uint64_t sx_fp = (uint64_t)dst_x * step_x_fp;
            uint32_t sx = (uint32_t)(sx_fp >> 16U);
            uint32_t fx8 = (uint32_t)((sx_fp >> 8U) & 0xFFU);

            uint32_t px;
            if (filter == KIRA_SCALER_NATIVE_1TO1 || filter == KIRA_SCALER_INTEGER_NEAREST) {
                px = read_px32(src_geom, src_buf, sx, sy);
            } else {
                uint32_t p00 = read_px32(src_geom, src_buf, sx, sy);
                uint32_t p10 = read_px32(src_geom, src_buf, sx + 1U, sy);
                uint32_t p01 = read_px32(src_geom, src_buf, sx, sy + 1U);
                uint32_t p11 = read_px32(src_geom, src_buf, sx + 1U, sy + 1U);
                /* Sharp-bilinear: bias subpixel blend toward nearest texel center */
                uint32_t sharp_fx = (fx8 < 64U) ? 0U : (fx8 > 192U ? 256U : ((fx8 - 64U) * 2U));
                uint32_t sharp_fy = (fy8 < 64U) ? 0U : (fy8 > 192U ? 256U : ((fy8 - 64U) * 2U));
                px = bilerp_argb8888(p00, p10, p01, p11, sharp_fx, sharp_fy);
            }
            write_px32(dst_geom, dst_buf, dst_x, dst_y, px);
        }
    }

    return true;
}

bool kira_surface_scaler_selftest(void) {
    kira_scaler_input_t in = {
        .surface_scale_120 = 120U,
        .output_scale_120 = 150U,
        .gpu_tier = KIRA_GPU_LEGACY_CROCUS,
        .is_fractional_aware = false,
        .is_text_or_pixel_ui = false
    };
    kira_scaler_policy_t pol;
    if (!kira_scaler_classify_surface(&in, &pol) ||
        pol.filter != KIRA_SCALER_SHARP_BILINEAR ||
        !pol.oversample_rejected) {
        return false;
    }

    kira_gpu_budget_t gov;
    kira_gpu_budget_init(&gov, KIRA_GPU_MODERN_IRIS_VK, false);
    if (kira_gpu_budget_record_frame(&gov, 5200U, 18000U) != KIRA_BLUR_CACHED_QUARTER_RES) {
        return false;
    }
    kira_gpu_budget_set_fast_mode(&gov, true);
    if (gov.active_blur != KIRA_BLUR_FLAT_TRANSLUCENT) {
        return false;
    }

    uint32_t src[4] = { 0xFF102030U, 0xFF203040U, 0xFF304050U, 0xFF405060U };
    uint32_t dst[16] = { 0 };
    kira_surface_geom_t sg = { 2U, 2U, 4U, 8U, sizeof(src), false };
    kira_surface_geom_t dg = { 4U, 4U, 4U, 16U, sizeof(dst), false };
    kira_rect_i32_t dirty = { -2, -2, 8, 8 };

    if (!kira_surface_blit_scaled_32(&sg, (const uint8_t *)src,
                                     &dg, (uint8_t *)dst,
                                     &dirty, KIRA_SCALER_INTEGER_NEAREST)) {
        return false;
    }
    return dst[0] == src[0] && dst[15] == src[3];
}
