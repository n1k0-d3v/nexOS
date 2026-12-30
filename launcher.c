/* Блочный экран для Samsung Wave: рисует в /dev/fb0, читает сенсор. */
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <unistd.h>
#include "font8.h"

#define W 240
#define H 400
#define STONE 0x707682
#define CLAY  0x805438
#define MOSS  0x539442
#define AMBER 0xF2C14E

static uint32_t c[H][W];
static int press = -1, down, tx, ty, ndots, dots[200][2];
static char status[40] = "TAP THE SCREEN";

static const struct { int x, y, w, h; const char *name; uint32_t col; } btn[] = {
    {20, 80, 200, 60, "FILES", STONE},   {20, 148, 200, 60, "TERMINAL", STONE},
    {20, 216, 200, 60, "BROWSER", STONE}, {14, 320, 102, 40, "REBOOT", CLAY},
    {124, 320, 102, 40, "POWER", CLAY},
};
#define NBTN 5

static void fill(int x, int y, int w, int h, uint32_t col)
{
    int i, j;
    for (j = y; j < y + h; j++)
        for (i = x; i < x + w; i++)
            if (i >= 0 && j >= 0 && i < W && j < H)
                c[j][i] = col;
}

static uint32_t shade(uint32_t col, int d)
{
    uint32_t out = 0;
    int s, v;
    for (s = 0; s <= 16; s += 8) {
        v = (int)((col >> s) & 255) + d;
        out |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << s;
    }
    return out;
}

static void text(const char *s, int cx, int y, int k, uint32_t col)
{
    int x = cx - (int)strlen(s) * 4 * k, row, bit;
    for (; *s; s++, x += 8 * k)
        for (row = 0; row < 8; row++)
            for (bit = 0; bit < 8; bit++)
                if (fontdata_8x8[(unsigned char)*s * 8 + row] & (0x80 >> bit))
                    fill(x + bit * k, y + row * k, k, k, col);
}

static void block(int x, int y, int w, int h, uint32_t col)
{
    fill(x, y, w, h, 0);
    fill(x + 1, y + 1, w - 2, h - 2, shade(col, -45));
    fill(x + 1, y + 1, w - 4, h - 4, shade(col, 45));
    fill(x + 3, y + 3, w - 6, h - 6, col);
}

static void draw(void)
{
    int i, x, y;
    srand(7); /* одни и те же "блоки" при каждой перерисовке */
    fill(0, 0, W, H, 0x1B2340);
    for (x = 0; x < W; x += 8)
        for (y = 368; y < H; y += 8)
            fill(x, y, 8, 8, shade(y == 368 ? MOSS : CLAY, rand() % 36 - 18));
    block(0, 0, W, 28, STONE);
    text("BLOCKS", W / 2, 6, 2, 0xFFFFFF);
    /* проверка цветов: подписи должны совпадать с цветом */
    block(20, 36, 64, 32, 0xC00000);  text("RED", 52, 48, 1, 0xFFFFFF);
    block(88, 36, 64, 32, 0x00A000);  text("GREEN", 120, 48, 1, 0xFFFFFF);
    block(156, 36, 64, 32, 0x0000C0); text("BLUE", 188, 48, 1, 0xFFFFFF);
    for (i = 0; i < NBTN; i++) {
        block(btn[i].x, btn[i].y, btn[i].w, btn[i].h,
              down && press == i ? MOSS : btn[i].col);
        text(btn[i].name, btn[i].x + btn[i].w / 2,
             btn[i].y + btn[i].h / 2 - 8, 2, 0xFFFFFF);
    }
    text(status, W / 2, 294, 1, AMBER);
    text("USB 192.168.2.15", W / 2, 306, 1, 0x9AA4C8);
    for (i = 0; i < ndots && i < 200; i++)
        fill(dots[i][0] - 2, dots[i][1] - 2, 4, 4, AMBER);
}

static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;
static uint8_t *mem;
static int fb;

static uint32_t channel(uint32_t v, struct fb_bitfield f)
{
    return (v >> (8 - f.length)) << f.offset;
}

