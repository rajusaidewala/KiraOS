/*
 * KiraOS v0.1.0-alpha — Module N192: Kira-AluminiumContinuity
 * Clean-room ISO C11 Universal Clipboard & Handoff Continuity Engine
 */

#include "kira_w45_continuity.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define KIRA_CONT_MAGIC 0x4B434F4EU /* "KCON" */

static void kira_cont_secure_zero(void *ptr, size_t len) {
    volatile unsigned char *p = (volatile unsigned char *)ptr;
    while (len > 0U) {
        *p++ = 0U;
        len--;
    }
}

static bool kira_cont_is_initialized(const kira_w45_cont_engine_t *eng) {
    return (eng != NULL) && (eng->initialized == KIRA_CONT_MAGIC);
}

static kira_w45_cont_peer_t *kira_cont_find_peer_mut(kira_w45_cont_engine_t *eng,
                                                     uint32_t peer_id) {
    if (peer_id == 0U) {
        return NULL;
    }
    for (size_t i = 0U; i < KIRA_CONT_MAX_PEERS; ++i) {
        if ((eng->peers[i].state != KIRA_CONT_PEER_EMPTY) &&
            (eng->peers[i].peer_id == peer_id)) {
            return &eng->peers[i];
        }
    }
    return NULL;
}

static const kira_w45_cont_peer_t *kira_cont_find_peer_const(
    const kira_w45_cont_engine_t *eng, uint32_t peer_id) {
    if (peer_id == 0U) {
        return NULL;
    }
    for (size_t i = 0U; i < KIRA_CONT_MAX_PEERS; ++i) {
        if ((eng->peers[i].state != KIRA_CONT_PEER_EMPTY) &&
            (eng->peers[i].peer_id == peer_id)) {
            return &eng->peers[i];
        }
    }
    return NULL;
}

static void kira_cont_clear_clipboard(kira_w45_cont_clip_slot_t *clip) {
    kira_cont_secure_zero(clip->payload, sizeof(clip->payload));
    clip->owner_peer_id = 0U;
    clip->active = 0U;
    clip->created_ms = 0ULL;
    clip->expires_ms = 0ULL;
    clip->session_nonce = 0ULL;
    clip->format_mask = 0U;
    clip->trust_zone = KIRA_TRUST_ZONE_LOCAL;
    clip->render_deadline_ms = 0U;
    clip->gesture_serial = 0ULL;
    clip->len = 0U;
}

static void kira_cont_clear_handoff(kira_w45_cont_handoff_t *ho) {
    kira_cont_secure_zero(ho->bundle_id, sizeof(ho->bundle_id));
    ho->peer_id = 0U;
    ho->active = 0U;
    ho->seq = 0ULL;
    ho->session_nonce = 0ULL;
    ho->bundle_len = 0U;
}

static bool kira_cont_is_valid_bundle_char(unsigned char c) {
    return ((c >= (unsigned char)'A') && (c <= (unsigned char)'Z')) ||
           ((c >= (unsigned char)'a') && (c <= (unsigned char)'z')) ||
           ((c >= (unsigned char)'0') && (c <= (unsigned char)'9')) ||
           (c == (unsigned char)'.') ||
           (c == (unsigned char)'_') ||
           (c == (unsigned char)'-');
}

static bool kira_cont_validate_bundle_id(const char *bundle_id, size_t *out_len) {
    if ((bundle_id == NULL) || (out_len == NULL)) {
        return false;
    }

    size_t len = 0U;
    while (len < KIRA_CONT_BUNDLE_MAX) {
        unsigned char c = (unsigned char)bundle_id[len];
        if (c == 0U) {
            break;
        }
        if (!kira_cont_is_valid_bundle_char(c)) {
            return false;
        }
        len++;
    }

    if ((len == 0U) || (len >= KIRA_CONT_BUNDLE_MAX)) {
        return false;
    }

    *out_len = len;
    return true;
}

int kira_w45_cont_init(kira_w45_cont_engine_t *eng) {
    if (eng == NULL) {
        return KIRA_CONT_ERR_INVAL;
    }

    kira_cont_secure_zero(eng, sizeof(*eng));
    eng->initialized = KIRA_CONT_MAGIC;
    eng->peer_count = 0U;
    eng->global_nonce = 1ULL;
    return KIRA_CONT_OK;
}

