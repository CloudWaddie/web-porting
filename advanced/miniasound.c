/* Minimal direct-OSS libasound replacement for Boxedwine browser runtime.
 * Implements only the PCM/control surface winealsa.drv uses; sequencer/MIDI
 * entry points are inert stubs. This avoids the generic ALSA plugin/config
 * stack while preserving sound through /dev/dsp. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/soundcard.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

typedef unsigned long snd_pcm_uframes_t;
typedef long snd_pcm_sframes_t;
typedef struct mini_pcm snd_pcm_t;
typedef struct mini_ctl snd_ctl_t;
typedef unsigned int snd_pcm_format_t;
typedef unsigned int snd_pcm_access_t;
typedef unsigned int snd_pcm_stream_t;

#define SND_PCM_STREAM_PLAYBACK 0
#define SND_PCM_STREAM_CAPTURE 1
#define SND_PCM_NONBLOCK 1
#define SND_PCM_ACCESS_RW_INTERLEAVED 3
#define SND_PCM_FORMAT_S8 0
#define SND_PCM_FORMAT_U8 1
#define SND_PCM_FORMAT_S16_LE 2
#define SND_PCM_FORMAT_S16_BE 3
#define SND_PCM_FORMAT_U16_LE 4
#define SND_PCM_FORMAT_U16_BE 5
#define SND_PCM_FORMAT_S32_LE 10
#define SND_PCM_FORMAT_FLOAT_LE 14
#define SND_PCM_STATE_OPEN 0
#define SND_PCM_STATE_SETUP 1
#define SND_PCM_STATE_PREPARED 2
#define SND_PCM_STATE_RUNNING 3
#define SND_PCM_STATE_XRUN 4
#define SND_PCM_STATE_DISCONNECTED 8
#ifndef AFMT_FLOAT
#define AFMT_FLOAT 0x00004000
#endif

struct mini_hw_params {
    int access;
    int format;
    unsigned int channels;
    unsigned int rate;
    unsigned int period_time;
    unsigned int periods;
    snd_pcm_uframes_t period_size;
    snd_pcm_uframes_t buffer_size;
};

struct mini_sw_params {
    snd_pcm_uframes_t start_threshold;
    snd_pcm_uframes_t stop_threshold;
};

struct mini_pcm {
    int fd;
    int stream;
    int nonblock;
    int state;
    int applied;
    struct mini_hw_params hw;
    struct mini_sw_params sw;
    snd_pcm_uframes_t written;
};

struct mini_ctl { int card; };
struct mini_pcm_info {
    unsigned int device;
    unsigned int subdevice;
    unsigned int stream;
    char name[64];
};
struct mini_format_mask { uint32_t bits[2]; };

static unsigned int bytes_per_sample(unsigned int format) {
    switch (format) {
    case SND_PCM_FORMAT_S8:
    case SND_PCM_FORMAT_U8: return 1;
    case SND_PCM_FORMAT_S16_LE:
    case SND_PCM_FORMAT_S16_BE:
    case SND_PCM_FORMAT_U16_LE:
    case SND_PCM_FORMAT_U16_BE: return 2;
    case SND_PCM_FORMAT_S32_LE:
    case SND_PCM_FORMAT_FLOAT_LE: return 4;
    default: return 2;
    }
}

static int oss_format(unsigned int format) {
    switch (format) {
    case SND_PCM_FORMAT_U8: return AFMT_U8;
    case SND_PCM_FORMAT_S8: return AFMT_S8;
    case SND_PCM_FORMAT_S16_BE: return AFMT_S16_BE;
    case SND_PCM_FORMAT_U16_LE: return AFMT_U16_LE;
    case SND_PCM_FORMAT_U16_BE: return AFMT_U16_BE;
    case SND_PCM_FORMAT_FLOAT_LE: return AFMT_FLOAT;
    case SND_PCM_FORMAT_S16_LE:
    default: return AFMT_S16_LE;
    }
}

static unsigned int frame_bytes(const struct mini_pcm *pcm) {
    unsigned int channels = pcm->hw.channels ? pcm->hw.channels : 2;
    return channels * bytes_per_sample(pcm->hw.format);
}

static void hw_defaults(struct mini_hw_params *hw) {
    memset(hw, 0, sizeof(*hw));
    hw->access = SND_PCM_ACCESS_RW_INTERLEAVED;
    hw->format = SND_PCM_FORMAT_S16_LE;
    hw->channels = 2;
    hw->rate = 48000;
    hw->period_time = 10000;
    hw->periods = 4;
    hw->period_size = 480;
    hw->buffer_size = 1920;
}

const char *snd_strerror(int errnum) {
    if (errnum < 0) errnum = -errnum;
    return strerror(errnum);
}

int snd_pcm_open(snd_pcm_t **out, const char *name, snd_pcm_stream_t stream, int mode) {
    (void)name;
    if (!out || stream != SND_PCM_STREAM_PLAYBACK) return -EINVAL;
    int flags = O_WRONLY;
    if (mode & SND_PCM_NONBLOCK) flags |= O_NONBLOCK;
    int fd = open("/dev/dsp", flags);
    if (fd < 0) return -errno;
    struct mini_pcm *pcm = calloc(1, sizeof(*pcm));
    if (!pcm) { close(fd); return -ENOMEM; }
    pcm->fd = fd;
    pcm->stream = (int)stream;
    pcm->nonblock = !!(mode & SND_PCM_NONBLOCK);
    pcm->state = SND_PCM_STATE_OPEN;
    hw_defaults(&pcm->hw);
    *out = pcm;
    return 0;
}

int snd_pcm_close(snd_pcm_t *pcm) {
    if (!pcm) return -EINVAL;
    if (pcm->fd >= 0) close(pcm->fd);
    free(pcm);
    return 0;
}

size_t snd_pcm_hw_params_sizeof(void) { return sizeof(struct mini_hw_params); }
size_t snd_pcm_sw_params_sizeof(void) { return sizeof(struct mini_sw_params); }

int snd_pcm_hw_params_any(snd_pcm_t *pcm, void *params) {
    if (!pcm || !params) return -EINVAL;
    hw_defaults((struct mini_hw_params *)params);
    return 0;
}

int snd_pcm_hw_params_set_access(snd_pcm_t *pcm, void *params, snd_pcm_access_t access) {
    (void)pcm;
    if (access != SND_PCM_ACCESS_RW_INTERLEAVED) return -EINVAL;
    ((struct mini_hw_params *)params)->access = (int)access;
    return 0;
}

int snd_pcm_hw_params_set_format(snd_pcm_t *pcm, void *params, snd_pcm_format_t format) {
    (void)pcm;
    switch (format) {
    case SND_PCM_FORMAT_U8:
    case SND_PCM_FORMAT_S8:
    case SND_PCM_FORMAT_S16_LE:
    case SND_PCM_FORMAT_S16_BE:
    case SND_PCM_FORMAT_U16_LE:
    case SND_PCM_FORMAT_U16_BE:
    case SND_PCM_FORMAT_FLOAT_LE:
        ((struct mini_hw_params *)params)->format = (int)format;
        return 0;
    default:
        return -EINVAL;
    }
}

int snd_pcm_hw_params_set_rate_near(snd_pcm_t *pcm, void *params, unsigned int *val, int *dir) {
    (void)pcm;
    if (!val || !*val) return -EINVAL;
    ((struct mini_hw_params *)params)->rate = *val;
    if (dir) *dir = 0;
    return 0;
}

int snd_pcm_hw_params_set_channels(snd_pcm_t *pcm, void *params, unsigned int val) {
    (void)pcm;
    if (val < 1 || val > 2) return -EINVAL;
    ((struct mini_hw_params *)params)->channels = val;
    return 0;
}

int snd_pcm_hw_params_set_period_time_near(snd_pcm_t *pcm, void *params, unsigned int *val, int *dir) {
    struct mini_hw_params *hw = (struct mini_hw_params *)params;
    (void)pcm;
    if (!val || !*val) return -EINVAL;
    hw->period_time = *val;
    hw->period_size = ((uint64_t)hw->rate * *val + 999999) / 1000000;
    if (dir) *dir = 0;
    return 0;
}

int snd_pcm_hw_params_set_periods_near(snd_pcm_t *pcm, void *params, unsigned int *val, int *dir) {
    struct mini_hw_params *hw = (struct mini_hw_params *)params;
    (void)pcm;
    if (!val || !*val) return -EINVAL;
    hw->periods = *val;
    if (!hw->period_size) hw->period_size = (hw->rate * hw->period_time + 999999) / 1000000;
    hw->buffer_size = hw->period_size * hw->periods;
    if (dir) *dir = 0;
    return 0;
}

int snd_pcm_hw_params_set_buffer_size_near(snd_pcm_t *pcm, void *params, snd_pcm_uframes_t *val) {
    struct mini_hw_params *hw = (struct mini_hw_params *)params;
    (void)pcm;
    if (!val || !*val) return -EINVAL;
    hw->buffer_size = *val;
    if (hw->periods && hw->buffer_size >= hw->periods) {
        hw->period_size = hw->buffer_size / hw->periods;
    } else if (!hw->period_size) {
        hw->period_size = hw->buffer_size / 4;
    }
    *val = hw->buffer_size;
    return 0;
}

int snd_pcm_hw_params(snd_pcm_t *pcm, void *paramsv) {
    if (!pcm || !paramsv) return -EINVAL;
    struct mini_hw_params *hw = (struct mini_hw_params *)paramsv;
    pcm->hw = *hw;
    unsigned int fb = frame_bytes(pcm);
    if (!fb) return -EINVAL;
    snd_pcm_uframes_t max_frames = 32768 / fb;
    if (pcm->hw.buffer_size == 0 || pcm->hw.buffer_size > max_frames) {
        pcm->hw.buffer_size = max_frames;
    }
    if (pcm->hw.period_size == 0 || pcm->hw.period_size > pcm->hw.buffer_size) {
        pcm->hw.period_size = pcm->hw.buffer_size / 4;
    }

    int value = oss_format(pcm->hw.format);
    if (ioctl(pcm->fd, SNDCTL_DSP_SETFMT, &value) < 0) return -errno;
    value = (int)pcm->hw.channels;
    if (ioctl(pcm->fd, SNDCTL_DSP_CHANNELS, &value) < 0) return -errno;
    value = (int)pcm->hw.rate;
    if (ioctl(pcm->fd, SNDCTL_DSP_SPEED, &value) < 0) return -errno;
    unsigned int fragbytes = (unsigned int)(pcm->hw.period_size * fb);
    unsigned int shift = 12;
    while ((1U << shift) < fragbytes && shift < 15) shift++;
    unsigned int fragment = ((pcm->hw.periods ? pcm->hw.periods : 4) << 16) | shift;
    if (ioctl(pcm->fd, SNDCTL_DSP_SETFRAGMENT, &fragment) < 0) return -errno;
    pcm->applied = 1;
    pcm->state = SND_PCM_STATE_SETUP;
    return 0;
}

int snd_pcm_hw_params_get_period_size(const void *params, snd_pcm_uframes_t *frames, int *dir) {
    if (frames) *frames = ((const struct mini_hw_params *)params)->period_size;
    if (dir) *dir = 0;
    return 0;
}
int snd_pcm_hw_params_get_buffer_size(const void *params, snd_pcm_uframes_t *val) {
    if (val) *val = ((const struct mini_hw_params *)params)->buffer_size;
    return 0;
}
int snd_pcm_hw_params_get_rate_min(const void *params, unsigned int *val, int *dir) {
    (void)params; if (val) *val = 8000; if (dir) *dir = 0; return 0;
}
int snd_pcm_hw_params_get_rate_max(const void *params, unsigned int *val, int *dir) {
    (void)params; if (val) *val = 48000; if (dir) *dir = 0; return 0;
}
int snd_pcm_hw_params_get_channels_min(const void *params, unsigned int *val) {
    (void)params; if (val) *val = 1; return 0;
}
int snd_pcm_hw_params_get_channels_max(const void *params, unsigned int *val) {
    (void)params; if (val) *val = 2; return 0;
}

size_t snd_pcm_format_mask_sizeof(void) { return sizeof(struct mini_format_mask); }
void snd_pcm_hw_params_get_format_mask(void *params, void *maskv) {
    (void)params;
    struct mini_format_mask *mask = (struct mini_format_mask *)maskv;
    memset(mask, 0, sizeof(*mask));
    mask->bits[0] = (1U << SND_PCM_FORMAT_U8) | (1U << SND_PCM_FORMAT_S8) |
                    (1U << SND_PCM_FORMAT_S16_LE) | (1U << SND_PCM_FORMAT_S16_BE) |
                    (1U << SND_PCM_FORMAT_U16_LE) | (1U << SND_PCM_FORMAT_U16_BE) |
                    (1U << SND_PCM_FORMAT_FLOAT_LE);
}
int snd_pcm_format_mask_test(const void *maskv, snd_pcm_format_t format) {
    const struct mini_format_mask *mask = (const struct mini_format_mask *)maskv;
    if (format > 63) return 0;
    return !!(mask->bits[format / 32] & (1U << (format % 32)));
}

int snd_pcm_sw_params_current(snd_pcm_t *pcm, void *params) {
    if (!pcm || !params) return -EINVAL;
    *(struct mini_sw_params *)params = pcm->sw;
    return 0;
}
int snd_pcm_sw_params_set_start_threshold(snd_pcm_t *pcm, void *params, snd_pcm_uframes_t val) {
    (void)pcm; ((struct mini_sw_params *)params)->start_threshold = val; return 0;
}
int snd_pcm_sw_params_set_stop_threshold(snd_pcm_t *pcm, void *params, snd_pcm_uframes_t val) {
    (void)pcm; ((struct mini_sw_params *)params)->stop_threshold = val; return 0;
}
int snd_pcm_sw_params(snd_pcm_t *pcm, void *params) {
    if (!pcm || !params) return -EINVAL;
    pcm->sw = *(struct mini_sw_params *)params;
    return 0;
}

int snd_pcm_prepare(snd_pcm_t *pcm) {
    if (!pcm) return -EINVAL;
    pcm->state = SND_PCM_STATE_PREPARED;
    return 0;
}
int snd_pcm_drop(snd_pcm_t *pcm) {
    if (!pcm) return -EINVAL;
    pcm->state = SND_PCM_STATE_PREPARED;
    return 0;
}
int snd_pcm_reset(snd_pcm_t *pcm) {
    if (!pcm) return -EINVAL;
    pcm->written = 0;
    return 0;
}
int snd_pcm_recover(snd_pcm_t *pcm, int err, int silent) {
    (void)silent;
    if (!pcm) return -EINVAL;
    if (err == -EPIPE || err == -ESTRPIPE) {
        pcm->state = SND_PCM_STATE_PREPARED;
        return 0;
    }
    return err;
}
int snd_pcm_state(snd_pcm_t *pcm) {
    if (!pcm) return SND_PCM_STATE_DISCONNECTED;
    if (pcm->state == SND_PCM_STATE_PREPARED && pcm->written) return SND_PCM_STATE_RUNNING;
    return pcm->state;
}

snd_pcm_sframes_t snd_pcm_avail_update(snd_pcm_t *pcm) {
    if (!pcm) return -EINVAL;
    audio_buf_info info;
    memset(&info, 0, sizeof(info));
    if (ioctl(pcm->fd, SNDCTL_DSP_GETOSPACE, &info) == 0 && info.bytes >= 0) {
        return info.bytes / frame_bytes(pcm);
    }
    return pcm->hw.buffer_size;
}

static snd_pcm_sframes_t convert_and_write_float(snd_pcm_t *pcm, const float *input, snd_pcm_uframes_t frames) {
    unsigned int channels = pcm->hw.channels ? pcm->hw.channels : 2;
    size_t samples = (size_t)frames * channels;
    int16_t *buf = malloc(samples * sizeof(int16_t));
    if (!buf) return -ENOMEM;
    for (size_t i = 0; i < samples; i++) {
        float v = input[i];
        if (v > 1.0f) v = 1.0f;
        else if (v < -1.0f) v = -1.0f;
        buf[i] = (int16_t)(v * 32767.0f);
    }
    ssize_t done = write(pcm->fd, buf, samples * sizeof(int16_t));
    free(buf);
    if (done < 0) return -errno;
    return done / frame_bytes(pcm);
}

snd_pcm_sframes_t snd_pcm_writei(snd_pcm_t *pcm, const void *buffer, snd_pcm_uframes_t frames) {
    if (!pcm || !buffer) return -EINVAL;
    if (!frames) return 0;
    if (pcm->hw.format == SND_PCM_FORMAT_FLOAT_LE) {
        /* The OSS bridge is 16-bit. Convert here instead of sending bytes in
         * the wrong representation; this is still far cheaper than ALSA's
         * generic plug+oss chain. */
        snd_pcm_sframes_t out = convert_and_write_float(pcm, (const float *)buffer, frames);
        if (out > 0) { pcm->written += out; pcm->state = SND_PCM_STATE_RUNNING; }
        return out;
    }
    size_t bytes = (size_t)frames * frame_bytes(pcm);
    ssize_t done = write(pcm->fd, buffer, bytes);
    if (done < 0) return -errno;
    snd_pcm_sframes_t out = done / frame_bytes(pcm);
    if (out > 0) { pcm->written += out; pcm->state = SND_PCM_STATE_RUNNING; }
    return out;
}

