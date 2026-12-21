#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "doomtype.h"
#include "i_sound.h"
#include "w_wad.h"
#include "z_zone.h"

/*
 * Lightweight 8-channel DMX SFX mixer streaming 11025 Hz S16_LE mono PCM over UDP
 * Target default: 192.168.10.253:5000 (override via DOOM_AUDIO_HOST / DOOM_AUDIO_PORT)
 * On laptop: nc -lu -p 5000 | aplay -r 11025 -f S16_LE -c 1
 */

#define OUT_RATE     11025
#define NUM_CHANNELS 8
#define MAX_CHUNK    512

typedef struct {
    const uint8_t *samples;
    uint32_t length;       /* in source samples */
    uint32_t pos_fp;       /* 16.16 fixed-point position */
    uint32_t step_fp;      /* 16.16 fixed-point step */
    int vol;               /* 0..127 */
    int active;
    int lumpnum;
} UdpChan;

/* Globals expected by i_sound.c */
int use_libsamplerate = 0;
float libsamplerate_scale = 0.65f;

static UdpChan chans[NUM_CHANNELS];
static int udp_fd = -1;
static struct sockaddr_in dst_addr;
static boolean use_prefix = true;
static uint64_t last_mix_us = 0;
static uint64_t sample_accum = 0;

static uint64_t now_us(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000000ULL + (uint64_t)tv.tv_usec;
}

static snddevice_t udp_sound_devices[] = {
    SNDDEVICE_SB,
    SNDDEVICE_PAS,
    SNDDEVICE_GUS,
    SNDDEVICE_WAVEBLASTER,
    SNDDEVICE_SOUNDCANVAS,
    SNDDEVICE_AWE32,
};

static boolean UdpSfx_Init(boolean use_sfx_prefix) {
    use_prefix = use_sfx_prefix;
    memset(chans, 0, sizeof(chans));

    const char *host = getenv("DOOM_AUDIO_HOST");
    if (!host || !*host) host = "192.168.10.253";
    const char *port_s = getenv("DOOM_AUDIO_PORT");
    int port = (port_s && *port_s) ? atoi(port_s) : 5000;

    udp_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (udp_fd < 0) return false;

    memset(&dst_addr, 0, sizeof(dst_addr));
    dst_addr.sin_family = AF_INET;
    dst_addr.sin_port = htons((uint16_t)port);
    if (inet_aton(host, &dst_addr.sin_addr) == 0) {
        close(udp_fd);
        udp_fd = -1;
        return false;
    }

    last_mix_us = now_us();
    sample_accum = 0;
    return true;
}

static void UdpSfx_Shutdown(void) {
    if (udp_fd >= 0) {
        close(udp_fd);
        udp_fd = -1;
    }
}

static int UdpSfx_GetSfxLumpNum(sfxinfo_t *sfx) {
    char namebuf[16];
    if (sfx->link != NULL) sfx = sfx->link;
    if (use_prefix) {
        snprintf(namebuf, sizeof(namebuf), "ds%s", sfx->name);
    } else {
        snprintf(namebuf, sizeof(namebuf), "%s", sfx->name);
    }
    return W_CheckNumForName(namebuf);
}

static void UdpSfx_UpdateParams(int channel, int vol, int sep) {
    (void)sep;
    if (channel < 0 || channel >= NUM_CHANNELS) return;
    chans[channel].vol = vol;
}

static int UdpSfx_StartSound(sfxinfo_t *sfxinfo, int channel, int vol, int sep) {
    (void)sep;
    if (channel < 0 || channel >= NUM_CHANNELS || udp_fd < 0) return -1;

    int lumpnum = sfxinfo->lumpnum;
    if (lumpnum < 0) return -1;

    int lumplen = W_LumpLength(lumpnum);
    if (lumplen < 16) return -1;

    const uint8_t *data = (const uint8_t *)W_CacheLumpNum(lumpnum, PU_STATIC);
    if (!data) return -1;

    /* DMX sound header (always Little-Endian) */
    uint16_t fmt = (uint16_t)(data[0] | ((uint16_t)data[1] << 8));
    uint16_t rate = (uint16_t)(data[2] | ((uint16_t)data[3] << 8));
    uint32_t count = (uint32_t)data[4] | ((uint32_t)data[5] << 8) |
                     ((uint32_t)data[6] << 16) | ((uint32_t)data[7] << 24);
    if (fmt != 3 || rate < 4000 || rate > 48000) return -1;

    uint32_t avail = (uint32_t)(lumplen - 8);
    if (count > avail) count = avail;

    /* Skip 16-byte DMX pre/post padding if present */
    uint32_t start_off = 8;
    if (count > 32) {
        start_off += 16;
        count -= 32;
    }

    chans[channel].samples = data + start_off;
    chans[channel].length = count;
    chans[channel].pos_fp = 0;
    chans[channel].step_fp = ((uint32_t)rate << 16) / OUT_RATE;
    chans[channel].vol = vol;
    chans[channel].lumpnum = lumpnum;
    chans[channel].active = 1;
    return channel;
}

