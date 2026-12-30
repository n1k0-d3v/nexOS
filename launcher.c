/* Блочный лаунчер для Samsung Wave: рабочий стол, шторка, настройки, файлы. */
#include <dirent.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/reboot.h>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#include "font8.h"

#define W 240
#define H 400
#define STONE 0x707682
#define CLAY  0x805438
#define MOSS  0x539442
#define AMBER 0xF2C14E
#define DARK  0x1B2340
#define WHITE 0xFFFFFF

enum { HOME, SETTINGS, FILES, WIFI, KEYS };
enum { A_OPEN, A_SOON, A_BACK, A_HOME, A_DIM, A_LIT, A_VIBRO, A_REBOOT, A_OFF, A_ENTRY, A_PAGE,
       A_SCAN, A_NET, A_KEY, A_SHIFT, A_DEL, A_OK };

static uint32_t c[H][W];
static int view = HOME, shade, page, nhits, nnames;
static char cwd[1024] = "/", note[64], names[256][64], bl[300];
static struct { int x, y, w, h, act, arg; } hits[64];

static void fill(int x, int y, int w, int h, uint32_t col)
{
    int i, j;
    for (j = y < 0 ? 0 : y; j < y + h && j < H; j++)
        for (i = x < 0 ? 0 : x; i < x + w && i < W; i++)
            c[j][i] = col;
}

static uint32_t tone(uint32_t col, int d)
{
    uint32_t out = 0;
    int s, v;
    for (s = 0; s <= 16; s += 8) {
        v = (int)((col >> s) & 255) + d;
        out |= (uint32_t)(v < 0 ? 0 : v > 255 ? 255 : v) << s;
    }
    return out;
}

static void text(const char *s, int x, int y, uint32_t col)
{
    int row, bit;
    for (; *s && x < W - 7; s++, x += 8)
        for (row = 0; row < 8; row++)
            for (bit = 0; bit < 8; bit++)
                if (fontdata_8x8[(unsigned char)*s * 8 + row] & (0x80 >> bit))
                    fill(x + bit, y + row, 1, 1, col);
}

static void mid(const char *s, int cx, int y, uint32_t col)
{
    text(s, cx - (int)strlen(s) * 4, y, col);
}

static void block(int x, int y, int w, int h, uint32_t col)
{
    fill(x, y, w, h, 0);
    fill(x + 1, y + 1, w - 2, h - 2, tone(col, -45));
    fill(x + 1, y + 1, w - 4, h - 4, tone(col, 45));
    fill(x + 3, y + 3, w - 6, h - 6, col);
}

static void hit(int x, int y, int w, int h, int act, int arg)
{
    if (nhits < 64) {
        hits[nhits].x = x; hits[nhits].y = y; hits[nhits].w = w;
        hits[nhits].h = h; hits[nhits].act = act; hits[nhits].arg = arg;
        nhits++;
    }
}

static void button(int x, int y, int w, int h, uint32_t col, const char *s, int act, int arg)
{
    block(x, y, w, h, col);
    mid(s, x + w / 2, y + h / 2 - 4, WHITE);
    hit(x, y, w, h, act, arg);
}

static int read_num(const char *path)
{
    FILE *f = fopen(path, "r");
    int v = -1;
    if (f) {
        if (fscanf(f, "%d", &v) != 1) v = -1;
        fclose(f);
    }
    return v;
}

static void write_num(const char *path, int v)
{
    FILE *f = fopen(path, "w");
    if (f) { fprintf(f, "%d\n", v); fclose(f); }
}

static int brightness(int step) /* меняет на step пятых и возвращает проценты */
{
    char p[340];
    int max, cur;
    snprintf(p, sizeof p, "%s/max_brightness", bl);
    max = read_num(p);
    snprintf(p, sizeof p, "%s/brightness", bl);
    cur = read_num(p);
    if (max <= 0 || cur < 0) return -1;
    if (step) {
        cur += step * max / 5;
        if (cur < max / 5) cur = max / 5;
        if (cur > max) cur = max;
        write_num(p, cur);
    }
    return cur * 100 / max;
}

static void find_backlight(void)
{
    DIR *d = opendir("/sys/class/backlight");
    struct dirent *e;
    while (d && (e = readdir(d)))
        if (e->d_name[0] != '.') {
            snprintf(bl, sizeof bl, "/sys/class/backlight/%s", e->d_name);
            break;
        }
    if (d) closedir(d);
}

static int by_name(const void *a, const void *b) { return strcmp(a, b); }

