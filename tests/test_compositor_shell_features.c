#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "kira_aluminium_shell.h"
#include "../src/compositor/kira_aluminium_shell.c"
#include "kira_media.h"
#include "../src/compositor/kira_media.c"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg)                                                       \
    do {                                                                       \
        if (cond) {                                                            \
            g_pass++;                                                          \
            printf("[PASS] %s\n", (msg));                                      \
        } else {                                                               \
            g_fail++;                                                          \
            fprintf(stderr, "[FAIL] %s\n", (msg));                             \
        }                                                                      \
    } while (0)

int main(void) {
    CHECK(kira_aluminium_shell_selftest() == 0,
          "shell geometry, adaptive layout, and association selftest");

    /* Adaptive Shell layout checks across form factors & island modes */
    {
        kira_alu_adaptive_layout_t desktop;
        CHECK(kira_aluminium_shell_compute_adaptive_layout(
                  1920U, 1080U, 8192U, 8U, KIRA_ALU_ISLAND_CONTINUITY,
                  &desktop) == 0,
              "1920x1080 desktop continuity layout");
        CHECK(desktop.form_factor == KIRA_ALU_FORM_DESKTOP,
              "1920x1080 form factor is DESKTOP");
        CHECK(desktop.stage_collapsed == 0U,
              "1920x1080 stage strip expanded");
        CHECK(desktop.base.dynamic_island.w >= 240,
              "continuity island widens on 1920x1080");

        kira_alu_adaptive_layout_t compact;
        CHECK(kira_aluminium_shell_compute_adaptive_layout(
                  800U, 600U, 2048U, 2U, KIRA_ALU_ISLAND_COMPACT, &compact) == 0,
              "800x600 compact handheld layout");
        CHECK(compact.form_factor == KIRA_ALU_FORM_COMPACT_HANDHELD,
              "800x600 form factor is COMPACT_HANDHELD");
        CHECK(compact.stage_collapsed == 1U && compact.base.stage_strip.w == 0,
              "800x600 collapses stage_strip for full work_area");
        CHECK(kira_aluminium_shell_compute_adaptive_layout(
                  1920U, 1080U, 4096U, 4U, (kira_alu_island_mode_t)99,
                  &desktop) != 0,
              "rejects invalid island_mode");
    }

    /* Shell File & URI Association checks */
    {
        kira_shell_assoc_t assoc;
        CHECK(kira_shell_assoc_resolve("/Applications/Notes.APP", &assoc) == 0 &&
                  assoc.kind == KIRA_ASSOC_MACOS_APP &&
                  strcmp(assoc.handler_bin, "kira-run") == 0 &&
                  assoc.sandbox_required == 1U,
              ".APP resolves to kira-run sandboxed");
        CHECK(kira_shell_assoc_resolve("MobileApp.ipa", &assoc) == 0 &&
                  assoc.kind == KIRA_ASSOC_IOS_IPA &&
                  strcmp(assoc.handler_bin, "kira-run") == 0,
              ".ipa resolves to kira-run");
        CHECK(kira_shell_assoc_resolve("models/qwen2.5.GGUF", &assoc) == 0 &&
                  assoc.kind == KIRA_ASSOC_AI_GGUF &&
                  strcmp(assoc.handler_bin, "kira-ai") == 0,
              ".gguf resolves to kira-ai");
        CHECK(kira_shell_assoc_resolve("kira://settings/display", &assoc) == 0 &&
                  assoc.kind == KIRA_ASSOC_KIRA_URI &&
                  strcmp(assoc.handler_bin, "kira-compositor") == 0,
              "kira:// URI resolves to kira-compositor");
        CHECK(kira_shell_assoc_resolve("", &assoc) != 0,
              "rejects empty path");
        CHECK(kira_shell_assoc_resolve("unknown.xyz", &assoc) != 0,
              "rejects unknown extension");
    }

    CHECK(kira_mix_lowlat_selftest() == 0, "low-latency audio mixer selftest");

    printf("SUMMARY: %d PASS, %d FAIL\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