static void UdpSfx_StopSound(int channel) {
    if (channel < 0 || channel >= NUM_CHANNELS) return;
    chans[channel].active = 0;
}

static boolean UdpSfx_SoundIsPlaying(int channel) {
    if (channel < 0 || channel >= NUM_CHANNELS) return false;
    return chans[channel].active ? true : false;
}

static void UdpSfx_Update(void) {
    if (udp_fd < 0) return;

    uint64_t now = now_us();
    uint64_t dt = now - last_mix_us;
    if (dt > 100000ULL) dt = 100000ULL; /* clamp 100ms */
    last_mix_us = now;

    sample_accum += dt * OUT_RATE;
    uint32_t nsamples = (uint32_t)(sample_accum / 1000000ULL);
    sample_accum %= 1000000ULL;

    if (nsamples == 0) return;
    if (nsamples > MAX_CHUNK) nsamples = MAX_CHUNK;

    uint8_t out[MAX_CHUNK * 2];
    int any_active = 0;

    for (uint32_t i = 0; i < nsamples; i++) {
        int32_t mix = 0;
        for (int ch = 0; ch < NUM_CHANNELS; ch++) {
            if (!chans[ch].active) continue;
            uint32_t idx = chans[ch].pos_fp >> 16;
            if (idx >= chans[ch].length) {
                chans[ch].active = 0;
                continue;
            }
            any_active = 1;
            int32_t s = ((int32_t)chans[ch].samples[idx] - 128) * chans[ch].vol;
            /* vol is 0..127 -> s in -16256..16129; scale up slightly */
            mix += (s * 2);
            chans[ch].pos_fp += chans[ch].step_fp;
        }
        if (mix > 32767) mix = 32767;
        else if (mix < -32768) mix = -32768;
        int16_t pcm = (int16_t)mix;
        out[i * 2]     = (uint8_t)(pcm & 0xFF);
        out[i * 2 + 1] = (uint8_t)((pcm >> 8) & 0xFF);
    }

    /* Always stream PCM (silence keeps aplay buffer steady without underrun clicks) */
    (void)any_active;
    (void)sendto(udp_fd, out, nsamples * 2, 0,
                 (struct sockaddr *)&dst_addr, sizeof(dst_addr));
}

static void UdpSfx_CacheSounds(sfxinfo_t *sounds, int num_sounds) {
    (void)sounds;
    (void)num_sounds;
}

sound_module_t DG_sound_module = {
    udp_sound_devices,
    sizeof(udp_sound_devices) / sizeof(udp_sound_devices[0]),
    UdpSfx_Init,
    UdpSfx_Shutdown,
    UdpSfx_GetSfxLumpNum,
    UdpSfx_Update,
    UdpSfx_UpdateParams,
    UdpSfx_StartSound,
    UdpSfx_StopSound,
    UdpSfx_SoundIsPlaying,
    UdpSfx_CacheSounds,
};

/* Dummy music module */
static boolean UdpMus_Init(void) { return true; }
static void UdpMus_Shutdown(void) {}
static void UdpMus_SetVol(int v) { (void)v; }
static void UdpMus_Pause(void) {}
static void UdpMus_Resume(void) {}
static void *UdpMus_Reg(void *d, int l) { (void)d; (void)l; return (void *)1; }
static void UdpMus_Unreg(void *h) { (void)h; }
static void UdpMus_Play(void *h, boolean loop) { (void)h; (void)loop; }
static void UdpMus_Stop(void) {}
static boolean UdpMus_IsPlaying(void) { return false; }
static void UdpMus_Poll(void) {}

music_module_t DG_music_module = {
    udp_sound_devices,
    sizeof(udp_sound_devices) / sizeof(udp_sound_devices[0]),
    UdpMus_Init,
    UdpMus_Shutdown,
    UdpMus_SetVol,
    UdpMus_Pause,
    UdpMus_Resume,
    UdpMus_Reg,
    UdpMus_Unreg,
    UdpMus_Play,
    UdpMus_Stop,
    UdpMus_IsPlaying,
    UdpMus_Poll,
};
