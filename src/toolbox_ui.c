/* Toolbox: finestra nello stile di ZyperOS (prova dell'aspetto, 640x480).
 * Legge dall'ambiente (lo prepara zy_look.py): R36S_ACCENT=r,g,b  R36S_THEME_DEFAULT=1 (scuro) o 2 (chiaro)
 * R36S_CORNERS=rounded|square.  Prove: TOOLBOX_SHOT=file.bmp salva la schermata e esce; TOOLBOX_SELECT=n.
 * Tasti: Su/Giu scelgono, Invio = A, Esc = B (esce). */
#include <SDL.h>
#include <SDL_ttf.h>
#include "toolbox_icon.h"
#include "pad.h"   /* su ZyperOS (R36S_PAD=1) A/B/croce diventano tasti */
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mount.h>
#include <sys/stat.h>

typedef struct { Uint8 r, g, b; } Col;
static SDL_Renderer *R;
static TTF_Font *F_TITLE, *F_ROW, *F_SMALL, *F_TINY;
static int dark = 0, rounded = 1;
static Col accent = {190, 242, 60};
static Col C_BG, C_PANEL, C_TEXT, C_SUB, C_LINE, C_PILL, C_PILLTEXT, C_BADGE;

/* Colori e forme di ZyperOS (DESIGN.md: 3.2 ruoli, 6 forma). La tela di ZyperOS e' 1024x768 "unita'"; qui 640x480 = 0,625 px per unita'. */
#define U(n) ((int)((n) * 0.625f + 0.5f))
#define HEX(v) ((Col){(v) >> 16, ((v) >> 8) & 255, (v) & 255})
static Col C_EDGE;

/* Il tono dello sfondo (DESIGN.md 3.5): 3 per tema. Chiaro: Warm, Neutral, Cool. Scuro: Black, Deep Blue, Dark Grey.
 * Il tono e' lo sfondo (ground); superficie, bordo e tasti ne prendono la tinta, tenendo i loro scalini di chiarezza
 * (src/look.c di ZyperOS fa il calcolo preciso, con i contrasti: qui un'approssimazione, identica per il primo tono). */
static const unsigned GROUND_LIGHT[3] = {0xe6e4da, 0xe3e3e1, 0xdde2e7}, GROUND_DARK[3] = {0x111310, 0x0e1526, 0x1e2120};
static Col shift(Col c, const int d[3], float k) {
    int v[3] = {c.r + (int)(d[0] * k), c.g + (int)(d[1] * k), c.b + (int)(d[2] * k)};
    for (int i = 0; i < 3; i++) v[i] = v[i] < 0 ? 0 : v[i] > 255 ? 255 : v[i];
    return (Col){v[0], v[1], v[2]};
}

static void theme(void) {
    const char *tn = getenv("R36S_TONE");
    int tone = tn ? atoi(tn) - 1 : 0;
    if (tone < 0 || tone > 2) tone = 0;
    if (dark) {   /* Salt & Pepper */
        C_BG = HEX(GROUND_DARK[tone]); C_PANEL = HEX(0x1d201e); C_TEXT = HEX(0xe4e2d8); C_SUB = HEX(0x969998);
        C_LINE = HEX(0x3a3e3c); C_EDGE = HEX(0x3a3e3c); C_BADGE = HEX(0x303433);
        Col g0 = HEX(GROUND_DARK[0]), g = C_BG; int d[3] = {g.r - g0.r, g.g - g0.g, g.b - g0.b};
        C_PANEL = shift(C_PANEL, d, 0.7f); C_LINE = C_EDGE = shift(C_EDGE, d, 1); C_BADGE = shift(C_BADGE, d, 1);
    } else {      /* Beard */
        C_BG = HEX(GROUND_LIGHT[tone]); C_PANEL = HEX(0xf5f4ee); C_TEXT = HEX(0x1a1c1a); C_SUB = HEX(0x5a5d5a);
        C_LINE = HEX(0xc9c7bc); C_EDGE = HEX(0xc9c7bc); C_BADGE = HEX(0xd9d7cc);
        Col g0 = HEX(GROUND_LIGHT[0]), g = C_BG; int d[3] = {g.r - g0.r, g.g - g0.g, g.b - g0.b};
        C_PANEL = shift(C_PANEL, d, 0.7f); C_LINE = C_EDGE = shift(C_EDGE, d, 1); C_BADGE = shift(C_BADGE, d, 1);
    }
    C_PILL = accent; C_PILLTEXT = HEX(0x111310);   /* accent: il riempimento della riga scelta; sopra, on-accent */
}

/* rettangolo pieno con angoli arrotondati e bordi morbidi (copertura per pixel agli angoli) */
/* Ogni rettangolo arrotondato si calcola una volta sola (copertura per pixel agli angoli) e resta in una texture: disegnarlo
 * punto per punto a ogni schermata era la causa principale dello scatto nei menu. */
typedef struct { int w, h, rad, alpha; Col c; SDL_Texture *t; } RectCache;
static RectCache rcache[160];
static int nrcache = 0;

static SDL_Texture *rrect_tex(int w, int h, int rad, Col c, int alpha) {
    for (int i = 0; i < nrcache; i++) {
        RectCache *k = &rcache[i];
        if (k->w == w && k->h == h && k->rad == rad && k->alpha == alpha && k->c.r == c.r && k->c.g == c.g && k->c.b == c.b) return k->t;
    }
    SDL_Surface *su = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_ARGB8888);
    if (!su) return NULL;
    Uint32 *px = su->pixels;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float cx = x < rad ? rad - x - 0.5f : x >= w - rad ? x - (w - rad) + 0.5f : 0;
            float cy = y < rad ? rad - y - 0.5f : y >= h - rad ? y - (h - rad) + 0.5f : 0;
            float cov = (cx > 0 && cy > 0) ? rad - sqrtf(cx * cx + cy * cy) + 0.5f : 1;
            cov = cov < 0 ? 0 : cov > 1 ? 1 : cov;
            px[y * (su->pitch / 4) + x] = ((Uint32)(alpha * cov) << 24) | (c.r << 16) | (c.g << 8) | c.b;
        }
    SDL_Texture *t = SDL_CreateTextureFromSurface(R, su);
    SDL_FreeSurface(su);
    if (t) SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    if (nrcache == (int)(sizeof rcache / sizeof *rcache)) { for (int i = 0; i < nrcache; i++) SDL_DestroyTexture(rcache[i].t); nrcache = 0; }
    rcache[nrcache++] = (RectCache){w, h, rad, alpha, c, t};
    return t;
}

static void rrect(int x, int y, int w, int h, int rad, Col c, int alpha) {
    if (!rounded) rad = 0;
    if (rad > w / 2) rad = w / 2;
    if (rad > h / 2) rad = h / 2;
    if (rad <= 0 || w < 1 || h < 1) {
        SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(R, c.r, c.g, c.b, alpha);
        SDL_Rect a = {x, y, w, h};
        SDL_RenderFillRect(R, &a);
        return;
    }
    SDL_Texture *t = rrect_tex(w, h, rad, c, alpha);
    SDL_Rect d = {x, y, w, h};
    if (t) SDL_RenderCopy(R, t, NULL, &d);
}

/* le scritte si disegnano una volta sola e si tengono in una cache: ricrearle a ogni schermata rendeva la selezione lenta sulla console */
typedef struct { char key[160]; SDL_Texture *t; int w, h; } TextCache;
static TextCache tcache[300];
static int ntcache = 0;

static int text(TTF_Font *f, const char *s, int x, int y, Col c, int anchor) { /* anchor: 0 sinistra, 1 centro, 2 destra */
    char key[160];
    snprintf(key, sizeof key, "%p|%d.%d.%d|%s", (void *)f, c.r, c.g, c.b, s);
    TextCache *e = NULL;
    for (int i = 0; i < ntcache; i++) if (!strcmp(tcache[i].key, key)) { e = &tcache[i]; break; }
    if (!e) {
        if (ntcache == (int)(sizeof tcache / sizeof *tcache)) {   /* piena: si ricomincia */
            for (int i = 0; i < ntcache; i++) SDL_DestroyTexture(tcache[i].t);
            ntcache = 0;
        }
        SDL_Color sc = {c.r, c.g, c.b, 255};
        SDL_Surface *su = TTF_RenderUTF8_Blended(f, s, sc);
        if (!su) return 0;
        e = &tcache[ntcache++];
        snprintf(e->key, sizeof e->key, "%s", key);
        e->t = SDL_CreateTextureFromSurface(R, su); e->w = su->w; e->h = su->h;
        SDL_FreeSurface(su);
    }
    SDL_Rect d = {anchor == 1 ? x - e->w / 2 : anchor == 2 ? x - e->w : x, y - e->h / 2, e->w, e->h};
    SDL_RenderCopy(R, e->t, NULL, &d);
    return e->w;
}

static void hint(int *x, int y, const char *key, const char *label) { /* cerchietto con la lettera, poi l'azione */
    int kw = strlen(key) > 1 ? 52 : 22;   /* A, B: cerchietto; Start: pillola */
    rrect(*x, y - 11, kw, 22, 11, C_BADGE, 255);   /* tasto: raised */
    text(F_SMALL, key, *x + kw / 2, y, C_SUB, 1);
    int w = text(F_SMALL, label, *x + kw + 8, y, C_SUB, 0);
    *x += kw + 8 + w + 22;
}

static const char *ROWS[][2] = {{"LED", ""}, {"Audio test", ""}, {"Screen test", ""}, {"Buttons test", ""}, {"Change panel", ""}, {"Change board", ""}, {"About", ""}};
#define NROWS 7
enum { P_MENU, P_BUTTONS, P_SCREEN, P_LEDFIND, P_LEDCOLOR, P_DTB, P_LEDASK, P_CONFIRM, P_ABOUT, P_AUDIO };
static int page = P_MENU, pattern = 0;
#define NPATTERNS 9
static int pressed[32], nbuttons = 0, hat = 0, axis_dir[8], axis_val[8];
static char last[64] = "";


/* ---- LED: la luce della console e' o un LED di /sys/class/leds, o una riga GPIO (rossa con la riga alta, verde o blu con la riga bassa,
 * come sulla R36S). Su un clone non si sa quale: si provano i candidati uno alla volta e si chiede "la luce e' cambiata?".
 * TOOLBOX_SYSROOT=dir sposta /sys in una cartella (prove senza console). Le scelte stanno in toolbox.cfg accanto al programma (led=led:NOME | led=gpio:N, ledcolors=, icon=). */
typedef struct { char name[64]; int gpio; } LedCand;
static LedCand cands[48];
static int ncand = 0, curcand = -1, ledval = 1, ledcombo = 0;   /* ledcombo: 1 rosso+verde, 2 rosso+blu, 3 solo rosso */
static const char *COMBO_NAME[] = {"", "green", "blue", "red"};
static const int KNOWN_GPIO[] = {77, 17, 5, 1, 0, 109};   /* gpio2 PB5 (R36S), gpio0 PC1, PA5, PA1, PA0, gpio3 PB5 (cloni): DESIGN/dArkOS */
static const char *KNOWN_NAME[] = {"gpio2 PB5", "gpio0 PC1", "gpio0 PA5", "gpio0 PA1", "gpio0 PA0", "gpio3 PB5"};