snd_pcm_sframes_t snd_pcm_readi(snd_pcm_t *pcm, void *buffer, snd_pcm_uframes_t frames) {
    (void)pcm; (void)buffer; (void)frames;
    return -EINVAL;
}

snd_pcm_sframes_t snd_pcm_rewind(snd_pcm_t *pcm, snd_pcm_uframes_t frames) {
    (void)pcm;
    /* OSS cannot unwrite queued bytes. Wine already treats this as best-effort;
     * report success so pause/stop logic does not enter an error path. */
    return frames;
}

int snd_pcm_format_set_silence(snd_pcm_format_t format, void *buf, unsigned int samples) {
    if (!buf) return -EINVAL;
    memset(buf, format == SND_PCM_FORMAT_U8 ? 0x80 : 0, samples * bytes_per_sample(format));
    return 0;
}

/* Minimal card/control enumeration: expose one playback device, plughw:0,0. */
size_t snd_pcm_info_sizeof(void) { return sizeof(struct mini_pcm_info); }
void snd_pcm_info_set_device(void *info, unsigned int val) { ((struct mini_pcm_info *)info)->device = val; }
void snd_pcm_info_set_subdevice(void *info, unsigned int val) { ((struct mini_pcm_info *)info)->subdevice = val; }
void snd_pcm_info_set_stream(void *info, snd_pcm_stream_t val) { ((struct mini_pcm_info *)info)->stream = val; }
const char *snd_pcm_info_get_name(const void *info) { return ((const struct mini_pcm_info *)info)->name; }