int kira_w45_cont_pair_peer(kira_w45_cont_engine_t *eng,
                            uint32_t peer_id,
                            uint64_t trust_token) {
    if (eng == NULL) {
        return KIRA_CONT_ERR_INVAL;
    }
    if (!kira_cont_is_initialized(eng)) {
        return KIRA_CONT_ERR_UNINIT;
    }
    if ((peer_id == 0U) || (trust_token == 0ULL)) {
        return KIRA_CONT_ERR_INVAL;
    }
    if (eng->global_nonce == UINT64_MAX) {
        return KIRA_CONT_ERR_INVAL;
    }

    kira_w45_cont_peer_t *existing = kira_cont_find_peer_mut(eng, peer_id);
    if (existing != NULL) {
        if (existing->state == KIRA_CONT_PEER_REVOKED) {
            return KIRA_CONT_ERR_AUTH;
        }
        eng->global_nonce++;
        existing->trust_token = trust_token;
        existing->session_nonce = eng->global_nonce;
        existing->state = KIRA_CONT_PEER_AUTHENTICATED;
        return KIRA_CONT_OK;
    }

    kira_w45_cont_peer_t *free_slot = NULL;
    for (size_t i = 0U; i < KIRA_CONT_MAX_PEERS; ++i) {
        if (eng->peers[i].state == KIRA_CONT_PEER_EMPTY) {
            free_slot = &eng->peers[i];
            break;
        }
    }
    if (free_slot == NULL) {
        return KIRA_CONT_ERR_FULL;
    }

    eng->global_nonce++;
    free_slot->peer_id = peer_id;
    free_slot->state = KIRA_CONT_PEER_AUTHENTICATED;
    free_slot->trust_token = trust_token;
    free_slot->session_nonce = eng->global_nonce;
    free_slot->last_handoff_seq = 0ULL;
    eng->peer_count++;
    return KIRA_CONT_OK;
}

int kira_w45_cont_revoke_peer(kira_w45_cont_engine_t *eng, uint32_t peer_id) {
    if ((eng == NULL) || (peer_id == 0U)) {
        return KIRA_CONT_ERR_INVAL;
    }
    if (!kira_cont_is_initialized(eng)) {
        return KIRA_CONT_ERR_UNINIT;
    }

    kira_w45_cont_peer_t *peer = kira_cont_find_peer_mut(eng, peer_id);
    if (peer == NULL) {
        return KIRA_CONT_ERR_AUTH;
    }

    peer->state = KIRA_CONT_PEER_REVOKED;
    kira_cont_secure_zero(&peer->trust_token, sizeof(peer->trust_token));

    if ((eng->clipboard.active != 0U) && (eng->clipboard.owner_peer_id == peer_id)) {
        kira_cont_clear_clipboard(&eng->clipboard);
    }
    if ((eng->handoff.active != 0U) && (eng->handoff.peer_id == peer_id)) {
        kira_cont_clear_handoff(&eng->handoff);
    }

    return KIRA_CONT_OK;
}

int kira_w45_cont_clip_push(kira_w45_cont_engine_t *eng,
                            uint32_t peer_id,
                            const uint8_t *data,
                            size_t len,
                            uint64_t now_ms,
                            uint64_t ttl_ms) {
    if ((eng == NULL) || (data == NULL)) {
        return KIRA_CONT_ERR_INVAL;
    }
    if (!kira_cont_is_initialized(eng)) {
        return KIRA_CONT_ERR_UNINIT;
    }
    if ((len == 0U) || (len > KIRA_CONT_CLIP_MAX)) {
        return KIRA_CONT_ERR_INVAL;
    }
    if ((ttl_ms == 0ULL) || (ttl_ms > (UINT64_MAX - now_ms))) {
        return KIRA_CONT_ERR_INVAL;
    }
    if (eng->global_nonce == UINT64_MAX) {
        return KIRA_CONT_ERR_INVAL;
    }

    kira_w45_cont_peer_t *peer = kira_cont_find_peer_mut(eng, peer_id);
    if ((peer == NULL) || (peer->state != KIRA_CONT_PEER_AUTHENTICATED)) {
        return KIRA_CONT_ERR_AUTH;
    }

    kira_cont_clear_clipboard(&eng->clipboard);
    memcpy(eng->clipboard.payload, data, len);

    eng->global_nonce++;
    peer->session_nonce = eng->global_nonce;

    eng->clipboard.owner_peer_id = peer_id;
    eng->clipboard.active = 1U;
    eng->clipboard.created_ms = now_ms;
    eng->clipboard.expires_ms = now_ms + ttl_ms;
    eng->clipboard.session_nonce = eng->global_nonce;
    eng->clipboard.len = len;
    return KIRA_CONT_OK;
}