static void load_dir(void)
{
    DIR *d = opendir(cwd);
    struct dirent *e;
    struct stat st;
    char p[1300];
    nnames = page = 0;
    while (d && (e = readdir(d)) && nnames < 256) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        snprintf(p, sizeof p, "%s%s", cwd, e->d_name);
        snprintf(names[nnames++], 64, "%.62s%s", e->d_name,
                 !stat(p, &st) && S_ISDIR(st.st_mode) ? "/" : "");
    }
    if (d) closedir(d);
    qsort(names, nnames, 64, by_name);
}

static void app(int i, const char *s, uint32_t col, int act, int arg)
{
    int x = 10 + i * 58, y = 40;
    block(x, y, 46, 46, col);
    if (i == 0) {          /* папка */
        fill(x + 9, y + 12, 12, 5, tone(AMBER, -50));
        fill(x + 9, y + 17, 28, 18, AMBER);
    } else if (i == 1) {   /* ползунки настроек */
        int k;
        for (k = 0; k < 3; k++) {
            fill(x + 9, y + 13 + k * 9, 28, 3, DARK);
            fill(x + 13 + (k * 7) % 17, y + 11 + k * 9, 6, 7, WHITE);
        }
    } else if (i == 2) {   /* приглашение терминала */
        text(">_", x + 15, y + 19, 0x78FF78);
    } else {               /* глобус из блоков */
        fill(x + 10, y + 10, 26, 26, 0x4287C8);
        fill(x + 13, y + 13, 10, 8, MOSS);
        fill(x + 24, y + 22, 9, 11, MOSS);
    }
    mid(s, x + 23, y + 51, WHITE);
    hit(x, y, 46, 62, act, arg);
}

static void draw_settings(void)
{
    char s[64], k[64];
    FILE *f;
    long kb = 0, v;
    struct utsname u;
    int b = brightness(0), up = 0;
    text("Settings", 8, 26, AMBER);
    if (b >= 0) snprintf(s, sizeof s, "Brightness %d%%", b);
    else strcpy(s, "Brightness n/a");
    block(4, 40, 232, 34, STONE); text(s, 12, 53, WHITE);
    button(164, 44, 32, 26, CLAY, "-", A_DIM, 0);
    button(200, 44, 32, 26, CLAY, "+", A_LIT, 0);
    snprintf(s, sizeof s, "Battery  %d%%", read_num("/sys/class/power_supply/battery/capacity"));
    text(s, 12, 86, WHITE);
    f = fopen("/proc/meminfo", "r");
    while (f && fscanf(f, "%63s %ld %*[^\n]", k, &v) == 2)
        if (!strcmp(k, "MemFree:")) kb = v;
    if (f) fclose(f);
    snprintf(s, sizeof s, "Free RAM %ld MB", kb / 1024);
    text(s, 12, 104, WHITE);
    if (!uname(&u)) { snprintf(s, sizeof s, "Linux    %.18s", u.release); text(s, 12, 122, WHITE); }
    f = fopen("/proc/uptime", "r");
    if (f) { if (fscanf(f, "%d", &up) != 1) up = 0; fclose(f); }
    snprintf(s, sizeof s, "Uptime   %d min", up / 60);
    text(s, 12, 140, WHITE);
    text("USB      192.168.2.15", 12, 158, WHITE);
    button(4, 180, 232, 32, STONE, "Test vibration", A_VIBRO, 0);
    button(4, 216, 232, 32, CLAY, "Reboot", A_REBOOT, 0);
    button(4, 252, 232, 32, CLAY, "Power off", A_OFF, 0);
    button(4, 290, 232, 32, MOSS, "Wi-Fi", A_OPEN, WIFI);
}

static char nets[9][33], ssid[33], pass[64], wifi_info[48];
static int secured[9], nnets, layout; /* 0 строчные, 1 заглавные, 2 знаки */
static const char *keys[3][4] = {
    {"1234567890", "qwertyuiop", "asdfghjkl@", "zxcvbnm._-"},
    {"1234567890", "QWERTYUIOP", "ASDFGHJKL@", "ZXCVBNM._-"},
    {"!\"#$%&'()*", "+,/:;<=>?@", "[\\]^`{|}~ ", "_-.       "},
};

static void draw(void);
static void present(void);

static void busy(const char *msg)
{
    snprintf(note, sizeof note, "%s", msg);
    draw();
    present();
}

