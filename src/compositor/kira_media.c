/*
 * KiraOS v1.1.0 — Media Player Queue & ID3v1 Metadata Parser Implementation
 *
 * Pure C11, 100% self-contained (zero external library dependencies).
 */

#include "kira_media.h"

#include <limits.h>
#include <string.h>

/* =========================================================================
 * Internal Helpers
 * ========================================================================= */

static void sync_active_duration(kira_media_player_t *player)
{
    if (player->count == 0U || player->current_index < 0 ||
        (size_t)player->current_index >= player->count) {
        player->current_index = KIRA_MEDIA_NO_TRACK;
        player->duration_ms = 0U;
        player->position_ms = 0U;
        return;
    }

    player->duration_ms = player->queue[player->current_index].duration_ms;
    if (player->position_ms > player->duration_ms) {
        player->position_ms = player->duration_ms;
    }
}

static void copy_uri_clamped(char *dst, size_t dst_size, const char *src)
{
    if (dst == NULL || dst_size == 0U) {
        return;
    }
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    size_t i = 0U;
    while (i + 1U < dst_size && src[i] != '\0') {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
}

/*
 * Copies a fixed-width ID3v1 field into a NUL-terminated buffer:
 *   - Stops at the first embedded NUL byte (if any)
 *   - Trims trailing ASCII spaces (' ') and NULs
 */
static void extract_id3_field(char *dst, size_t dst_size, const uint8_t *src, size_t field_len)
{
    if (dst == NULL || dst_size == 0U) {
        return;
    }

    size_t max_copy = field_len;
    if (max_copy >= dst_size) {
        max_copy = dst_size - 1U;
    }

    size_t len = 0U;
    while (len < max_copy && src[len] != 0U) {
        dst[len] = (char)src[len];
        len++;
    }

    while (len > 0U && dst[len - 1U] == ' ') {
        len--;
    }

    dst[len] = '\0';
}

/* =========================================================================
 * Lifecycle
 * ========================================================================= */

void kira_media_init(kira_media_player_t *player)
{
    if (player == NULL) {
        return;
    }
    memset(player, 0, sizeof(*player));
    player->state = KIRA_MEDIA_STATE_STOPPED;
    player->repeat_mode = KIRA_MEDIA_REPEAT_OFF;
    player->current_index = KIRA_MEDIA_NO_TRACK;
    player->next_track_id = 1U;
}

void kira_media_reset(kira_media_player_t *player)
{
    kira_media_init(player);
}

/* =========================================================================
 * Playback FSM
 * ========================================================================= */

kira_media_err_t kira_media_play(kira_media_player_t *player)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->count == 0U) {
        return KIRA_MEDIA_ERR_EMPTY;
    }

    if (player->current_index < 0 || (size_t)player->current_index >= player->count) {
        player->current_index = 0;
        player->position_ms = 0U;
    }

    sync_active_duration(player);

    if (player->state == KIRA_MEDIA_STATE_STOPPED &&
        player->duration_ms > 0U &&
        player->position_ms >= player->duration_ms) {
        player->position_ms = 0U;
    }

    player->state = KIRA_MEDIA_STATE_PLAYING;
    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_media_pause(kira_media_player_t *player)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->state == KIRA_MEDIA_STATE_STOPPED) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    player->state = KIRA_MEDIA_STATE_PAUSED;
    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_media_toggle_play_pause(kira_media_player_t *player)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->state == KIRA_MEDIA_STATE_PLAYING) {
        return kira_media_pause(player);
    }
    return kira_media_play(player);
}

kira_media_err_t kira_media_stop(kira_media_player_t *player)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    player->state = KIRA_MEDIA_STATE_STOPPED;
    player->position_ms = 0U;
    return KIRA_MEDIA_OK;
}

kira_media_state_t kira_media_get_state(const kira_media_player_t *player)
{
    if (player == NULL) {
        return KIRA_MEDIA_STATE_STOPPED;
    }
    return player->state;
}

