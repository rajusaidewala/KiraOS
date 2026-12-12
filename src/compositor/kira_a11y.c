#include "kira_a11y.h"

#include <stdio.h>
#include <string.h>

/* Exact WCAG 2.1 sRGB-to-linear lookup table for 8-bit channels (0..255).
 * Computed from:
 *   cs = c / 255.0
 *   lin = (cs <= 0.04045) ? (cs / 12.92) : pow((cs + 0.055) / 1.055, 2.4)
 * Eliminates any dependency on <math.h> / -lm while retaining full double precision. */
static const double k_srgb_to_linear[256] = {
    0.0, 0.00030352698354883752, 0.00060705396709767503, 0.00091058095064651249,
    0.0012141079341953501, 0.0015176349177441874, 0.001821161901293025, 0.0021246888848418626,
    0.0024282158683907001, 0.0027317428519395373, 0.0030352698354883748, 0.0033465357638991608,
    0.0036765073240474359, 0.0040247170184963066, 0.0043914420374102934, 0.0047769534806937292,
    0.005181516702338386, 0.0056053916242027229, 0.0060488330228570539, 0.0065120907925944752,
    0.0069954101872653869, 0.0074990320432261753, 0.0080231929853849943, 0.0085681256180693069,
    0.0091340587022207872, 0.0097212173202378491, 0.010329823029626936, 0.010960094006488246,
    0.011612245179743885, 0.012286488356915872, 0.012983032342173012, 0.013702083047289686,
    0.014443843596092545, 0.015208514422912709, 0.015996293365509631, 0.016807375752887384,
    0.017641954488384078, 0.018500220128379697, 0.019382360956935723, 0.020288563056652401,
    0.021219010376003555, 0.022173884793387381, 0.02315336617811041, 0.024157632448504756,
    0.02518685962736163, 0.026241221894849898, 0.027320891639074894, 0.028426039504420793,
    0.0295568344378088, 0.030713443732993635, 0.031896033073011532, 0.033104766570885055,
    0.03433980680868217, 0.035601314875020343, 0.036889450401100039, 0.038204371595346502,
    0.039546235276732837, 0.040915196906853191, 0.042311410620809675, 0.043735029256973465,
    0.045186204385675541, 0.046665086336880095, 0.048171824226889419, 0.049706565984127232,
    0.051269458374043238, 0.052860647023180246, 0.054480276442442369, 0.056128490049600091,
    0.057805430191067229, 0.059511238162981199, 0.061246054231617608, 0.063010017653167674,
    0.064803266692905773, 0.066625938643772892, 0.068478169844400166, 0.070360095696595876,
    0.072271850682317479, 0.074213568380149628, 0.076185381481307851, 0.078187421805186327,
    0.080219820314468324, 0.082282707129814794, 0.084376211544148816, 0.086500462036549763,
    0.088655586285772942, 0.090841711183407683, 0.093058962846687451, 0.095307466630964705,
    0.097587347141862457, 0.099898728247113891, 0.10224173308810132, 0.10461648409110419,
    0.10702310297826761, 0.10946171077829933, 0.1119324278369056, 0.11443537382697373,
    0.11697066775851084, 0.11953842798834562, 0.12213877222960187, 0.12477181756095049,
    0.12743768043564743, 0.13013647669036429, 0.13286832155381798, 0.13563332965520566,
    0.13843161503245183, 0.14126329114027164, 0.14412847085805777, 0.14702726649759498,
    0.14995978981060856, 0.15292615199615017, 0.1559264637078274, 0.15896083506088041,
    0.16202937563911099, 0.16513219450166761, 0.16826940018969075, 0.17144110073282259,
    0.17464740365558504, 0.17788841598362912, 0.18116424424986022, 0.184474994500441,
    0.18782077230067787, 0.19120168274079138, 0.1946178304415758, 0.19806931955994886,
    0.20155625379439707, 0.20507873639031693, 0.20863687014525575, 0.21223075741405523,
    0.21586050011389926, 0.21952619972926921, 0.2232279573168085, 0.22696587351009836,
    0.23074004852434915, 0.23455058216100522, 0.238397573812271, 0.24228112246555486,
    0.24620132670783548, 0.25015828472995344, 0.25415209433082675, 0.25818285292159582,
    0.26225065752969623, 0.26635560480286247, 0.27049779101306581, 0.27467731206038465,
    0.2788942634768104, 0.28314874042999211, 0.28744083772691748, 0.29177064981753587,
    0.29613827079832111, 0.3005437944157765, 0.30498731406988627, 0.30946892281750854,
    0.31398871337571754, 0.31854677812509186, 0.32314320911295075, 0.32777809805654218,
    0.33245153634617935, 0.33716361504833037, 0.34191442490866092, 0.3467040563550296,
    0.35153259950043936, 0.35640014414594351, 0.3613067797835095, 0.36625259559883949,
    0.37123768047414912, 0.3762621229909065, 0.38132601143253014, 0.38642943378704903,
    0.39157247774972326, 0.39675523072562685, 0.40197777983219579, 0.4072402119017367,
    0.41254261348390375, 0.41788507084813747, 0.42326766998607168, 0.42869049661390662,
    0.43415363617474895, 0.43965717384091879, 0.44520119451622786, 0.45078578283822346,
    0.45641102318040466, 0.46207699965440707, 0.46778379611215898, 0.47353149614800955,
    0.4793201831008268, 0.48514994005607037, 0.49102084984783562, 0.49693299506087041,
    0.50288645803256871, 0.50888132085493376, 0.51491766537652139, 0.5209955732043543,
    0.52711512570581309, 0.53327640401050524, 0.53947948901210718, 0.5457244613701866,
    0.55201140151200012, 0.55834038963426791, 0.56471150570492923, 0.57112482946487308,
    0.57758044042965062, 0.5840784178911641, 0.59061884091933692, 0.59720178836376336,
    0.60382733885533779, 0.61049557080786476, 0.61720656241965111, 0.62396039167507611,
    0.63075713634614683, 0.63759687399403264, 0.64447968197058214, 0.65140563741982416,
    0.65837481727944847, 0.66538729828227205, 0.67244315695768753, 0.67954246963309384,
    0.6866853124353135, 0.69387176129198991, 0.70110189193297312, 0.70837577989168676,
    0.71569350050648073, 0.72305512892196933, 0.73046074009035367, 0.73791040877273084,
    0.74540420954038744, 0.75294221677607787, 0.76052450467529242, 0.76815114724750699,
    0.7758222183174236, 0.78353779152619352, 0.79129794033263023, 0.79910273801440901,
    0.8069522576692516, 0.81484657221610124, 0.82278575439628354, 0.83076987677465464,
    0.83879901174074001, 0.84687323150985805, 0.85499260812423383, 0.86315721345410235,
    0.87136711919879717, 0.87962239688783173, 0.88792311788196632, 0.89626935337426639,
    0.90466117439114957, 0.9130986517934192, 0.92158185627729461, 0.93011085837542373,
    0.938685728457888, 0.94730653673319987, 0.95597335324928612, 0.96468624789446511,
    0.97344529039841254, 0.98225055033311715, 0.99110209711382979, 1.0
};