int kira_w45_cont_clip_read(kira_w45_cont_engine_t *eng,
                            uint32_t peer_id,
                            uint8_t *out,
                            size_t cap,
                            size_t *out_len,
                            uint64_t now_ms) {
    if ((eng == NULL) || (out == NULL) || (out_len == NULL)) {
        return KIRA_CONT_ERR_INVAL;
    }
    *out_len = 0U;

    if (!kira_cont_is_initialized(eng)) {
        return KIRA_CONT_ERR_UNINIT;
    }

    const kira_w45_cont_peer_t *caller = kira_cont_find_peer_const(eng, peer_id);
    if ((caller == NULL) || (caller->state != KIRA_CONT_PEER_AUTHENTICATED)) {
        return KIRA_CONT_ERR_AUTH;
    }

    if (eng->clipboard.active == 0U) {
        return KIRA_CONT_ERR_EXPIRED;
    }

    const kira_w45_cont_peer_t *owner =
        kira_cont_find_peer_const(eng, eng->clipboard.owner_peer_id);
    if ((owner == NULL) || (owner->state != KIRA_CONT_PEER_AUTHENTICATED)) {
        kira_cont_clear_clipboard(&eng->clipboard);
        return KIRA_CONT_ERR_AUTH;
    }

    if ((now_ms > eng->clipboard.expires_ms) || (now_ms < eng->clipboard.created_ms)) {
        kira_cont_clear_clipboard(&eng->clipboard);
        return KIRA_CONT_ERR_EXPIRED;
    }

    if ((eng->clipboard.len == 0U) || (eng->clipboard.len > KIRA_CONT_CLIP_MAX)) {
        kira_cont_clear_clipboard(&eng->clipboard);
        return KIRA_CONT_ERR_EXPIRED;
    }

    if (cap < eng->clipboard.len) {
        return KIRA_CONT_ERR_NOBUF;
    }

    memcpy(out, eng->clipboard.payload, eng->clipboard.len);
    *out_len = eng->clipboard.len;
    return KIRA_CONT_OK;
}

int kira_w45_cont_handoff_publish(kira_w45_cont_engine_t *eng,
                                  uint32_t peer_id,
                                  const char *bundle_id,
                                  uint64_t seq) {
    if ((eng == NULL) || (bundle_id == NULL)) {
        return KIRA_CONT_ERR_INVAL;
    }
    if (!kira_cont_is_initialized(eng)) {
        return KIRA_CONT_ERR_UNINIT;
    }
    if (eng->global_nonce == UINT64_MAX) {
        return KIRA_CONT_ERR_INVAL;
    }

    kira_w45_cont_peer_t *peer = kira_cont_find_peer_mut(eng, peer_id);
    if ((peer == NULL) || (peer->state != KIRA_CONT_PEER_AUTHENTICATED)) {
        return KIRA_CONT_ERR_AUTH;
    }

    size_t blen = 0U;
    if (!kira_cont_validate_bundle_id(bundle_id, &blen)) {
        return KIRA_CONT_ERR_INVAL;
    }

    if (seq <= peer->last_handoff_seq) {
        return KIRA_CONT_ERR_REPLAY;
    }

    eng->global_nonce++;
    peer->session_nonce = eng->global_nonce;
    peer->last_handoff_seq = seq;

    kira_cont_clear_handoff(&eng->handoff);
    memcpy(eng->handoff.bundle_id, bundle_id, blen);
    eng->handoff.bundle_id[blen] = '\0';
    eng->handoff.bundle_len = blen;
    eng->handoff.peer_id = peer_id;
    eng->handoff.seq = seq;
    eng->handoff.session_nonce = eng->global_nonce;
    eng->handoff.active = 1U;
    return KIRA_CONT_OK;
}