static void present(void)
{
    unsigned x, y;
    for (y = 0; y < var.yres; y++) {
        uint8_t *row = mem + (y + var.yoffset) * fix.line_length
                       + var.xoffset * var.bits_per_pixel / 8;
        for (x = 0; x < var.xres; x++) {
            uint32_t p = c[y * H / var.yres][x * W / var.xres];
            uint32_t v = channel((p >> 16) & 255, var.red)
                       | channel((p >> 8) & 255, var.green)
                       | channel(p & 255, var.blue);
            if (var.transp.length)
                v |= ((1u << var.transp.length) - 1) << var.transp.offset;
            if (var.bits_per_pixel == 32)
                ((uint32_t *)row)[x] = v;
            else
                ((uint16_t *)row)[x] = v;
        }
    }
    ioctl(fb, FBIOPAN_DISPLAY, &var);
}

static int hit(int x, int y)
{
    int i;
    for (i = 0; i < NBTN; i++)
        if (x >= btn[i].x && x < btn[i].x + btn[i].w &&
            y >= btn[i].y && y < btn[i].y + btn[i].h)
            return i;
    return -1;
}

static void touch(int now)
{
    if (now) {
        if (!down)
            press = hit(tx, ty);
        dots[ndots % 200][0] = tx;
        dots[ndots % 200][1] = ty;
        ndots++;
        snprintf(status, sizeof status, "TOUCH %d %d", tx, ty);
    } else if (down && press >= 0 && hit(tx, ty) == press) {
        if (press >= 3) {
            sync();
            reboot(press == 3 ? RB_AUTOBOOT : RB_POWER_OFF);
        }
        snprintf(status, sizeof status, "%s: SOON", btn[press].name);
    }
    down = now;
}

int main(void)
{
    struct input_event e;
    struct input_absinfo ax, ay;
    char path[32], name[64];
    int i, ts = -1, x = -1, y = 0, p = 0, got = 0, fx = 0, fy = 0, fp = 0;

    fb = open("/dev/fb0", O_RDWR);
    if (fb < 0 || ioctl(fb, FBIOGET_VSCREENINFO, &var) ||
        ioctl(fb, FBIOGET_FSCREENINFO, &fix)) {
        perror("fb0");
        return 1;
    }
    mem = mmap(0, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
    if (mem == MAP_FAILED) {
        perror("mmap");
        return 1;
    }
    ioctl(open("/dev/tty0", O_RDWR), KDSETMODE, KD_GRAPHICS);

    for (i = 0; i < 16 && ts < 0; i++) {
        int fd;
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        fd = open(path, O_RDONLY);
        memset(name, 0, sizeof name);
        if (fd >= 0 && ioctl(fd, EVIOCGNAME(sizeof name - 1), name) > 0 &&
            strstr(name, "ts_input"))
            ts = fd;
        else if (fd >= 0)
            close(fd);
    }
    if (ts < 0 || ioctl(ts, EVIOCGABS(ABS_MT_POSITION_X), &ax) ||
        ioctl(ts, EVIOCGABS(ABS_MT_POSITION_Y), &ay)) {
        strcpy(status, "NO TOUCHSCREEN");
        draw();
        present();
        for (;;)
            pause();
    }
    draw();
    present();

    while (read(ts, &e, sizeof e) == sizeof e) {
        if (e.type == EV_ABS && e.code == ABS_MT_POSITION_X) x = e.value;
        if (e.type == EV_ABS && e.code == ABS_MT_POSITION_Y) y = e.value;
        if (e.type == EV_ABS && e.code == ABS_MT_PRESSURE)   p = e.value;
        if (e.type != EV_SYN)
            continue;
        if (e.code == SYN_MT_REPORT) {
            if (!got && x >= 0) { fx = x; fy = y; fp = p; got = 1; }
            x = -1;
            p = 0;
        } else if (e.code == SYN_REPORT) {
            if (got && fp > 0) {
                tx = fx * W / (ax.maximum + 1);
                ty = fy * H / (ay.maximum + 1);
            }
            touch(got && fp > 0);
            got = 0;
            draw();
            present();
        }
    }
    return 1;
}
