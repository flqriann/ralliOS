#include "splash_logo.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

static uint32_t pack_pixel(const struct fb_var_screeninfo *v, uint8_t r, uint8_t g, uint8_t b)
{
    uint32_t rv = (uint32_t)(r >> (8 - v->red.length)) << v->red.offset;
    uint32_t gv = (uint32_t)(g >> (8 - v->green.length)) << v->green.offset;
    uint32_t bv = (uint32_t)(b >> (8 - v->blue.length)) << v->blue.offset;
    uint32_t av = v->transp.length ? (((1u << v->transp.length) - 1u) << v->transp.offset) : 0u;
    return rv | gv | bv | av;
}

static void put_pixel(uint8_t *dst, unsigned bpp, uint32_t px)
{
    if (bpp == 32) {
        *(uint32_t *)dst = px;
    } else if (bpp == 16) {
        *(uint16_t *)dst = (uint16_t)px;
    } else if (bpp == 24) {
        dst[0] = (uint8_t)(px & 0xffu);
        dst[1] = (uint8_t)((px >> 8) & 0xffu);
        dst[2] = (uint8_t)((px >> 16) & 0xffu);
    }
}

int main(int argc, char **argv)
{
    const int clear_only = (argc > 1 && strcmp(argv[1], "--clear") == 0);

    int fd = -1;
    // Maximal 1 s warten, falls vc4-fbdev gerade noch initialisiert
    for (int i = 0; i < (clear_only ? 1 : 100); ++i) {
        fd = open("/dev/fb0", O_RDWR);
        if (fd >= 0)
            break;
        struct timespec ts = { 0, 10 * 1000 * 1000 };
        nanosleep(&ts, NULL);
    }
    if (fd < 0)
        return 0;

    // Ausgang beim Start sicher aktivieren (kein Energiespar-/Blanking-Zustand)
    if (!clear_only)
        ioctl(fd, FBIOBLANK, FB_BLANK_UNBLANK);

    struct fb_fix_screeninfo finfo;
    struct fb_var_screeninfo vinfo;
    if (ioctl(fd, FBIOGET_FSCREENINFO, &finfo) < 0 || ioctl(fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        close(fd);
        return 0;
    }

    const unsigned bpp = vinfo.bits_per_pixel;
    if (bpp != 32 && bpp != 24 && bpp != 16) {
        close(fd);
        return 0;
    }

    const size_t map_len = finfo.smem_len ? (size_t)finfo.smem_len : (size_t)finfo.line_length * vinfo.yres_virtual;
    uint8_t *fb = mmap(NULL, map_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (fb == MAP_FAILED) {
        close(fd);
        return 0;
    }

    if (clear_only) {
        // Reines Schwarz (#000000) ohne HDMI abzuschalten (vermeidet blauen No-Signal-Screen)
        memset(fb, 0, map_len);
        msync(fb, map_len, MS_SYNC);
        munmap(fb, map_len);
        close(fd);
        return 0;
    }

    const unsigned xres = vinfo.xres;
    const unsigned yres = vinfo.yres;
    const unsigned stride = finfo.line_length;
    const unsigned bytes_pp = bpp / 8;

    // 1. Kompletten Bildschirm mit Theme.bg (#020303) fuellen
    const uint32_t bg_px = pack_pixel(&vinfo, SPLASH_BG_R, SPLASH_BG_G, SPLASH_BG_B);
    for (unsigned y = 0; y < yres; ++y) {
        uint8_t *row = fb + (size_t)(y + vinfo.yoffset) * stride + (size_t)vinfo.xoffset * bytes_pp;
        if (bpp == 32) {
            uint32_t *p = (uint32_t *)row;
            for (unsigned x = 0; x < xres; ++x)
                p[x] = bg_px;
        } else if (bpp == 16) {
            uint16_t *p = (uint16_t *)row;
            for (unsigned x = 0; x < xres; ++x)
                p[x] = (uint16_t)bg_px;
        } else {
            for (unsigned x = 0; x < xres; ++x)
                put_pixel(row + (size_t)x * 3, 24, bg_px);
        }
    }

    // 2. Exaktes Ralliart-Logo einblenden (pixelgleich zu BootSplash.qml bei 1024x600)
    int ox = (xres == SPLASH_REF_W && yres == SPLASH_REF_H)
                 ? SPLASH_LOGO_X
                 : ((int)xres - SPLASH_LOGO_W) / 2;
    int oy = (xres == SPLASH_REF_W && yres == SPLASH_REF_H)
                 ? SPLASH_LOGO_Y
                 : ((int)yres - SPLASH_LOGO_H) / 2;

    int lx = 0, ly = 0;
    for (size_t i = 0; i + 3 < SPLASH_RLE_LEN && ly < SPLASH_LOGO_H; i += 4) {
        unsigned cnt = kSplashLogoRle[i];
        const uint32_t px = pack_pixel(&vinfo, kSplashLogoRle[i + 1], kSplashLogoRle[i + 2], kSplashLogoRle[i + 3]);
        while (cnt-- > 0 && ly < SPLASH_LOGO_H) {
            const int dx = ox + lx;
            const int dy = oy + ly;
            if (dx >= 0 && dx < (int)xres && dy >= 0 && dy < (int)yres) {
                uint8_t *dst = fb + (size_t)((unsigned)dy + vinfo.yoffset) * stride
                               + (size_t)((unsigned)dx + vinfo.xoffset) * bytes_pp;
                put_pixel(dst, bpp, px);
            }
            if (++lx >= SPLASH_LOGO_W) {
                lx = 0;
                ++ly;
            }
        }
    }

    msync(fb, map_len, MS_SYNC);
    ioctl(fd, FBIOPAN_DISPLAY, &vinfo);
    munmap(fb, map_len);
    close(fd);
    return 0;
}