int kira_w45_cont_handoff_resume(const kira_w45_cont_engine_t *eng,
                                 uint32_t peer_id,
                                 char *out_bundle,
                                 size_t cap,
                                 uint64_t *out_seq) {
    if ((eng == NULL) || (out_bundle == NULL) || (out_seq == NULL)) {
        return KIRA_CONT_ERR_INVAL;
    }
    *out_seq = 0ULL;
    if (cap > 0U) {
        out_bundle[0] = '\0';
    }

    if (!kira_cont_is_initialized(eng)) {
        return KIRA_CONT_ERR_UNINIT;
    }

    const kira_w45_cont_peer_t *caller = kira_cont_find_peer_const(eng, peer_id);
    if ((caller == NULL) || (caller->state != KIRA_CONT_PEER_AUTHENTICATED)) {
        return KIRA_CONT_ERR_AUTH;
    }

    if ((eng->handoff.active == 0U) ||
        (eng->handoff.bundle_len == 0U) ||
        (eng->handoff.bundle_len >= KIRA_CONT_BUNDLE_MAX)) {
        return KIRA_CONT_ERR_EXPIRED;
    }

    const kira_w45_cont_peer_t *owner =
        kira_cont_find_peer_const(eng, eng->handoff.peer_id);
    if ((owner == NULL) || (owner->state != KIRA_CONT_PEER_AUTHENTICATED)) {
        return KIRA_CONT_ERR_AUTH;
    }

    if (cap < (eng->handoff.bundle_len + 1U)) {
        return KIRA_CONT_ERR_NOBUF;
    }

    memcpy(out_bundle, eng->handoff.bundle_id, eng->handoff.bundle_len);
    out_bundle[eng->handoff.bundle_len] = '\0';
    *out_seq = eng->handoff.seq;
    return KIRA_CONT_OK;
}


/* Gated Clipboard & Serial-Bound Drag-and-Drop */
int kira_w45_cont_clip_probe_mask(const kira_w45_cont_engine_t *eng,
                                  uint32_t *out_format_mask,
                                  uint32_t *out_trust_zone) {
    if (eng == NULL || eng->initialized == 0U ||
        out_format_mask == NULL || out_trust_zone == NULL) {
        return KIRA_CONT_ERR_INVAL;
    }
    if (eng->clipboard.active == 0U) {
        *out_format_mask = 0U;
        *out_trust_zone = KIRA_TRUST_ZONE_UNTRUSTED;
        return KIRA_CONT_ERR_EXPIRED;
    }
    *out_format_mask = eng->clipboard.format_mask;
    *out_trust_zone = eng->clipboard.trust_zone;
    return KIRA_CONT_OK;
}

int kira_w45_cont_clip_read_gated(kira_w45_cont_engine_t *eng,
                                  uint32_t peer_id,
                                  uint32_t reader_trust_zone,
                                  uint64_t gesture_serial,
                                  uint32_t elapsed_ms,
                                  uint8_t *out,
                                  size_t cap,
                                  size_t *out_len,
                                  uint64_t now_ms) {
    if (eng == NULL || eng->initialized == 0U || gesture_serial == 0ULL) {
        return KIRA_CONT_ERR_INVAL;
    }
    if (elapsed_ms > KIRA_CONT_CLIP_DEADLINE_MAX_MS ||
        (eng->clipboard.render_deadline_ms > 0U &&
         elapsed_ms > eng->clipboard.render_deadline_ms)) {
        return KIRA_CONT_ERR_EXPIRED;
    }
    if (eng->clipboard.active != 0U &&
        reader_trust_zone > eng->clipboard.trust_zone) {
        return KIRA_CONT_ERR_AUTH;
    }
    eng->clipboard.gesture_serial = gesture_serial;
    return kira_w45_cont_clip_read(eng, peer_id, out, cap, out_len, now_ms);
}