const char *kira_media_state_name(kira_media_state_t state)
{
    switch (state) {
        case KIRA_MEDIA_STATE_STOPPED: return "STOPPED";
        case KIRA_MEDIA_STATE_PLAYING: return "PLAYING";
        case KIRA_MEDIA_STATE_PAUSED:  return "PAUSED";
        default:                       return "UNKNOWN";
    }
}

/* =========================================================================
 * Clamped Seek & Playback Time Advancement
 * ========================================================================= */

kira_media_err_t kira_media_seek(kira_media_player_t *player, int64_t target_ms)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->count == 0U || player->current_index < 0) {
        return KIRA_MEDIA_ERR_EMPTY;
    }

    sync_active_duration(player);

    if (target_ms <= 0) {
        player->position_ms = 0U;
    } else if ((uint64_t)target_ms >= player->duration_ms) {
        player->position_ms = player->duration_ms;
    } else {
        player->position_ms = (uint64_t)target_ms;
    }

    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_media_seek_relative(kira_media_player_t *player, int64_t delta_ms)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->count == 0U || player->current_index < 0) {
        return KIRA_MEDIA_ERR_EMPTY;
    }

    sync_active_duration(player);

    if (delta_ms < 0) {
        /* Compute magnitude safely even for INT64_MIN */
        uint64_t mag = (delta_ms == INT64_MIN)
                           ? ((uint64_t)INT64_MAX + 1ULL)
                           : (uint64_t)(-delta_ms);
        if (mag >= player->position_ms) {
            player->position_ms = 0U;
        } else {
            player->position_ms -= mag;
        }
    } else {
        uint64_t add = (uint64_t)delta_ms;
        if (add >= player->duration_ms - player->position_ms) {
            player->position_ms = player->duration_ms;
        } else {
            player->position_ms += add;
        }
    }

    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_media_advance(kira_media_player_t *player, uint64_t delta_ms)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->state != KIRA_MEDIA_STATE_PLAYING) {
        return KIRA_MEDIA_OK;
    }
    if (player->count == 0U || player->current_index < 0) {
        player->state = KIRA_MEDIA_STATE_STOPPED;
        player->position_ms = 0U;
        player->duration_ms = 0U;
        return KIRA_MEDIA_ERR_EMPTY;
    }

    sync_active_duration(player);

    if (delta_ms == 0U) {
        return KIRA_MEDIA_OK;
    }

    uint64_t remaining = player->duration_ms - player->position_ms;
    if (delta_ms < remaining) {
        player->position_ms += delta_ms;
        return KIRA_MEDIA_OK;
    }

    /* Track reached or exceeded duration_ms: apply repeat policy */
    switch (player->repeat_mode) {
        case KIRA_MEDIA_REPEAT_ONE:
            player->position_ms = 0U;
            break;

        case KIRA_MEDIA_REPEAT_ALL:
            player->current_index = (int32_t)(((size_t)player->current_index + 1U) % player->count);
            player->position_ms = 0U;
            sync_active_duration(player);
            break;

        case KIRA_MEDIA_REPEAT_OFF:
        default:
            if ((size_t)player->current_index + 1U < player->count) {
                player->current_index++;
                player->position_ms = 0U;
                sync_active_duration(player);
            } else {
                player->position_ms = player->duration_ms;
                player->state = KIRA_MEDIA_STATE_STOPPED;
            }
            break;
    }

    return KIRA_MEDIA_OK;
}

/* =========================================================================
 * Playlist Queue Management
 * ========================================================================= */