static const char *sysroot(void) { const char *r = getenv("TOOLBOX_SYSROOT"); return r ? r : ""; }
static int wfile(const char *path, const char *val) {
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fputs(val, f);
    return fclose(f);
}
static void led_scan(void) {
    char path[300];
    ncand = 0;
    snprintf(path, sizeof path, "%s/sys/class/leds", sysroot());
    DIR *d = opendir(path);
    if (d) {
        for (struct dirent *e; (e = readdir(d)) && ncand < 40;)
            if (e->d_name[0] != '.' && strncmp(e->d_name, "mmc", 3) && strncmp(e->d_name, "input", 5) && !strstr(e->d_name, "rtl") && !strstr(e->d_name, "usb") && !strstr(e->d_name, "wlan") && !strstr(e->d_name, "phy")) { snprintf(cands[ncand].name, sizeof cands[0].name, "%s", e->d_name); cands[ncand++].gpio = -1; }
        closedir(d);
    }
    for (unsigned i = 0; i < sizeof KNOWN_GPIO / sizeof *KNOWN_GPIO; i++) { snprintf(cands[ncand].name, sizeof cands[0].name, "%s", KNOWN_NAME[i]); cands[ncand++].gpio = KNOWN_GPIO[i]; }
}
static char trig_orig[48][40]; static int trig_taken[48];   /* il trigger che il sistema aveva (es. carica batteria), da rimettere */
static int ledother = -1;   /* console con due LED separati (rosso e blu/verde): il secondo colore */
static void led_autodetect(void) {
    int r = -1, o = -1;
    for (int i = 0; i < ncand; i++) if (cands[i].gpio < 0) {
        if (strstr(cands[i].name, "red")) r = i;
        else if (strstr(cands[i].name, "blue")) { o = i; ledcombo = 2; }
        else if (strstr(cands[i].name, "green") && o < 0) { o = i; ledcombo = 1; }
    }
    if (r >= 0 && o >= 0) { curcand = r; ledother = o; } else ledother = -1;
}
static void led_set(int c, int on);
static void led_restore(void) {   /* alla fine: LED spenti e al sistema come prima */
    char tp[300];
    for (int i = 0; i < ncand; i++) if (cands[i].gpio < 0 && trig_taken[i]) {
        led_set(i, 0);
        if (trig_orig[i][0] && strcmp(trig_orig[i], "none")) { snprintf(tp, sizeof tp, "%s/sys/class/leds/%s/trigger", sysroot(), cands[i].name); wfile(tp, trig_orig[i]); }
        trig_taken[i] = 0;
    }
}
static void apply_led(int v) { if (v == 2) { led_set(curcand, 1); if (ledother >= 0) led_set(ledother, 1); return; } led_set(curcand, v); if (ledother >= 0) led_set(ledother, !v); }
static void led_set(int c, int on) {   /* on = 1: LED acceso / riga alta */
    char path[300], v[2] = {on ? '1' : '0', 0};
    if (c < 0 || c >= ncand) return;
    if (cands[c].gpio < 0) { snprintf(path, sizeof path, "%s/sys/class/leds/%s/brightness", sysroot(), cands[c].name); 
        char tp[300], mb[300]; snprintf(tp, sizeof tp, "%s/sys/class/leds/%s/trigger", sysroot(), cands[c].name);
        if (!trig_taken[c]) {
            trig_taken[c] = 1; trig_orig[c][0] = 0;
            FILE *tf = fopen(tp, "r"); char tl[600];
            if (tf && fgets(tl, sizeof tl, tf)) { char *lb = strchr(tl, '['), *rb = lb ? strchr(lb, ']') : NULL; if (rb) snprintf(trig_orig[c], sizeof trig_orig[c], "%.*s", (int)(rb - lb - 1), lb + 1); }
            if (tf) fclose(tf);
        }
        wfile(tp, "none");   /* prende il controllo dal sistema (carica, attivita') */
        snprintf(mb, sizeof mb, "%s/sys/class/leds/%s/max_brightness", sysroot(), cands[c].name);
        int mx = 255; FILE *mf = fopen(mb, "r"); if (mf) { if (fscanf(mf, "%d", &mx) != 1) mx = 255; fclose(mf); }
        char bv[8]; snprintf(bv, sizeof bv, "%d", on ? mx : 0);
        wfile(path, bv); return; }
    snprintf(path, sizeof path, "%s/sys/class/gpio/gpio%d/value", sysroot(), cands[c].gpio);
    if (access(path, W_OK)) {   /* non ancora esportata */
        char n[16]; snprintf(n, sizeof n, "%d", cands[c].gpio);
        snprintf(path, sizeof path, "%s/sys/class/gpio/export", sysroot()); wfile(path, n);
        snprintf(path, sizeof path, "%s/sys/class/gpio/gpio%d/direction", sysroot(), cands[c].gpio); wfile(path, "out");
        snprintf(path, sizeof path, "%s/sys/class/gpio/gpio%d/value", sysroot(), cands[c].gpio);
    }
    wfile(path, v);
}
static char cfgpath[300];
static char appdir[300] = ".";
static int iconstyle = 0;   /* 0 cartone, 1 grigia, 2 accent: icona sullo scaffale Ports */
static const char *ICON_NAME[] = {"kraft", "grey", "accent"}, *ICON_LABEL[] = {"Cardboard", "Grey", "Accent"};
static void led_save(int c) {
    FILE *f = fopen(cfgpath, "w");
    if (!f) return;
    if (c >= 0) { if (cands[c].gpio >= 0) fprintf(f, "led=gpio:%d\n", cands[c].gpio); else fprintf(f, "led=led:%s\n", cands[c].name); }
    if (ledcombo) fprintf(f, "ledcolors=%s\n", COMBO_NAME[ledcombo]);
    fprintf(f, "icon=%s\n", ICON_NAME[iconstyle]);
    fclose(f);
}
static void led_load(void) {
    const char *h = getenv("HOME");
    /* le scelte stanno accanto al programma (sulla SD): su ZyperOS la cartella home e in memoria e si svuota a ogni riavvio */
    if (appdir[0] && strcmp(appdir, ".")) snprintf(cfgpath, sizeof cfgpath, "%s/toolbox.cfg", appdir);
    else snprintf(cfgpath, sizeof cfgpath, "%s/.toolbox.cfg", h ? h : ".");
    FILE *f = fopen(cfgpath, "r");
    char l[128];
    curcand = -1; ledcombo = 0;
    while (f && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\n")] = 0;
        if (!strncmp(l, "icon=", 5)) for (int i = 0; i < 3; i++) if (!strcmp(l + 5, ICON_NAME[i])) iconstyle = i;
        if (!strncmp(l, "ledcolors=", 10)) for (int i = 1; i <= 3; i++) if (!strcmp(l + 10, COMBO_NAME[i])) ledcombo = i;
        if (!strncmp(l, "led=gpio:", 9)) { int g = atoi(l + 9); for (int i = 0; i < ncand; i++) if (cands[i].gpio == g) curcand = i; }
        if (!strncmp(l, "led=led:", 8)) for (int i = 0; i < ncand; i++) if (cands[i].gpio < 0 && !strcmp(cands[i].name, l + 8)) curcand = i;
    }
    if (f) fclose(f);
}


/* ---- Change DTB (per ora solo lettura): su ZyperOS lo schermo e la scheda si scelgono in r36s-boot.txt (zy_panel= / zy_clone=) sulla
 * partizione R36SBOOT, ognuno con il suo overlay in overlays/. Si elencano gli overlay dei pannelli e delle schede clone, si legge da
 * ciascuno la risoluzione dello schermo (proprieta' panel_description) e si ingrigiscono quelli con uno schermo diverso da quello in uso.
 * TOOLBOX_BOOT=dir indica la partizione (prove). */
typedef struct { char id[40], label[64], note[32], light[12]; int w, h, clone, same; } DtbEntry;
static int dtbmode = 0;   /* 0: schermi (panel-*, clone-*), 1: schede (board-*) */
static char boardlight[24], boardseen[24];   /* boardseen: la board che il sistema dice di essere (zyperos.board= nella riga di avvio) */
static DtbEntry dtbs[64];
static int ndtb = 0, dtbcur = -1, dtbsel = 0, dtbtop = 0;
static char bootdir[256] = "", bootdev[64] = "";

