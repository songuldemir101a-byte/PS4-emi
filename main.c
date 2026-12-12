// PS4 tarzi PSP launcher - PSPSDK
#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <psprtc.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

PSP_MODULE_INFO("PS4UI", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(PSP_THREAD_ATTR_USER);
PSP_HEAP_SIZE_KB(-1024);

#define SCR_W 480
#define SCR_H 272
#define BUF_W 512
#define FB_SIZE (BUF_W * SCR_H * 4)
#define VRAM_BASE 0x04000000
#define MAX_APPS 48

typedef unsigned int u32;
typedef unsigned char u8;
typedef unsigned short u16;

typedef struct { int w, h; u32 *px; } Img;
typedef struct { char title[40]; char path[256]; int is_iso; Img *icon; } App;

static App apps[MAX_APPS];
static int app_count = 0;
static int draw_off = 0, show_off = FB_SIZE;
static char status[64] = "";

/* ---------- cikis callback ---------- */
static int exit_cb(int a, int b, void *c) { sceKernelExitGame(); return 0; }
static int cb_thread(SceSize args, void *argp) {
    int id = sceKernelCreateCallback("exit", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}
static void setup_callbacks(void) {
    int t = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);
}

/* ---------- cizim ---------- */
static inline u32 *fb(void) { return (u32 *)(0x44000000 + draw_off); }
#define RGB(r, g, b) (0xFF000000u | ((b) << 16) | ((g) << 8) | (r))

static void rect(int x, int y, int w, int h, u32 c) {
    u32 *v = fb();
    for (int j = y; j < y + h; j++) {
        if (j < 0 || j >= SCR_H) continue;
        for (int i = x; i < x + w; i++)
            if (i >= 0 && i < SCR_W) v[j * BUF_W + i] = c;
    }
}

static void background(void) {
    u32 *v = fb();
    for (int y = 0; y < SCR_H; y++) {
        int r = 5 + y / 12, g = 25 + y / 3, b = 70 + y / 1;
        if (b > 255) b = 255;
        u32 c = RGB(r, g, b);
        for (int x = 0; x < SCR_W; x++) v[y * BUF_W + x] = c;
    }
}

static void blit(Img *im, int x, int y, int w, int h) {
    u32 *v = fb();
    for (int j = 0; j < h; j++) {
        int dy = y + j;
        if (dy < 0 || dy >= SCR_H) continue;
        int sy = j * im->h / h;
        for (int i = 0; i < w; i++) {
            int dx = x + i;
            if (dx < 0 || dx >= SCR_W) continue;
            v[dy * BUF_W + dx] = im->px[sy * im->w + i * im->w / w] | 0xFF000000u;
        }
    }
}

static void text(int x, int y, u32 col, const char *s) {
    pspDebugScreenSetOffset(draw_off);
    pspDebugScreenSetXY(x / 8, y / 8);
    pspDebugScreenSetTextColor(col);
    pspDebugScreenPuts(s);
}
static void text_center(int cx, int y, u32 col, const char *s) {
    text(cx - (int)strlen(s) * 4, y, col, s);
}

/* ---------- PNG (bellekten) ---------- */
typedef struct { const u8 *d; size_t pos, len; } Mem;
static void mem_read(png_structp p, png_bytep out, png_size_t n) {
    Mem *m = (Mem *)png_get_io_ptr(p);
    if (m->pos + n > m->len) png_error(p, "eof");
    memcpy(out, m->d + m->pos, n);
    m->pos += n;
}

static Img *load_png(const u8 *buf, size_t len) {
    if (len < 8 || png_sig_cmp((png_bytep)buf, 0, 8)) return NULL;
    png_structp p = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    if (!p) return NULL;
    png_infop info = png_create_info_struct(p);
    Img *volatile img = NULL;
    png_bytep *volatile rows = NULL;
    if (!info || setjmp(png_jmpbuf(p))) {
        png_destroy_read_struct(&p, &info, NULL);
        if (img) { free(img->px); free(img); }
        free(rows);
        return NULL;
    }
    Mem m = { buf, 0, len };
    png_set_read_fn(p, &m, mem_read);
    png_read_info(p, info);
    int w = png_get_image_width(p, info), h = png_get_image_height(p, info);
    int ct = png_get_color_type(p, info), bd = png_get_bit_depth(p, info);
    if (bd == 16) png_set_strip_16(p);
    if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(p);
    if (ct == PNG_COLOR_TYPE_GRAY || ct == PNG_COLOR_TYPE_GRAY_ALPHA) png_set_gray_to_rgb(p);
    if (png_get_valid(p, info, PNG_INFO_tRNS)) png_set_tRNS_to_alpha(p);
    png_set_filler(p, 0xFF, PNG_FILLER_AFTER);
    png_read_update_info(p, info);
    img = (Img *)malloc(sizeof(Img));
    img->w = w; img->h = h;
    img->px = (u32 *)malloc(w * h * 4);
    rows = (png_bytep *)malloc(sizeof(png_bytep) * h);
    for (int y = 0; y < h; y++) rows[y] = (png_bytep)(img->px + y * w);
    png_read_image(p, rows);
    png_destroy_read_struct(&p, &info, NULL);
    free(rows);
    return img;
}

static Img *placeholder(const char *name) {
    unsigned hsh = 5381;
    for (const char *c = name; *c; c++) hsh = hsh * 33 + *c;
    Img *im = (Img *)malloc(sizeof(Img));
    im->w = 144; im->h = 80;
    im->px = (u32 *)malloc(144 * 80 * 4);
    int r = 40 + (hsh & 0x7F), g = 40 + ((hsh >> 8) & 0x7F), b = 90 + ((hsh >> 16) & 0x7F);
    for (int y = 0; y < 80; y++)
        for (int x = 0; x < 144; x++)
            im->px[y * 144 + x] = RGB(r * (160 - y) / 160, g * (160 - y) / 160, b * (160 - y) / 160);
    return im;
}

/* ---------- EBOOT.PBP okuma ---------- */
static void ascii_only(char *s) {
    for (; *s; s++) if ((u8)*s < 32 || (u8)*s > 126) *s = '?';
}

static int load_pbp(const char *path, App *a) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    u32 h[10];
    if (fread(h, 4, 10, f) != 10 || h[0] != 0x50425000) { fclose(f); return 0; }
    u32 sfo_off = h[2], icon_off = h[3], icon_end = h[4];

    // PARAM.SFO -> TITLE
    u32 sfo_len = icon_off - sfo_off;
    if (sfo_len > 0 && sfo_len < 65536) {
        u8 *sfo = (u8 *)malloc(sfo_len);
        fseek(f, sfo_off, SEEK_SET);
        if (fread(sfo, 1, sfo_len, f) == sfo_len) {
            u32 kt, dt, n;
            memcpy(&kt, sfo + 8, 4); memcpy(&dt, sfo + 12, 4); memcpy(&n, sfo + 16, 4);
            for (u32 i = 0; i < n && 20 + i * 16 + 16 <= sfo_len; i++) {
                u8 *e = sfo + 20 + i * 16;
                u16 ko; u32 doff;
                memcpy(&ko, e, 2); memcpy(&doff, e + 12, 4);
                if (!strcmp((char *)sfo + kt + ko, "TITLE")) {
                    strncpy(a->title, (char *)sfo + dt + doff, sizeof(a->title) - 1);
                    break;
                }
            }
        }
        free(sfo);
    }
    // ICON0.PNG
    u32 icon_len = icon_end - icon_off;
    if (icon_len > 8 && icon_len < 400000) {
        u8 *buf = (u8 *)malloc(icon_len);
        fseek(f, icon_off, SEEK_SET);
        if (fread(buf, 1, icon_len, f) == icon_len) a->icon = load_png(buf, icon_len);
        free(buf);
    }
    fclose(f);
    ascii_only(a->title);
    return 1;
}