static void wifi_status(void)
{
    char line[128], state[24] = "off", ip[20] = "";
    FILE *f = popen("/tmp/wifi/wpa_cli -p /tmp/wpa status 2>/dev/null", "r");
    while (f && fgets(line, sizeof line, f)) {
        sscanf(line, "wpa_state=%23s", state);
        sscanf(line, "ip_address=%19s", ip);
    }
    if (f) pclose(f);
    snprintf(wifi_info, sizeof wifi_info, "%.12s %s", state, ip);
}

static void wifi_scan(void)
{
    char line[256];
    FILE *f;
    int i;
    if (access("/tmp/wifi/wifi.sh", F_OK)) { busy("Run send.sh on PC"); return; }
    busy("Scanning...");
    if (system("sh /tmp/wifi/wifi.sh on")) { busy("Wi-Fi did not start"); return; }
    f = popen("cd /tmp/wifi; ./wpa_cli -p /tmp/wpa scan >/dev/null; sleep 4;"
              "./wpa_cli -p /tmp/wpa scan_results", "r");
    nnets = 0;
    while (f && fgets(line, sizeof line, f) && nnets < 9) {
        char *col[5], *q = line;
        line[strcspn(line, "\n")] = 0;
        for (i = 0; i < 5 && q; i++) col[i] = strsep(&q, "\t");
        if (i < 5 || !col[4][0]) continue;
        for (i = 0; i < nnets && strncmp(nets[i], col[4], 32); i++) ;
        if (i < nnets) continue;
        snprintf(nets[nnets], 33, "%s", col[4]);
        secured[nnets++] = strstr(col[3], "WPA") != NULL;
    }
    if (f) pclose(f);
    snprintf(note, sizeof note, "%d networks", nnets);
    wifi_status();
}

static void wifi_connect(int secure)
{
    FILE *f = fopen("/tmp/wpa.conf", "w");
    const char *q;
    if (!f) return;
    fprintf(f, "ctrl_interface=/tmp/wpa\nnetwork={\n ssid=");
    for (q = ssid; *q; q++) fprintf(f, "%02x", (unsigned char)*q);
    if (secure) fprintf(f, "\n psk=\"%s\"\n}\n", pass);
    else fprintf(f, "\n key_mgmt=NONE\n}\n");
    fclose(f);
    view = WIFI;
    busy("Connecting...");
    system("sh /tmp/wifi/wifi.sh connect");
    sleep(6);
    wifi_status();
    busy("Tap status to refresh");
}

static void draw_keys(void)
{
    int r, k, len = strlen(pass);
    char ch[2] = {0, 0};
    text(ssid, 8, 26, AMBER);
    text("Password:", 8, 46, WHITE);
    block(4, 58, 232, 24, DARK);
    text(len > 27 ? pass + len - 27 : pass, 10, 66, WHITE);
    for (r = 0; r < 4; r++)
        for (k = 0; k < 10; k++) {
            ch[0] = keys[layout][r][k];
            button(k * 24, 110 + r * 36, 24, 36, STONE, ch, A_KEY, ch[0]);
        }
    button(2, 260, 76, 34, CLAY, layout == 0 ? "ABC" : layout == 1 ? "#+=" : "abc", A_SHIFT, 0);
    button(82, 260, 76, 34, CLAY, "Delete", A_DEL, 0);
    button(162, 260, 76, 34, MOSS, "Join", A_OK, 0);
}