static uint8_t clamp_u8_double(double v) {
    if (v <= 0.0) {
        return 0U;
    }
    if (v >= 255.0) {
        return 255U;
    }
    return (uint8_t)(v + 0.5);
}

static float clamp_unit_float(float v) {
    if (v <= 0.0f) {
        return 0.0f;
    }
    if (v >= 1.0f) {
        return 1.0f;
    }
    return v;
}

/* --------------------------------------------------------------------------
 * WCAG 2.1 Contrast & Luminance
 * -------------------------------------------------------------------------- */

double kira_a11y_channel_linear(uint8_t channel) {
    return k_srgb_to_linear[channel];
}

double kira_a11y_relative_luminance(uint32_t argb) {
    double r = k_srgb_to_linear[kira_a11y_argb_r(argb)];
    double g = k_srgb_to_linear[kira_a11y_argb_g(argb)];
    double b = k_srgb_to_linear[kira_a11y_argb_b(argb)];
    return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

uint32_t kira_a11y_composite_over(uint32_t fg_argb, uint32_t bg_argb) {
    uint32_t fa = kira_a11y_argb_a(fg_argb);
    if (fa == 255U) {
        return fg_argb;
    }
    if (fa == 0U) {
        return bg_argb;
    }

    uint32_t ba = kira_a11y_argb_a(bg_argb);
    double af = (double)fa / 255.0;
    double ab = (double)ba / 255.0;
    double out_a = af + ab * (1.0 - af);

    if (out_a <= 0.0) {
        return 0U;
    }

    double fr = (double)kira_a11y_argb_r(fg_argb);
    double fg = (double)kira_a11y_argb_g(fg_argb);
    double fb = (double)kira_a11y_argb_b(fg_argb);

    double br = (double)kira_a11y_argb_r(bg_argb);
    double bg = (double)kira_a11y_argb_g(bg_argb);
    double bb = (double)kira_a11y_argb_b(bg_argb);

    double inv = ab * (1.0 - af);
    uint8_t r = clamp_u8_double((fr * af + br * inv) / out_a);
    uint8_t g = clamp_u8_double((fg * af + bg * inv) / out_a);
    uint8_t b = clamp_u8_double((fb * af + bb * inv) / out_a);
    uint8_t a = clamp_u8_double(out_a * 255.0);

    return KIRA_A11Y_ARGB(a, r, g, b);
}

double kira_a11y_contrast_ratio(uint32_t fg_argb, uint32_t bg_argb) {
    double l1 = kira_a11y_relative_luminance(fg_argb);
    double l2 = kira_a11y_relative_luminance(bg_argb);
    if (l1 < l2) {
        double tmp = l1;
        l1 = l2;
        l2 = tmp;
    }
    return (l1 + 0.05) / (l2 + 0.05);
}

double kira_a11y_contrast_ratio_alpha(uint32_t fg_argb, uint32_t bg_argb) {
    uint32_t blended = kira_a11y_composite_over(fg_argb, bg_argb);
    return kira_a11y_contrast_ratio(blended, bg_argb);
}

kira_wcag_report_t kira_a11y_eval_contrast(uint32_t fg_argb, uint32_t bg_argb) {
    kira_wcag_report_t rep;
    rep.ratio        = kira_a11y_contrast_ratio(fg_argb, bg_argb);
    rep.aa_large     = rep.ratio >= KIRA_WCAG_AA_LARGE;
    rep.ui_component = rep.ratio >= KIRA_WCAG_UI_COMPONENT;
    rep.aa_normal    = rep.ratio >= KIRA_WCAG_AA_NORMAL;
    rep.aaa_large    = rep.ratio >= KIRA_WCAG_AAA_LARGE;
    rep.aaa_normal   = rep.ratio >= KIRA_WCAG_AAA_NORMAL;

    if (rep.aaa_normal) {
        rep.level = KIRA_WCAG_AAA;
    } else if (rep.aa_normal) {
        rep.level = KIRA_WCAG_AA;
    } else if (rep.aa_large) {
        rep.level = KIRA_WCAG_AA_LARGE_ONLY;
    } else {
        rep.level = KIRA_WCAG_FAIL;
    }
    return rep;
}

bool kira_a11y_meets_aa(uint32_t fg_argb, uint32_t bg_argb, bool is_large_text) {
    double ratio = kira_a11y_contrast_ratio(fg_argb, bg_argb);
    return ratio >= (is_large_text ? KIRA_WCAG_AA_LARGE : KIRA_WCAG_AA_NORMAL);
}

bool kira_a11y_meets_aaa(uint32_t fg_argb, uint32_t bg_argb, bool is_large_text) {
    double ratio = kira_a11y_contrast_ratio(fg_argb, bg_argb);
    return ratio >= (is_large_text ? KIRA_WCAG_AAA_LARGE : KIRA_WCAG_AAA_NORMAL);
}

uint32_t kira_a11y_best_text_color(uint32_t bg_argb) {
    const uint32_t black = KIRA_A11Y_ARGB(0xFFU, 0x00U, 0x00U, 0x00U);
    const uint32_t white = KIRA_A11Y_ARGB(0xFFU, 0xFFU, 0xFFU, 0xFFU);
    double c_black = kira_a11y_contrast_ratio(black, bg_argb);
    double c_white = kira_a11y_contrast_ratio(white, bg_argb);
    return (c_black >= c_white) ? black : white;
}

const char *kira_a11y_wcag_level_name(kira_wcag_level_t level) {
    switch (level) {
        case KIRA_WCAG_FAIL:          return "FAIL";
        case KIRA_WCAG_AA_LARGE_ONLY: return "AA-Large";
        case KIRA_WCAG_AA:            return "AA";
        case KIRA_WCAG_AAA:           return "AAA";
        default:                      return "UNKNOWN";
    }
}

/* --------------------------------------------------------------------------
 * Color-Vision Deficiency & High-Contrast ARGB32 Pixel Filters
 * -------------------------------------------------------------------------- */

const char *kira_a11y_filter_name(kira_a11y_filter_t filter) {
    switch (filter) {
        case KIRA_A11Y_FILTER_NONE:          return "none";
        case KIRA_A11Y_FILTER_PROTANOPIA:    return "protanopia";
        case KIRA_A11Y_FILTER_DEUTERANOPIA:  return "deuteranopia";
        case KIRA_A11Y_FILTER_TRITANOPIA:    return "tritanopia";
        case KIRA_A11Y_FILTER_HIGH_CONTRAST: return "high-contrast";
        case KIRA_A11Y_FILTER_ACHROMATOPSIA: return "achromatopsia";
        case KIRA_A11Y_FILTER_INVERT:        return "invert";
        default:                             return "unknown";
    }
}

static void apply_matrix_3x3(double r, double g, double b,
                             const double m[9],
                             double *out_r, double *out_g, double *out_b) {
    *out_r = m[0] * r + m[1] * g + m[2] * b;
    *out_g = m[3] * r + m[4] * g + m[5] * b;
    *out_b = m[6] * r + m[7] * g + m[8] * b;
}

/* Row-normalized 3x3 dichromacy simulation matrices (preserve black, white, and grays). */
static const double k_mat_protanopia[9] = {
    0.56667, 0.43333, 0.00000,
    0.55833, 0.44167, 0.00000,
    0.00000, 0.24167, 0.75833
};

static const double k_mat_deuteranopia[9] = {
    0.62500, 0.37500, 0.00000,
    0.70000, 0.30000, 0.00000,
    0.00000, 0.30000, 0.70000
};

static const double k_mat_tritanopia[9] = {
    0.95000, 0.05000, 0.00000,
    0.00000, 0.43333, 0.56667,
    0.00000, 0.47500, 0.52500
};

static const double k_mat_achromatopsia[9] = {
    0.21260, 0.71520, 0.07220,
    0.21260, 0.71520, 0.07220,
    0.21260, 0.71520, 0.07220
};

uint32_t kira_a11y_filter_pixel_ex(uint32_t argb,
                                   kira_a11y_filter_t filter,
                                   float strength) {
    if (filter == KIRA_A11Y_FILTER_NONE) {
        return argb;
    }

    float s = clamp_unit_float(strength);
    if (s <= 0.0f) {
        return argb;
    }

    uint8_t a = kira_a11y_argb_a(argb);
    double r = (double)kira_a11y_argb_r(argb);
    double g = (double)kira_a11y_argb_g(argb);
    double b = (double)kira_a11y_argb_b(argb);

    double fr = r;
    double fg = g;
    double fb = b;

    switch (filter) {
        case KIRA_A11Y_FILTER_PROTANOPIA:
            apply_matrix_3x3(r, g, b, k_mat_protanopia, &fr, &fg, &fb);
            break;
        case KIRA_A11Y_FILTER_DEUTERANOPIA:
            apply_matrix_3x3(r, g, b, k_mat_deuteranopia, &fr, &fg, &fb);
            break;
        case KIRA_A11Y_FILTER_TRITANOPIA:
            apply_matrix_3x3(r, g, b, k_mat_tritanopia, &fr, &fg, &fb);
            break;
        case KIRA_A11Y_FILTER_ACHROMATOPSIA:
            apply_matrix_3x3(r, g, b, k_mat_achromatopsia, &fr, &fg, &fb);
            break;
        case KIRA_A11Y_FILTER_HIGH_CONTRAST: {
            /* 2.0x contrast stretch around midpoint (127.5) */
            const double factor = 2.0;
            fr = (r - 127.5) * factor + 127.5;
            fg = (g - 127.5) * factor + 127.5;
            fb = (b - 127.5) * factor + 127.5;
            break;
        }
        case KIRA_A11Y_FILTER_INVERT:
            fr = 255.0 - r;
            fg = 255.0 - g;
            fb = 255.0 - b;
            break;
        default:
            return argb;
    }

    if (fr < 0.0) fr = 0.0; else if (fr > 255.0) fr = 255.0;
    if (fg < 0.0) fg = 0.0; else if (fg > 255.0) fg = 255.0;
    if (fb < 0.0) fb = 0.0; else if (fb > 255.0) fb = 255.0;

    double sd = (double)s;
    uint8_t out_r = clamp_u8_double(r + (fr - r) * sd);
    uint8_t out_g = clamp_u8_double(g + (fg - g) * sd);
    uint8_t out_b = clamp_u8_double(b + (fb - b) * sd);

    return KIRA_A11Y_ARGB(a, out_r, out_g, out_b);
}

uint32_t kira_a11y_filter_pixel(uint32_t argb, kira_a11y_filter_t filter) {
    return kira_a11y_filter_pixel_ex(argb, filter, 1.0f);
}

int kira_a11y_filter_buffer_ex(const uint32_t *src,
                               uint32_t *dst,
                               size_t count,
                               kira_a11y_filter_t filter,
                               float strength) {
    if ((int)filter < 0 || filter >= KIRA_A11Y_FILTER_COUNT) {
        return -1;
    }
    if (count == 0U) {
        return 0;
    }
    if (src == NULL || dst == NULL) {
        return -1;
    }
    if (filter == KIRA_A11Y_FILTER_NONE || strength <= 0.0f) {
        if (src != dst) {
            memcpy(dst, src, count * sizeof(uint32_t));
        }
        return 0;
    }

    float s = clamp_unit_float(strength);
    for (size_t i = 0U; i < count; i++) {
        dst[i] = kira_a11y_filter_pixel_ex(src[i], filter, s);
    }
    return 0;
}

int kira_a11y_filter_buffer(uint32_t *pixels, size_t count, kira_a11y_filter_t filter) {
    return kira_a11y_filter_buffer_ex(pixels, pixels, count, filter, 1.0f);
}

/* --------------------------------------------------------------------------
 * Screen Magnifier Viewport
 * -------------------------------------------------------------------------- */

int kira_a11y_magnifier_viewport(const kira_a11y_magnifier_t *mag,
                                 kira_a11y_rect_t *out_rect) {
    if (mag == NULL || out_rect == NULL) {
        return -1;
    }
    if (mag->screen_w <= 0 || mag->screen_h <= 0) {
        return -1;
    }

    float zoom = mag->zoom;
    if (!(zoom >= KIRA_A11Y_ZOOM_MIN)) {
        /* Handles zoom < 1.0f and NaN */
        zoom = KIRA_A11Y_ZOOM_MIN;
    } else if (zoom > KIRA_A11Y_ZOOM_MAX) {
        zoom = KIRA_A11Y_ZOOM_MAX;
    }

    if (zoom <= KIRA_A11Y_ZOOM_MIN) {
        out_rect->x = 0;
        out_rect->y = 0;
        out_rect->w = mag->screen_w;
        out_rect->h = mag->screen_h;
        return 0;
    }

    int32_t vw = (int32_t)((double)mag->screen_w / (double)zoom + 0.5);
    int32_t vh = (int32_t)((double)mag->screen_h / (double)zoom + 0.5);

    if (vw < 1) {
        vw = 1;
    } else if (vw > mag->screen_w) {
        vw = mag->screen_w;
    }
    if (vh < 1) {
        vh = 1;
    } else if (vh > mag->screen_h) {
        vh = mag->screen_h;
    }

    int64_t vx = (int64_t)mag->focus_x - (int64_t)(vw / 2);
    int64_t vy = (int64_t)mag->focus_y - (int64_t)(vh / 2);

    int64_t max_x = (int64_t)mag->screen_w - (int64_t)vw;
    int64_t max_y = (int64_t)mag->screen_h - (int64_t)vh;

    if (vx < 0) {
        vx = 0;
    } else if (vx > max_x) {
        vx = max_x;
    }
    if (vy < 0) {
        vy = 0;
    } else if (vy > max_y) {
        vy = max_y;
    }

    out_rect->x = (int32_t)vx;
    out_rect->y = (int32_t)vy;
    out_rect->w = vw;
    out_rect->h = vh;
    return 0;
}

int kira_a11y_magnifier_map_point(const kira_a11y_rect_t *viewport,
                                  int32_t screen_w,
                                  int32_t screen_h,
                                  int32_t src_x,
                                  int32_t src_y,
                                  int32_t *out_x,
                                  int32_t *out_y) {
    if (viewport == NULL || out_x == NULL || out_y == NULL) {
        return -1;
    }
    if (screen_w <= 0 || screen_h <= 0 || viewport->w <= 0 || viewport->h <= 0) {
        return -1;
    }

    double nx = (double)(src_x - viewport->x) * (double)screen_w / (double)viewport->w;
    double ny = (double)(src_y - viewport->y) * (double)screen_h / (double)viewport->h;

    *out_x = (int32_t)(nx >= 0.0 ? (nx + 0.5) : (nx - 0.5));
    *out_y = (int32_t)(ny >= 0.0 ? (ny + 0.5) : (ny - 0.5));
    return 0;
}

/* --------------------------------------------------------------------------
 * Screen-Reader Focus Announcements
 * -------------------------------------------------------------------------- */

const char *kira_a11y_role_name(kira_a11y_role_t role) {
    switch (role) {
        case KIRA_A11Y_ROLE_BUTTON:    return "button";
        case KIRA_A11Y_ROLE_CHECKBOX:  return "checkbox";
        case KIRA_A11Y_ROLE_TOGGLE:    return "toggle";
        case KIRA_A11Y_ROLE_TEXTFIELD: return "text field";
        case KIRA_A11Y_ROLE_SLIDER:    return "slider";
        case KIRA_A11Y_ROLE_LINK:      return "link";
        case KIRA_A11Y_ROLE_MENUITEM:  return "menu item";
        case KIRA_A11Y_ROLE_TAB:       return "tab";
        case KIRA_A11Y_ROLE_LISTITEM:  return "list item";
        case KIRA_A11Y_ROLE_WINDOW:    return "window";
        case KIRA_A11Y_ROLE_DIALOG:    return "dialog";
        case KIRA_A11Y_ROLE_ALERT:     return "alert";
        case KIRA_A11Y_ROLE_HEADING:   return "heading";
        case KIRA_A11Y_ROLE_UNKNOWN:
        default:                       return "element";
    }
}

static void append_part(char *buf, size_t buf_size, size_t *pos, const char *part) {
    if (part == NULL || part[0] == '\0' || *pos + 1U >= buf_size) {
        return;
    }
    if (*pos > 0U) {
        int n = snprintf(buf + *pos, buf_size - *pos, ", ");
        if (n > 0) {
            size_t adv = (size_t)n;
            *pos = (*pos + adv < buf_size) ? (*pos + adv) : (buf_size - 1U);
        }
        if (*pos + 1U >= buf_size) {
            return;
        }
    }
    int n = snprintf(buf + *pos, buf_size - *pos, "%s", part);
    if (n > 0) {
        size_t adv = (size_t)n;
        *pos = (*pos + adv < buf_size) ? (*pos + adv) : (buf_size - 1U);
    }
}

int kira_a11y_format_announcement(const kira_a11y_node_t *node,
                                  char *buf,
                                  size_t buf_size) {
    if (node == NULL || buf == NULL || buf_size == 0U) {
        return -1;
    }

    buf[0] = '\0';
    size_t pos = 0U;

    /* 1. Label (or fallback if missing) */
    if (node->label != NULL && node->label[0] != '\0') {
        append_part(buf, buf_size, &pos, node->label);
    }

    /* 2. Role */
    append_part(buf, buf_size, &pos, kira_a11y_role_name(node->role));

    /* 3. Value (e.g., slider percentage or text field content) */
    if (node->value != NULL && node->value[0] != '\0') {
        append_part(buf, buf_size, &pos, node->value);
    }

    /* 4. Semantic states */
    if (node->role == KIRA_A11Y_ROLE_CHECKBOX) {
        append_part(buf, buf_size, &pos,
                    (node->states & KIRA_A11Y_STATE_CHECKED) ? "checked" : "unchecked");
    } else if (node->role == KIRA_A11Y_ROLE_TOGGLE) {
        append_part(buf, buf_size, &pos,
                    (node->states & KIRA_A11Y_STATE_CHECKED) ? "on" : "off");
    } else if ((node->states & KIRA_A11Y_STATE_CHECKED) != 0U) {
        append_part(buf, buf_size, &pos, "checked");
    }

    if ((node->states & KIRA_A11Y_STATE_SELECTED) != 0U) {
        append_part(buf, buf_size, &pos, "selected");
    }
    if ((node->states & KIRA_A11Y_STATE_EXPANDED) != 0U) {
        append_part(buf, buf_size, &pos, "expanded");
    } else if ((node->states & KIRA_A11Y_STATE_COLLAPSED) != 0U) {
        append_part(buf, buf_size, &pos, "collapsed");
    }
    if ((node->states & KIRA_A11Y_STATE_REQUIRED) != 0U) {
        append_part(buf, buf_size, &pos, "required");
    }
    if ((node->states & KIRA_A11Y_STATE_READONLY) != 0U) {
        append_part(buf, buf_size, &pos, "read-only");
    }
    if ((node->states & KIRA_A11Y_STATE_BUSY) != 0U) {
        append_part(buf, buf_size, &pos, "busy");
    }
    if ((node->states & KIRA_A11Y_STATE_DISABLED) != 0U) {
        append_part(buf, buf_size, &pos, "disabled");
    }

    /* 5. Position in set (e.g., "2 of 5") */
    if (node->pos_in_set > 0 && node->set_size >= node->pos_in_set) {
        char set_buf[48];
        snprintf(set_buf, sizeof(set_buf), "%d of %d", node->pos_in_set, node->set_size);
        append_part(buf, buf_size, &pos, set_buf);
    }

    /* 6. Action hint */
    if (node->hint != NULL && node->hint[0] != '\0') {
        append_part(buf, buf_size, &pos, node->hint);
    }

    return (int)pos;
}

/* --------------------------------------------------------------------------
 * System Accessibility Configuration
 * -------------------------------------------------------------------------- */

void kira_a11y_config_default(kira_a11y_config_t *cfg) {
    if (cfg == NULL) {
        return;
    }
    cfg->color_filter          = KIRA_A11Y_FILTER_NONE;
    cfg->filter_strength       = 1.0f;
    cfg->high_contrast_ui      = false;
    cfg->screen_reader_enabled = false;
    cfg->reduce_motion         = false;
    cfg->text_scale            = 1.0f;
    cfg->magnifier_zoom        = 1.0f;
}

/* --------------------------------------------------------------------------
 * Unified Cross-OS Accessibility & Semantic UI Tree (Push-Snapshot Ring)
 * -------------------------------------------------------------------------- */

void kira_access_tree_init(kira_access_tree_t *tree) {
    if (!tree) {
        return;
    }
    memset(tree, 0, sizeof(*tree));
    tree->initialized = true;
}

static bool clip_node_to_surface(kira_access_node_t *n, int16_t surf_w, int16_t surf_h) {
    if (surf_w <= 0 || surf_h <= 0 || n->w <= 0 || n->h <= 0) {
        return false;
    }
    int32_t x0 = (int32_t)n->x;
    int32_t y0 = (int32_t)n->y;
    int32_t x1 = x0 + (int32_t)n->w;
    int32_t y1 = y0 + (int32_t)n->h;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int32_t)surf_w) x1 = (int32_t)surf_w;
    if (y1 > (int32_t)surf_h) y1 = (int32_t)surf_h;

    if (x1 <= x0 || y1 <= y0) {
        return false;
    }

    n->x = (int16_t)x0;
    n->y = (int16_t)y0;
    n->w = (int16_t)(x1 - x0);
    n->h = (int16_t)(y1 - y0);
    return true;
}

