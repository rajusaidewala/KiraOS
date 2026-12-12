#ifndef KIRA_MEDIA_H
#define KIRA_MEDIA_H

/*
 * KiraOS v1.1.0 — Media Player Queue & ID3v1 Metadata Parser
 *
 * Pure C11, 100% self-contained (zero external library dependencies).
 * Provides:
 *   - Media playback finite state machine (STOPPED / PLAYING / PAUSED)
 *   - Overflow-safe clamped seek (position_ms clamped to [0, duration_ms])
 *   - Fixed-capacity playlist queue (add / remove / select / next / prev / clear)
 *   - Repeat modes (OFF / ONE / ALL) integrated with track navigation & advance
 *   - ID3v1 / ID3v1.1 128-byte metadata tag parser (TAG, title/artist/album/year)
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KIRA_MEDIA_VERSION              "1.1.0"

/* Queue & string limits */
#define KIRA_MEDIA_MAX_QUEUE            64U
#define KIRA_MEDIA_URI_MAX              256U

/* ID3v1 128-byte tag layout constants */
#define KIRA_MEDIA_ID3V1_SIZE           128U
#define KIRA_MEDIA_ID3V1_TITLE_MAX      31U  /* 30 bytes + NUL */
#define KIRA_MEDIA_ID3V1_ARTIST_MAX     31U  /* 30 bytes + NUL */
#define KIRA_MEDIA_ID3V1_ALBUM_MAX      31U  /* 30 bytes + NUL */
#define KIRA_MEDIA_ID3V1_YEAR_MAX       5U   /*  4 bytes + NUL */
#define KIRA_MEDIA_ID3V1_COMMENT_MAX    31U  /* 30 bytes + NUL (28 in ID3v1.1) */

/* Sentinel index when queue is empty */
#define KIRA_MEDIA_NO_TRACK             (-1)

/* =========================================================================
 * Status & Enumerations
 * ========================================================================= */

typedef enum {
    KIRA_MEDIA_OK = 0,
    KIRA_MEDIA_ERR_INVAL = -1,   /* NULL pointer or invalid argument/state */
    KIRA_MEDIA_ERR_FULL = -2,    /* Playlist queue is at capacity */
    KIRA_MEDIA_ERR_EMPTY = -3,   /* Operation requires at least one track */
    KIRA_MEDIA_ERR_RANGE = -4,   /* Index out of bounds or end/start of queue */
    KIRA_MEDIA_ERR_NO_TAG = -5   /* Buffer < 128 bytes or missing "TAG" header */
} kira_media_err_t;

typedef enum {
    KIRA_MEDIA_STATE_STOPPED = 0,
    KIRA_MEDIA_STATE_PLAYING,
    KIRA_MEDIA_STATE_PAUSED
} kira_media_state_t;

typedef enum {
    KIRA_MEDIA_REPEAT_OFF = 0,
    KIRA_MEDIA_REPEAT_ONE,
    KIRA_MEDIA_REPEAT_ALL
} kira_media_repeat_t;

/* =========================================================================
 * Data Structures
 * ========================================================================= */

typedef struct {
    char title[KIRA_MEDIA_ID3V1_TITLE_MAX];
    char artist[KIRA_MEDIA_ID3V1_ARTIST_MAX];
    char album[KIRA_MEDIA_ID3V1_ALBUM_MAX];
    char year[KIRA_MEDIA_ID3V1_YEAR_MAX];
    char comment[KIRA_MEDIA_ID3V1_COMMENT_MAX];
    uint8_t track_number;     /* Non-zero when ID3v1.1 track byte is present */
    uint8_t genre;            /* Raw ID3v1 genre index (0xFF = unknown) */
    bool has_track_number;    /* True for ID3v1.1 (byte 125 == 0, byte 126 != 0) */
    bool valid;               /* True if parsed from a valid "TAG" block */
} kira_id3v1_tag_t;

typedef struct {
    uint32_t id;                      /* Monotonic track ID (>= 1) */
    char uri[KIRA_MEDIA_URI_MAX];     /* File path or media URI */
    uint64_t duration_ms;             /* Track duration in milliseconds */
    kira_id3v1_tag_t tag;             /* Optional parsed ID3v1 metadata */
} kira_media_track_t;

typedef struct {
    kira_media_state_t state;
    kira_media_repeat_t repeat_mode;
    uint64_t position_ms;
    uint64_t duration_ms;
    int32_t current_index;
    size_t count;
    uint32_t next_track_id;
    kira_media_track_t queue[KIRA_MEDIA_MAX_QUEUE];
} kira_media_player_t;

/* =========================================================================
 * Lifecycle
 * ========================================================================= */

void kira_media_init(kira_media_player_t *player);
void kira_media_reset(kira_media_player_t *player);

/* =========================================================================
 * Playback FSM
 * ========================================================================= */

kira_media_err_t kira_media_play(kira_media_player_t *player);
kira_media_err_t kira_media_pause(kira_media_player_t *player);
kira_media_err_t kira_media_toggle_play_pause(kira_media_player_t *player);
kira_media_err_t kira_media_stop(kira_media_player_t *player);

