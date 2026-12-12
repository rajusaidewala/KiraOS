#ifndef KIRA_SURFACE_SCALER_H
#define KIRA_SURFACE_SCALER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * KiraOS Adaptive HiDPI & Legacy GPU Surface Scaler
 *
 * Pure ISO C11, self-contained, zero heap allocation, zero libm dependency.
 * Provides:
 *   1. Per-surface rational 1/120th DPI scaling policy (native, integer nearest,
 *      sharp bilinear for unaware legacy apps, and dirty-rect Lanczos-2).
 *   2. Overflow-proof size_t dirty-region span clipping & stride validation.
 *   3. Rolling GPU frame-budget governor (<= 4 ms GPU pass) for Intel Haswell
 *      (crocus), modern Iris/Vulkan, and Fast Graphics mode.
 *   4. Fixed-point 16.16 DDA horizontal span rasterizer for 32-bit ARGB/XRGB
 *      surfaces.
 */

#ifdef __cplusplus
extern "C" {
#endif

#define KIRA_SCALER_DENOM_120       120U
#define KIRA_SCALER_GPU_BUDGET_US   4000U
#define KIRA_SCALER_FRAME_BUDGET_US 16667U
#define KIRA_SCALER_RECOVERY_FRAMES 8U

typedef enum {
    KIRA_GPU_SOFTWARE = 0,
    KIRA_GPU_LEGACY_CROCUS = 1,
    KIRA_GPU_MODERN_IRIS_VK = 2
} kira_gpu_tier_t;

typedef enum {
    KIRA_SCALER_NATIVE_1TO1 = 0,
    KIRA_SCALER_INTEGER_NEAREST = 1,
    KIRA_SCALER_SHARP_BILINEAR = 2,
    KIRA_SCALER_LANCZOS2_DIRTY = 3
} kira_scaler_filter_t;

typedef enum {
    KIRA_BLUR_FLAT_TRANSLUCENT = 0,
    KIRA_BLUR_CACHED_QUARTER_RES = 1,
    KIRA_BLUR_FULL_DUAL_KAWASE = 2
} kira_blur_mode_t;

typedef struct {
    uint32_t surface_scale_120;
    uint32_t output_scale_120;
    kira_gpu_tier_t gpu_tier;
    bool is_fractional_aware;
    bool is_text_or_pixel_ui;
} kira_scaler_input_t;

typedef struct {
    kira_scaler_filter_t filter;
    uint32_t ratio_num;
    uint32_t ratio_den;
    bool oversample_rejected;
    bool dirty_rect_only;
} kira_scaler_policy_t;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t bpp;
    size_t abs_stride;
    size_t buffer_bytes;
    bool bottom_up;
} kira_surface_geom_t;

typedef struct {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} kira_rect_i32_t;

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
    size_t first_row_offset;
    bool empty;
} kira_clipped_span_t;

typedef struct {
    kira_gpu_tier_t gpu_tier;
    kira_blur_mode_t active_blur;
    uint32_t rolling_gpu_us;
    uint32_t rolling_frame_us;
    uint32_t under_budget_streak;
    bool fast_graphics_mode;
} kira_gpu_budget_t;

/* Classify the optimal scaling filter for a surface without oversampling */
bool kira_scaler_classify_surface(const kira_scaler_input_t *in,
                                  kira_scaler_policy_t *out);

/* Validate surface geometry and buffer size using overflow-safe size_t math */
bool kira_scaler_validate_geom(const kira_surface_geom_t *geom);

/* Clip a signed dirty rectangle to surface bounds and compute safe byte offset */
bool kira_dirty_clip_rect(const kira_surface_geom_t *geom,
                          const kira_rect_i32_t *dirty,
                          kira_clipped_span_t *out);

/* Initialize the GPU blur/frame-time governor */
void kira_gpu_budget_init(kira_gpu_budget_t *gov,
                          kira_gpu_tier_t gpu_tier,
                          bool fast_graphics_mode);

/* Update Fast Graphics mode dynamically */
void kira_gpu_budget_set_fast_mode(kira_gpu_budget_t *gov, bool fast_graphics_mode);

/* Record a frame's GPU pass & total frame time; returns updated blur mode */
kira_blur_mode_t kira_gpu_budget_record_frame(kira_gpu_budget_t *gov,
                                              uint32_t gpu_pass_us,
                                              uint32_t frame_total_us);

/* Fixed-point 16.16 DDA 32-bit ARGB/XRGB blit over a validated clipped region */
bool kira_surface_blit_scaled_32(const kira_surface_geom_t *src_geom,
                                 const uint8_t *src_buf,
                                 const kira_surface_geom_t *dst_geom,
                                 uint8_t *dst_buf,
                                 const kira_rect_i32_t *dst_dirty,
                                 kira_scaler_filter_t filter);

/* Built-in selftest */
bool kira_surface_scaler_selftest(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRA_SURFACE_SCALER_H */