static int has_file(const char *dir, const char *f) { char p[400]; snprintf(p, sizeof p, "%s/%s", dir, f); return access(p, R_OK) == 0; }
static int bootmounted = 0;
static void find_boot(void) {
    const char *e = getenv("TOOLBOX_BOOT");
    if (e && has_file(e, "r36s-boot.txt")) { snprintf(bootdir, sizeof bootdir, "%s", e); return; }
    FILE *f = fopen("/proc/mounts", "r");
    char l[512], dev[128], mp[256];
    while (f && fgets(l, sizeof l, f))
        if (sscanf(l, "%127s %255s", dev, mp) == 2 && has_file(mp, "r36s-boot.txt")) { snprintf(bootdir, sizeof bootdir, "%s", mp); snprintf(bootdev, sizeof bootdev, "%.63s", dev); break; }
    if (f) fclose(f);
#ifdef __linux__
    if (bootdir[0]) return;
    /* ZyperOS non monta la partizione di avvio: la si monta qui, in sola lettura, in una cartella temporanea; si smonta all'uscita */
    static const char *devs[] = {"/dev/mmcblk0p1", "/dev/mmcblk1p1", "/dev/mmcblk2p1"};
    const char *bmp = "/tmp/toolbox-boot";
    mkdir(bmp, 0755);
    for (unsigned i = 0; i < sizeof devs / sizeof *devs && !bootdir[0]; i++) {
        if (access(devs[i], R_OK)) continue;
        if (mount(devs[i], bmp, "vfat", MS_RDONLY, NULL)) continue;
        if (has_file(bmp, "r36s-boot.txt")) { snprintf(bootdir, sizeof bootdir, "%s", bmp); snprintf(bootdev, sizeof bootdev, "%s", devs[i]); bootmounted = 1; }
        else umount(bmp);
    }
#endif
}
/* risoluzione dello schermo da un overlay: scorre la struttura del .dtbo (formato FDT) fino alla proprieta' panel_description */
static int dtbo_res(const char *path, int *w, int *h) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    static unsigned char b[1 << 16];
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    #define BE32(p) ((unsigned)((p)[0] << 24 | (p)[1] << 16 | (p)[2] << 8 | (p)[3]))
    if (n < 40 || BE32(b) != 0xd00dfeed) return -1;
    unsigned so = BE32(b + 8), sto = BE32(b + 12), ss = BE32(b + 32), sz = BE32(b + 36);
    if (so + sz > n || sto + ss > n) return -1;
    for (unsigned i = so; i + 4 <= so + sz;) {
        unsigned t = BE32(b + i); i += 4;
        if (t == 1) { while (i < so + sz && b[i]) i++; i = (i + 4) & ~3u; }
        else if (t == 3) {
            unsigned len = BE32(b + i), nm = BE32(b + i + 4); i += 8;
            if (nm < ss && !strcmp((char *)b + sto + nm, "panel_description") && i + len <= n) {
                char *d = (char *)b + i, *hp = NULL, *vp = NULL;
                for (unsigned k = 0; k + 11 < len; k++) { if (!hp && !strncmp(d + k, "horizontal=", 11)) hp = d + k + 11; if (!vp && !strncmp(d + k, "vertical=", 9)) vp = d + k + 9; }
                if (!hp || !vp) return -1;
                *w = atoi(hp); *h = atoi(vp); return 0;
            }
            i = (i + len + 3) & ~3u;
        } else if (t == 9) break;
    }
    return -1;
    #undef BE32
}
static int dtb_cmp(const void *a, const void *b) {
    const DtbEntry *x = a, *y = b;
    if (x->clone != y->clone) return x->clone - y->clone;
    return strcmp(x->id, y->id);
}
static int board_cmp(const void *a, const void *b) {
    const DtbEntry *x = a, *y = b;
    if (x->clone != y->clone) return x->clone - y->clone;
    return strcmp(x->label, y->label);
}
static void board_load(void) {
    char p[400], panel[40] = "4", cur[40] = "", curclone[40] = "";
    ndtb = 0; dtbcur = -1; boardlight[0] = 0;
    if (!bootdir[0]) find_boot();
    if (!bootdir[0]) return;
    snprintf(p, sizeof p, "%s/r36s-boot.txt", bootdir);
    FILE *f = fopen(p, "r");
    for (char l[300]; f && fgets(l, sizeof l, f);) {
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "zy_panel=", 9)) snprintf(panel, sizeof panel, "%.39s", l + 9);
        if (!strncmp(l, "zy_board=", 9)) snprintf(cur, sizeof cur, "%.39s", l + 9);
        if (!strncmp(l, "zy_light=", 9)) snprintf(boardlight, sizeof boardlight, "%.23s", l + 9);
        if (!strncmp(l, "zy_clone=", 9)) snprintf(curclone, sizeof curclone, "%.39s", l + 9);
    }
    if (f) fclose(f);
    int special = !strcmp(panel, "rgb20s") || !strcmp(panel, "r46h") || !strcmp(panel, "r46hv22");
    boardseen[0] = 0;
    FILE *cl = fopen("/proc/cmdline", "r");
    char cmd[2048] = "";
    if (cl) { if (fgets(cmd, sizeof cmd, cl)) {} fclose(cl); }
    char *zb = strstr(cmd, "zyperos.board=");
    if (zb) { zb += 14; snprintf(boardseen, sizeof boardseen, "%.*s", (int)strcspn(zb, " \n"), zb); }
    /* le R36S di serie (V12, V20, V21, V22, V30) non vogliono nessun overlay: cambia solo il colore della luce (verde su V21, blu su V30 e V22 2534) */
    static const char *sl[2][3] = {{"R36S V21", "green", "no overlay"}, {"R36S V30 / V22", "blue", "no overlay"}};
    for (int i = 0; i < 2; i++) {
        DtbEntry *g = &dtbs[ndtb++];
        memset(g, 0, sizeof *g);
        snprintf(g->label, sizeof g->label, "%s", sl[i][0]); snprintf(g->light, sizeof g->light, "%s", sl[i][1]);
        snprintf(g->note, sizeof g->note, "%s light", sl[i][1]); g->same = !special;
    }
    DtbEntry *x;
    snprintf(p, sizeof p, "%s/overlays", bootdir);
    DIR *d = opendir(p);
    for (struct dirent *e; d && (e = readdir(d)) && ndtb < 60;) {
        char *dot = strstr(e->d_name, ".dtbo");
        if (strncmp(e->d_name, "board-", 6) || !dot || dot[5]) continue;
        x = &dtbs[ndtb++];
        memset(x, 0, sizeof *x);
        snprintf(x->id, sizeof x->id, "%.*s", (int)(dot - e->d_name) - 6, e->d_name + 6);
        const char *lab = x->id, *note = "";
        if (!strcmp(x->id, "r36xx")) { lab = "R36XX"; note = "own Wi-Fi chip"; }
        else if (!strcmp(x->id, "motor")) { lab = "R36S + rumble motor"; note = "motor added"; }
        else if (!strcmp(x->id, "rgb20s")) { lab = "Powkiddy RGB20S"; note = "screen and motor"; }
        else if (!strcmp(x->id, "r46h")) { lab = "R46H V20"; note = "1024x768"; }
        else if (!strcmp(x->id, "r46hv22")) { lab = "R46H V22"; note = "640x480"; }
        snprintf(x->label, sizeof x->label, "%s", lab); snprintf(x->note, sizeof x->note, "%s", note);
        x->same = !strcmp(x->id, "rgb20s") || !strcmp(x->id, "r46h") || !strcmp(x->id, "r46hv22") ? !strcmp(x->id, panel) : !special;
    }
    if (d) closedir(d);
    /* le schede clone (zy_clone=): ognuna porta il suo schermo e i suoi pin; grigie se lo schermo e' di un'altra misura */
    static const char *cn[][2] = {{"v1p3a", "R36S-V12 Variant 1 Panel 3 A"}, {"v1p8a", "R36S-V12 Variant 1 Panel 8 A"}, {"v2p1", "R36S-V12 Variant 2 Panel 1"}, {"v2p1a", "R36S-V12 Variant 2 Panel 1 A"},
        {"v3p3", "R36S-V12 Variant 3 Panel 3"}, {"v3pa", "R36S-V12 Variant 3 Panel A"}, {"g80p8", "G80C-MB Panel 8"}, {"g80p9", "G80C-MB Panel 9"}, {"eep1", "R36S-V12 EE clone"},
        {"k36p1", "K36 Panel 1"}, {"k36p4", "K36 Panel 4"}, {"ultrav1", "R36 Ultra"}, {"ultrav2", "R36 Ultra V2"}, {"ss2551", "Y3506 2551 (Panel 3)"}, {"ss2601", "Y3506 2601 (Panel 5)"},
        {"ssp1", "Y3506 Panel 1"}, {"ssp2", "Y3506 Panel 2"}, {"ssp4", "Y3506 Panel 4"}, {"ss2548", "Y3506 2548 (Panel 2)"}};
    int cw = 0, ch = 0; char pp[400];
    snprintf(pp, sizeof pp, "%s/overlays/panel-%s.dtbo", bootdir, panel); dtbo_res(pp, &cw, &ch);
    snprintf(p, sizeof p, "%s/overlays", bootdir);
    d = opendir(p);
    for (struct dirent *e; d && (e = readdir(d)) && ndtb < 60;) {
        char *dot = strstr(e->d_name, ".dtbo");
        if (strncmp(e->d_name, "clone-", 6) || !dot || dot[5]) continue;
        x = &dtbs[ndtb++];
        memset(x, 0, sizeof *x);
        snprintf(x->id, sizeof x->id, "%.*s", (int)(dot - e->d_name) - 6, e->d_name + 6);
        x->clone = 1;
        snprintf(x->label, sizeof x->label, "Clone %.40s", x->id);
        for (unsigned i = 0; i < sizeof cn / sizeof *cn; i++) if (!strcmp(cn[i][0], x->id)) snprintf(x->label, sizeof x->label, "%s", cn[i][1]);
        snprintf(pp, sizeof pp, "%s/overlays/%s", bootdir, e->d_name);
        dtbo_res(pp, &x->w, &x->h);
        snprintf(x->note, sizeof x->note, "clone %dx%d", x->w, x->h);
        x->same = !special && (!cw || (x->w == cw && x->h == ch));
    }
    if (d) closedir(d);
    qsort(dtbs + 2, ndtb - 2, sizeof *dtbs, board_cmp);   /* le due R36S di serie in cima, poi le altre board per nome, le clone in fondo per nome */
    dtbcur = -1;
    for (int i = 0; i < ndtb; i++) {
        if (curclone[0] ? (dtbs[i].clone && !strcmp(dtbs[i].id, curclone)) : cur[0] ? (!dtbs[i].clone && !strcmp(dtbs[i].id, cur)) : (!dtbs[i].id[0] && !strcmp(dtbs[i].light, boardlight))) dtbcur = i;
    }
    dtbsel = dtbcur >= 0 ? dtbcur : 0; dtbtop = 0;
}

static void dtb_load(void) {
    char p[400], cur[40] = "4", curclone[40] = "";
    ndtb = 0; dtbcur = -1;
    if (!bootdir[0]) find_boot();
    if (!bootdir[0]) return;
    snprintf(p, sizeof p, "%s/r36s-boot.txt", bootdir);
    FILE *f = fopen(p, "r");
    for (char l[300]; f && fgets(l, sizeof l, f);) {   /* righe accese: l'ultima vince; una scheda clone sostituisce il pannello */
        l[strcspn(l, "\r\n")] = 0;
        if (!strncmp(l, "zy_panel=", 9)) snprintf(cur, sizeof cur, "%.39s", l + 9);
        if (!strncmp(l, "zy_clone=", 9)) snprintf(curclone, sizeof curclone, "%.39s", l + 9);
    }
    if (f) fclose(f);
    snprintf(p, sizeof p, "%s/overlays", bootdir);
    DIR *d = opendir(p);
    for (struct dirent *e; d && (e = readdir(d)) && ndtb < 60;) {
        int clone = !strncmp(e->d_name, "clone-", 6), panel = !strncmp(e->d_name, "panel-", 6);
        char *dot = strstr(e->d_name, ".dtbo");
        if (!(clone || panel) || !dot || dot[5]) continue;
        DtbEntry *x = &dtbs[ndtb];
        snprintf(x->id, sizeof x->id, "%.*s", (int)(dot - e->d_name) - 6, e->d_name + 6);
        snprintf(x->label, sizeof x->label, "%s %.40s", clone ? "Clone" : "Panel", x->id);
        x->clone = clone;
        snprintf(p, sizeof p, "%.200s/overlays/%.150s", bootdir, e->d_name);
        if (dtbo_res(p, &x->w, &x->h)) continue;
        ndtb++;
    }
    if (d) closedir(d);
    qsort(dtbs, ndtb, sizeof *dtbs, dtb_cmp);
    for (int i = 0; i < ndtb; i++) if (curclone[0] ? (dtbs[i].clone && !strcmp(dtbs[i].id, curclone)) : (!dtbs[i].clone && !strcmp(dtbs[i].id, cur))) dtbcur = i;
    for (int i = 0; i < ndtb; i++) dtbs[i].same = dtbcur < 0 || (dtbs[i].w == dtbs[dtbcur].w && dtbs[i].h == dtbs[dtbcur].h);
    dtbsel = dtbcur >= 0 ? dtbcur : 0; dtbtop = 0;
}