int snd_card_next(int *card) {
    if (!card) return -EINVAL;
    if (*card < 0) *card = 0;
    else *card = -1;
    return 0;
}
int snd_card_get_name(int card, char **name) {
    (void)card;
    if (!name) return -EINVAL;
    *name = strdup("Boxedwine OSS Audio");
    return *name ? 0 : -ENOMEM;
}
int snd_ctl_open(snd_ctl_t **out, const char *name, int mode) {
    (void)name; (void)mode;
    if (!out) return -EINVAL;
    *out = calloc(1, sizeof(**out));
    return *out ? 0 : -ENOMEM;
}
int snd_ctl_close(snd_ctl_t *ctl) { free(ctl); return 0; }
int snd_ctl_pcm_next_device(snd_ctl_t *ctl, int *device) {
    (void)ctl;
    if (!device) return -EINVAL;
    if (*device < 0) *device = 0;
    else *device = -1;
    return 0;
}
int snd_ctl_pcm_info(snd_ctl_t *ctl, void *infov) {
    (void)ctl;
    struct mini_pcm_info *info = (struct mini_pcm_info *)infov;
    if (!info || info->stream != SND_PCM_STREAM_PLAYBACK) return -ENOENT;
    snprintf(info->name, sizeof(info->name), "OSS DSP");
    return 0;
}

