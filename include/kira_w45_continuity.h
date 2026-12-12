/*
 * KiraOS v0.1.0-alpha — Module N192: Kira-AluminiumContinuity
 * Clean-room ISO C11 Universal Clipboard & Handoff Continuity Engine
 *
 * Guarantees:
 *   - Pure ISO C11 (stdint.h, stddef.h, stdbool.h, string.h only)
 *   - Zero heap allocations, 0 B static .bss
 *   - Stack-friendly engine struct (<= 4 KiB)
 *   - Fail-closed peer auth, TTL auto-zeroing clipboard, anti-replay handoff
 */

#ifndef KIRA_W45_CONTINUITY_H
#define KIRA_W45_CONTINUITY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KIRA_CONT_MAX_PEERS          8U
#define KIRA_CONT_CLIP_MAX           512U
#define KIRA_CONT_BUNDLE_MAX         128U

#define KIRA_CONT_PEER_EMPTY         0U
#define KIRA_CONT_PEER_AUTHENTICATED 1U
#define KIRA_CONT_PEER_REVOKED       2U

#define KIRA_CONT_OK                 0
#define KIRA_CONT_ERR_INVAL          (-1)
#define KIRA_CONT_ERR_UNINIT         (-2)
#define KIRA_CONT_ERR_FULL           (-3)
#define KIRA_CONT_ERR_AUTH           (-4)
#define KIRA_CONT_ERR_EXPIRED        (-5)
#define KIRA_CONT_ERR_REPLAY         (-6)
#define KIRA_CONT_ERR_NOBUF          (-7)

typedef struct {
    uint32_t peer_id;
    uint32_t state;
    uint64_t trust_token;
    uint64_t session_nonce;
    uint64_t last_handoff_seq;
} kira_w45_cont_peer_t;

#define KIRA_CONT_CLIP_DEADLINE_MAX_MS 250U
#define KIRA_CLIP_FMT_UTF8             (1U << 0)
#define KIRA_CLIP_FMT_URI              (1U << 1)
#define KIRA_CLIP_FMT_IMAGE            (1U << 2)
#define KIRA_TRUST_ZONE_LOCAL          0U
#define KIRA_TRUST_ZONE_SANDBOX        1U
#define KIRA_TRUST_ZONE_UNTRUSTED      2U

typedef struct {
    uint32_t owner_peer_id;
    uint32_t active;
    uint64_t created_ms;
    uint64_t expires_ms;
    uint64_t session_nonce;
    uint32_t format_mask;
    uint32_t trust_zone;
    uint32_t render_deadline_ms;
    uint64_t gesture_serial;
    size_t len;
    uint8_t payload[KIRA_CONT_CLIP_MAX];
} kira_w45_cont_clip_slot_t;

typedef struct {
    uint32_t peer_id;
    uint32_t active;
    uint64_t seq;
    uint64_t session_nonce;
    size_t bundle_len;
    char bundle_id[KIRA_CONT_BUNDLE_MAX];
} kira_w45_cont_handoff_t;

typedef struct {
    uint32_t initialized;
    uint32_t peer_count;
    uint64_t global_nonce;
    kira_w45_cont_peer_t peers[KIRA_CONT_MAX_PEERS];
    kira_w45_cont_clip_slot_t clipboard;
    kira_w45_cont_handoff_t handoff;
} kira_w45_cont_engine_t;

_Static_assert(sizeof(kira_w45_cont_engine_t) <= 4096U,
               "kira_w45_cont_engine_t must remain <= 4 KiB");

int kira_w45_cont_init(kira_w45_cont_engine_t *eng);

int kira_w45_cont_pair_peer(kira_w45_cont_engine_t *eng,
                            uint32_t peer_id,
                            uint64_t trust_token);

int kira_w45_cont_revoke_peer(kira_w45_cont_engine_t *eng,
                              uint32_t peer_id);

int kira_w45_cont_clip_push(kira_w45_cont_engine_t *eng,
                            uint32_t peer_id,
                            const uint8_t *data,
                            size_t len,
                            uint64_t now_ms,
                            uint64_t ttl_ms);

int kira_w45_cont_clip_read(kira_w45_cont_engine_t *eng,
                            uint32_t peer_id,
                            uint8_t *out,
                            size_t cap,
                            size_t *out_len,
                            uint64_t now_ms);

int kira_w45_cont_handoff_publish(kira_w45_cont_engine_t *eng,
                                  uint32_t peer_id,
                                  const char *bundle_id,
                                  uint64_t seq);

int kira_w45_cont_handoff_resume(const kira_w45_cont_engine_t *eng,
                                 uint32_t peer_id,
                                 char *out_bundle,
                                 size_t cap,
                                 uint64_t *out_seq);


/* Gated Clipboard & Serial-Bound Drag-and-Drop */
int kira_w45_cont_clip_probe_mask(const kira_w45_cont_engine_t *eng,
                                  uint32_t *out_format_mask,
                                  uint32_t *out_trust_zone);

int kira_w45_cont_clip_read_gated(kira_w45_cont_engine_t *eng,
                                  uint32_t peer_id,
                                  uint32_t reader_trust_zone,
                                  uint64_t gesture_serial,
                                  uint32_t elapsed_ms,
                                  uint8_t *out,
                                  size_t cap,
                                  size_t *out_len,
                                  uint64_t now_ms);

int kira_w45_cont_dnd_commit(kira_w45_cont_engine_t *eng,
                             uint32_t peer_id,
                             uint32_t target_trust_zone,
                             uint64_t gesture_serial,
                             uint32_t format_mask,
                             uint32_t render_deadline_ms,
                             uint64_t now_ms);

int kira_w45_cont_selftest(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRA_W45_CONTINUITY_H */