kira_media_err_t kira_media_queue_add(kira_media_player_t *player,
                                      const char *uri,
                                      uint64_t duration_ms,
                                      const kira_id3v1_tag_t *tag,
                                      uint32_t *out_track_id)
{
    if (player == NULL || uri == NULL || uri[0] == '\0') {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->count >= KIRA_MEDIA_MAX_QUEUE) {
        return KIRA_MEDIA_ERR_FULL;
    }

    kira_media_track_t *slot = &player->queue[player->count];
    memset(slot, 0, sizeof(*slot));

    slot->id = player->next_track_id++;
    if (player->next_track_id == 0U) {
        player->next_track_id = 1U;
    }
    copy_uri_clamped(slot->uri, sizeof(slot->uri), uri);
    slot->duration_ms = duration_ms;

    if (tag != NULL) {
        slot->tag = *tag;
    }

    bool was_empty = (player->count == 0U);
    player->count++;

    if (was_empty) {
        player->current_index = 0;
        player->position_ms = 0U;
        player->duration_ms = duration_ms;
    }

    if (out_track_id != NULL) {
        *out_track_id = slot->id;
    }

    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_media_queue_remove(kira_media_player_t *player, size_t index)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->count == 0U) {
        return KIRA_MEDIA_ERR_EMPTY;
    }
    if (index >= player->count) {
        return KIRA_MEDIA_ERR_RANGE;
    }

    size_t tail = player->count - index - 1U;
    if (tail > 0U) {
        memmove(&player->queue[index],
                &player->queue[index + 1U],
                tail * sizeof(kira_media_track_t));
    }
    memset(&player->queue[player->count - 1U], 0, sizeof(kira_media_track_t));
    player->count--;

    if (player->count == 0U) {
        player->current_index = KIRA_MEDIA_NO_TRACK;
        player->duration_ms = 0U;
        player->position_ms = 0U;
        player->state = KIRA_MEDIA_STATE_STOPPED;
        return KIRA_MEDIA_OK;
    }

    if (player->current_index >= 0) {
        size_t cur = (size_t)player->current_index;
        if (index < cur) {
            player->current_index--;
        } else if (index == cur) {
            player->position_ms = 0U;
            if (cur >= player->count) {
                if (player->repeat_mode == KIRA_MEDIA_REPEAT_ALL) {
                    player->current_index = 0;
                } else {
                    player->current_index = (int32_t)(player->count - 1U);
                    player->state = KIRA_MEDIA_STATE_STOPPED;
                }
            }
            sync_active_duration(player);
        }
    }

    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_media_queue_clear(kira_media_player_t *player)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    memset(player->queue, 0, sizeof(player->queue));
    player->count = 0U;
    player->current_index = KIRA_MEDIA_NO_TRACK;
    player->position_ms = 0U;
    player->duration_ms = 0U;
    player->state = KIRA_MEDIA_STATE_STOPPED;
    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_media_queue_select(kira_media_player_t *player, size_t index)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->count == 0U) {
        return KIRA_MEDIA_ERR_EMPTY;
    }
    if (index >= player->count) {
        return KIRA_MEDIA_ERR_RANGE;
    }

    player->current_index = (int32_t)index;
    player->position_ms = 0U;
    sync_active_duration(player);
    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_media_next(kira_media_player_t *player)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->count == 0U || player->current_index < 0) {
        return KIRA_MEDIA_ERR_EMPTY;
    }

    switch (player->repeat_mode) {
        case KIRA_MEDIA_REPEAT_ONE:
            player->position_ms = 0U;
            sync_active_duration(player);
            return KIRA_MEDIA_OK;

        case KIRA_MEDIA_REPEAT_ALL:
            player->current_index = (int32_t)(((size_t)player->current_index + 1U) % player->count);
            player->position_ms = 0U;
            sync_active_duration(player);
            return KIRA_MEDIA_OK;

        case KIRA_MEDIA_REPEAT_OFF:
        default:
            if ((size_t)player->current_index + 1U < player->count) {
                player->current_index++;
                player->position_ms = 0U;
                sync_active_duration(player);
                return KIRA_MEDIA_OK;
            }
            player->state = KIRA_MEDIA_STATE_STOPPED;
            player->position_ms = 0U;
            return KIRA_MEDIA_ERR_RANGE;
    }
}

kira_media_err_t kira_media_prev(kira_media_player_t *player)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (player->count == 0U || player->current_index < 0) {
        return KIRA_MEDIA_ERR_EMPTY;
    }

    switch (player->repeat_mode) {
        case KIRA_MEDIA_REPEAT_ONE:
            player->position_ms = 0U;
            sync_active_duration(player);
            return KIRA_MEDIA_OK;

        case KIRA_MEDIA_REPEAT_ALL:
            if (player->current_index == 0) {
                player->current_index = (int32_t)(player->count - 1U);
            } else {
                player->current_index--;
            }
            player->position_ms = 0U;
            sync_active_duration(player);
            return KIRA_MEDIA_OK;

        case KIRA_MEDIA_REPEAT_OFF:
        default:
            if (player->current_index > 0) {
                player->current_index--;
                player->position_ms = 0U;
                sync_active_duration(player);
                return KIRA_MEDIA_OK;
            }
            player->position_ms = 0U;
            return KIRA_MEDIA_ERR_RANGE;
    }
}

