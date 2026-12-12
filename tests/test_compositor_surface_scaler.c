#include "kira_surface_scaler.h"

#include <stdio.h>
#include <string.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { \
        printf("[PASS] %s\n", (msg)); \
        g_pass++; \
    } else { \
        printf("[FAIL] %s\n", (msg)); \
        g_fail++; \
    } \
} while (0)

int main(void) {
    CHECK(kira_surface_scaler_selftest(), "built-in surface scaler selftest");

    /* 1. Policy classification */
    kira_scaler_policy_t pol;
    kira_scaler_input_t in_native = { 120U, 120U, KIRA_GPU_LEGACY_CROCUS, false, false };
    CHECK(kira_scaler_classify_surface(&in_native, &pol) &&
          pol.filter == KIRA_SCALER_NATIVE_1TO1 &&
          pol.ratio_num == 1U && pol.ratio_den == 1U,
          "120->120 selects native 1:1");

    kira_scaler_input_t in_int = { 120U, 240U, KIRA_GPU_LEGACY_CROCUS, false, true };
    CHECK(kira_scaler_classify_surface(&in_int, &pol) &&
          pol.filter == KIRA_SCALER_INTEGER_NEAREST &&
          !pol.oversample_rejected,
          "120->240 selects integer nearest without oversampling");

    kira_scaler_input_t in_crocus_text = { 120U, 150U, KIRA_GPU_LEGACY_CROCUS, false, true };
    CHECK(kira_scaler_classify_surface(&in_crocus_text, &pol) &&
          pol.filter == KIRA_SCALER_INTEGER_NEAREST &&
          pol.oversample_rejected,
          "legacy crocus 1.25x text UI rejects oversample");

    kira_scaler_input_t in_modern_aware = { 120U, 180U, KIRA_GPU_MODERN_IRIS_VK, true, false };
    CHECK(kira_scaler_classify_surface(&in_modern_aware, &pol) &&
          pol.filter == KIRA_SCALER_LANCZOS2_DIRTY &&
          pol.dirty_rect_only,
          "modern GPU fractional-aware surface uses dirty-rect Lanczos-2");

    /* 2. Overflow-proof geometry & dirty-rect clipping */
    kira_surface_geom_t bad_stride = { 100U, 100U, 4U, 396U, 40000U, false };
    CHECK(!kira_scaler_validate_geom(&bad_stride), "rejects stride < width * bpp");

    kira_surface_geom_t bad_wrap = { UINT32_MAX, UINT32_MAX, 4U, SIZE_MAX, SIZE_MAX, false };
    CHECK(!kira_scaler_validate_geom(&bad_wrap), "rejects size_t integer overflow");

    kira_surface_geom_t bu_geom = { 10U, 8U, 4U, 40U, 320U, true };
    kira_rect_i32_t dirty = { -4, 2, 6, 4 };
    kira_clipped_span_t span;
    CHECK(kira_dirty_clip_rect(&bu_geom, &dirty, &span) &&
          !span.empty && span.x == 0U && span.y == 2U &&
          span.w == 2U && span.h == 4U &&
          span.first_row_offset == (size_t)(8U - 1U - 2U) * 40U,
          "bottom-up dirty rect clips and computes safe offset");

    kira_rect_i32_t disjoint = { 20, 20, 4, 4 };
    CHECK(kira_dirty_clip_rect(&bu_geom, &disjoint, &span) && span.empty,
          "disjoint dirty rect yields empty span");

    /* 3. GPU budget governor & asymmetric hysteresis */
    kira_gpu_budget_t gov;
    kira_gpu_budget_init(&gov, KIRA_GPU_MODERN_IRIS_VK, false);
    CHECK(gov.active_blur == KIRA_BLUR_FULL_DUAL_KAWASE,
          "modern GPU starts at full dual-Kawase blur");

    CHECK(kira_gpu_budget_record_frame(&gov, 4500U, 12000U) == KIRA_BLUR_CACHED_QUARTER_RES,
          "immediate downgrade when GPU pass > 4000 us");

    for (int i = 0; i < 7; i++) {
        (void)kira_gpu_budget_record_frame(&gov, 1800U, 8000U);
    }
    CHECK(gov.active_blur == KIRA_BLUR_CACHED_QUARTER_RES,
          "holds degraded blur before 8-frame recovery streak");

    kira_blur_mode_t recovered = kira_gpu_budget_record_frame(&gov, 1800U, 8000U);
    CHECK(recovered == KIRA_BLUR_FULL_DUAL_KAWASE,
          "recovers blur tier after 8 consecutive under-budget frames");

    kira_gpu_budget_init(&gov, KIRA_GPU_LEGACY_CROCUS, false);
    CHECK(gov.active_blur == KIRA_BLUR_CACHED_QUARTER_RES,
          "crocus legacy GPU caps blur at cached quarter-res");

    /* 4. Sharp-bilinear 32-bit blit */
    uint32_t src[4] = { 0xFF000000U, 0xFFFFFFFFU, 0xFF000000U, 0xFFFFFFFFU };
    uint32_t dst[9] = { 0 };
    kira_surface_geom_t sg = { 2U, 2U, 4U, 8U, sizeof(src), false };
    kira_surface_geom_t dg = { 3U, 3U, 4U, 12U, sizeof(dst), false };
    kira_rect_i32_t full = { 0, 0, 3, 3 };
    CHECK(kira_surface_blit_scaled_32(&sg, (const uint8_t *)src,
                                      &dg, (uint8_t *)dst,
                                      &full, KIRA_SCALER_SHARP_BILINEAR) &&
          dst[0] == 0xFF000000U && dst[8] == 0xFFFFFFFFU,
          "sharp-bilinear 2x2->3x3 blit produces valid pixels");

    printf("SUMMARY: %d PASS, %d FAIL\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