/* ---------- tarama ---------- */
static int has_ext(const char *n, const char *e) {
    size_t a = strlen(n), b = strlen(e);
    if (a < b) return 0;
    for (size_t i = 0; i < b; i++) {
        char c = n[a - b + i];
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c != e[i]) return 0;
    }
    return 1;
}

static void scan(const char *self) {
    SceUID d = sceIoDopen("ms0:/PSP/GAME");
    SceIoDirent ent;
    if (d >= 0) {
        memset(&ent, 0, sizeof(ent));
        while (sceIoDread(d, &ent) > 0 && app_count < MAX_APPS) {
            if (FIO_S_ISDIR(ent.d_stat.st_mode) && ent.d_name[0] != '.' && strcmp(ent.d_name, self)) {
                App *a = &apps[app_count];
                memset(a, 0, sizeof(App));
                snprintf(a->path, sizeof(a->path), "ms0:/PSP/GAME/%s/EBOOT.PBP", ent.d_name);
                strncpy(a->title, ent.d_name, sizeof(a->title) - 1);
                if (load_pbp(a->path, a)) {
                    if (!a->icon) a->icon = placeholder(a->title);
                    app_count++;
                }
            }
            memset(&ent, 0, sizeof(ent));
        }
        sceIoDclose(d);
    }
    // ISO / CSO (Tekken, Mortal Kombat vb.) - listelenir
    d = sceIoDopen("ms0:/ISO");
    if (d >= 0) {
        memset(&ent, 0, sizeof(ent));
        while (sceIoDread(d, &ent) > 0 && app_count < MAX_APPS) {
            if (has_ext(ent.d_name, ".iso") || has_ext(ent.d_name, ".cso")) {
                App *a = &apps[app_count++];
                memset(a, 0, sizeof(App));
                a->is_iso = 1;
                snprintf(a->path, sizeof(a->path), "ms0:/ISO/%s", ent.d_name);
                strncpy(a->title, ent.d_name, sizeof(a->title) - 1);
                char *dot = strrchr(a->title, '.');
                if (dot) *dot = 0;
                ascii_only(a->title);
                a->icon = placeholder(a->title);
            }
            memset(&ent, 0, sizeof(ent));
        }
        sceIoDclose(d);
    }
}