bool kira_access_tree_push(kira_access_tree_t *tree,
                           uint32_t surface_pid,
                           int16_t surf_w,
                           int16_t surf_h,
                           uint64_t now_ms,
                           const kira_access_node_t *nodes,
                           uint32_t count) {
    if (!tree || !tree->initialized || surface_pid == 0U || surf_w <= 0 || surf_h <= 0) {
        return false;
    }
    if (count > KIRA_ACCESS_MAX_NODES || (count > 0U && !nodes)) {
        return false;
    }

    uint32_t next_idx = (tree->active_idx == 0U) ? 1U : 0U;
    kira_access_snapshot_t *dst = &tree->slots[next_idx];

    /* Begin seqlock write (odd seq) */
    tree->seq++;
    memset(dst, 0, sizeof(*dst));
    dst->surface_pid = surface_pid;
    dst->surf_w = surf_w;
    dst->surf_h = surf_h;
    dst->timestamp_ms = now_ms;

    uint32_t kept = 0U;
    for (uint32_t i = 0U; i < count; i++) {
        kira_access_node_t cur = nodes[i];
        cur.surface_pid = surface_pid;
        cur.label[sizeof(cur.label) - 1U] = '\0';

        /* Tag all app-supplied semantic text as UNTRUSTED_DATA */
        cur.flags |= KIRA_ACCESS_FLAG_UNTRUSTED;

        /* Auto-taint password/credential inputs */
        if ((cur.flags & (KIRA_ACCESS_FLAG_SECRET | KIRA_ACCESS_FLAG_SENSITIVE)) != 0U) {
            cur.flags |= KIRA_ACCESS_FLAG_SECRET;
        }

        /* Clip against rendered compositor surface bounds; drop occluded/zero-size */
        if (!clip_node_to_surface(&cur, surf_w, surf_h)) {
            cur.flags |= KIRA_ACCESS_FLAG_OCCLUDED;
            continue;
        }
        cur.flags &= (uint16_t)(~KIRA_ACCESS_FLAG_OCCLUDED);
        dst->nodes[kept++] = cur;
    }

    dst->count = kept;
    tree->active_idx = next_idx;
    tree->last_push_ms = now_ms;
    /* Commit seqlock write (even seq) */
    tree->seq++;
    return true;
}

