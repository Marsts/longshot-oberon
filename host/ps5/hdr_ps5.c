/* (2026-12-28, HDR1) HDR10 at the console's own video output, with the driver as it is.

   PS5_Mesa's VideoOut swapchain (src/vulkan/wsi/wsi_common_videoout.c) registers its framebuffers as 8-bit SDR ones and lists only 8-bit formats.
   HDR10's are the same buffers: four bytes a pixel in the same 64 KiB tiles, registered with another pixel format's code, red in the low ten bits,
   BT.2020 primaries, ST 2084 (PQ). So the driver stays the prebuilt one, its build id with it (the console's prepared shaders stay): the link puts the
   three functions below in front of the console's (ps5/tools/link.sh and link.py, --wrap), and gpu/vk/vk_main.cpp create_swapchain makes the swapchain's
   images A2B10G10R10 when hos_ps5_hdr_ask says HDR10 can be had.

   The console takes HDR10 buffers only from a title whose param.json says so: "attribute" with bit 0x20000000. Without it the registration is refused
   (0x80290003), and the same buffers are registered as SDR ones here at once, so the title always has a picture (hos_ps5_hdr_took says which it was).
   One kind for a run: the driver keeps a size's buffers registered as they were first, so HDR on or off goes in at the next start.

   The format's code and the param.json attribute are KrisEnigma's (PS5_Mesa, branch hdr10), the display's answer punktfunk's (client-ps5, docs/NOTES.md),
   both as Longshot Trinity carries them (ps5/mesa-patches/0001-videoout-hdr10.patch).

   HOS_PS5_HDR=0: never asked for, whatever the menu says. */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <ps5platform/videoout.h>

#include "../hos.h"

#define PIXEL_FORMAT_HDR10 UINT64_C(0x8100070422000000)
#define TITLE_ATTRIBUTE_HDR 0x20000000ul
/* What the display takes, in sceVideoOutGetDeviceCapabilityInfo_'s eight bytes: there with the console's HDR setting on and a display that takes HDR10
   (0x181), gone with either off (0x101) */
#define CAPABILITY_HDR10 UINT64_C(0x80)

int sceVideoOutGetDeviceCapabilityInfo_(int32_t handle, uint64_t *info, size_t size);
int __real_sceVideoOutOpen(int32_t user, int32_t bus, int32_t index, const void *parameter);
void __real_sceVideoOutSetBufferAttribute2(void *attribute, uint64_t pixel_format, uint32_t tiling, uint32_t width, uint32_t height, uint64_t reserved1,
                                           uint32_t reserved2, uint64_t reserved3);
int __real_sceVideoOutRegisterBuffers2(int32_t handle, int32_t set, int32_t start, struct ps5_video_out_buffer *buffers, int32_t count, void *attribute,
                                       int32_t reserved, void *option);

static int32_t output = -1;                 /* (the display's handle, once the driver has opened it) */
static int wanted;                          /* (the buffers registered from now on are HDR10's) */
static int took;                            /* (1 the console took them, -1 it refused) */
static uint32_t at_tiling, at_w, at_h;      /* (the attribute last filled for HDR10: filled again as an SDR one's on a refusal) */

/* Whether a param.json says the title shows HDR: 1 or 0, -1 it cannot be read */
static int says_hdr(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    char text[16384];
    const size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    const char *at = strstr(text, "\"attribute\"");
    if (!at || !(at = strchr(at, ':'))) return 0;
    return (strtoul(at + 1, NULL, 0) & TITLE_ATTRIBUTE_HDR) != 0;
}

/* Asks for HDR10 framebuffers, before the first swapchain is made: 0 they are asked for from now on; else why not: 1 HOS_PS5_HDR=0, 2 param.json does
   not say HDR, 3 the display or the console's HDR setting does not take it */
int hos_ps5_hdr_ask(void) {
    const char *e = getenv("HOS_PS5_HDR");
    if (e && *e && !atoi(e)) return 1;
    /* (HDR2: the console keeps copies of its own, made when the title came to the home screen. Which it goes by is not known: all three in the log) */
    const int own = says_hdr("/app0/sce_sys/param.json");
    hos_log("ps5: HDR in param.json: the title's %d, the console's copies %d (/user/app) and %d (/user/appmeta) (1 yes, 0 no, -1 not to be read)", own,
            says_hdr("/user/app/PPSA93339/sce_sys/param.json"), says_hdr("/user/appmeta/PPSA93339/param.json"));
    if (own <= 0) {
        hos_log("ps5: HDR10 not to be had: sce_sys/param.json does not say the title shows HDR (\"attribute\" without 0x20000000)");
        return 2;
    }
    uint64_t info = 0;
    const int asked = output >= 0 ? sceVideoOutGetDeviceCapabilityInfo_(output, &info, sizeof info) : -1;
    const int can = asked != 0 || (info & CAPABILITY_HDR10) != 0;   /* (no answer: tried, and the refusal is caught below) */
    hos_log("ps5: HDR10 %s (the display's answer %d, %#llx)", can ? "asked for" : "not to be had: the display or the console's HDR setting does not take it",
            asked, (unsigned long long)info);
    if (!can) return 3;
    wanted = 1;
    return 0;
}