kira_media_state_t kira_media_get_state(const kira_media_player_t *player);
const char *kira_media_state_name(kira_media_state_t state);

/* =========================================================================
 * Clamped Seek & Playback Time Advancement
 * ========================================================================= */

/* Clamps target_ms into [0, player->duration_ms]. */
kira_media_err_t kira_media_seek(kira_media_player_t *player, int64_t target_ms);

/* Relative clamped seek from player->position_ms by delta_ms. */
kira_media_err_t kira_media_seek_relative(kira_media_player_t *player, int64_t delta_ms);

/*
 * Advances playback clock by delta_ms when in PLAYING state.
 * Handles end-of-track transitions according to repeat_mode:
 *   - REPEAT_ONE: restarts current track at 0 ms, remains PLAYING
 *   - REPEAT_ALL: advances to next track (wrapping to 0), remains PLAYING
 *   - REPEAT_OFF: advances to next track if available; otherwise clamps
 *                 position_ms to duration_ms and transitions to STOPPED
 */
kira_media_err_t kira_media_advance(kira_media_player_t *player, uint64_t delta_ms);

/* =========================================================================
 * Playlist Queue Management
 * ========================================================================= */

kira_media_err_t kira_media_queue_add(kira_media_player_t *player,
                                      const char *uri,
                                      uint64_t duration_ms,
                                      const kira_id3v1_tag_t *tag,
                                      uint32_t *out_track_id);

kira_media_err_t kira_media_queue_remove(kira_media_player_t *player, size_t index);
kira_media_err_t kira_media_queue_clear(kira_media_player_t *player);
kira_media_err_t kira_media_queue_select(kira_media_player_t *player, size_t index);

kira_media_err_t kira_media_next(kira_media_player_t *player);
kira_media_err_t kira_media_prev(kira_media_player_t *player);

const kira_media_track_t *kira_media_current_track(const kira_media_player_t *player);
const kira_media_track_t *kira_media_get_track(const kira_media_player_t *player, size_t index);
size_t kira_media_queue_count(const kira_media_player_t *player);

/* =========================================================================
 * Repeat Mode
 * ========================================================================= */

kira_media_err_t kira_media_set_repeat(kira_media_player_t *player, kira_media_repeat_t mode);
kira_media_repeat_t kira_media_get_repeat(const kira_media_player_t *player);
const char *kira_media_repeat_name(kira_media_repeat_t mode);

/* =========================================================================
 * ID3v1 128-Byte Tag Parser
 * ========================================================================= */

/*
 * Parses an ID3v1/ID3v1.1 tag from the trailing 128 bytes of buf[0..len-1].
 * Works on both standalone 128-byte tag buffers and full audio file buffers.
 */
kira_media_err_t kira_id3v1_parse(const uint8_t *buf, size_t len, kira_id3v1_tag_t *out_tag);

const char *kira_id3v1_genre_name(uint8_t genre);


/* =========================================================================
 * Low-Latency Fixed-Point Audio Mixer (Pure ISO C11, 0 B .bss)
 * ========================================================================= */
#define KIRA_MIX_MAX_SLOTS          4U
#define KIRA_MIX_MIN_RATE_HZ        8000U
#define KIRA_MIX_MAX_RATE_HZ        192000U
#define KIRA_MIX_RAMP_SAMPLES       32U

typedef struct {
    uint8_t  active;
    uint8_t  duck_tier;       /* 0=0dB, 1=-6dB, 2=-12dB, 3=muted */
    uint8_t  reserved[2];
    uint32_t src_rate_hz;
    uint64_t phase_q32;       /* Q32.32 fractional phase accumulator */
    uint64_t step_q32;        /* Q32.32 SRC step */
} kira_mix_slot_t;

typedef struct {
    uint32_t        out_rate_hz;
    uint16_t        quantum_frames;   /* 128, 256, or 512 */
    uint16_t        ramp_samples_rem; /* 32-sample zero-crossing ramp */
    uint32_t        quantum_switches;
    kira_mix_slot_t slots[KIRA_MIX_MAX_SLOTS];
} kira_mix_lowlat_t;

kira_media_err_t kira_mix_lowlat_init(kira_mix_lowlat_t *mix,
                                      uint32_t out_rate_hz,
                                      uint16_t quantum_frames);
kira_media_err_t kira_mix_lowlat_set_quantum(kira_mix_lowlat_t *mix,
                                             uint16_t next_quantum);
kira_media_err_t kira_mix_lowlat_configure_slot(kira_mix_lowlat_t *mix,
                                                size_t slot_idx,
                                                uint32_t src_rate_hz,
                                                uint8_t duck_tier,
                                                bool exclusive_req);
kira_media_err_t kira_mix_lowlat_mix_frame(kira_mix_lowlat_t *mix,
                                           const int16_t *const slot_pcm[KIRA_MIX_MAX_SLOTS],
                                           size_t in_frames,
                                           int16_t *out_pcm,
                                           size_t out_frames);
int kira_mix_lowlat_selftest(void);

#ifdef __cplusplus
}
#endif

#endif /* KIRA_MEDIA_H */