static void draw(void)
{
    char s[32];
    time_t t = time(NULL);
    int x, y, i;
    nhits = 0;
    srand(7);
    fill(0, 0, W, H, DARK);
    if (view == HOME) {
        for (i = 0; i < 40; i++)
            fill(rand() % 60 * 4, 120 + rand() % 50 * 4, 2, 2, 0x9AA4C8);
        for (x = 0; x < W; x += 8)
            for (y = 320; y < 372; y += 8)
                fill(x, y, 8, 8, tone(y == 320 ? MOSS : CLAY, rand() % 36 - 18));
        app(0, "Files", STONE, A_OPEN, FILES);
        app(1, "Settings", STONE, A_OPEN, SETTINGS);
        app(2, "Term", 0x202028, A_SOON, 0);
        app(3, "Web", STONE, A_SOON, 0);
    } else if (view == SETTINGS) {
        draw_settings();
    } else if (view == WIFI) {
        text("Wi-Fi", 8, 26, AMBER);
        button(4, 40, 232, 30, MOSS, "Turn on / Scan", A_SCAN, 0);
        for (i = 0; i < nnets; i++) {
            y = 74 + i * 28;
            block(4, y, 232, 28, STONE);
            text(nets[i], 12, y + 10, WHITE);
            if (secured[i]) text("*", 218, y + 10, AMBER);
            hit(4, y, 232, 28, A_NET, i);
        }
        mid(wifi_info, W / 2, 338, WHITE);
        hit(0, 328, W, 26, A_NET, -1);
    } else if (view == KEYS) {
        draw_keys();
    } else {
        text(strlen(cwd) > 28 ? cwd + strlen(cwd) - 28 : cwd, 8, 26, AMBER);
        for (i = 0; i < 11 && page + i < nnames; i++) {
            const char *n = names[page + i];
            y = 40 + i * 25;
            block(2, y, 236, 25, n[strlen(n) - 1] == '/' ? MOSS : STONE);
            text(n, 10, y + 9, WHITE);
            hit(2, y, 236, 25, A_ENTRY, page + i);
        }
        button(2, 320, 116, 28, CLAY, "Prev", A_PAGE, -11);
        button(122, 320, 116, 28, CLAY, "Next", A_PAGE, 11);
    }
    mid(note, W / 2, 358, AMBER);
    fill(0, 372, W, 28, 0x10152A);
    button(20, 374, 90, 24, STONE, "< Back", A_BACK, 0);
    button(130, 374, 90, 24, STONE, "Home", A_HOME, 0);
    fill(0, 0, W, 20, 0x10152A);
    strftime(s, sizeof s, "%H:%M", localtime(&t));
    text(s, 6, 6, WHITE);
    snprintf(s, sizeof s, "%d%%", read_num("/sys/class/power_supply/battery/capacity"));
    text(s, W - 6 - 8 * (int)strlen(s), 6, WHITE);
    mid("v", W / 2, 6, 0x9AA4C8);
    if (shade) {
        nhits = 0;
        fill(0, 20, W, 150, 0x10152A);
        button(8, 30, 70, 52, STONE, "Dim", A_DIM, 0);
        button(85, 30, 70, 52, STONE, "Light", A_LIT, 0);
        button(162, 30, 70, 52, STONE, "Vibro", A_VIBRO, 0);
        button(8, 90, 70, 52, STONE, "Setup", A_OPEN, SETTINGS);
        button(85, 90, 70, 52, CLAY, "Reboot", A_REBOOT, 0);
        button(162, 90, 70, 52, CLAY, "Off", A_OFF, 0);
        mid("swipe up to close", W / 2, 154, 0x9AA4C8);
        fill(0, 170, W, 2, AMBER);
    }
}

static void act(int a, int arg)
{
    char p[1200], *q;
    struct stat st;
    note[0] = 0;
    if (a == A_OPEN) { view = arg; shade = 0; if (arg == FILES) load_dir(); }
    else if (a == A_SOON) strcpy(note, "Coming soon");
    else if (a == A_HOME) view = HOME;
    else if (a == A_BACK) {
        if (view == FILES && strcmp(cwd, "/")) {
            cwd[strlen(cwd) - 1] = 0;
            q = strrchr(cwd, '/');
            q[1] = 0;
            load_dir();
        } else if (view == KEYS) view = WIFI;
        else if (view == WIFI) view = SETTINGS;
        else view = HOME;
    }
    else if (a == A_SCAN) wifi_scan();
    else if (a == A_NET && arg < 0) wifi_status();
    else if (a == A_NET) {
        strcpy(ssid, nets[arg]);
        pass[0] = 0;
        if (secured[arg]) view = KEYS;
        else wifi_connect(0);
    }
    else if (a == A_KEY) {
        int len = strlen(pass);
        if (len < 63) { pass[len] = arg; pass[len + 1] = 0; }
    }
    else if (a == A_SHIFT) layout = (layout + 1) % 3;
    else if (a == A_DEL) { if (pass[0]) pass[strlen(pass) - 1] = 0; }
    else if (a == A_OK) {
        if (strlen(pass) < 8) strcpy(note, "At least 8 characters");
        else wifi_connect(1);
    }
    else if (a == A_DIM) brightness(-1);
    else if (a == A_LIT) brightness(1);
    else if (a == A_VIBRO) write_num("/sys/class/timed_output/vibrator/enable", 150);
    else if (a == A_REBOOT) { sync(); reboot(RB_AUTOBOOT); }
    else if (a == A_OFF) { sync(); reboot(RB_POWER_OFF); }
    else if (a == A_PAGE) { if (page + arg >= 0 && page + arg < nnames) page += arg; }
    else if (a == A_ENTRY) {
        const char *n = names[arg];
        if (n[strlen(n) - 1] == '/') {
            if (strlen(cwd) + strlen(n) < sizeof cwd) { strcat(cwd, n); load_dir(); }
        } else {
            snprintf(p, sizeof p, "%s%s", cwd, n);
            if (!stat(p, &st)) snprintf(note, sizeof note, "%.14s: %ld bytes", n, (long)st.st_size);
        }
    }
}