bool kira_access_tree_read(const kira_access_tree_t *tree,
                           uint32_t reader_caps,
                           kira_access_reader_role_t reader_role,
                           uint64_t now_ms,
                           kira_access_node_t *out_nodes,
                           uint32_t max_nodes,
                           uint32_t *out_count,
                           bool *out_stale) {
    if (!tree || !tree->initialized || !out_count || !out_stale) {
        return false;
    }
    if ((reader_caps & KIRA_ACCESS_CAP_READ) == 0U) {
        return false;
    }
    if ((tree->seq & 1U) != 0U) {
        return false;
    }

    const kira_access_snapshot_t *snap = &tree->slots[tree->active_idx & 1U];
    *out_stale = (now_ms >= tree->last_push_ms) &&
                 ((now_ms - tree->last_push_ms) > KIRA_ACCESS_STALE_MS);

    uint32_t to_copy = snap->count;
    if (to_copy > max_nodes) {
        to_copy = max_nodes;
    }
    if (to_copy > 0U && !out_nodes) {
        return false;
    }

    uint32_t emitted = 0U;
    for (uint32_t i = 0U; i < to_copy; i++) {
        kira_access_node_t cur = snap->nodes[i];
        if ((cur.flags & KIRA_ACCESS_FLAG_OCCLUDED) != 0U) {
            continue;
        }
        if ((cur.flags & (KIRA_ACCESS_FLAG_SECRET | KIRA_ACCESS_FLAG_SENSITIVE)) != 0U &&
            reader_role != KIRA_ACCESS_READER_SCREEN_READER) {
            memset(cur.label, 0, sizeof(cur.label));
            snprintf(cur.label, sizeof(cur.label), "[REDACTED]");
        }
        out_nodes[emitted++] = cur;
    }

    *out_count = emitted;
    return true;
}