const kira_media_track_t *kira_media_current_track(const kira_media_player_t *player)
{
    if (player == NULL || player->count == 0U ||
        player->current_index < 0 || (size_t)player->current_index >= player->count) {
        return NULL;
    }
    return &player->queue[player->current_index];
}

const kira_media_track_t *kira_media_get_track(const kira_media_player_t *player, size_t index)
{
    if (player == NULL || index >= player->count) {
        return NULL;
    }
    return &player->queue[index];
}

size_t kira_media_queue_count(const kira_media_player_t *player)
{
    if (player == NULL) {
        return 0U;
    }
    return player->count;
}

/* =========================================================================
 * Repeat Mode
 * ========================================================================= */

kira_media_err_t kira_media_set_repeat(kira_media_player_t *player, kira_media_repeat_t mode)
{
    if (player == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (mode != KIRA_MEDIA_REPEAT_OFF &&
        mode != KIRA_MEDIA_REPEAT_ONE &&
        mode != KIRA_MEDIA_REPEAT_ALL) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    player->repeat_mode = mode;
    return KIRA_MEDIA_OK;
}

kira_media_repeat_t kira_media_get_repeat(const kira_media_player_t *player)
{
    if (player == NULL) {
        return KIRA_MEDIA_REPEAT_OFF;
    }
    return player->repeat_mode;
}

const char *kira_media_repeat_name(kira_media_repeat_t mode)
{
    switch (mode) {
        case KIRA_MEDIA_REPEAT_OFF: return "OFF";
        case KIRA_MEDIA_REPEAT_ONE: return "ONE";
        case KIRA_MEDIA_REPEAT_ALL: return "ALL";
        default:                    return "UNKNOWN";
    }
}

/* =========================================================================
 * ID3v1 128-Byte Metadata Tag Parser
 * ========================================================================= */

kira_media_err_t kira_id3v1_parse(const uint8_t *buf, size_t len, kira_id3v1_tag_t *out_tag)
{
    if (buf == NULL || out_tag == NULL) {
        return KIRA_MEDIA_ERR_INVAL;
    }

    memset(out_tag, 0, sizeof(*out_tag));
    out_tag->genre = 0xFFU;

    if (len < KIRA_MEDIA_ID3V1_SIZE) {
        return KIRA_MEDIA_ERR_NO_TAG;
    }

    const uint8_t *tag = buf + (len - KIRA_MEDIA_ID3V1_SIZE);
    if (tag[0] != (uint8_t)'T' || tag[1] != (uint8_t)'A' || tag[2] != (uint8_t)'G') {
        return KIRA_MEDIA_ERR_NO_TAG;
    }

    extract_id3_field(out_tag->title, sizeof(out_tag->title), tag + 3U, 30U);
    extract_id3_field(out_tag->artist, sizeof(out_tag->artist), tag + 33U, 30U);
    extract_id3_field(out_tag->album, sizeof(out_tag->album), tag + 63U, 30U);
    extract_id3_field(out_tag->year, sizeof(out_tag->year), tag + 93U, 4U);

    /* ID3v1.1 extension: byte 125 == 0 and byte 126 != 0 stores track number */
    if (tag[125] == 0U && tag[126] != 0U) {
        extract_id3_field(out_tag->comment, sizeof(out_tag->comment), tag + 97U, 28U);
        out_tag->track_number = tag[126];
        out_tag->has_track_number = true;
    } else {
        extract_id3_field(out_tag->comment, sizeof(out_tag->comment), tag + 97U, 30U);
        out_tag->track_number = 0U;
        out_tag->has_track_number = false;
    }

    out_tag->genre = tag[127];
    out_tag->valid = true;
    return KIRA_MEDIA_OK;
}

const char *kira_id3v1_genre_name(uint8_t genre)
{
    static const char *const k_genres[] = {
        "Blues", "Classic Rock", "Country", "Dance", "Disco",
        "Funk", "Grunge", "Hip-Hop", "Jazz", "Metal",
        "New Age", "Oldies", "Other", "Pop", "R&B",
        "Rap", "Reggae", "Rock", "Techno", "Industrial",
        "Alternative", "Ska", "Death Metal", "Pranks", "Soundtrack",
        "Euro-Techno", "Ambient", "Trip-Hop", "Vocal", "Jazz+Funk",
        "Fusion", "Trance", "Classical", "Instrumental", "Acid",
        "House", "Game", "Sound Clip", "Gospel", "Noise",
        "AlternRock", "Bass", "Soul", "Punk", "Space",
        "Meditative", "Instrumental Pop", "Instrumental Rock", "Ethnic", "Gothic",
        "Darkwave", "Techno-Industrial", "Electronic", "Pop-Folk", "Eurodance",
        "Dream", "Southern Rock", "Comedy", "Cult", "Gangsta",
        "Top 40", "Christian Rap", "Pop/Funk", "Jungle", "Native American",
        "Cabaret", "New Wave", "Psychedelic", "Rave", "Showtunes",
        "Trailer", "Lo-Fi", "Tribal", "Acid Punk", "Acid Jazz",
        "Polka", "Retro", "Musical", "Rock & Roll", "Hard Rock"
    };

    const size_t n = sizeof(k_genres) / sizeof(k_genres[0]);
    if ((size_t)genre < n) {
        return k_genres[genre];
    }
    return "Unknown";
}

/* =========================================================================
 * Low-Latency Fixed-Point Audio Mixer
 * ========================================================================= */
static bool kira_mix_valid_quantum(uint16_t q) {
    return (q == 128U) || (q == 256U) || (q == 512U);
}

static int32_t kira_mix_duck_gain_q15(uint8_t tier) {
    switch (tier) {
    case 0U: return 32767; /* 0 dB */
    case 1U: return 16384; /* -6 dB */
    case 2U: return 8231;  /* -12 dB */
    default: return 0;     /* muted */
    }
}

kira_media_err_t kira_mix_lowlat_init(kira_mix_lowlat_t *mix,
                                      uint32_t out_rate_hz,
                                      uint16_t quantum_frames) {
    if (mix == NULL ||
        out_rate_hz < KIRA_MIX_MIN_RATE_HZ ||
        out_rate_hz > KIRA_MIX_MAX_RATE_HZ ||
        !kira_mix_valid_quantum(quantum_frames)) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    mix->out_rate_hz = out_rate_hz;
    mix->quantum_frames = quantum_frames;
    mix->ramp_samples_rem = 0U;
    mix->quantum_switches = 0U;
    for (size_t i = 0U; i < KIRA_MIX_MAX_SLOTS; ++i) {
        mix->slots[i].active = 0U;
        mix->slots[i].duck_tier = 0U;
        mix->slots[i].reserved[0] = 0U;
        mix->slots[i].reserved[1] = 0U;
        mix->slots[i].src_rate_hz = 0U;
        mix->slots[i].phase_q32 = 0ULL;
        mix->slots[i].step_q32 = 0ULL;
    }
    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_mix_lowlat_set_quantum(kira_mix_lowlat_t *mix,
                                             uint16_t next_quantum) {
    if (mix == NULL || !kira_mix_valid_quantum(next_quantum)) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    if (mix->quantum_frames != next_quantum) {
        mix->quantum_frames = next_quantum;
        mix->ramp_samples_rem = KIRA_MIX_RAMP_SAMPLES;
        mix->quantum_switches++;
    }
    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_mix_lowlat_configure_slot(kira_mix_lowlat_t *mix,
                                                size_t slot_idx,
                                                uint32_t src_rate_hz,
                                                uint8_t duck_tier,
                                                bool exclusive_req) {
    if (mix == NULL || slot_idx >= KIRA_MIX_MAX_SLOTS ||
        src_rate_hz < KIRA_MIX_MIN_RATE_HZ ||
        src_rate_hz > KIRA_MIX_MAX_RATE_HZ ||
        duck_tier > 3U || exclusive_req) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    mix->slots[slot_idx].active = 1U;
    mix->slots[slot_idx].duck_tier = duck_tier;
    mix->slots[slot_idx].src_rate_hz = src_rate_hz;
    mix->slots[slot_idx].phase_q32 = 0ULL;
    mix->slots[slot_idx].step_q32 =
        (((uint64_t)src_rate_hz) << 32) / (uint64_t)mix->out_rate_hz;
    return KIRA_MEDIA_OK;
}

kira_media_err_t kira_mix_lowlat_mix_frame(
    kira_mix_lowlat_t *mix,
    const int16_t *const slot_pcm[KIRA_MIX_MAX_SLOTS],
    size_t in_frames,
    int16_t *out_pcm,
    size_t out_frames) {
    if (mix == NULL || slot_pcm == NULL || out_pcm == NULL ||
        in_frames == 0U || out_frames == 0U) {
        return KIRA_MEDIA_ERR_INVAL;
    }
    for (size_t f = 0U; f < out_frames; ++f) {
        int32_t acc = 0;
        for (size_t s = 0U; s < KIRA_MIX_MAX_SLOTS; ++s) {
            kira_mix_slot_t *sl = &mix->slots[s];
            if (sl->active == 0U || slot_pcm[s] == NULL) {
                continue;
            }
            size_t idx = (size_t)(sl->phase_q32 >> 32);
            if (idx >= in_frames) {
                idx = in_frames - 1U;
            }
            const int32_t sample = (int32_t)slot_pcm[s][idx];
            const int32_t gain = kira_mix_duck_gain_q15(sl->duck_tier);
            acc += (sample * gain) >> 15;
            sl->phase_q32 += sl->step_q32;
        }
        if (mix->ramp_samples_rem > 0U) {
            const int32_t num = (int32_t)(KIRA_MIX_RAMP_SAMPLES - mix->ramp_samples_rem + 1U);
            acc = (acc * num) / (int32_t)KIRA_MIX_RAMP_SAMPLES;
            mix->ramp_samples_rem--;
        }
        if (acc > 32767) {
            acc = 32767;
        } else if (acc < -32768) {
            acc = -32768;
        }
        out_pcm[f] = (int16_t)acc;
    }
    return KIRA_MEDIA_OK;
}

int kira_mix_lowlat_selftest(void) {
    kira_mix_lowlat_t mix;
    if (kira_mix_lowlat_init(&mix, 48000U, 256U) != KIRA_MEDIA_OK) {
        return -1;
    }
    /* Reject exclusive lockout */
    if (kira_mix_lowlat_configure_slot(&mix, 0U, 44100U, 0U, true) == KIRA_MEDIA_OK) {
        return -2;
    }
    if (kira_mix_lowlat_configure_slot(&mix, 0U, 48000U, 0U, false) != KIRA_MEDIA_OK ||
        kira_mix_lowlat_configure_slot(&mix, 1U, 96000U, 2U, false) != KIRA_MEDIA_OK) {
        return -3;
    }
    if (kira_mix_lowlat_set_quantum(&mix, 128U) != KIRA_MEDIA_OK ||
        mix.ramp_samples_rem != KIRA_MIX_RAMP_SAMPLES ||
        mix.quantum_switches != 1U) {
        return -4;
    }
    int16_t s0[64];
    int16_t s1[128];
    for (size_t i = 0U; i < 64U; ++i) { s0[i] = 10000; }
    for (size_t i = 0U; i < 128U; ++i) { s1[i] = 8000; }
    const int16_t *ptrs[KIRA_MIX_MAX_SLOTS] = { s0, s1, NULL, NULL };
    int16_t out[64];
    if (kira_mix_lowlat_mix_frame(&mix, ptrs, 64U, out, 64U) != KIRA_MEDIA_OK) {
        return -5;
    }
    if (mix.ramp_samples_rem != 0U || out[63] <= 10000) {
        return -6;
    }
    return 0;
}