static struct fb_var_screeninfo var;
static struct fb_fix_screeninfo fix;
static uint8_t *mem;
static int fb;

static uint32_t channel(uint32_t v, struct fb_bitfield f) { return (v >> (8 - f.length)) << f.offset; }

static void present(void)
{
    unsigned x, y;
    for (y = 0; y < var.yres; y++) {
        uint8_t *row = mem + (y + var.yoffset) * fix.line_length + var.xoffset * var.bits_per_pixel / 8;
        for (x = 0; x < var.xres; x++) {
            uint32_t p = c[y * H / var.yres][x * W / var.xres];
            uint32_t v = channel((p >> 16) & 255, var.red) | channel((p >> 8) & 255, var.green)
                       | channel(p & 255, var.blue);
            if (var.transp.length) v |= ((1u << var.transp.length) - 1) << var.transp.offset;
            if (var.bits_per_pixel == 32) ((uint32_t *)row)[x] = v;
            else ((uint16_t *)row)[x] = v;
        }
    }
    ioctl(fb, FBIOPAN_DISPLAY, &var);
}

int main(void)
{
    struct input_event e;
    struct input_absinfo ax, ay;
    struct pollfd pf;
    char path[32], name[64];
    int i, ts = -1, x = -1, y = 0, p = 0, got = 0, fx = 0, fy = 0, fp = 0;
    int down = 0, sx = 0, sy = 0, tx = 0, ty = 0;

    fb = open("/dev/fb0", O_RDWR);
    if (fb < 0 || ioctl(fb, FBIOGET_VSCREENINFO, &var) || ioctl(fb, FBIOGET_FSCREENINFO, &fix))
        return 1;
    mem = mmap(0, fix.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fb, 0);
    if (mem == MAP_FAILED) return 1;
    ioctl(open("/dev/tty0", O_RDWR), KDSETMODE, KD_GRAPHICS);
    for (i = 0; i < 16 && ts < 0; i++) {
        int fd;
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        fd = open(path, O_RDONLY);
        memset(name, 0, sizeof name);
        if (fd >= 0 && ioctl(fd, EVIOCGNAME(sizeof name - 1), name) > 0 && strstr(name, "ts_input"))
            ts = fd;
        else if (fd >= 0) close(fd);
    }
    if (ts < 0 || ioctl(ts, EVIOCGABS(ABS_MT_POSITION_X), &ax) || ioctl(ts, EVIOCGABS(ABS_MT_POSITION_Y), &ay))
        return 1;
    find_backlight();
    draw();
    present();
    pf.fd = ts;
    pf.events = POLLIN;
    for (;;) {
        if (poll(&pf, 1, 10000) == 0) { draw(); present(); continue; } /* часы */
        if (read(ts, &e, sizeof e) != sizeof e) return 1;
        if (e.type == EV_ABS && e.code == ABS_MT_POSITION_X) x = e.value;
        if (e.type == EV_ABS && e.code == ABS_MT_POSITION_Y) y = e.value;
        if (e.type == EV_ABS && e.code == ABS_MT_PRESSURE) p = e.value;
        if (e.type != EV_SYN) continue;
        if (e.code == SYN_MT_REPORT) {
            if (!got && x >= 0) { fx = x; fy = y; fp = p; got = 1; }
            x = -1;
            p = 0;
        } else if (e.code == SYN_REPORT) {
            int now = got && fp > 0;
            got = 0;
            if (now) {
                tx = fx * W / (ax.maximum + 1);
                ty = fy * H / (ay.maximum + 1);
                if (!down) { sx = tx; sy = ty; }
            } else if (down) {
                if (sy < 30 && ty - sy > 40) shade = 1;
                else if (shade && sy - ty > 40) shade = 0;
                else if (abs(tx - sx) < 15 && abs(ty - sy) < 15) {
                    for (i = nhits - 1; i >= 0; i--)
                        if (tx >= hits[i].x && tx < hits[i].x + hits[i].w &&
                            ty >= hits[i].y && ty < hits[i].y + hits[i].h) {
                            act(hits[i].act, hits[i].arg);
                            break;
                        }
                    if (i < 0 && ty > 170) shade = 0;
                }
                draw();
                present();
            }
            down = now;
        }
    }
}