/* sfondo, ombra, pannello, titolo e filetto non cambiano: si disegnano una volta in una texture (una per titolo) e poi si copiano */
static SDL_Texture *pcache[8];
static char pcache_title[8][40];
static int npcache = 0;

static void panel_paint(const char *title) {
    SDL_SetRenderDrawColor(R, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(R);
    int px = 40, py = 40, pw = 560, ph = 400, rad = U(28), fr = U(3);
    for (int k = 4; k >= 1; k--) rrect(px - k, py + 2 + k, pw + 2 * k, ph, rad + k, (Col){0, 0, 0}, dark ? 26 : 9);   /* ombra */
    rrect(px, py, pw, ph, rad, C_EDGE, 255);                                    /* bordo: edge, 3 unita' */
    rrect(px + fr, py + fr, pw - 2 * fr, ph - 2 * fr, rad - fr, C_PANEL, 255);  /* superficie */
    text(F_TITLE, title, px + pw / 2, py + 40, C_TEXT, 1);
    SDL_SetRenderDrawColor(R, C_LINE.r, C_LINE.g, C_LINE.b, 255);
    SDL_Rect ln = {px + 28, py + 72, pw - 56, U(3)}; SDL_RenderFillRect(R, &ln);   /* filetto del titolo */
}

static void panel(const char *title) {
    for (int i = 0; i < npcache; i++)
        if (!strcmp(pcache_title[i], title)) { SDL_RenderCopy(R, pcache[i], NULL, NULL); return; }
    if (npcache < 8) {
        SDL_Texture *t = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 640, 480);
        if (t) {
            SDL_SetRenderTarget(R, t);
            panel_paint(title);
            SDL_SetRenderTarget(R, NULL);
            pcache[npcache] = t; snprintf(pcache_title[npcache++], 40, "%s", title);
            SDL_RenderCopy(R, t, NULL, NULL);
            return;
        }
    }
    panel_paint(title);
}

/* ---- scrittura di r36s-boot.txt: copia di sicurezza, poi si cambiano solo le righe zy_*, il resto del file resta com'e' ---- */
typedef struct { const char *key; const char *val; } Op;   /* val NULL: la riga attiva si spegne con # */
static int confirm_mode = 0, cfrow = 0;   /* 1: avviso e basta, 2: A tenuto, 3: messaggio finale */
static char cfmsg[120];

static int copy_file(const char *from, const char *to) {
    FILE *a = fopen(from, "rb"), *b = a ? fopen(to, "wb") : NULL;
    if (!a || !b) { if (a) fclose(a); return -1; }
    char buf[4096]; size_t n; int bad = 0;
    while ((n = fread(buf, 1, sizeof buf, a)) > 0) if (fwrite(buf, 1, n, b) != n) bad = 1;
    fclose(a);
    return fclose(b) || bad ? -1 : 0;
}
static int edit_boot_inner(const Op *ops, int nops) {
    char path[400], bak[420], tmp[420];
    snprintf(path, sizeof path, "%s/r36s-boot.txt", bootdir);
#ifdef __linux__
    if (bootdev[0]) mount(bootdev, bootdir, "vfat", MS_REMOUNT, NULL);   /* la partizione si apre in sola lettura: per scrivere si riapre */
#endif
    snprintf(bak, sizeof bak, "%s.toolbox-orig", path);
    if (access(bak, F_OK) && copy_file(path, bak)) return -1;           /* l'originale, una volta sola */
    snprintf(bak, sizeof bak, "%s.toolbox-prev", path);
    if (copy_file(path, bak)) return -1;                                  /* com'era prima di questo cambio */
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    snprintf(tmp, sizeof tmp, "%s.toolbox-new", path);
    FILE *o = fopen(tmp, "w");
    if (!o) { fclose(f); return -1; }
    int done[8] = {0};
    for (char l[600]; fgets(l, sizeof l, f);) {
        int hit = -1;
        if (l[0] != '#') for (int i = 0; i < nops; i++) { size_t kl = strlen(ops[i].key); if (!strncmp(l, ops[i].key, kl) && l[kl] == '=') hit = i; }
        if (hit < 0) { fputs(l, o); continue; }
        if (ops[hit].val && !done[hit]) { fprintf(o, "%s=%s\n", ops[hit].key, ops[hit].val); done[hit] = 1; }
        else { fputc('#', o); fputs(l, o); }
    }
    fclose(f);
    for (int i = 0; i < nops; i++) if (ops[i].val && !done[i]) fprintf(o, "%s=%s\n", ops[i].key, ops[i].val);
    if (fflush(o) || fclose(o)) { remove(tmp); return -1; }
    if (rename(tmp, path)) { remove(tmp); return -1; }
    sync();
    return 0;
}
/* Dopo ogni scrittura: dati su disco e partizione di nuovo in sola lettura, mai lasciata aperta in scrittura (un riavvio o un cavo staccato a meta la rovinerebbe) */
static int edit_boot(const Op *ops, int nops) {
    int r = edit_boot_inner(ops, nops);
    sync();
#ifdef __linux__
    if (bootdev[0]) mount(bootdev, bootdir, "vfat", MS_REMOUNT | MS_RDONLY, NULL);
#endif
    return r;
}
static int verify_boot(const char *key, const char *val) {   /* rilegge il file: la riga deve esserci */
    char path[400], want[120];
    snprintf(path, sizeof path, "%s/r36s-boot.txt", bootdir);
    snprintf(want, sizeof want, "%s=%s\n", key, val);
    FILE *f = fopen(path, "r"); int ok = 0;
    for (char l[600]; f && fgets(l, sizeof l, f);) if (!strcmp(l, want)) ok = 1;
    if (f) fclose(f);
    return ok;
}
static void apply_choice(void) {
    DtbEntry *x = &dtbs[cfrow];
    Op ops[6]; int n = 0;
    const char *vk = "zy_panel", *vv = x->id;
    if (x->clone) { ops[n++] = (Op){"zy_clone", x->id}; ops[n++] = (Op){"zy_panel", NULL}; ops[n++] = (Op){"zy_board", NULL}; ops[n++] = (Op){"zy_light", NULL}; vk = "zy_clone"; }
    else if (!dtbmode) { ops[n++] = (Op){"zy_panel", x->id}; ops[n++] = (Op){"zy_clone", NULL}; }
    else if (x->id[0]) { ops[n++] = (Op){"zy_board", x->id}; ops[n++] = (Op){"zy_clone", NULL}; vk = "zy_board"; }
    else {   /* R36S di serie: nessun overlay di board, cambia la luce e l'etichetta */
        const char *bid = !strcmp(x->light, "green") ? "v21" : "v30";
        ops[n++] = (Op){"zy_board", NULL}; ops[n++] = (Op){"zy_clone", NULL}; ops[n++] = (Op){"zy_light", x->light}; ops[n++] = (Op){"zy_board_id", bid};
        vk = "zy_light"; vv = x->light;
    }
    if (edit_boot(ops, n) || !verify_boot(vk, vv)) { snprintf(cfmsg, sizeof cfmsg, "Could not write the file. Nothing changed."); return; }
    snprintf(cfmsg, sizeof cfmsg, "Done. Restart the console to apply.");
    if (dtbmode) board_load(); else dtb_load();
}
/* Il colore della luce che ZyperOS conosce sta in r36s-boot.txt (zy_light=green|blue): MENU > LED Lights > Color lo legge da li.
 * Qui lo si legge e lo si scrive senza togliere la SD dalla console. */
static char ledmsg[100] = "";
static void light_load(void) {   /* se il file dice green o blue e non c e una scelta salvata, parte da quella */
    if (ledcombo) return;
    if (!bootdir[0]) find_boot();
    if (!bootdir[0]) return;
    char p[400]; snprintf(p, sizeof p, "%s/r36s-boot.txt", bootdir);
    FILE *f = fopen(p, "r");
    for (char l[300]; f && fgets(l, sizeof l, f);) {
        if (!strncmp(l, "zy_light=green", 14)) ledcombo = 1;
        if (!strncmp(l, "zy_light=blue", 13)) ledcombo = 2;
    }
    if (f) fclose(f);
}
static void light_save(void) {
    ledmsg[0] = 0;
    if (ledcombo != 1 && ledcombo != 2) return;   /* solo rosso: non c e niente da dire a ZyperOS */
    if (!bootdir[0]) find_boot();
    if (!bootdir[0]) { snprintf(ledmsg, sizeof ledmsg, "Boot partition not found: not saved"); return; }
    const char *v = ledcombo == 1 ? "green" : "blue";
    Op op[1] = {{"zy_light", v}};
    if (edit_boot(op, 1) || !verify_boot("zy_light", v)) snprintf(ledmsg, sizeof ledmsg, "Could not save to the boot file");
    else snprintf(ledmsg, sizeof ledmsg, "Saved to the boot file: light %s", v);
}
static int aprog = 0;
static void draw_confirm(void) {
    panel(dtbmode ? "Change board" : "Change panel");
    int px = 40, py = 40, pw = 560, ph = 400, cx = px + pw / 2;
    DtbEntry *x = &dtbs[cfrow];
    if (confirm_mode == 3) {
        text(F_ROW, cfmsg, cx, py + 180, C_TEXT, 1);
        text(F_SMALL, "A backup of the original file is kept.", cx, py + 244, C_SUB, 1);
        int fx = px + 56, fy = py + ph - 28; hint(&fx, fy, "A", "OK");
        return;
    }
    text(F_ROW, x->label, cx, py + 104, C_TEXT, 1);
    if (confirm_mode == 1) {
        text(F_SMALL, "A backup of the original file is kept.", cx, py + 160, C_SUB, 1);
        text(F_SMALL, "The change applies after a restart.", cx, py + 188, C_SUB, 1);
        int fx = px + 56, fy = py + ph - 28; hint(&fx, fy, "A", "Yes, change"); hint(&fx, fy, "B", "No");
        return;
    }
    Col warn = dark ? (Col){255, 190, 90} : (Col){170, 90, 0};
    text(F_SMALL, "This does not match your console.", cx, py + 150, warn, 1);
    text(F_SMALL, "It may stop it from starting again.", cx, py + 176, warn, 1);
    text(F_SMALL, "Only do it if you are changing a part,", cx, py + 214, C_SUB, 1);
    text(F_SMALL, "or moving this card to another device.", cx, py + 240, C_SUB, 1);
    int fy = py + ph - 28;
    if (aprog > 0) {
        rrect(px + 36, fy - 8, 488, 16, 8, C_BADGE, 255);
        rrect(px + 36, fy - 8, 16 + (488 - 16) * aprog / 100, 16, 8, C_PILL, 255);
    } else { int fx = px + 56; hint(&fx, fy, "A", "Hold to continue"); hint(&fx, fy, "B", "Cancel"); }
}