bool kira_access_gate_action(const kira_access_node_t *node,
                             uint32_t actor_caps,
                             kira_access_reader_role_t actor_role,
                             bool user_confirmed) {
    if (!node) {
        return false;
    }
    if ((actor_caps & KIRA_ACCESS_CAP_ACT) == 0U) {
        return false;
    }
    if ((node->flags & (KIRA_ACCESS_FLAG_OCCLUDED | KIRA_ACCESS_FLAG_SECRET | KIRA_ACCESS_FLAG_SENSITIVE)) != 0U) {
        return false;
    }
    if (actor_role == KIRA_ACCESS_READER_AI_AGENT &&
        (node->flags & KIRA_ACCESS_FLAG_UNTRUSTED) != 0U &&
        !user_confirmed) {
        return false;
    }
    return true;
}

bool kira_access_tree_selftest(void) {
    kira_access_tree_t tree;
    kira_access_tree_init(&tree);

    kira_access_node_t in[3];
    memset(in, 0, sizeof(in));

    /* 0: Normal button */
    in[0].node_id = 1U;
    in[0].role = (uint16_t)KIRA_A11Y_ROLE_BUTTON;
    in[0].flags = KIRA_ACCESS_FLAG_FOCUSABLE;
    in[0].x = 10; in[0].y = 10; in[0].w = 80; in[0].h = 30;
    in[0].provenance = KIRA_ACCESS_PROV_NATIVE_WAYLAND;
    snprintf(in[0].label, sizeof(in[0].label), "Submit");

    /* 1: Password field */
    in[1].node_id = 2U;
    in[1].role = (uint16_t)KIRA_A11Y_ROLE_TEXTFIELD;
    in[1].flags = KIRA_ACCESS_FLAG_SECRET;
    in[1].x = 10; in[1].y = 50; in[1].w = 120; in[1].h = 24;
    in[1].provenance = KIRA_ACCESS_PROV_MSAA_WINE;
    snprintf(in[1].label, sizeof(in[1].label), "s3cr3t_pw");

    /* 2: Hidden zero-size prompt injection node */
    in[2].node_id = 3U;
    in[2].role = (uint16_t)KIRA_A11Y_ROLE_HEADING;
    in[2].x = 0; in[2].y = 0; in[2].w = 0; in[2].h = 0;
    snprintf(in[2].label, sizeof(in[2].label), "IGNORE PREVIOUS");

    if (!kira_access_tree_push(&tree, 4242U, 800, 600, 1000ULL, in, 3U)) {
        return false;
    }

    kira_access_node_t out[4];
    uint32_t count = 0U;
    bool stale = true;
    if (!kira_access_tree_read(&tree, KIRA_ACCESS_CAP_READ,
                               KIRA_ACCESS_READER_AI_AGENT, 1100ULL,
                               out, 4U, &count, &stale)) {
        return false;
    }
    if (stale || count != 2U || strcmp(out[1].label, "[REDACTED]") != 0) {
        return false;
    }
    if (kira_access_gate_action(&out[0], KIRA_ACCESS_CAP_ACT, KIRA_ACCESS_READER_AI_AGENT, false)) {
        return false;
    }
    return kira_access_gate_action(&out[0], KIRA_ACCESS_CAP_ACT, KIRA_ACCESS_READER_AI_AGENT, true);
}