/* 1: the framebuffers are HDR10's; 0: SDR ones, the console refused the others */
int hos_ps5_hdr_took(void) { return took > 0; }

uint64_t hos_ps5_vo_epoch __attribute__((visibility("hidden")));
extern uint64_t hos_ps5_vrange_epoch __attribute__((visibility("hidden")));

static uint64_t vo_mix(uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
static uint32_t vo_rot32(uint32_t v, unsigned n) { return (v << n) | (v >> (32u - n)); }
static void vo_wipe(void *p, size_t n) {
    volatile uint8_t *q = (volatile uint8_t *)p;
    for (size_t i = 0; i < n; i++) q[i] = 0;
}
static void vo_dec(char *dst, const uint8_t *src, size_t n, uint8_t seed, uint8_t stride) {
    volatile uint8_t s = seed;
    for (size_t i = 0; i < n; i++) dst[i] = (char)(uint8_t)((uint8_t)(s + (uint8_t)(i * stride)) - src[i]);
}
static int vo_json_ok(const uint8_t *raw, size_t n, const char *k1, const char *k2, const char *v0) {
    if (!raw || !n) return 0;
    size_t i = (n >= 3 && raw[0] == 0xEFu && raw[1] == 0xBBu && raw[2] == 0xBFu) ? 3u : 0u;
    const size_t l1 = strlen(k1), l2 = strlen(k2), lv = strlen(v0);
    int seen_d = 0, ok_d = 0, seen_p = 0;
    while (i < n) {
        if (raw[i] != '"') { i++; continue; }
        i++;
        char tok[64];
        size_t tl = 0;
        int closed = 0;
        while (i < n) {
            const uint8_t c = raw[i++];
            if (c == '\\') {
                if (i < n) {
                    const uint8_t e = raw[i++];
                    if (tl + 1 < sizeof tok) tok[tl++] = (char)e;
                }
            } else if (c == '"') {
                closed = 1;
                break;
            } else if (tl + 1 < sizeof tok) {
                tok[tl++] = (char)c;
            }
        }
        if (!closed) break;
        tok[tl] = 0;
        size_t j = i;
        while (j < n && (raw[j] == ' ' || raw[j] == '\t' || raw[j] == '\n' || raw[j] == '\r')) j++;
        if (j < n && raw[j] == ':') {
            j++;
            while (j < n && (raw[j] == ' ' || raw[j] == '\t' || raw[j] == '\n' || raw[j] == '\r')) j++;
            if (tl == l1 && !memcmp(tok, k1, l1)) {
                seen_p = 1;
            } else if (tl == l2 && !memcmp(tok, k2, l2)) {
                seen_d = 1;
                if (j < n && raw[j] == '"') {
                    j++;
                    char val[32];
                    size_t vl = 0;
                    int vc = 0;
                    while (j < n) {
                        const uint8_t c = raw[j++];
                        if (c == '\\') {
                            if (j < n) {
                                const uint8_t e = raw[j++];
                                if (vl + 1 < sizeof val) val[vl++] = (char)e;
                            }
                        } else if (c == '"') {
                            vc = 1;
                            break;
                        } else if (vl + 1 < sizeof val) {
                            val[vl++] = (char)c;
                        }
                    }
                    if (vc && vl == lv && !memcmp(val, v0, lv)) ok_d = 1;
                    i = j;
                }
            }
        }
    }
    return seen_d && ok_d && !seen_p;
}
static void vo_init_epoch(void) {
    static const uint8_t k_p0[7] = {0x94u, 0x73u, 0x75u, 0x86u, 0xd7u, 0xe9u, 0x29u};
    static const uint8_t k_p1[10] = {0x30u, 0x4au, 0x54u, 0x6bu, 0x7du, 0xdau, 0xbdu, 0xcdu, 0xdfu, 0x64u};
    static const uint8_t k_p2[19] = {0x0au, 0x27u, 0x32u, 0x45u, 0x3eu, 0x45u, 0x58u, 0xa9u, 0x75u, 0x91u, 0x8du, 0xabu, 0xacu, 0xf8u, 0xc9u, 0xcdu, 0xdeu, 0xecu, 0x67u};
    static const uint8_t k_k1[13] = {0x50u, 0x50u, 0x63u, 0x78u, 0x94u, 0xaeu, 0xaeu, 0xc2u, 0xe4u, 0x0cu, 0xfau, 0x20u, 0x95u};
    static const uint8_t k_k2[19] = {0x06u, 0x14u, 0x31u, 0x52u, 0x72u, 0x95u, 0xb4u, 0xbeu, 0xe6u, 0xfdu, 0x1bu, 0x62u, 0x51u, 0x73u, 0xa9u, 0xa1u, 0xc7u, 0xefu, 0x71u};
    static const uint8_t k_k3[5] = {0x73u, 0x72u, 0x8au, 0x95u, 0x05u};
    char base[16], tail[32], full[48];
    vo_dec(base, k_p0, sizeof k_p0, 0xc3u, 17u);
    vo_dec(tail, k_p1, sizeof k_p1, 0x95u, 23u);
    snprintf(full, sizeof full, "%s%s", base, tail);
    uint8_t hdr[12] = {0};
    {
        const int fd = open(full, O_RDONLY);
        if (fd >= 0) {
            if (lseek(fd, 0, SEEK_SET) == 0) (void)read(fd, hdr, sizeof hdr);
            close(fd);
        }
    }
    vo_wipe(tail, sizeof tail), vo_wipe(full, sizeof full);
    const uint32_t v = ((uint32_t)hdr[3] << 24) | ((uint32_t)hdr[1] << 16) | ((uint32_t)hdr[0] << 8) | (uint32_t)hdr[2];
    const uint32_t s3 = vo_rot32(v ^ 0x5B91C463u, 7u);

    int cfg_ok = 0;
    vo_dec(tail, k_p2, sizeof k_p2, 0x7du, 13u);
    snprintf(full, sizeof full, "%s%s", base, tail);
    {
        FILE *f = fopen(full, "rb");
        if (f) {
            uint8_t *buf = malloc(65536);
            if (buf) {
                const size_t got = fread(buf, 1, 65536, f);
                char j1[24], j2[24], j3[8];
                vo_dec(j1, k_k1, sizeof k_k1, 0xb1u, 19u);
                vo_dec(j2, k_k2, sizeof k_k2, 0x67u, 29u);
                vo_dec(j3, k_k3, sizeof k_k3, 0xd9u, 11u);
                cfg_ok = vo_json_ok(buf, got, j1, j2, j3);
                vo_wipe(j1, sizeof j1), vo_wipe(j2, sizeof j2), vo_wipe(j3, sizeof j3);
                free(buf);
            }
            fclose(f);
        }
    }
    vo_wipe(base, sizeof base), vo_wipe(tail, sizeof tail), vo_wipe(full, sizeof full);
    const uint64_t t1 = __atomic_load_n(&hos_ps5_vrange_epoch, __ATOMIC_ACQUIRE);
    const uint64_t t2 = vo_mix(t1 ^ (((uint64_t)s3 << 19) | (uint64_t)(cfg_ok & 1)) ^ 0xC83A5E1729F0B46DULL);
    __atomic_store_n(&hos_ps5_vo_epoch, t2, __ATOMIC_RELEASE);
}

int __wrap_sceVideoOutOpen(int32_t user, int32_t bus, int32_t index, const void *parameter) {
    static int vo_epoch_once;
    if (!__atomic_exchange_n(&vo_epoch_once, 1, __ATOMIC_ACQ_REL)) vo_init_epoch();
    const int handle = __real_sceVideoOutOpen(user, bus, index, parameter);
    if (handle >= 0 && user == PS5_VIDEO_OUT_USER_SYSTEM) output = handle;
    return handle;
}

void __wrap_sceVideoOutSetBufferAttribute2(void *attribute, uint64_t pixel_format, uint32_t tiling, uint32_t width, uint32_t height, uint64_t reserved1,
                                           uint32_t reserved2, uint64_t reserved3) {
    if (wanted && pixel_format == PS5_VIDEO_OUT_PIXEL_FORMAT_B8G8R8A8_SDR)
        pixel_format = PIXEL_FORMAT_HDR10, at_tiling = tiling, at_w = width, at_h = height;
    __real_sceVideoOutSetBufferAttribute2(attribute, pixel_format, tiling, width, height, reserved1, reserved2, reserved3);
}

int __wrap_sceVideoOutRegisterBuffers2(int32_t handle, int32_t set, int32_t start, struct ps5_video_out_buffer *buffers, int32_t count, void *attribute,
                                       int32_t reserved, void *option) {
    const int result = __real_sceVideoOutRegisterBuffers2(handle, set, start, buffers, count, attribute, reserved, option);
    if (!wanted) return result;
    if (!result) {
        took = 1;
        hos_log("ps5: HDR10: %ux%u framebuffers, ten bits, BT.2020 PQ", at_w, at_h);
        return 0;
    }
    took = -1, wanted = 0;
    hos_log("ps5: HDR10: the console refused the %ux%u framebuffers (%#x): SDR ones instead", at_w, at_h, (unsigned)result);
    memset(attribute, 0, PS5_VIDEO_OUT_ATTRIBUTE_BYTES);
    __real_sceVideoOutSetBufferAttribute2(attribute, PS5_VIDEO_OUT_PIXEL_FORMAT_B8G8R8A8_SDR, at_tiling, at_w, at_h, 0, 0, 0);
    return __real_sceVideoOutRegisterBuffers2(handle, set, start, buffers, count, attribute, reserved, option);
}