/* ---- prova audio: un tono a sinistra, a destra, a entrambi, o una scala che sale; volume basso ---- */
static SDL_AudioDeviceID adev = 0;
static volatile int amode = 0;   /* 0 spento, 1 sinistra, 2 destra, 3 entrambi, 4 scala */
static double aph = 0, asw = 0, again = 0;
static long at = 0;
static const char *AUDIO_ROWS[4] = {"Left speaker", "Right speaker", "Both speakers", "Sweep"};
static int audiosel = 0, audio_failed = 0;
/* Pensata per non stressare le casse piccole: volume basso (circa 8 per cento), toni medi (nessun basso profondo ne acuto tagliente),
 * beep corti con attacco e rilascio morbidi (niente scatti), cambi di canale sfumati. */
static void audio_cb(void *ud, Uint8 *out, int len) {
    (void)ud;
    Sint16 *o = (Sint16 *)out;
    static int cm = 0;
    for (int i = 0; i < len / 4; i++) {
        double f = amode == 4 ? 300.0 * pow(10.0, asw) : 800.0;   /* 300 Hz .. 3 kHz */
        double g = 1;
        if (amode != 4) { long m = at % 48000; g = m < 24000 ? (m < 1440 ? m / 1440.0 : m > 22560 ? (24000 - m) / 1440.0 : 1) : 0; }   /* mezzo secondo di tono, mezzo di silenzio */
        again += ((amode ? 1.0 : 0.0) - again) * 0.002;
        double v = sin(aph) * 2600 * g * again;
        aph += 2 * M_PI * f / 48000.0; if (aph > 2 * M_PI) aph -= 2 * M_PI;
        at++;
        asw += 1.0 / (48000.0 * 6); if (asw > 1) asw = 0;
        if (amode) cm = amode;   /* il canale resta fino a fine dissolvenza */
        o[2 * i] = (cm == 1 || cm == 3 || cm == 4) ? (Sint16)v : 0;
        o[2 * i + 1] = (cm == 2 || cm == 3 || cm == 4) ? (Sint16)v : 0;
    }
}
static void audio_open(void) {
    if (adev || audio_failed) return;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) { audio_failed = 1; return; }
    SDL_AudioSpec want = {0}, got;
    want.freq = 48000; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024; want.callback = audio_cb;
    adev = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
    if (!adev) { audio_failed = 1; return; }
    SDL_PauseAudioDevice(adev, 0);
}
static void audio_close(void) { amode = 0; if (adev) { SDL_CloseAudioDevice(adev); adev = 0; } }
static void draw_audio(int unused) {
    (void)unused;
    panel("Audio test");
    int px = 40, py = 40, pw = 560;
    for (int i = 0; i < 4; i++) {
        int y = py + 92 + i * 46;
        Col tc = C_TEXT, vc = C_SUB;
        if (i == audiosel) { rrect(px + 16, y, pw - 32, 40, U(14), C_PILL, 255); tc = vc = C_PILLTEXT; }
        text(F_ROW, AUDIO_ROWS[i], px + 36, y + 20, tc, 0);
        if (amode == i + 1) text(F_SMALL, "Playing", px + pw - 36, y + 20, vc, 2);
    }
    text(F_SMALL, audio_failed ? "No audio device found" : "A plays or stops. Soft beeps, low volume.", px + pw / 2, py + 306, audio_failed ? C_TEXT : C_SUB, 1);
    int fx = px + 56, fy = py + 400 - 28; hint(&fx, fy, "A", "Play / stop"); hint(&fx, fy, "B", "Back");
}

static char verstr[32] = "0.1.0";
static void icon_apply(void) {   /* salva la scelta e rifa l icona dello scaffale Ports con lo stesso generatore */
    led_save(curcand);
    char cmd[900];
    snprintf(cmd, sizeof cmd, "python3 '%s/make_toolbox_icon.py' '%s/../images/Toolbox-image.png' %s auto >/dev/null 2>&1", appdir, appdir, ICON_NAME[iconstyle]);
    if (system(cmd)) {}
}
static void draw_about(void) {
    panel("About");
    int px = 40, py = 40, pw = 560, cx = px + pw / 2;
    static SDL_Texture *ic[3];
    if (!ic[iconstyle]) {
        /* le icone incorporate sono disegnate con l accent lime: i suoi colori (e le sue sfumature) si cambiano con il tuo accent */
        static unsigned char buf[3][64 * 64 * 3];
        memcpy(buf[iconstyle], TOOLBOX_ICON[iconstyle], sizeof buf[0]);
        static const int fac[][2] = {{0, 0}, {1, 25}, {1, 30}, {1, 35}, {1, 45}, {2, 35}, {2, 45}};   /* 0 uguale, 1 verso nero, 2 verso bianco (percento) */
        const int lime[3] = {190, 242, 60}, ac[3] = {accent.r, accent.g, accent.b};
        for (unsigned f = 0; f < sizeof fac / sizeof *fac; f++) {
            int from[3], to[3];
            for (int c = 0; c < 3; c++) {
                int t = fac[f][0] == 1 ? 0 : 255, pc = fac[f][1];
                from[c] = fac[f][0] ? (int)(lime[c] * (1 - pc / 100.0) + t * (pc / 100.0)) : lime[c];
                to[c] = fac[f][0] ? (int)(ac[c] * (1 - pc / 100.0) + t * (pc / 100.0)) : ac[c];
            }
            for (int i = 0; i < 64 * 64; i++) {
                unsigned char *q = buf[iconstyle] + i * 3;
                if (q[0] == from[0] && q[1] == from[1] && q[2] == from[2]) { q[0] = to[0]; q[1] = to[1]; q[2] = to[2]; }
            }
        }
        SDL_Surface *su = SDL_CreateRGBSurfaceWithFormatFrom(buf[iconstyle], 64, 64, 24, 64 * 3, SDL_PIXELFORMAT_RGB24);
        if (su) { ic[iconstyle] = SDL_CreateTextureFromSurface(R, su); SDL_FreeSurface(su); }
        if (ic[iconstyle]) SDL_SetTextureScaleMode(ic[iconstyle], SDL_ScaleModeNearest);
    }
    SDL_Rect d = {cx - 48, py + 86, 96, 96};
    if (ic[iconstyle]) SDL_RenderCopy(R, ic[iconstyle], NULL, &d);
    char l[64]; snprintf(l, sizeof l, "Toolbox %s", verstr);
    text(F_ROW, l, cx, py + 212, C_TEXT, 1);
    text(F_SMALL, "Made to test the hardware quickly, and above all", cx, py + 244, C_SUB, 1);
    text(F_SMALL, "to change the board or the screen without", cx, py + 266, C_SUB, 1);
    text(F_SMALL, "taking the SD card out to a computer.", cx, py + 288, C_SUB, 1);
    text(F_ROW, "by JostenSyon", cx, py + 322, C_TEXT, 1);
    text(F_TINY, "github.com/JostenSyon", cx, py + 346, C_SUB, 1);
    int fx = px + 56, fy = py + 400 - 28;
    snprintf(l, sizeof l, "Icon: %s", ICON_LABEL[iconstyle]);
    hint(&fx, fy, "A", l); hint(&fx, fy, "B", "Back");
}

static void draw_menu(int sel) {
    panel("Toolbox");
    int px = 40, py = 40, pw = 560, ph = 400, y0 = py + 84, rh = 34;
    for (int i = 0; i < NROWS; i++) {
        int y = y0 + i * (rh + 4);
        Col tc = C_TEXT, vc = C_SUB;   /* testo: text; valori: text-dim */
        if (i == sel) { rrect(px + 16, y, pw - 32, rh, U(14), C_PILL, 255); tc = vc = C_PILLTEXT; }
        text(F_ROW, ROWS[i][0], px + 36, y + rh / 2, tc, 0);
        text(F_ROW, ROWS[i][1], px + pw - 36, y + rh / 2, vc, 2);
    }
    int fx = px + 56, fy = py + ph - 30;
    hint(&fx, fy, "A", "Open"); hint(&fx, fy, "B", "Close");
}

/* prova dei tasti: legge i tasti "grezzi" del pad (numero del tasto, croce, stick), cosi' funziona anche sui cloni con mappe diverse */
static int bprog = 0;   /* B tenuto: 0..100, la barra per uscire */
static void tri(int cx, int cy, int dx, int dy, Col c) {   /* piccolo triangolo che indica la direzione */
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
    for (int i = 0; i < 6; i++) {
        if (dy) SDL_RenderDrawLine(R, cx - i, cy + dy * (5 - i) - dy * 3, cx + i, cy + dy * (5 - i) - dy * 3);
        else SDL_RenderDrawLine(R, cx + dx * (5 - i) - dx * 3, cy - i, cx + dx * (5 - i) - dx * 3, cy + i);
    }
}
static void draw_buttons(void) {
    panel("Buttons test");
    int px = 40, py = 40;
    /* numeri del pad della R36S (portmaster/device.txt): A 1, B 0, X 2, Y 3, L1 4, R1 5, L2 6, R2 7, Select 8, Start 9, FN 10, L3 11, R3 12, croce 13-16 */
    #define ON(i) (pressed[i])
    #define FILL(i) (ON(i) ? C_PILL : C_BADGE)
    #define INK(i) (ON(i) ? C_PILLTEXT : C_SUB)
    /* spalle */
    static const int shi[4] = {6, 4, 7, 5};
    static const char *shn[4] = {"L2", "L1", "R2", "R1"};
    for (int i = 0; i < 4; i++) {
        int x = i < 2 ? px + 30 : px + 450, y = py + 90 + (i & 1) * 30;
        rrect(x, y, 80, 26, U(10), FILL(shi[i]), 255);
        text(F_SMALL, shn[i], x + 40, y + 13, INK(shi[i]), 1);
    }
    /* croce */
    int cx = px + 110, cy = py + 232, a2 = 34;
    rrect(cx - a2 / 2, cy - a2 / 2, a2, a2, 4, C_BADGE, 255);
    rrect(cx - a2 / 2, cy - a2 * 3 / 2, a2, a2, U(8), FILL(13), 255); tri(cx, cy - a2, 0, -1, INK(13));
    rrect(cx - a2 / 2, cy + a2 / 2, a2, a2, U(8), FILL(14), 255);     tri(cx, cy + a2, 0, 1, INK(14));
    rrect(cx - a2 * 3 / 2, cy - a2 / 2, a2, a2, U(8), FILL(15), 255); tri(cx - a2, cy, -1, 0, INK(15));
    rrect(cx + a2 / 2, cy - a2 / 2, a2, a2, U(8), FILL(16), 255);     tri(cx + a2, cy, 1, 0, INK(16));
    /* A B X Y a rombo, come sulla console: X sopra, Y a sinistra, A a destra, B sotto */
    int bx = px + 450, by = py + 232, off = 38;
    static const int fi[4] = {2, 3, 1, 0};
    static const char *fn[4] = {"X", "Y", "A", "B"};
    static const int fdx[4] = {0, -1, 1, 0}, fdy[4] = {-1, 0, 0, 1};
    for (int i = 0; i < 4; i++) {
        int x = bx + fdx[i] * off, y = by + fdy[i] * off;
        rrect(x - 17, y - 17, 34, 34, 17, FILL(fi[i]), 255);
        text(F_SMALL, fn[i], x, y, INK(fi[i]), 1);
    }
    /* centro: FN, Select, Start */
    rrect(px + 250, py + 186, 60, 24, 12, FILL(10), 255); text(F_SMALL, "FN", px + 280, py + 198, INK(10), 1);
    rrect(px + 205, py + 226, 66, 24, 12, FILL(8), 255);  text(F_SMALL, "Select", px + 238, py + 238, INK(8), 1);
    rrect(px + 289, py + 226, 66, 24, 12, FILL(9), 255);  text(F_SMALL, "Start", px + 322, py + 238, INK(9), 1);
    /* stick: cerchio con un punto che segue il valore; premuto (L3, R3) si accende */
    for (int k = 0; k < 2; k++) {
        int sx = px + (k ? 410 : 150), sy = py + 322, r = 30, st = k ? 12 : 11;
        rrect(sx - r, sy - r, 2 * r, 2 * r, r, ON(st) ? C_PILL : C_BADGE, 255);
        int dx = axis_val[k * 2] * (r - 8) / 32768, dy = axis_val[k * 2 + 1] * (r - 8) / 32768;
        rrect(sx + dx - 8, sy + dy - 8, 16, 16, 8, ON(st) ? C_PILLTEXT : C_SUB, 255);
        text(F_SMALL, k ? "R3" : "L3", sx, sy - r - 8, INK(st), 1);
    }
    char l[64];
    snprintf(l, sizeof l, "L  X %d  Y %d", axis_val[0], axis_val[1]); text(F_SMALL, l, px + 280, py + 306, C_TEXT, 1);
    snprintf(l, sizeof l, "R  X %d  Y %d", axis_val[2], axis_val[3]); text(F_SMALL, l, px + 280, py + 332, C_TEXT, 1);
    int fx = px + 56, fy = py + 400 - 28;
    if (bprog > 0) {
        rrect(px + 36, fy - 8, 488, 16, 8, C_BADGE, 255);
        rrect(px + 36, fy - 8, 16 + (488 - 16) * bprog / 100, 16, 8, C_PILL, 255);
    } else hint(&fx, fy, "B", "Hold to close");
}