/* ---------- baslatma ---------- */
static void launch(App *a) {
    if (a->is_iso) {
        // ISO acmak icin CFW'nin SystemCtrl fonksiyonu gerekir
        // (sctrlKernelLoadExecVSHWithApitype). Buraya eklenebilir.
        snprintf(status, sizeof(status), "ISO: SystemCtrl ile acilmali");
        return;
    }
    struct SceKernelLoadExecParam p;
    memset(&p, 0, sizeof(p));
    p.size = sizeof(p);
    p.args = strlen(a->path) + 1;
    p.argp = a->path;
    p.key = NULL;
    sceKernelLoadExec(a->path, &p);
}

/* ---------- ekran ---------- */
static void draw_ui(int sel, int frame) {
    background();
    pspTime t;
    sceRtcGetCurrentClockLocalTime(&t);
    char buf[32];

    // ust bar
    rect(0, 0, SCR_W, 22, RGB(0, 10, 40));
    text(10, 7, 0xFFFFFFFF, "PS4");
    snprintf(buf, sizeof(buf), "%02d:%02d", t.hour, t.minutes);
    text(SCR_W - 60, 7, 0xFFFFFFFF, buf);

    if (app_count == 0) {
        text_center(240, 130, 0xFFFFFFFF, "ms0:/PSP/GAME icinde uygulama yok");
        return;
    }

    // oyun satiri
    const int ty = 95;
    for (int d = -3; d <= 3; d++) {
        int i = sel + d;
        if (i < 0 || i >= app_count) continue;
        int w, h, cx;
        if (d == 0) { w = 192; h = 108; cx = 240; }
        else {
            w = 108; h = 60;
            int s = d < 0 ? -1 : 1, n = d * s;
            cx = 240 + s * (96 + 12 + 54 + (n - 1) * 120);
        }
        int x = cx - w / 2, y = ty + (108 - h) / 2;
        rect(x + 4, y + 5, w, h, RGB(0, 5, 25));           // golge
        blit(apps[i].icon, x, y, w, h);
        if (d == 0) {                                        // secili cerceve
            u32 c = (frame / 20) % 2 ? 0xFFFFFFFF : RGB(120, 200, 255);
            rect(x - 3, y - 3, w + 6, 3, c);
            rect(x - 3, y + h, w + 6, 3, c);
            rect(x - 3, y, 3, h, c);
            rect(x + w, y, 3, h, c);
        }
    }

    // baslik
    text_center(240, 218, 0xFFFFFFFF, apps[sel].title);
    snprintf(buf, sizeof(buf), "%d / %d", sel + 1, app_count);
    text_center(240, 232, RGB(170, 200, 255), buf);

    // alt bar
    rect(0, SCR_H - 18, SCR_W, 18, RGB(0, 10, 40));
    text(10, SCR_H - 13, RGB(200, 220, 255), "< > Gez    X Baslat");
    if (status[0]) text(240, SCR_H - 13, RGB(255, 200, 100), status);
}

int main(int argc, char *argv[]) {
    setup_callbacks();
    pspDebugScreenInit();
    pspDebugScreenEnableBackColor(0);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    // kendi klasor adimizi atla
    char self[64] = "";
    if (argc > 0 && argv[0]) {
        char *s = strstr(argv[0], "/GAME/");
        if (s) { strncpy(self, s + 6, 63); char *sl = strchr(self, '/'); if (sl) *sl = 0; }
    }
    scan(self);

    int sel = 0, frame = 0;
    u32 old = 0;
    SceCtrlData pad;

    while (1) {
        sceCtrlPeekBufferPositive(&pad, 1);
        u32 press = pad.Buttons & ~old;
        old = pad.Buttons;

        if (app_count) {
            if ((press & PSP_CTRL_RIGHT) && sel < app_count - 1) { sel++; status[0] = 0; }
            if ((press & PSP_CTRL_LEFT) && sel > 0) { sel--; status[0] = 0; }
            if ((press & PSP_CTRL_RTRIGGER)) { sel = (sel + 5 < app_count) ? sel + 5 : app_count - 1; status[0] = 0; }
            if ((press & PSP_CTRL_LTRIGGER)) { sel = (sel - 5 > 0) ? sel - 5 : 0; status[0] = 0; }
            if (press & PSP_CTRL_CROSS) launch(&apps[sel]);
        }

        draw_ui(sel, frame++);
        sceDisplayWaitVblankStart();
        sceDisplaySetFrameBuf((void *)(VRAM_BASE + draw_off), BUF_W,
                              PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);
        int tmp = draw_off; draw_off = show_off; show_off = tmp;
    }
    return 0;
}