int kira_w45_cont_dnd_commit(kira_w45_cont_engine_t *eng,
                             uint32_t peer_id,
                             uint32_t target_trust_zone,
                             uint64_t gesture_serial,
                             uint32_t format_mask,
                             uint32_t render_deadline_ms,
                             uint64_t now_ms) {
    if (eng == NULL || eng->initialized == 0U || gesture_serial == 0ULL ||
        format_mask == 0U || render_deadline_ms == 0U ||
        render_deadline_ms > KIRA_CONT_CLIP_DEADLINE_MAX_MS) {
        return KIRA_CONT_ERR_INVAL;
    }
    kira_w45_cont_peer_t *p = kira_cont_find_peer_mut(eng, peer_id);
    if (p == NULL || p->state != KIRA_CONT_PEER_AUTHENTICATED) {
        return KIRA_CONT_ERR_AUTH;
    }
    if (eng->clipboard.active == 0U || eng->clipboard.expires_ms <= now_ms) {
        return KIRA_CONT_ERR_EXPIRED;
    }
    eng->clipboard.format_mask = format_mask;
    eng->clipboard.trust_zone = target_trust_zone;
    eng->clipboard.render_deadline_ms = render_deadline_ms;
    eng->clipboard.gesture_serial = gesture_serial;
    return KIRA_CONT_OK;
}