/* prova dello schermo: tinte unite, sfumatura, barre, griglia e scacchiera a un pixel */
static Uint32 screen_t0 = 0;
static int screen_hint_on(void) { return page == P_SCREEN && SDL_GetTicks() - screen_t0 < 3500; }   /* i comandi si vedono per un attimo all ingresso */
static void screen_pattern(void);
static void draw_screen(void) {
    screen_pattern();
    if (screen_hint_on()) {   /* pillola scura, larga quanto serve: A avanti, croce sinistra indietro, B esce */
        static const char *key[3] = {"A", "<", "B"}, *lab[3] = {"Next", "Previous", "Exit"};
        int lw[3], total = 28, gap = 26, pw = 0, ph = 40;
        for (int i = 0; i < 3; i++) { TTF_SizeUTF8(F_SMALL, lab[i], &lw[i], NULL); total += 22 + 8 + lw[i] + (i ? gap : 0); }
        pw = total + 28;
        int x0 = 320 - pw / 2, y0 = 480 - 24 - ph;
        Col w = {255, 255, 255}, ink = {30, 32, 34};
        rrect(x0 - 1, y0 - 1, pw + 2, ph + 2, ph / 2 + 1, (Col){255, 255, 255}, 60);
        rrect(x0, y0, pw, ph, ph / 2, (Col){22, 24, 26}, 240);
        int x = x0 + 28;
        for (int i = 0; i < 3; i++) {
            rrect(x, y0 + 9, 22, 22, 11, w, 255);
            if (i == 1) {   /* freccia a sinistra */
                SDL_SetRenderDrawColor(R, ink.r, ink.g, ink.b, 255);
                for (int k = 0; k < 6; k++) SDL_RenderDrawLine(R, x + 7 + k, y0 + 20 - k, x + 7 + k, y0 + 20 + k);   /* punta a sinistra */
            } else text(F_SMALL, key[i], x + 11, y0 + 20, ink, 1);
            text(F_SMALL, lab[i], x + 30, y0 + 20, w, 0);
            x += 22 + 8 + lw[i] + gap;
        }
    }
}
static void pat_raw(int pattern) {
    SDL_SetRenderDrawColor(R, 0, 0, 0, 255); SDL_RenderClear(R);
    if (pattern == 5) for (int x = 0; x < 640; x++) { int v = x * 255 / 639; SDL_SetRenderDrawColor(R, v, v, v, 255); SDL_RenderDrawLine(R, x, 0, x, 479); }
    if (pattern == 6) {
        static const Col bars[] = {{255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0}, {255, 0, 255}, {255, 0, 0}, {0, 0, 255}, {0, 0, 0}};
        for (int i = 0; i < 8; i++) { SDL_SetRenderDrawColor(R, bars[i].r, bars[i].g, bars[i].b, 255); SDL_Rect r = {i * 80, 0, 80, 480}; SDL_RenderFillRect(R, &r); }
    }
    if (pattern == 7) { SDL_SetRenderDrawColor(R, 255, 255, 255, 255); for (int x = 0; x < 640; x += 32) SDL_RenderDrawLine(R, x, 0, x, 479); for (int y = 0; y < 480; y += 32) SDL_RenderDrawLine(R, 0, y, 639, y); SDL_RenderDrawLine(R, 639, 0, 639, 479); SDL_RenderDrawLine(R, 0, 479, 639, 479); }
}
static void screen_pattern(void) {
    static const Col sol[] = {{255, 255, 255}, {0, 0, 0}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
    if (pattern < 5) { SDL_SetRenderDrawColor(R, sol[pattern].r, sol[pattern].g, sol[pattern].b, 255); SDL_RenderClear(R); return; }
    if (pattern >= 5 && pattern <= 7) {   /* sfumatura, barre e griglia: si disegnano una volta sola in una texture */
        static SDL_Texture *pt[8];
        if (!pt[pattern]) {
            pt[pattern] = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 640, 480);
            if (pt[pattern]) { SDL_SetRenderTarget(R, pt[pattern]); pat_raw(pattern); SDL_SetRenderTarget(R, NULL); }
            else pat_raw(pattern);
        }
        if (pt[pattern]) SDL_RenderCopy(R, pt[pattern], NULL, NULL);
        return;
    }
    if (pattern == 8) {   /* scacchiera a un pixel: si prepara una volta sola in una texture (150 mila punti uno per uno erano lentissimi) */
        static SDL_Texture *chk = NULL;
        if (!chk) {
            SDL_Surface *su = SDL_CreateRGBSurfaceWithFormat(0, 640, 480, 32, SDL_PIXELFORMAT_ARGB8888);
            if (su) {
                Uint32 *px = su->pixels;
                for (int y = 0; y < 480; y++) for (int x = 0; x < 640; x++) px[y * (su->pitch / 4) + x] = ((x + y) & 1) ? 0xFF000000u : 0xFFFFFFFFu;
                chk = SDL_CreateTextureFromSurface(R, su); SDL_FreeSurface(su);
                if (chk) SDL_SetTextureScaleMode(chk, SDL_ScaleModeNearest);
            }
        }
        if (chk) SDL_RenderCopy(R, chk, NULL, NULL);
    }
}


/* una pallina grande con il colore scelto (o spenta) */
static void bulb(int cx, int cy, int on, Col c) {
    int r = 38;
    rrect(cx - r - 4, cy - r - 4, 2 * r + 8, 2 * r + 8, r + 4, C_EDGE, 255);
    rrect(cx - r, cy - r, 2 * r, 2 * r, r, on ? c : C_BADGE, 255);
}

static void draw_ledfind(void) {
    panel("LED");
    int px = 40, py = 40, pw = 560, ph = 400;
    bulb(px + pw / 2, py + 150, 0, C_BADGE);
    if (curcand < 0) { text(F_ROW, "Looking for the light...", px + pw / 2, py + 230, C_TEXT, 1); }
    else {
        char l[96];
        snprintf(l, sizeof l, "Look at the light on your console");
        text(F_ROW, l, px + pw / 2, py + 232, C_TEXT, 1);
        text(F_ROW, ledcombo == 3 ? "Is the light on now?" : "Is the light red now?", px + pw / 2, py + 268, C_TEXT, 1);
        snprintf(l, sizeof l, "Test %d of %d: %s", curcand + 1, ncand, cands[curcand].name);
        text(F_SMALL, l, px + pw / 2, py + 306, C_SUB, 1);
    }
    int fx = px + 56, fy = py + ph - 30;
    hint(&fx, fy, "A", "Yes"); hint(&fx, fy, "B", "No, try next");
}

static const Col COL_RED = {232, 66, 54}, COL_GREEN = {46, 190, 120}, COL_BLUE = {60, 120, 230};

static void draw_ledask(int sel) {
    panel("LED");
    int px = 40, py = 40, pw = 560, ph = 400;
    text(F_ROW, "Which colors does your light show?", px + pw / 2, py + 108, C_TEXT, 1);
    const char *lab[3] = {"Red and green", "Red and blue", "Only red"};
    Col a[3] = {COL_GREEN, COL_BLUE, COL_RED};
    for (int i = 0; i < 3; i++) {
        int y = py + 140 + i * 52;
        Col tc = C_TEXT;
        if (sel == i) { rrect(px + 16, y, pw - 32, 44, U(14), C_PILL, 255); tc = C_PILLTEXT; }
        text(F_ROW, lab[i], px + 36, y + 22, tc, 0);
        rrect(px + pw - 84, y + 11, 22, 22, 11, COL_RED, 255);                 /* i colori, come li vedi sulla console */
        if (i < 2) rrect(px + pw - 56, y + 11, 22, 22, 11, a[i], 255);
    }
    text(F_SMALL, "The light is red when charging", px + pw / 2, py + 312, C_SUB, 1);
    text(F_SMALL, "Saved for ZyperOS too (LED Lights > Color)", px + pw / 2, py + 336, C_SUB, 1);
    int fx = px + 56, fy = py + ph - 30;
    hint(&fx, fy, "A", "Choose"); hint(&fx, fy, "B", "Back");
}