/* Unused sequencer/MIDI API surface required by winealsa.so's dynamic imports. */
#define STUB0(name) long name() { return -ENOSYS; }
STUB0(snd_seq_query_next_client)
STUB0(snd_seq_event_input)
STUB0(snd_seq_delete_simple_port)
STUB0(snd_seq_create_simple_port)
STUB0(snd_seq_query_next_port)
STUB0(snd_seq_client_info_sizeof)
STUB0(snd_seq_event_output_direct)
STUB0(snd_seq_port_info_set_client)
STUB0(snd_seq_client_info_set_client)
STUB0(snd_midi_event_init)
STUB0(snd_midi_event_free)
STUB0(snd_seq_set_client_name)
STUB0(snd_seq_poll_descriptors)
STUB0(snd_seq_port_info_get_capability)
STUB0(snd_seq_port_info_get_addr)
STUB0(snd_seq_connect_from)
STUB0(snd_seq_client_info_get_client)
STUB0(snd_seq_port_info_get_port)
STUB0(snd_seq_client_info_get_name)
STUB0(snd_seq_event_input_pending)
STUB0(snd_seq_poll_descriptors_count)
STUB0(snd_seq_connect_to)
STUB0(snd_seq_port_info_get_type)
STUB0(snd_seq_free_event)
STUB0(snd_seq_disconnect_from)
STUB0(snd_seq_port_info_get_name)
STUB0(snd_seq_close)
STUB0(snd_midi_event_new)
STUB0(snd_seq_port_info_set_port)
STUB0(snd_seq_port_info_sizeof)
STUB0(snd_seq_client_info_get_type)
STUB0(snd_seq_open)
STUB0(snd_midi_event_encode_byte)