int kira_w45_cont_selftest(void) {
    kira_w45_cont_engine_t eng;
    uint8_t buf[KIRA_CONT_CLIP_MAX];
    size_t out_len = 0U;
    char bundle_out[KIRA_CONT_BUNDLE_MAX];
    uint64_t seq_out = 0ULL;

    /* 1. Uninitialized engine must fail closed */
    memset(&eng, 0, sizeof(eng));
    if (kira_w45_cont_pair_peer(&eng, 1U, 0xCAFEBABEULL) != KIRA_CONT_ERR_UNINIT) {
        return -1;
    }
    if (kira_w45_cont_clip_read(&eng, 1U, buf, sizeof(buf), &out_len, 1000ULL) !=
        KIRA_CONT_ERR_UNINIT) {
        return -2;
    }

    /* 2. Init and NULL guards */
    if (kira_w45_cont_init(NULL) != KIRA_CONT_ERR_INVAL) {
        return -3;
    }
    if (kira_w45_cont_init(&eng) != KIRA_CONT_OK) {
        return -4;
    }

    /* 3. Peer pairing, invalid params, monotonic session nonces */
    if (kira_w45_cont_pair_peer(&eng, 0U, 1ULL) != KIRA_CONT_ERR_INVAL) {
        return -5;
    }
    if (kira_w45_cont_pair_peer(&eng, 1U, 0ULL) != KIRA_CONT_ERR_INVAL) {
        return -6;
    }
    if (kira_w45_cont_pair_peer(&eng, 10U, 0x1111ULL) != KIRA_CONT_OK) {
        return -7;
    }
    uint64_t nonce_p1 = eng.peers[0].session_nonce;
    if (kira_w45_cont_pair_peer(&eng, 20U, 0x2222ULL) != KIRA_CONT_OK) {
        return -8;
    }
    uint64_t nonce_p2 = eng.peers[1].session_nonce;
    if (nonce_p2 <= nonce_p1) {
        return -9;
    }

    /* 4. Universal Clipboard push/read + exact TTL boundary + expiry auto-zero */
    const uint8_t secret_clip[] = "KiraOS-Continuity-Clip-Payload";
    const size_t secret_len = sizeof(secret_clip) - 1U;

    /* Unauthenticated peer must fail closed */
    if (kira_w45_cont_clip_push(&eng, 99U, secret_clip, secret_len, 1000ULL, 5000ULL) !=
        KIRA_CONT_ERR_AUTH) {
        return -10;
    }
    /* Invalid length / TTL / overflow must fail closed */
    if (kira_w45_cont_clip_push(&eng, 10U, secret_clip, 0U, 1000ULL, 5000ULL) !=
        KIRA_CONT_ERR_INVAL) {
        return -11;
    }
    if (kira_w45_cont_clip_push(&eng, 10U, secret_clip, KIRA_CONT_CLIP_MAX + 1U,
                                1000ULL, 5000ULL) != KIRA_CONT_ERR_INVAL) {
        return -12;
    }
    if (kira_w45_cont_clip_push(&eng, 10U, secret_clip, secret_len, 1000ULL, 0ULL) !=
        KIRA_CONT_ERR_INVAL) {
        return -13;
    }
    if (kira_w45_cont_clip_push(&eng, 10U, secret_clip, secret_len, 1000ULL,
                                UINT64_MAX) != KIRA_CONT_ERR_INVAL) {
        return -14;
    }

    /* Valid push from peer 10 */
    if (kira_w45_cont_clip_push(&eng, 10U, secret_clip, secret_len, 1000ULL, 5000ULL) !=
        KIRA_CONT_OK) {
        return -15;
    }

    /* Buffer too small */
    if (kira_w45_cont_clip_read(&eng, 20U, buf, 4U, &out_len, 2000ULL) !=
        KIRA_CONT_ERR_NOBUF) {
        return -16;
    }

    /* Valid read at exact expiry boundary (now_ms == expires_ms == 6000) */
    memset(buf, 0, sizeof(buf));
    if (kira_w45_cont_clip_read(&eng, 20U, buf, sizeof(buf), &out_len, 6000ULL) !=
        KIRA_CONT_OK) {
        return -17;
    }
    if ((out_len != secret_len) || (memcmp(buf, secret_clip, secret_len) != 0)) {
        return -18;
    }

    /* Unauthenticated read must fail closed */
    if (kira_w45_cont_clip_read(&eng, 99U, buf, sizeof(buf), &out_len, 6000ULL) !=
        KIRA_CONT_ERR_AUTH) {
        return -19;
    }

    /* Expired read (now_ms == 6001 > 6000) must reject AND zero payload */
    if (kira_w45_cont_clip_read(&eng, 20U, buf, sizeof(buf), &out_len, 6001ULL) !=
        KIRA_CONT_ERR_EXPIRED) {
        return -20;
    }
    if (eng.clipboard.active != 0U) {
        return -21;
    }
    for (size_t i = 0U; i < KIRA_CONT_CLIP_MAX; ++i) {
        if (eng.clipboard.payload[i] != 0U) {
            return -22;
        }
    }

    /* 5. Handoff publish/resume + bundle-ID validation + anti-replay */
    if (kira_w45_cont_handoff_publish(&eng, 10U, "", 1ULL) != KIRA_CONT_ERR_INVAL) {
        return -23;
    }
    if (kira_w45_cont_handoff_publish(&eng, 10U, "org.kira/evil", 1ULL) !=
        KIRA_CONT_ERR_INVAL) {
        return -24;
    }
    if (kira_w45_cont_handoff_publish(&eng, 10U, "org.kira bad", 1ULL) !=
        KIRA_CONT_ERR_INVAL) {
        return -25;
    }
    if (kira_w45_cont_handoff_publish(&eng, 10U, "org.kiraos.Notes-App_1", 0ULL) !=
        KIRA_CONT_ERR_REPLAY) {
        return -26;
    }
    if (kira_w45_cont_handoff_publish(&eng, 10U, "org.kiraos.Notes-App_1", 1ULL) !=
        KIRA_CONT_OK) {
        return -27;
    }
    /* Anti-replay: equal and lower sequences rejected */
    if (kira_w45_cont_handoff_publish(&eng, 10U, "org.kiraos.Notes-App_1", 1ULL) !=
        KIRA_CONT_ERR_REPLAY) {
        return -28;
    }
    if (kira_w45_cont_handoff_publish(&eng, 10U, "org.kiraos.Notes-App_1", 2ULL) !=
        KIRA_CONT_OK) {
        return -29;
    }
    if (kira_w45_cont_handoff_publish(&eng, 10U, "org.kiraos.Notes-App_1", 1ULL) !=
        KIRA_CONT_ERR_REPLAY) {
        return -30;
    }

    /* Resume from authenticated peer 20 */
    if (kira_w45_cont_handoff_resume(&eng, 20U, bundle_out, sizeof(bundle_out),
                                     &seq_out) != KIRA_CONT_OK) {
        return -31;
    }
    if ((seq_out != 2ULL) || (strcmp(bundle_out, "org.kiraos.Notes-App_1") != 0)) {
        return -32;
    }

    /* 6. Revocation fail-closed & payload wipe */
    if (kira_w45_cont_clip_push(&eng, 10U, secret_clip, secret_len, 7000ULL, 5000ULL) !=
        KIRA_CONT_OK) {
        return -33;
    }
    if (kira_w45_cont_revoke_peer(&eng, 10U) != KIRA_CONT_OK) {
        return -34;
    }
    if (eng.clipboard.active != 0U) {
        return -35;
    }
    if (kira_w45_cont_clip_push(&eng, 10U, secret_clip, secret_len, 7100ULL, 5000ULL) !=
        KIRA_CONT_ERR_AUTH) {
        return -36;
    }
    if (kira_w45_cont_clip_read(&eng, 10U, buf, sizeof(buf), &out_len, 7100ULL) !=
        KIRA_CONT_ERR_AUTH) {
        return -37;
    }
    if (kira_w45_cont_handoff_publish(&eng, 10U, "org.kiraos.Mail", 3ULL) !=
        KIRA_CONT_ERR_AUTH) {
        return -38;
    }
    if (kira_w45_cont_pair_peer(&eng, 10U, 0x9999ULL) != KIRA_CONT_ERR_AUTH) {
        return -39;
    }

    /* 7. Max peer capacity (8 peers total; slots 0..1 already occupied) */
    for (uint32_t pid = 30U; pid <= 80U; pid += 10U) {
        if (kira_w45_cont_pair_peer(&eng, pid, (uint64_t)pid * 0x101ULL) !=
            KIRA_CONT_OK) {
            return -40;
        }
    }
    if (kira_w45_cont_pair_peer(&eng, 90U, 0x9090ULL) != KIRA_CONT_ERR_FULL) {
        return -41;
    }

    /* 8. Gated Clipboard & Drag-and-Drop deadline/trust-zone checks */
    if (kira_w45_cont_pair_peer(&eng, 95U, 0x9595ULL) == KIRA_CONT_OK) {
        /* If full, reuse paired peer 20U */
    }
    if (kira_w45_cont_clip_push(&eng, 20U, secret_clip, secret_len, 8000ULL, 5000ULL) != KIRA_CONT_OK) {
        return -42;
    }
    if (kira_w45_cont_dnd_commit(&eng, 20U, KIRA_TRUST_ZONE_SANDBOX, 777ULL,
                                 KIRA_CLIP_FMT_UTF8, 120U, 8100ULL) != KIRA_CONT_OK) {
        return -43;
    }
    uint32_t pmask = 0U, pzone = 99U;
    if (kira_w45_cont_clip_probe_mask(&eng, &pmask, &pzone) != KIRA_CONT_OK ||
        pmask != KIRA_CLIP_FMT_UTF8 || pzone != KIRA_TRUST_ZONE_SANDBOX) {
        return -44;
    }
    if (kira_w45_cont_clip_read_gated(&eng, 20U, KIRA_TRUST_ZONE_UNTRUSTED, 778ULL,
                                      50U, buf, sizeof(buf), &out_len, 8150ULL) != KIRA_CONT_ERR_AUTH) {
        return -45;
    }
    if (kira_w45_cont_clip_read_gated(&eng, 20U, KIRA_TRUST_ZONE_SANDBOX, 778ULL,
                                      300U, buf, sizeof(buf), &out_len, 8150ULL) != KIRA_CONT_ERR_EXPIRED) {
        return -46;
    }
    if (kira_w45_cont_clip_read_gated(&eng, 20U, KIRA_TRUST_ZONE_SANDBOX, 778ULL,
                                      50U, buf, sizeof(buf), &out_len, 8150ULL) != KIRA_CONT_OK) {
        return -47;
    }

    return KIRA_CONT_OK;
}