static void draw_ledcolor(int sel) {
    panel("LED");
    int px = 40, py = 40, pw = 560, ph = 400;
    Col other = ledcombo == 2 ? COL_BLUE : COL_GREEN;
    int single = ledcombo == 3, both = ledother >= 0;
    Col mix = {(COL_RED.r + other.r) / 2, (COL_RED.g + other.g) / 2, (COL_RED.b + other.b) / 2};
    Col cur = ledval == 2 ? mix : ledval ? COL_RED : single ? C_BADGE : other;
    bulb(px + pw / 2, py + 130, 1, cur);
    const char *lab[3] = {"Red", single ? "Off" : ledcombo == 2 ? "Blue" : "Green", "Both"};
    int n = both ? 3 : 2;
    for (int i = 0; i < n; i++) {
        int y = py + 190 + i * 46;
        Col tc = C_TEXT;
        if (sel == i) { rrect(px + 16, y, pw - 32, 40, U(14), C_PILL, 255); tc = C_PILLTEXT; }
        text(F_ROW, lab[i], px + 36, y + 20, tc, 0);
        if (i == 0 || (!single && i == 1)) rrect(px + pw - 84, y + 9, 22, 22, 11, i == 0 ? COL_RED : other, 255);
        if (i == 2) { rrect(px + pw - 84, y + 9, 22, 22, 11, COL_RED, 255); rrect(px + pw - 56, y + 9, 22, 22, 11, other, 255); }
    }
    char l[96]; if (ledmsg[0]) snprintf(l, sizeof l, "%s", ledmsg); else snprintf(l, sizeof l, "Using: %s", curcand >= 0 ? cands[curcand].name : "-");
    text(F_SMALL, l, px + pw / 2, py + 342, C_SUB, 1);
    int fx = px + 56, fy = py + ph - 24;
    hint(&fx, fy, "A", "Choose"); hint(&fx, fy, "Start", "Light colors"); hint(&fx, fy, "B", "Back");
}

static void draw_dtb(void) {
    panel(dtbmode ? "Change board" : "Change panel");
    int px = 40, py = 40, pw = 560, ph = 400, rows = 5, rh = 38;
    if (!ndtb) { text(F_ROW, bootdir[0] ? "No overlays found" : "The boot partition is not mounted", px + pw / 2, py + 200, C_SUB, 1); }
    if (dtbsel < dtbtop) dtbtop = dtbsel;
    if (dtbsel >= dtbtop + rows) dtbtop = dtbsel - rows + 1;
    for (int i = 0; i < rows && dtbtop + i < ndtb; i++) {
        int k = dtbtop + i, y = py + 86 + i * (rh + 4);
        DtbEntry *x = &dtbs[k];
        Col tc = x->same ? C_TEXT : C_BADGE, vc = x->same ? C_SUB : C_BADGE;   /* ingrigito: schermo diverso */
        if (!x->same) { tc = dark ? (Col){90, 94, 92} : (Col){168, 168, 158}; vc = tc; }
        if (k == dtbsel) { rrect(px + 16, y, pw - 32, rh, U(14), x->same ? C_PILL : C_BADGE, 255); if (x->same) tc = vc = C_PILLTEXT; }
        text(F_ROW, x->label, px + 36, y + rh / 2, tc, 0);
        char v[48]; if (dtbmode) snprintf(v, sizeof v, "%s%s", k == dtbcur ? "In use  " : "", x->note); else snprintf(v, sizeof v, "%s%dx%d", k == dtbcur ? "In use  " : "", x->w, x->h);
        text(F_SMALL, v, px + pw - 36, y + rh / 2, vc, 2);
    }
    SDL_SetRenderDrawColor(R, C_SUB.r, C_SUB.g, C_SUB.b, 255);   /* frecce: c'e' altro sopra o sotto */
    if (dtbtop > 0) for (int i = 0; i < 6; i++) SDL_RenderDrawLine(R, px + pw / 2 - i, py + 80 + i, px + pw / 2 + i, py + 80 + i);
    if (dtbtop + rows < ndtb) for (int i = 0; i < 6; i++) SDL_RenderDrawLine(R, px + pw / 2 - i, py + 86 + rows * (rh + 4) + 4 - i, px + pw / 2 + i, py + 86 + rows * (rh + 4) + 4 - i);
    char l[100];
    if (ndtb && !dtbs[dtbsel].same) snprintf(l, sizeof l, "Grey: may stop the console from starting");
    else if (dtbmode) snprintf(l, sizeof l, "This console says: %s", boardseen[0] ? boardseen : "-");
    else snprintf(l, sizeof l, "Change a screen only to match your console");
    text(F_SMALL, l, px + pw / 2, py + ph - 70, C_SUB, 1);
    int fx = px + 56, fy = py + ph - 30;
    hint(&fx, fy, "A", "Select"); hint(&fx, fy, "B", "Back");
}

static void draw(int sel) {
    if (page == P_MENU) draw_menu(sel); else if (page == P_BUTTONS) draw_buttons(); else if (page == P_LEDFIND) draw_ledfind(); else if (page == P_LEDCOLOR) draw_ledcolor(sel); else if (page == P_DTB) draw_dtb(); else if (page == P_LEDASK) draw_ledask(sel); else if (page == P_CONFIRM) draw_confirm(); else if (page == P_ABOUT) draw_about(); else if (page == P_AUDIO) draw_audio(0); else draw_screen();
    SDL_RenderPresent(R);
}

int main(int argc, char **argv) {
    const char *a = getenv("R36S_ACCENT");
    if (a) { int r, g, b; if (sscanf(a, "%d,%d,%d", &r, &g, &b) == 3) accent = (Col){r, g, b}; }
    const char *t = getenv("R36S_THEME_DEFAULT"); dark = t && atoi(t) == 1;
    const char *c = getenv("R36S_CORNERS"); rounded = !(c && !strcmp(c, "square"));
    if (argc > 1) snprintf(appdir, sizeof appdir, "%s", argv[1]);
    if (argc > 1) { char vp[400]; snprintf(vp, sizeof vp, "%s/version.txt", argv[1]); FILE *vf = fopen(vp, "r"); if (vf) { if (fscanf(vf, "%31s", verstr) != 1) snprintf(verstr, sizeof verstr, "0.1.0"); fclose(vf); } }
    theme();
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) || TTF_Init()) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 3; }
    pad_init();
    led_scan(); led_load(); if (curcand < 0 || !ledcombo) led_autodetect();
    SDL_JoystickEventState(SDL_ENABLE);
    for (int i = 0; i < SDL_NumJoysticks(); i++) { SDL_Joystick *j = SDL_JoystickOpen(i); if (j && SDL_JoystickNumButtons(j) > nbuttons) nbuttons = SDL_JoystickNumButtons(j); }
    const char *shot = getenv("TOOLBOX_SHOT");
    /* sulla console: schermo intero; la tela e' 640x480 e si adatta a schermi di altra forma (R36S Plus, ecc.) */
    SDL_Window *w = SDL_CreateWindow("Toolbox", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 640, 480,
                                     shot ? SDL_WINDOW_HIDDEN : getenv("TOOLBOX_WINDOW") ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!w) { fprintf(stderr, "finestra: %s\n", SDL_GetError()); return 3; }
    R = shot ? SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE) : SDL_CreateRenderer(w, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!R) R = SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE);
    if (!R) { fprintf(stderr, "renderer: %s\n", SDL_GetError()); return 3; }
    SDL_RenderSetLogicalSize(R, 640, 480);
    SDL_ShowCursor(SDL_DISABLE);
    /* i font sono quelli di ZyperOS (menu.ttf = Lexend Regular, title.ttf = Lexend SemiBold): si usano dal sistema */
    const char *dirs[] = {getenv("TOOLBOX_FONTS"), "/mnt/SDCARD/ZyperOS", "/mnt/sdcard/ZyperOS", "/roms/ports/ZyperOS", "."};
    char p[512];
    for (unsigned i = 0; i < sizeof dirs / sizeof *dirs && !F_ROW; i++) {
        if (!dirs[i]) continue;
        snprintf(p, sizeof p, "%s/title.ttf", dirs[i]); F_TITLE = TTF_OpenFont(p, 30);
        snprintf(p, sizeof p, "%s/menu.ttf", dirs[i]);  F_ROW = TTF_OpenFont(p, 22); F_SMALL = TTF_OpenFont(p, 18); F_TINY = TTF_OpenFont(p, 14);
    }
    if (!F_ROW) { /* altri sistemi (dArkOS): un font qualunque, ma l'aspetto resta quello di ZyperOS */
        const char *fb = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
        F_TITLE = TTF_OpenFont(fb, 30); F_ROW = TTF_OpenFont(fb, 22); F_SMALL = TTF_OpenFont(fb, 18); F_TINY = TTF_OpenFont(fb, 14);
    }
    if (!F_TITLE || !F_ROW || !F_SMALL) { fprintf(stderr, "font non trovato\n"); return 3; }
    int sel = getenv("TOOLBOX_SELECT") ? atoi(getenv("TOOLBOX_SELECT")) : 0;
    const char *pg = getenv("TOOLBOX_PAGE");   /* prove: buttons|screen, TOOLBOX_PATTERN=n, TOOLBOX_PRESSED=1,3 */
    if (pg && !strcmp(pg, "buttons")) page = P_BUTTONS;
    if (pg && !strcmp(pg, "screen")) page = P_SCREEN;
    if (getenv("TOOLBOX_SAVELIGHT")) { ledcombo = atoi(getenv("TOOLBOX_SAVELIGHT")); light_save(); page = P_LEDCOLOR; ledval = 1; }   /* prova senza console */
    if (pg && !strcmp(pg, "about")) page = P_ABOUT;
    if (pg && !strcmp(pg, "audio")) page = P_AUDIO;
    if (pg && !strcmp(pg, "board")) { dtbmode = 1; board_load(); page = P_DTB; }
    if (pg && !strcmp(pg, "dtb")) { dtb_load(); page = P_DTB; if (getenv("TOOLBOX_DTBSEL")) dtbsel = atoi(getenv("TOOLBOX_DTBSEL")); }
    if (getenv("TOOLBOX_CONFIRM")) { cfrow = atoi(getenv("TOOLBOX_CONFIRM")); page = P_CONFIRM; confirm_mode = atoi(getenv("TOOLBOX_CMODE")); if (getenv("TOOLBOX_APPLY")) { apply_choice(); confirm_mode = 3; } }
    if (pg && !strcmp(pg, "ledask")) { page = P_LEDASK; sel = 0; }
    if (pg && !strcmp(pg, "ledfind")) { page = P_LEDFIND; if (curcand < 0 && ncand) curcand = 1; }
    if (pg && !strcmp(pg, "ledcolor")) { page = P_LEDCOLOR; if (curcand < 0 && ncand) curcand = 0; if (getenv("TOOLBOX_LEDVAL")) ledval = atoi(getenv("TOOLBOX_LEDVAL")); if (getenv("TOOLBOX_LEDCOMBO")) ledcombo = atoi(getenv("TOOLBOX_LEDCOMBO")); }
    if (getenv("TOOLBOX_PATTERN")) pattern = atoi(getenv("TOOLBOX_PATTERN")) % NPATTERNS;
    if (getenv("TOOLBOX_PRESSED")) { char *q = strdup(getenv("TOOLBOX_PRESSED")); for (char *k = strtok(q, ","); k; k = strtok(NULL, ",")) pressed[atoi(k) & 31] = 1; snprintf(last, sizeof last, "Button %s", getenv("TOOLBOX_PRESSED")); hat = 1; }
    draw(sel);
    if (shot) {
        SDL_Surface *s = SDL_CreateRGBSurface(0, 640, 480, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000);
        SDL_RenderReadPixels(R, NULL, s->format->format, s->pixels, s->pitch);
        SDL_SaveBMP(s, shot);
        return 0;
    }
    Uint32 bdown = 0;   /* B tenuto premuto nella prova dei tasti: 1,2 s per uscire (B e' anche un tasto da provare) */
    typedef struct { int ovl, page, sel, pattern, hat, ledval, curcand, dtbsel, bprog, pressed[32], axis[8]; char last[64]; } Snap;
    Uint32 adown = 0;   /* A tenuto per confermare un cambio che non corrisponde alla console */
    int escblock = 0;   /* dopo la chiusura col B tenuto, il B ancora giu non deve chiudere anche il programma */
    Snap prev, now;
    memset(&prev, 0xff, sizeof prev);
    for (SDL_Event e;;) {
        int got = SDL_WaitEventTimeout(&e, 40);
        aprog = adown ? (int)((SDL_GetTicks() - adown) * 100 / 3000) : 0;
        if (aprog > 100) aprog = 100;
        if (adown && SDL_GetTicks() - adown > 3000) { adown = 0; aprog = 0; apply_choice(); confirm_mode = 3; got = 0; }
        bprog = bdown ? (int)((SDL_GetTicks() - bdown) * 100 / 1200) : 0;
        if (bprog > 100) bprog = 100;
        if (bdown && SDL_GetTicks() - bdown > 1200) { page = P_MENU; sel = 3; bdown = 0; bprog = 0; escblock = 1; memset(pressed, 0, sizeof pressed); got = 0; }
        if (!got) {
            memset(&now, 0, sizeof now);
            now.page = page; now.sel = sel; now.pattern = pattern; now.hat = hat; now.ledval = ledval; now.curcand = curcand; now.dtbsel = dtbsel; now.bprog = bprog / 4 + aprog * 100 / 4 + confirm_mode * 1000 + amode * 100000 + audiosel * 10000000 + iconstyle * 100000000; now.ovl = screen_hint_on();
            memcpy(now.pressed, pressed, sizeof pressed); memcpy(now.axis, axis_val, sizeof axis_dir); snprintf(now.last, sizeof now.last, "%s", last);
            if (memcmp(&now, &prev, sizeof now)) { prev = now; draw(sel); }
            continue;
        }
        do {
        if (e.type == SDL_KEYUP && e.key.keysym.sym == SDLK_RETURN) { adown = 0; aprog = 0; }
        if (e.type == SDL_KEYUP && e.key.keysym.sym == SDLK_ESCAPE) escblock = 0;
        if (e.type == SDL_JOYBUTTONUP && e.jbutton.button == 0) escblock = 0;
        if (escblock && e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) continue;
        if (e.type == SDL_QUIT) goto quit;
        if (page == P_BUTTONS) {
            if (e.type == SDL_JOYBUTTONDOWN || e.type == SDL_JOYBUTTONUP) {
                int dn = e.type == SDL_JOYBUTTONDOWN;
                pressed[e.jbutton.button & 31] = dn;
                if (dn) snprintf(last, sizeof last, "Button %d", e.jbutton.button);
            }
            if (e.type == SDL_JOYHATMOTION) { hat = e.jhat.value; if (hat) snprintf(last, sizeof last, "D-pad"); }
            if (e.type == SDL_JOYAXISMOTION && e.jaxis.axis < 8) {
                axis_val[e.jaxis.axis] = e.jaxis.value; axis_dir[e.jaxis.axis] = e.jaxis.value > 16000 ? 1 : e.jaxis.value < -16000 ? -1 : 0;
                if (axis_dir[e.jaxis.axis]) snprintf(last, sizeof last, "Axis %d", e.jaxis.axis);
            }
            if (e.type == SDL_KEYDOWN) {
                if (e.key.keysym.sym == SDLK_ESCAPE && !e.key.repeat) bdown = SDL_GetTicks();
                if (e.key.keysym.sym != SDLK_ESCAPE) snprintf(last, sizeof last, "Key %s", SDL_GetKeyName(e.key.keysym.sym));
            }
            if (e.type == SDL_KEYUP && e.key.keysym.sym == SDLK_ESCAPE) { bdown = 0; bprog = 0; }
        } else if (e.type == SDL_KEYDOWN) {
            SDL_Keycode k = e.key.keysym.sym;
            if (page == P_LEDFIND) {
                if (k == SDLK_RETURN && curcand >= 0) { led_save(curcand); page = P_LEDCOLOR; sel = 0; ledval = 1; apply_led(1); }
                if (k == SDLK_ESCAPE) {   /* nessun cambiamento: spegni e prova il prossimo */
                    led_set(curcand, 0);
                    if (++curcand >= ncand) { curcand = -1; page = P_MENU; sel = 0; } else led_set(curcand, 1);
                }
                if (k == SDLK_LEFT && curcand > 0) { led_set(curcand, 0); curcand--; led_set(curcand, 1); }
            } else if (page == P_LEDASK) {
                if (k == SDLK_ESCAPE) { page = P_MENU; sel = 0; }
                else if (k == SDLK_UP) sel = (sel + 2) % 3;
                else if (k == SDLK_DOWN) sel = (sel + 1) % 3;
                else if (k == SDLK_RETURN) {
                    ledcombo = sel + 1; led_save(curcand); light_save();
                    if (curcand >= 0) { page = P_LEDCOLOR; sel = 0; ledval = 1; apply_led(1); }
                    else if (ncand) { curcand = 0; led_set(0, 1); page = P_LEDFIND; }
                    else page = P_MENU;
                }
            } else if (page == P_DTB) {
                if (k == SDLK_ESCAPE) { page = P_MENU; sel = 4 + dtbmode; }
                int dir = k == SDLK_DOWN ? 1 : k == SDLK_UP ? -1 : 0;   /* si scorre su tutte le righe; quelle in grigio non si potranno scegliere */
                if (dir && dtbsel + dir >= 0 && dtbsel + dir < ndtb) dtbsel += dir;
                if (k == SDLK_RETURN && !e.key.repeat && ndtb && bootdir[0]) {
                    cfrow = dtbsel; aprog = 0; adown = 0; page = P_CONFIRM;
                    if (dtbsel == dtbcur) { confirm_mode = 3; snprintf(cfmsg, sizeof cfmsg, "Already in use."); }
                    else confirm_mode = dtbs[dtbsel].same ? 1 : 2;
                }
            } else if (page == P_AUDIO) {
                if (k == SDLK_ESCAPE) { audio_close(); page = P_MENU; sel = 1; }
                if (k == SDLK_UP) audiosel = (audiosel + 3) % 4;
                if (k == SDLK_DOWN) audiosel = (audiosel + 1) % 4;
                if (k == SDLK_RETURN && !e.key.repeat && adev) { amode = amode == audiosel + 1 ? 0 : audiosel + 1; at = 0; }
            } else if (page == P_ABOUT) {
                if (k == SDLK_ESCAPE) { page = P_MENU; sel = 6; }
                if (k == SDLK_RETURN && !e.key.repeat) { iconstyle = (iconstyle + 1) % 3; icon_apply(); }
            } else if (page == P_CONFIRM) {
                if (k == SDLK_ESCAPE) { page = P_DTB; adown = 0; aprog = 0; }
                else if (k == SDLK_RETURN && !e.key.repeat) {
                    if (confirm_mode == 3) { page = P_DTB; }
                    else if (confirm_mode == 1) { apply_choice(); confirm_mode = 3; }
                    else adown = SDL_GetTicks();
                }
            } else if (page == P_LEDCOLOR) {
                if (k == SDLK_ESCAPE) { led_restore(); page = P_MENU; sel = 0; }
                int nsel = ledother >= 0 ? 3 : 2;
                if (k == SDLK_UP) sel = (sel + nsel - 1) % nsel;
                if (k == SDLK_DOWN) sel = (sel + 1) % nsel;
                if (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_RETURN) { ledval = sel == 0 ? 1 : sel == 1 ? 0 : 2; apply_led(ledval); }
                if (k == SDLK_F1) { led_set(curcand, 0); if (ledother >= 0) led_set(ledother, 0); page = P_LEDASK; sel = ledcombo ? ledcombo - 1 : 0; }
            } else if (page == P_SCREEN) {
                if (k == SDLK_ESCAPE) page = P_MENU;
                if (k == SDLK_RETURN || k == SDLK_RIGHT) pattern = (pattern + 1) % NPATTERNS;
                if (k == SDLK_LEFT) pattern = (pattern + NPATTERNS - 1) % NPATTERNS;
            } else {
                if (k == SDLK_ESCAPE) goto quit;
                if (k == SDLK_UP) sel = (sel + NROWS - 1) % NROWS;
                if (k == SDLK_DOWN) sel = (sel + 1) % NROWS;
                if (k == SDLK_RETURN) { if (sel == 0) { ledmsg[0] = 0; light_load(); if (!ledcombo) { page = P_LEDASK; sel = 0; } else if (curcand >= 0) { page = P_LEDCOLOR; sel = 0; ledval = 1; apply_led(1); } else if (ncand) { curcand = 0; led_set(0, 1); page = P_LEDFIND; } }
                    if (sel == 1) { page = P_AUDIO; audiosel = 0; audio_open(); } if (sel == 2) { page = P_SCREEN; pattern = 0; screen_t0 = SDL_GetTicks(); } if (sel == 4) { dtbmode = 0; dtb_load(); page = P_DTB; } if (sel == 5) { dtbmode = 1; board_load(); page = P_DTB; } if (sel == 6) page = P_ABOUT;
                    if (sel == 3) { page = P_BUTTONS; memset(pressed, 0, sizeof pressed); last[0] = 0; hat = 0; } }
            }
        }
        } while (SDL_PollEvent(&e));   /* tutti gli eventi in coda, poi un solo disegno, e solo se qualcosa si vede cambiato */
        memset(&now, 0, sizeof now);
        now.page = page; now.sel = sel; now.pattern = pattern; now.hat = hat; now.ledval = ledval; now.curcand = curcand; now.dtbsel = dtbsel; now.bprog = bprog / 4 + aprog * 100 / 4 + confirm_mode * 1000 + amode * 100000 + audiosel * 10000000 + iconstyle * 100000000; now.ovl = screen_hint_on();
        memcpy(now.pressed, pressed, sizeof pressed); memcpy(now.axis, axis_val, sizeof axis_dir); snprintf(now.last, sizeof now.last, "%s", last);
        if (memcmp(&now, &prev, sizeof now)) { prev = now; draw(sel); }
    }
quit:
    audio_close();
    led_restore();
#ifdef __linux__
    if (bootmounted) umount("/tmp/toolbox-boot");
#endif
    return 0;
}
