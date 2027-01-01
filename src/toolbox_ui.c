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
#include <signal.h>
#include <unistd.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <time.h>

typedef struct { Uint8 r, g, b; } Col;
static SDL_Renderer *R;
static TTF_Font *F_TITLE, *F_ROW, *F_SMALL, *F_TINY, *F_LABEL, *F_MENU;
static int dark = 0, rounded = 1;
static Col accent = {190, 242, 60};
static Col C_BG, C_PANEL, C_TEXT, C_SUB, C_SOFT, C_LINE, C_PILL, C_PILLTEXT, C_BADGE;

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
        C_BG = HEX(GROUND_DARK[tone]); C_PANEL = HEX(0x1d201e); C_SOFT = HEX(0xc3c3ba); C_TEXT = HEX(0xe4e2d8); C_SUB = HEX(0x969998);
        C_LINE = HEX(0x3a3e3c); C_EDGE = HEX(0x3a3e3c); C_BADGE = HEX(0x303433);
        Col g0 = HEX(GROUND_DARK[0]), g = C_BG; int d[3] = {g.r - g0.r, g.g - g0.g, g.b - g0.b};
        C_PANEL = shift(C_PANEL, d, 0.7f); C_LINE = C_EDGE = shift(C_EDGE, d, 1); C_BADGE = shift(C_BADGE, d, 1);
    } else {      /* Beard */
        C_BG = HEX(GROUND_LIGHT[tone]); C_PANEL = HEX(0xf5f4ee); C_SOFT = HEX(0x3d403e); C_TEXT = HEX(0x1a1c1a); C_SUB = HEX(0x5a5d5a);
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

/* I tasti in fondo: hint() li mette in coda e hint_flush(), a fine pagina, li disegna centrati, qualunque sia la scritta.
   La x che si passa non conta piu' */
static struct { int y; char key[8], label[48]; } hq[8]; static int nhq = 0;
static void hint_draw(int x, int y, const char *key, const char *label);
static int hint_width(const char *key, const char *label);
static void hint_at(int *x, int y, const char *key, const char *label) { hint_draw(*x, y, key, label); *x += hint_width(key, label) + 22; }   /* dove dice la pagina: accanto a una nota */
static void hint(int *x, int y, const char *key, const char *label) {
    if (nhq < 8) { hq[nhq].y = y; snprintf(hq[nhq].key, sizeof hq[0].key, "%s", key); snprintf(hq[nhq].label, sizeof hq[0].label, "%s", label); nhq++; }
    (void)x;
}
static int hint_width(const char *key, const char *label) { int w = 0; TTF_SizeUTF8(F_SMALL, label, &w, NULL); return (strlen(key) > 1 ? 52 : 22) + 8 + w; }
static void hint_draw(int x, int y, const char *key, const char *label) { /* cerchietto con la lettera, poi l'azione */
    int kw = strlen(key) > 1 ? 52 : 22;   /* A, B: cerchietto; Start: pillola */
    rrect(x, y - 11, kw, 22, 11, C_BADGE, 255);   /* tasto: raised */
    text(F_SMALL, key, x + kw / 2, y, C_SUB, 1);
    text(F_SMALL, label, x + kw + 8, y, C_SUB, 0);
}
static int hint_w(const char *key, const char *label) { int w = 0; TTF_SizeUTF8(F_SMALL, label, &w, NULL); return (strlen(key) > 1 ? 52 : 22) + 8 + w; }   /* larghezza di un hint senza lo spazio finale: per centrare un gruppo */
static void hint_flush(void) {
    int cw = 0, ch = 0; SDL_RenderGetLogicalSize(R, &cw, &ch); if (cw <= 0) cw = 640;
    for (int i = 0, j; i < nhq; i = j) {   /* una riga alla volta */
        int sum = 0, gap = 22; for (j = i; j < nhq && hq[j].y == hq[i].y; j++) sum += hint_w(hq[j].key, hq[j].label);
        if (j - i > 1 && sum + gap * (j - i - 1) > 590) gap = (590 - sum) / (j - i - 1);   /* tanti tasti: si stringono */
        int x = (cw - sum - gap * (j - i - 1)) / 2;
        for (int k = i; k < j; k++) { hint_draw(x, hq[k].y, hq[k].key, hq[k].label); x += hint_w(hq[k].key, hq[k].label) + gap; }
    }
    nhq = 0;
}
static void fit_text_f(char *dst, size_t n, const char *src, int maxw, TTF_Font *f) {   /* accorcia con ... il testo che non entra */
    snprintf(dst, n, "%s", src); int w = 0; TTF_SizeUTF8(f, dst, &w, NULL); if (w <= maxw) return;
    char t[200]; size_t k = strlen(src); if (k > sizeof t - 4) k = sizeof t - 4;
    while (k > 0) {
        k--; while (k > 0 && ((unsigned char)src[k] & 0xC0) == 0x80) k--;
        snprintf(t, sizeof t, "%.*s...", (int)k, src); TTF_SizeUTF8(f, t, &w, NULL);
        if (w <= maxw) break;
    }
    snprintf(dst, n, "%s", t);
}
static void fit_text(char *dst, size_t n, const char *src, int maxw) { fit_text_f(dst, n, src, maxw, F_SMALL); }
/* menu a schede (sinistra/destra o L1/R1): Toolbox, Test, Hardware */
static const char *TAB_NAME[3] = {"Toolbox", "Test", "Hardware"};
static const char *TAB_ROWS[3][8] = {{"LED", "Wi-Fi", "Bluetooth", "Battery", "Sensors", "Autostart", "Services", "About"}, {"Audio test", "Screen test", "Buttons test", "Benchmark"}, {"Change panel", "Change board", "Frequencies", "Overclock"}};
static const int TAB_N[3] = {8, 4, 4};
static int tab = 0, tsel[3] = {0, 0, 0}, tab_dir = 0; static Uint32 tab_t0 = 0;   /* cambio scheda: nome 96 u, righe 64 u, 160 ms curva out */
static int list_xoff = 0;
static const char **list_tabs = NULL; static int list_tab_n = 0, list_tab_on = 0;   /* se list_tabs c'e', l'intestazione e' la barra delle schede */
enum { P_MENU, P_BUTTONS, P_SCREEN, P_LEDFIND, P_LEDCOLOR, P_DTB, P_LEDASK, P_CONFIRM, P_ABOUT, P_AUDIO, P_BT, P_KCONF, P_KDL, P_STARTUP, P_SERVICES, P_BATTERY, P_BENCH, P_WIFI, P_SENSORS, P_FREQ, P_OC };
static int sn_inst = 0, sn_run = 0;   /* registro temperature: pagina Sensors e riga in Services */
static int page = P_MENU, pattern = 0;
static int on_darkos = 0;   /* TOOLBOX_OS=darkos (Toolbox.sh): le funzioni legate a ZyperOS restano in grigio */
#define ONLY_ZY "Only on ZyperOS for now"
/* righe del menu che senza ZyperOS non si aprono: Sensors, About e tutta la scheda Test restano */
static int os_locked(int t, int r) { return on_darkos && t == 2 && r < 2; }
/* dArkOS: Autostart (indice 5 del primo tab) non c'e', le righe dopo salgono di uno */
static int tab_n(int t) { return TAB_N[t] - (on_darkos && t == 0); }
static int tab_row(int t, int i) { return on_darkos && t == 0 && i >= 5 ? i + 1 : i; }
static int oc_writing = 0;   /* Overclock: scrittura in corso, schermata ferma fino a quella del riavvio */
static int fq_todo = 0, oc_then = 0;   /* livelli turbo da applicare (bit 1 CPU, 2 GPU, 4 RAM); oc_then: dopo, si scrive il file di avvio */
static int fqsel = 0; static char fq_msg[160]; static int fq_lvl = 0; static int fq_glvl = 0; static int fq_rlvl = 0;   /* Turbo boost: livello appena scelto, finche' il comando non e' finito (MHz) */
#define NPATTERNS 9
static int pressed[32], nbuttons = 0, hat = 0, axis_dir[8], axis_val[8];
static int jmap[32];   /* tasto fisico del pad -> numero che la schermata Tasti usa (A 1, B 0, X 2, Y 3, L1 4, R1 5, L2 6, R2 7, Select 8, Start 9, FN 10, L3 11, R3 12, croce 13-16) */
static int show_sticks = 1;   /* TOOLBOX_STICKS la da' ZyperOS: la Brick non ha stick */
static const char *dev_name = "";
static volatile int cur_page = 0;
/* se il programma cade, una riga in ui.log dice quale segnale e in quale pagina; poi Toolbox.sh scrive crash.log */
static void on_crash(int sig) {
    char m[64]; int n = snprintf(m, sizeof m, "crash: signal %d, page %d\n", sig, cur_page);
    if (n > 0) { ssize_t r = write(2, m, (size_t)n); (void)r; }
    _exit(128 + sig);
}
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
static char trig_orig[48][40]; static int trig_taken[48]; static char bri_orig[48][12];   /* e la luminosita' che aveva (su alcune board 0 = un altro colore) */   /* il trigger che il sistema aveva (es. carica batteria), da rimettere */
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
        else if (bri_orig[i][0]) { snprintf(tp, sizeof tp, "%s/sys/class/leds/%s/brightness", sysroot(), cands[i].name); wfile(tp, bri_orig[i]); }   /* senza trigger: rimette il valore di prima */
        trig_taken[i] = 0;
    }
}
static void apply_led(int v) { if (v == 2) { led_set(curcand, 1); if (ledother >= 0) led_set(ledother, 1); return; } led_set(curcand, v); if (ledother >= 0) led_set(ledother, !v); }
/* ZyperOS, luce unica rosso/verde (red:status): il colore a riposo e' il suo, MENU > LED Lights > Color, cioe' la parola
   "one=red" in side-lights (senza: verde o blu). La si scrive come fa lui e si avvisa gauge con SIGHUP, che rilegge il file. */
static void side_path(char *d, int n) { const char *u = getenv("USERDATA_PATH"); snprintf(d, n, "%s%s/side-lights", sysroot(), u ? u : ""); }   /* la cartella la dice il sistema */
static int zy_one(void) {
    if (on_darkos || !getenv("USERDATA_PATH") || curcand < 0 || curcand >= ncand || strcmp(cands[curcand].name, "red:status")) return 0;
    char p[400]; snprintf(p, sizeof p, "%s/usr/sbin/gauge", sysroot());
    return access(p, F_OK) == 0;
}
static int zy_led_red(void) {
    char p[400], w[64]; int red = 0; side_path(p, sizeof p);
    FILE *f = fopen(p, "r");
    while (f && fscanf(f, "%63s", w) == 1) if (!strncmp(w, "one=", 4)) red = !strcmp(w + 4, "red");
    if (f) fclose(f);
    return red;
}
static int zy_led_save(int red) {
    char p[400], t[420], w[64], line[600] = ""; side_path(p, sizeof p); snprintf(t, sizeof t, "%s.new", p);
    FILE *f = fopen(p, "r");
    while (f && fscanf(f, "%63s", w) == 1) if (strncmp(w, "one=", 4) && strlen(line) + strlen(w) + 2 < sizeof line) { if (line[0]) strcat(line, " "); strcat(line, w); }
    if (f) fclose(f);
    if (!line[0]) strcpy(line, "auto");   /* file mancante: il valore di partenza di ZyperOS */
    f = fopen(t, "w"); if (!f) return -1;
    int bad = fprintf(f, "%s%s\n", line, red ? " one=red" : "") < 0; fflush(f); fsync(fileno(f)); bad |= fclose(f) != 0;
    if (bad || rename(t, p)) return -1;
    if (!sysroot()[0] && system("kill -HUP $(pidof gauge) 2>/dev/null")) {}
    return 0;
}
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
            char bp[300]; snprintf(bp, sizeof bp, "%s/sys/class/leds/%s/brightness", sysroot(), cands[c].name);
            bri_orig[c][0] = 0; FILE *bf = fopen(bp, "r"); if (bf) { if (fscanf(bf, "%10s", bri_orig[c]) != 1) bri_orig[c][0] = 0; fclose(bf); }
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
static int ledin = 1;   /* dArkOSen: il colore che c'era entrando nella pagina */
static int led_darkos_enter(void) {
    for (int i = 0; i < ncand; i++) if (cands[i].gpio == 77) {
        char p[300], c = '1'; snprintf(p, sizeof p, "%s/sys/class/gpio/gpio77/value", sysroot());
        FILE *f = fopen(p, "r"); if (f) { int g = fgetc(f); if (g == '0') c = '0'; fclose(f); }
        curcand = i; ledother = -1; ledcombo = 1; ledval = ledin = c == '1';
        return 1;
    }
    return 0;
}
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
        if (!strcmp(x->id, "r36xx")) { lab = "R36XX"; note = "Wi-Fi chip, also V30"; }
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

static int foot_cy(void) { int pad = U(56), co = TTF_FontLineSkip(F_LABEL) + pad + pad / 2, ph = co + 6 * U(72) + pad / 2 + 2 + U(44) + pad * 7 / 12; return (12 + co + 6 * U(72) + pad / 4 + 2 + 12 + ph - U(3)) / 2; }   /* centro della legenda dei tasti, come in list_panel */
static void panel_paint(const char *title) {   /* stessa cornice e altezza delle liste (list_panel): 6 righe, filetto sotto il titolo e filetto sopra il piede */
    SDL_SetRenderDrawColor(R, C_BG.r, C_BG.g, C_BG.b, 255);
    SDL_RenderClear(R);
    int pw = U(976), px = (640 - pw) / 2, py = 12, rad = U(28), fr = U(3), pad = U(56), row_h = U(72);
    int head_h = TTF_FontLineSkip(F_LABEL) + pad, content_off = head_h + pad / 2, foot_h = pad / 2 + 2 + U(44);
    int ph = content_off + 6 * row_h + foot_h + pad * 7 / 12;
    for (int k = 3; k >= 1; k--) rrect(px - k, py + 2 + k, pw + 2 * k, ph, rad + k, (Col){0, 0, 0}, dark ? 20 : 7);   /* ombra */
    rrect(px, py, pw, ph, rad, C_EDGE, 255);
    rrect(px + fr, py + fr, pw - 2 * fr, ph - 2 * fr, rad - fr, C_PANEL, 255);
    text(F_LABEL, title, px + pw / 2, py + (head_h - pad / 2) / 2 + 4, C_SOFT, 1);
    SDL_SetRenderDrawColor(R, C_LINE.r, C_LINE.g, C_LINE.b, 255);
    SDL_Rect ln = {px + pad, py + head_h, pw - 2 * pad, 2}; SDL_RenderFillRect(R, &ln);
    SDL_Rect fl = {px + pad, py + content_off + 6 * row_h + pad / 4, pw - 2 * pad, 2}; SDL_RenderFillRect(R, &fl);
}
static void panel(const char *title) {
    nhq = 0;   /* un pannello copre quello di prima, tasti compresi */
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
    if (on_darkos) return;   /* il file di avvio e' di ZyperOS: qui non si scrive */
    if (ledcombo != 1 && ledcombo != 2) return;   /* solo rosso: non c e niente da dire a ZyperOS */
    if (!bootdir[0]) find_boot();
    if (!bootdir[0]) { snprintf(ledmsg, sizeof ledmsg, "Boot partition not found: not saved"); return; }
    const char *v = ledcombo == 1 ? "green" : "blue";
    Op op[1] = {{"zy_light", v}};
    if (edit_boot(op, 1) || !verify_boot("zy_light", v)) snprintf(ledmsg, sizeof ledmsg, "Could not save to the boot file");
    else snprintf(ledmsg, sizeof ledmsg, "Saved to the boot file: light %s", v);
}
static int aprog = 0;
/* placca di selezione: scivola in 120 ms (DS_MS_QUICK) con la curva "out" di ZyperOS, 1 - (1-t)^5 */
static int list_moving = 0, glide_ms = 120;   /* glide_ms: 120 a riposo, piu' corto col tasto tenuto (keyrepeat.h: ms * every / 90) */
static float ease_out(float t) { float u = 1 - t; return 1 - u * u * u * u * u; }
static float plate_y(int id, float tgt) {
    static float from[16], to[16], cur[16]; static Uint32 t0[16]; static int init[16];
    id &= 15;
    if (!init[id]) { init[id] = 1; from[id] = to[id] = cur[id] = tgt; }
    if (tgt != to[id]) { from[id] = cur[id]; to[id] = tgt; t0[id] = SDL_GetTicks(); }
    float t = (SDL_GetTicks() - t0[id]) / (float)glide_ms;
    if (t >= 1) { cur[id] = to[id]; return cur[id]; }
    cur[id] = from[id] + (to[id] - from[id]) * ease_out(t); list_moving = 1;
    return cur[id];
}
static Col col_mix(Col a, Col b, float t) { return (Col){(int)(a.r + (b.r - a.r) * t), (int)(a.g + (b.g - a.g) * t), (int)(a.b + (b.b - a.b) * t)}; }
/* riga di una lista come ZyperOS: 72 unita' (45 px), pillola accent di raggio 14 a 28 dal bordo, testo a 56 */
#define NROW_H 45
static void nrow_bg(int px, int pw, int y, Col c) { rrect(px + U(28), (int)(plate_y(100 + page, (float)y) + 0.5f), pw - U(56), NROW_H, U(14), c, 255); }
static void draw_confirm(void) {
    panel(dtbmode ? "Change board" : "Change panel");
    int px = 15, py = 40, pw = 610, ph = 400, cx = px + pw / 2;
    DtbEntry *x = &dtbs[cfrow];
    if (confirm_mode == 3) {
        text(F_MENU, cfmsg, cx, py + 180, C_TEXT, 1);
        text(F_SMALL, "A backup of the original file is kept.", cx, py + 244, C_SUB, 1);
        int fx = px + 120, fy = foot_cy(); hint(&fx, fy, "A", "OK");
        return;
    }
    text(F_MENU, x->label, cx, py + 104, C_TEXT, 1);
    if (confirm_mode == 1) {
        text(F_SMALL, "A backup of the original file is kept.", cx, py + 160, C_SUB, 1);
        text(F_SMALL, "The change applies after a restart.", cx, py + 188, C_SUB, 1);
        int fx = px + 120, fy = foot_cy(); hint(&fx, fy, "A", "Yes, change"); hint(&fx, fy, "B", "No");
        return;
    }
    Col warn = dark ? (Col){255, 190, 90} : (Col){170, 90, 0};
    text(F_SMALL, "This does not match your console.", cx, py + 150, warn, 1);
    text(F_SMALL, "It may stop it from starting again.", cx, py + 176, warn, 1);
    text(F_SMALL, "Only do it if you are changing a part,", cx, py + 214, C_SUB, 1);
    text(F_SMALL, "or moving this card to another device.", cx, py + 240, C_SUB, 1);
    int fy = foot_cy();
    if (aprog > 0) {
        rrect(px + 35, fy - 8, pw - 70, 16, 8, C_BADGE, 255);
        rrect(px + 35, fy - 8, 16 + (pw - 70 - 16) * aprog / 100, 16, 8, C_PILL, 255);
    } else { int fx = px + 120; hint(&fx, fy, "A", "Hold to continue"); hint(&fx, fy, "B", "Cancel"); }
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
    int px = 15, py = 40, pw = 610;
    for (int i = 0; i < 4; i++) {
        int y = py + 82 + i * NROW_H;
        Col tc = C_SOFT, vc = C_SUB;
        if (i == audiosel) { nrow_bg(px, pw, y, C_PILL); tc = C_PILLTEXT; vc = col_mix(C_PILL, C_PILLTEXT, 0.72f); }
        text(F_MENU, AUDIO_ROWS[i], px + 35, y + NROW_H / 2, tc, 0);
        if (amode == i + 1) text(F_MENU, "Playing", px + pw - 35, y + NROW_H / 2, vc, 2);
    }
    text(F_SMALL, audio_failed ? "No audio device found" : "A plays or stops. Soft beeps, low volume.", px + pw / 2, py + 82 + 4 * NROW_H + 22, audio_failed ? C_TEXT : C_SUB, 1);
    int fx = px + 120, fy = foot_cy(); hint(&fx, fy, "A", "Play / stop"); hint(&fx, fy, "B", "Back");
}

static char verstr[32] = "0.1.0";
static void icon_apply(void) {   /* salva la scelta e rifa l icona dello scaffale Ports con lo stesso generatore */
    led_save(curcand);
    char cmd[900];
    snprintf(cmd, sizeof cmd, "python3 '%s/make_toolbox_icon.py' '%s/../images/Toolbox-image.png' %s auto >/dev/null 2>&1", appdir, appdir, ICON_NAME[iconstyle]);
    if (system(cmd)) {}
}
/* About: Y = report del dispositivo (report.sh make), in un thread; il file va in <app>/report/ */
static SDL_Thread *rp_th = NULL; static volatile int rp_state = 0, rp_rc = 0; static char rp_out[300], rp_cmd[400], rp_msg[160] = ""; static int rp_kind = 0;   /* kind: 1 suggerimento "Hold to generate", 2 testo di stato (Making / Saved / errore) */
static int rp_thread(void *u) { (void)u; rp_out[0] = 0; FILE *f = popen(rp_cmd, "r"); int r = -1; if (f) { size_t k = fread(rp_out, 1, sizeof rp_out - 1, f); rp_out[k] = 0; r = pclose(f); r = r == -1 ? -1 : (r >> 8) & 255; } rp_rc = r; rp_state = 2; return 0; }
static void rp_start(void) {
    if (rp_state == 1) return; if (rp_th) { SDL_WaitThread(rp_th, NULL); rp_th = NULL; }
    snprintf(rp_cmd, sizeof rp_cmd, "sh '%s/report.sh' make 2>&1", appdir);
    snprintf(rp_msg, sizeof rp_msg, "Making the report..."); rp_kind = 2; rp_state = 1;
    rp_th = SDL_CreateThread(rp_thread, "rp", NULL); if (!rp_th) rp_thread(NULL);
}
static int btver;   /* definita piu' sotto (forza il ridisegno) */
static void rp_poll(void) {
    if (rp_state != 2) return;
    if (rp_th) { SDL_WaitThread(rp_th, NULL); rp_th = NULL; } rp_state = 0;
    char *nl = strchr(rp_out, '\n'); if (nl) *nl = 0;
    rp_kind = 2; if (rp_rc == 0 && rp_out[0]) snprintf(rp_msg, sizeof rp_msg, "Saved:\n%.140s", rp_out); else snprintf(rp_msg, sizeof rp_msg, "The report failed.\n%.100s", rp_out[0] ? rp_out : "No details.");
    btver++;
}
static void draw_about(void) {
    panel("About");
    int px = 40, py = 22, pw = 560, cx = px + pw / 2;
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
    int fx = px + 150, fy = foot_cy();
    snprintf(l, sizeof l, "Icon: %s", ICON_LABEL[iconstyle]);
    if (aprog > 0 && page == P_ABOUT) { rrect(px + 10, fy - 8, pw - 20, 16, 8, C_BADGE, 255); rrect(px + 10, fy - 8, 16 + (pw - 36) * aprog / 100, 16, 8, C_PILL, 255); }   /* X tenuto: barra (parte a 450 ms, como Services) */
    else if (rp_msg[0] && rp_kind == 2) {   /* durante y despues: solo el texto, sin glifos */
        char m1[160], m2[160] = "", t[160]; const char *nl = strchr(rp_msg, '\n'); snprintf(t, sizeof t, "%.*s", nl ? (int)(nl - rp_msg) : (int)strlen(rp_msg), rp_msg); fit_text(m1, sizeof m1, t, pw - 20); if (nl) fit_text(m2, sizeof m2, nl + 1, pw - 20);
        text(F_SMALL, m1, px + 10, fy - (m2[0] ? 11 : 0), C_SUB, 0); if (m2[0]) text(F_SMALL, m2, px + 10, fy + 11, C_SUB, 0);
    } else if (rp_msg[0] && rp_kind == 1) { fx = px + pw / 2 - hint_w("X", "Hold to generate") / 2; hint(&fx, fy, "X", "Hold to generate");
    } else { fx = px + pw / 2 - (hint_w("A", l) + 22 + hint_w("B", "Back") + 22 + hint_w("X", "Device report")) / 2; hint(&fx, fy, "A", l); hint(&fx, fy, "B", "Back"); hint(&fx, fy, "X", "Device report"); }
}

static void draw(int sel);
/* Bluetooth: chip USB (es. RTL8723BU saldato), driver su SD, accensione. Tutta la logica sta in bt/bt.sh */
static int btsel = 0, btver = 0, bt_present = 0, bt_inst = 0, bt_on = 0, bt_payload = 0;
static char bt_msg[120] = "";
static char bt_kwhy[160] = ""; static int bt_kok = 0;
static int bt_kern = 0, bt_known = 0, bt_codec = 1, bt_pick = 1, bt_hs = 0;   /* codec: 0 SBC Low, 1 SBC, 2 SBC XQ, 3 AAC, 4 LDAC; bt_hs: 0 nessuna, 1 non connessa, 2 connessa */
static char bt_hsname[48] = "";
static int bt_svc = 0;   /* 0 nessuno, 1 attivo, 2 fermo, 3 da riparare, 4 sta partendo */
#define NCODEC 5
static char bt_active[24] = "";
/* kbps nella descrizione in basso: misurati sulla console con le AirPods (byte TX di hci0 con la musica, overhead L2CAP/HCI compreso):
   SBC Low 223, SBC 356, SBC XQ 427-470, AAC 227. LDAC non provato: nominale della modalita' media (660), calcolo non misurato. */
static const char *CODEC_NAME[NCODEC] = {"SBC Low", "SBC", "SBC XQ", "AAC", "LDAC"};
static const char *CODEC_ID[NCODEC] = {"sbclow", "sbc", "sbcxq", "aac", "ldac"};
static const char *CODEC_CAP[NCODEC] = {"Steadier link, lower quality. Any headset.", "Lowest delay. Works with every headset.", "Better sound. Did not always start with AirPods.", "Good sound, what AirPods use. Needs headset support.", "Best sound, more delay. Needs headset support."};
static const char *CODEC_CAP2[NCODEC] = {"About 223 kbps.", "About 356 kbps.", "About 450 kbps.", "About 227 kbps.", "About 660 kbps (calculated)."};
static int bt_rate = 0;   /* dArkOS: la frequenza vera delle cuffie (bt.sh status) */
static void bt_parse(const char *text) {
    bt_rate = 0;
    char ln[80]; bt_kern = 0; bt_present = bt_inst = bt_on = bt_payload = bt_hs = bt_svc = 0; bt_active[0] = 0; bt_hsname[0] = 0;
    for (const char *q = text; *q; ) {
        size_t k = strcspn(q, "\n"); snprintf(ln, sizeof ln, "%.*s", (int)k, q); q += k + (q[k] ? 1 : 0);
        if (!strncmp(ln, "module=present", 14)) bt_present = 1;
        if (!strncmp(ln, "driver=installed", 16)) bt_inst = 1;
        if (!strncmp(ln, "running=on", 10)) bt_on = 1;
        if (!strncmp(ln, "payload=yes", 11)) bt_payload = 1;
        if (!strncmp(ln, "codec=", 6)) { ln[strcspn(ln, "\r\n")] = 0; for (int c = 0; c < NCODEC; c++) if (!strcmp(ln + 6, CODEC_ID[c])) bt_codec = c; }
        if (!strncmp(ln, "kernel=", 7)) bt_kern = !strncmp(ln + 7, "supported", 9) ? 1 : !strncmp(ln + 7, "unsupported", 11) ? 2 : !strncmp(ln + 7, "compatible", 10) ? 3 : 0;
        if (!strncmp(ln, "kernelwhy=", 10)) { ln[strcspn(ln, "\r\n")] = 0; snprintf(bt_kwhy, sizeof bt_kwhy, "%s", ln + 10); }
        if (!strncmp(ln, "kernelok=", 9)) bt_kok = !strncmp(ln + 9, "yes", 3);
        if (!strncmp(ln, "service=", 8)) bt_svc = !strncmp(ln + 8, "running", 7) ? 1 : !strncmp(ln + 8, "stopped", 7) ? 2 : !strncmp(ln + 8, "broken", 6) ? 3 : !strncmp(ln + 8, "starting", 8) ? 4 : 0;
        if (!strncmp(ln, "rate=", 5)) bt_rate = atoi(ln + 5);
        if (!strncmp(ln, "hsname=", 7)) { snprintf(bt_hsname, sizeof bt_hsname, "%s", ln + 7); bt_hsname[strcspn(bt_hsname, "\r\n")] = 0; }
        if (!strncmp(ln, "hs=connected", 12)) bt_hs = 2; else if (!strncmp(ln, "hs=disconnected", 15)) bt_hs = 1;
        if (!strncmp(ln, "active=", 7)) { snprintf(bt_active, sizeof bt_active, "%s", ln + 7); bt_active[strcspn(bt_active, "\r\n")] = 0; }
    }
    bt_pick = bt_codec; bt_known = 1; btver++;
}
/* i comandi lunghi (cambio codec, connessione) girano in un thread: la schermata resta viva e mostra "Please wait" animato */
static SDL_Thread *bt_th = NULL; static volatile int bt_busy = 0, bt_done = 0, bt_rc = 0, bt_need_anim = 0;
static char bt_cmd[400], bt_ok[100], bt_fail[100];
static char bt_stat[3000]; static SDL_Thread *bt_cth = NULL; static volatile int bt_chk = 0;   /* bt_chk: 0 fermo, 1 sta controllando, 2 finito */
static int bt_scanning = 0, bt_scan_on = 0, bt_nfound = 0, bt_fsel = 0;
static struct { char mac[20], name[48]; } bt_found[16];
static void bt_scan_read(void) {   /* bt.sh scan lascia qui "dev=MAC|nome" */
    bt_nfound = bt_fsel = 0;
    const char *path = getenv("BT_SCAN") ? getenv("BT_SCAN") : "/tmp/toolbox-bt.scan";
    FILE *f = fopen(path, "r");
    for (char l[120]; f && bt_nfound < 16 && fgets(l, sizeof l, f);) {
        char *bar = strchr(l, '|'); if (strncmp(l, "dev=", 4) || !bar) continue;
        *bar = 0; bar[1 + strcspn(bar + 1, "\r\n")] = 0;
        snprintf(bt_found[bt_nfound].mac, sizeof bt_found[0].mac, "%s", l + 4);
        snprintf(bt_found[bt_nfound].name, sizeof bt_found[0].name, "%s", bar + 1); bt_nfound++;
    }
    if (f) fclose(f);
}
static int bt_check_thread(void *u) {   /* il controllo (bt.sh status) gira a parte: la pagina si apre subito e mostra "Checking..." */
    (void)u; char cmd[400]; bt_stat[0] = 0;
    snprintf(cmd, sizeof cmd, "sh '%s/bt/bt.sh' status 2>/dev/null", appdir);
    FILE *f = popen(cmd, "r"); if (f) { size_t n = fread(bt_stat, 1, sizeof bt_stat - 1, f); bt_stat[n] = 0; pclose(f); }
    bt_chk = 2; return 0;
}
static void bt_refresh(void) {
    if (bt_chk == 1) return;
    bt_chk = 1; bt_cth = SDL_CreateThread(bt_check_thread, "btchk", NULL);
    if (!bt_cth) bt_check_thread(NULL);
    btver++;
}
static void bt_check_poll(void) { if (bt_chk != 2) return; if (bt_cth) { SDL_WaitThread(bt_cth, NULL); bt_cth = NULL; } bt_parse(bt_stat); bt_chk = 0;
    }
static int bt_thread(void *u) { (void)u; int r = system(bt_cmd); bt_rc = r; bt_done = 1; return 0; }
static void bt_run(const char *act, const char *ok, const char *fail) {
    if (bt_busy) return;
    snprintf(bt_cmd, sizeof bt_cmd, "sh '%s/bt/bt.sh' %s >/dev/null 2>&1", appdir, act);
    snprintf(bt_ok, sizeof bt_ok, "%s", ok); snprintf(bt_fail, sizeof bt_fail, "%s", fail);
    snprintf(bt_msg, sizeof bt_msg, "Please wait"); btver++;
    bt_done = 0; bt_busy = 1; bt_th = SDL_CreateThread(bt_thread, "bt", NULL);
    if (!bt_th) { bt_rc = system(bt_cmd); bt_done = 1; }   /* senza thread: come prima */
}
static void bt_run_poll(void) {   /* chiamata dal ciclo principale: se il comando e' finito, si chiude */
    bt_check_poll();
    /* cuffie collegate ma audio non ancora pronto: si rilegge qualche volta (non all'infinito: durante il controllo i tasti aspettano) */
    static int waits = 0; if (bt_busy || bt_active[0] || bt_hs != 2) waits = 0;
    if (page == P_BT && bt_known && bt_hs == 2 && !bt_active[0] && !bt_busy && bt_chk == 0 && waits < 3) { static Uint32 wt; Uint32 n = SDL_GetTicks(); if (n - wt > 2500) { wt = n; waits++; bt_refresh(); } }
    if (page == P_BT && bt_known && bt_svc == 4 && !bt_busy && bt_chk == 0) { static Uint32 lt; Uint32 n = SDL_GetTicks(); if (n - lt > 4000) { lt = n; bt_refresh(); } }   /* "Starting...": si ricontrolla finche' e' pronto */
    if (!bt_busy) return;
    if (!bt_done) { static Uint32 t; Uint32 n = SDL_GetTicks(); if (n - t > 300) { t = n; int d = (n / 300) % 4; snprintf(bt_msg, sizeof bt_msg, "%s%.*s", strstr(bt_cmd, " codec ") || strstr(bt_cmd, " connect ") || strstr(bt_cmd, " pair ") ? "Please wait, it can take a while" : "Please wait", d, "..."); btver++; } return; }
    if (bt_th) { SDL_WaitThread(bt_th, NULL); bt_th = NULL; }
    int r = bt_rc; bt_busy = 0;
    if (bt_scanning) {
        bt_scanning = 0;
        if (r == 0) { bt_scan_read(); bt_scan_on = bt_nfound > 0; snprintf(bt_msg, sizeof bt_msg, "%s", bt_nfound ? "" : "Nothing found. Is it in pairing mode?"); }
        else snprintf(bt_msg, sizeof bt_msg, "%s", bt_fail);
        btver++; return;
    }
    if (r == 0) snprintf(bt_msg, sizeof bt_msg, "%s", bt_ok);
    else {
        const char *why = "";
        if (r != -1 && (((r >> 8) & 255) == 2)) why = " Kernel without Bluetooth support?";
        if (r != -1 && (((r >> 8) & 255) == 3)) why = " Nothing to install here.";
        snprintf(bt_msg, sizeof bt_msg, "%s%s", bt_fail, why);
        /* codec salvato ma le cuffie non sono tornate: non e' un cambio fallito */
        if (r != -1 && ((r >> 8) & 255) == 7 && strstr(bt_cmd, " codec ")) snprintf(bt_msg, sizeof bt_msg, "Codec set, headset not back yet.");
    }
    bt_refresh();
}
/* prova audio sulle cuffie: un pezzo di musica di ZyperOS mandato al PCM Bluetooth, per provare i codec senza uscire */
static SDL_AudioDeviceID btdev = 0; static Uint8 *btwav = 0; static Uint32 btwavlen = 0; static int btplay = 0;
static void bt_play_stop(void) { if (btdev) { SDL_PauseAudioDevice(btdev, 1); SDL_ClearQueuedAudio(btdev); SDL_CloseAudioDevice(btdev); btdev = 0; } btplay = 0; }
/* decodifica un mp3 di ZyperOS (colonna sonora) con libmpg123 della console, caricata a runtime: ~25 secondi in memoria */
static int bt_decode(Uint32 *rate) {
    if (on_darkos) {
        /* due voci, perche' si senta la stereofonia: nel primo giro la melodia un po' a sinistra e la risposta (fra una nota e l'altra) un po' a destra;
           nel secondo suonano insieme, sulla stessa nota, al centro */
        static const double note[8] = {523.25, 659.25, 783.99, 1046.5, 783.99, 659.25, 587.33, 523.25};
        static const double second[8] = {329.63, 392.00, 523.25, 659.25, 523.25, 392.00, 392.00, 329.63};
        Uint32 r = bt_rate ? (Uint32)bt_rate : 44100, half = r / 2, n = r * 8;   /* la frequenza del codec: niente ricampionamento */ Sint16 *q = malloc((size_t)n * 4); if (!q) return 0;
        for (Uint32 i = 0; i < n; i++) {
            double t = (double)(i % half) / r, env = t < 0.02 ? t / 0.02 : 1 - (t - 0.02) / 0.48;
            double a = sin(2 * M_PI * note[(i / half) % 8] * t) * env * 12000, b = 0;
            int join = i >= n / 2; Uint32 shift = join ? 0 : half / 2;
            if (i >= shift) {
                Uint32 k = i - shift; double u = (double)(k % half) / r, e2 = u < 0.02 ? u / 0.02 : 1 - (u - 0.02) / 0.48, f = second[(k / half) % 8];
                b = (sin(2 * M_PI * f * u) + 0.3 * sin(4 * M_PI * f * u)) * e2 * 7500;   /* un'armonica in piu': timbro diverso */
            }
            q[2 * i] = (Sint16)(join ? a * 0.75 + b * 0.6 : a + b * 0.15); q[2 * i + 1] = (Sint16)(join ? a * 0.75 + b * 0.6 : a * 0.25 + b);
        }
        btwav = (Uint8 *)q; btwavlen = n * 4; *rate = r; return 1;
    }
    static const char *dirs[2] = {"/mnt/SDCARD/ZyperOS/res/bgm", "/usr/share/zyperos/card/ZyperOS/res/bgm"};
    void *h = dlopen("libmpg123.so.0", RTLD_NOW); if (!h) return 0;
    int (*m_init)(void) = dlsym(h, "mpg123_init"); void *(*m_new)(const char *, int *) = dlsym(h, "mpg123_new");
    int (*m_open)(void *, const char *) = dlsym(h, "mpg123_open"); int (*m_gf)(void *, long *, int *, int *) = dlsym(h, "mpg123_getformat");
    int (*m_none)(void *) = dlsym(h, "mpg123_format_none"); int (*m_fmt)(void *, long, int, int) = dlsym(h, "mpg123_format");
    int (*m_read)(void *, unsigned char *, size_t, size_t *) = dlsym(h, "mpg123_read"); int (*m_close)(void *) = dlsym(h, "mpg123_close");
    void (*m_del)(void *) = dlsym(h, "mpg123_delete");
    if (!m_init || !m_new || !m_open || !m_gf || !m_none || !m_fmt || !m_read || !m_close || !m_del) return 0;
    m_init(); void *mh = m_new(NULL, NULL); if (!mh) return 0;
    char path[400]; int ok = 0;
    for (int d = 0; d < 2 && !ok; d++) { snprintf(path, sizeof path, "%s/Bossa Nova.mp3", dirs[d]); ok = access(path, R_OK) == 0; }
    if (!ok || m_open(mh, path)) { m_del(mh); return 0; }
    long r; int ch, enc; if (m_gf(mh, &r, &ch, &enc)) { m_del(mh); return 0; }
    m_none(mh); m_fmt(mh, r, 2, 0xD0);   /* 16 bit con segno, stereo, la frequenza del file */
    Uint32 cap = (Uint32)r * 4 * 25, got = 0; Uint8 *buf = malloc(cap);
    if (!buf) { m_del(mh); return 0; }
    unsigned char tmp[16384]; size_t n; long skip = r * 4 * 20;   /* salta i primi 20 secondi (introduzione) */
    while (got < cap) {
        if (m_read(mh, tmp, sizeof tmp, &n) != 0 && n == 0) break;
        if (skip > 0) { skip -= (long)n; continue; }
        if (got + n > cap) n = cap - got;
        memcpy(buf + got, tmp, n); got += (Uint32)n;
    }
    m_close(mh); m_del(mh);
    if (got < 4) { free(buf); return 0; }
    btwav = buf; btwavlen = got; *rate = (Uint32)r; return 1;
}
static Uint32 btrate = 44100;
static int bt_play_start(void) {
    char pcm[128] = ""; FILE *f = fopen("/tmp/zyperos_btsink", "r");
    if (f) { if (fgets(pcm, sizeof pcm, f)) pcm[strcspn(pcm, "\r\n")] = 0; fclose(f); }
    if (!pcm[0]) { snprintf(bt_msg, sizeof bt_msg, "No headset connected."); return 0; }
    if (on_darkos && btwav && btrate != (Uint32)(bt_rate ? bt_rate : 44100)) { free(btwav); btwav = 0; }   /* frequenza cambiata col codec */
    if (!btwav && !bt_decode(&btrate)) { snprintf(bt_msg, sizeof bt_msg, "Could not read the ZyperOS music."); return 0; }
    /* il volume di ZyperOS sulle cuffie (bt.sh playvol, come fa il launcher); se non si riesce, un guadagno fisso basso sui campioni (circa 20 per cento), una volta sola */
    { static int lowered = 0; char vc[400]; snprintf(vc, sizeof vc, "sh '%s/bt/bt.sh' playvol >/dev/null 2>&1", appdir);
      if (system(vc) != 0 && !lowered) { lowered = 1; for (Sint16 *q = (Sint16 *)btwav; (Uint8 *)q + 2 <= btwav + btwavlen; q++) *q = (Sint16)((int)*q * 20 / 100); } }
    if (SDL_InitSubSystem(SDL_INIT_AUDIO)) { snprintf(bt_msg, sizeof bt_msg, "No audio."); return 0; }
    setenv("AUDIODEV", pcm, 1);
    SDL_AudioSpec want = {0}, got; want.freq = (int)btrate; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = on_darkos ? 4096 : 2048;   /* dArkOS: col buffer piccolo le cuffie restavano senza dati */
    btdev = SDL_OpenAudioDevice(NULL, 0, &want, &got, 0);
    unsetenv("AUDIODEV");
    if (!btdev) { snprintf(bt_msg, sizeof bt_msg, "Could not open the headset."); return 0; }
    SDL_QueueAudio(btdev, btwav, btwavlen); SDL_PauseAudioDevice(btdev, 0); btplay = 1; return 1;
}
/* Lista come il pannello menu di ZyperOS (DESIGN.md 11.3, src/menu_panel.c), nelle unita' del suo schermo 1024x768 (U = x 0.625):
 * riga 72 (menu-row), margine 56 (menu-pad), titolo in "label" (55) e testo in "menu" (49) su una superficie con bordo "edge" di 3, sezione
 * "edge" di 2 sotto il titolo. Righe vive text-soft, valori text-dim, righe spente text-dim. La riga col cursore e' una placca accent
 * (raggio 14) col testo on-accent (il valore al 72%); la placca scivola. Piu' righe sopra o sotto: un triangolino text-dim 24x12.
 * Un valore piu' lungo del suo posto scorre avanti e indietro, solo nella riga col cursore (attesa 1400 ms, 70 unita' al secondo,
 * ferma 900 ms alla fine); le altre righe lo accorciano. Ritorna 1 se qualcosa si muove (da ridisegnare). */
#define LIST_ROWS 6
/* la tela delle liste segue la forma dello schermo, come in ZyperOS: 16:9 piu' larga, 1:1 piu' alta (la R36S, 4:3, resta 640x480 identica) */
static int LW = 640, LH = 480, list_rows = LIST_ROWS;
static void canvas_for(int w, int h) {
    if (w < 1 || h < 1) { LW = 640; LH = 480; return; }
    if (w * 3 >= h * 4) { LH = 480; LW = (480 * w + h / 2) / h; if (LW < 640) LW = 640; }   /* piu' largo di 4:3 */
    else { LW = 640; LH = (640 * h + w / 2) / w; if (LH < 480) LH = 480; }   /* piu' stretto */
}
static const int *list_spark = NULL; static int list_spark_n = 0, list_spark_row = -1;   /* grafico piccolo (mV) a sinistra del valore di una riga */
static const int *list_dots = NULL;   /* un pallino per riga a sinistra del valore: 1 verde, 2 rosso, 3 grigio */
static int list_keep = 0, list_warn = 0, list_bar = 0;   /* bar: barra di avanzamento (A tenuto) al posto del testo del piede */   /* keep: il testo del piede sta a sinistra e i tasti A/B restano a destra; warn: righe con il valore in colore di avviso (bit per riga) */
static int list_bar_red; static const char *list_bar_text;   /* bar rossa con scritta dentro (es. "Hold to delete" nei risultati del benchmark) */
static int list_dot = -1;   /* riga con il pallino verde (running) accanto al valore */
static const char *list_ha = "Select", *list_hb = "Back", *list_f1 = NULL, *list_f2 = NULL;   /* f1/f2: testo nel piede al posto della legenda */
static const char *list_hx;   /* glifo X nel piede, quando serve (es. "Delete" nei risultati del benchmark) */
static const char *list_hy;   /* glifo Y nel piede, quando serve (es. "Compare" nei risultati del benchmark) */
static int list_panel(const char *title, int n, const char **lab, const char **val, const int *dim, int sel, int *top, int *py_out) {
    SDL_RenderSetLogicalSize(R, LW, LH);   /* questa pagina usa la tela della forma dello schermo */
    int pw = LW - U(48) > U(976) ? U(976) : LW - U(48), row_h = U(72), pad = U(56), rad = U(28), fr = U(3), moving = 0;   /* pannello: 24 unita'' dai bordi dello schermo (976 di 1024) */
    /* dimensioni come menu_panel.c: head_h = riga del titolo + pad (:471), righe da head_h + pad/2 (:474), filetto sotto il titolo a panel.y + head_h (:873);
     * finestra = (MENU_AVAIL_H - content_off - pad - footer) / row_h (:570, :603), MENU_AVAIL_H = 768 - 96 - 24 (panel.h:321); pannello centrato, mai sopra y 96 (:746-748).
     * Il footer (filetto + legenda dei tasti) e' una scelta nostra sull'aspetto dello screenshot: non verificato nel sorgente. */
    int head_h = TTF_FontLineSkip(F_LABEL) + pad, content_off = head_h + pad / 2, foot_h = pad / 2 + 2 + U(44);
    list_rows = LIST_ROWS + (LH - 480) / row_h;
    int vis = n < list_rows ? n : list_rows;   /* scelta nostra: sempre 6 righe di altezza (una piu' del nativo), uguale in tutte le pagine */
    int ph = content_off + list_rows * row_h + foot_h + pad * 7 / 12;
    int px = (LW - pw) / 2, py = 12;
    if (sel < *top) *top = sel;
    if (sel >= *top + vis) *top = sel - vis + 1;
    SDL_SetRenderDrawColor(R, C_BG.r, C_BG.g, C_BG.b, 255); SDL_RenderClear(R);
    for (int k = 3; k >= 1; k--) rrect(px - k, py + 2 + k, pw + 2 * k, ph, rad + k, (Col){0, 0, 0}, dark ? 20 : 7);
    rrect(px, py, pw, ph, rad, C_EDGE, 255);
    rrect(px + fr, py + fr, pw - 2 * fr, ph - 2 * fr, rad - fr, C_PANEL, 255);
    if (list_tabs) {   /* la scheda aperta e' sempre al centro; le altre scorrono ai lati (a giro) e sfumano verso i bordi */
        int hy = py + (head_h - pad / 2) / 2 + 4, gap = U(40), br = U(15), cxm = px + pw / 2;
        int lo = px + pad + 2 * br + U(10), hi = px + pw - pad - 2 * br - U(10);
        int slide = 0; list_xoff = 0;
        if (tab_dir) { float t = (SDL_GetTicks() - tab_t0) / 160.0f; if (t >= 1) tab_dir = 0; else { float k = 1 - ease_out(t); slide = (int)(tab_dir * U(96) * k); list_xoff = (int)(tab_dir * U(64) * k); list_moving = 1; } }
        SDL_Rect tclip = {lo, py, hi - lo, head_h}; SDL_RenderSetClipRect(R, &tclip);
        for (int o = -3; o <= 3; o++) {
            int i = ((list_tab_on + o) % list_tab_n + list_tab_n) % list_tab_n, w, w0, wo = 0;
            TTF_SizeUTF8(F_LABEL, list_tabs[list_tab_on], &w0, NULL);
            int x;   /* bordo sinistro del testo */
            if (o == 0) { TTF_SizeUTF8(F_LABEL, list_tabs[i], &w, NULL); x = cxm - w / 2; }
            else {
                int acc = w0 / 2 + gap;
                for (int q = 1; q < (o < 0 ? -o : o); q++) { int ii = ((list_tab_on + (o < 0 ? -q : q)) % list_tab_n + list_tab_n) % list_tab_n; TTF_SizeUTF8(F_MENU, list_tabs[ii], &wo, NULL); acc += wo + gap; }
                TTF_SizeUTF8(F_MENU, list_tabs[i], &w, NULL);
                x = o > 0 ? cxm + acc : cxm - acc - w;
            }
            x += slide;
            Col c = o == 0 ? C_TEXT : C_SUB;
            text(o == 0 ? F_LABEL : F_MENU, list_tabs[i], x, hy, c, 0);
            if (o == 0) rrect(x - 6, py + head_h - 8, w + 12, 4, 2, C_PILL, 255);
        }
        SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_BLEND);   /* sfumatura ai bordi: i nomi spariscono su 64 u verso i tasti L1/R1 */
        { int fw = U(64), hh = head_h - U(12);
          for (int k = 0; k < fw; k++) { int a = 255 - 255 * k / fw;
              SDL_SetRenderDrawColor(R, C_PANEL.r, C_PANEL.g, C_PANEL.b, a); SDL_Rect l1 = {lo + k, py + fr, 1, hh}, r1 = {hi - 1 - k, py + fr, 1, hh};
              SDL_RenderFillRect(R, &l1); SDL_RenderFillRect(R, &r1); } }
        SDL_RenderSetClipRect(R, NULL);
        rrect(px + pad - br, hy - br, 2 * br, 2 * br, br, C_BADGE, 255); text(F_TINY, "L1", px + pad, hy, C_SOFT, 1);
        rrect(px + pw - pad - br, hy - br, 2 * br, 2 * br, br, C_BADGE, 255); text(F_TINY, "R1", px + pw - pad, hy, C_SOFT, 1);
    } else text(F_LABEL, title, px + pw / 2, py + (head_h - pad / 2) / 2 + 4, C_SOFT, 1);
    SDL_SetRenderDrawColor(R, C_LINE.r, C_LINE.g, C_LINE.b, 255);
    SDL_Rect ln = {px + pad, py + head_h, pw - 2 * pad, 2}; SDL_RenderFillRect(R, &ln);
    int y0 = py + content_off, cw = pw - 2 * pad, gap = row_h;
    /* la finestra: quando la prima riga cambia di una, le righe sono gia' al loro posto e si disegnano spostate di "off", che va a 0 (tween "give" di ZyperOS); salti piu' grandi, nessun effetto */
    static int ptop[16]; static float goff[16]; static Uint32 gt0[16]; int gid = (title[0] * 7 + title[1]) & 15;
    float off = 0;
    { Uint32 now = SDL_GetTicks(); float t = (now - gt0[gid]) / (float)glide_ms, cur = t >= 1 ? 0 : goff[gid] * (1 - ease_out(t));
      if (*top != ptop[gid]) { int d = *top - ptop[gid]; goff[gid] = (d == 1 || d == -1) ? cur + d * row_h : 0; gt0[gid] = now; ptop[gid] = *top; cur = goff[gid]; }
      off = cur; if (off > 0.5f || off < -0.5f) list_moving = 1; }
    float ply = plate_y(title[0] * 7 + title[1], (float)(y0 + (sel - *top) * row_h));
    moving = list_moving;
    SDL_Rect clip = {px + fr, y0, pw - 2 * fr, vis * row_h}; SDL_RenderSetClipRect(R, &clip);
    rrect(px + pad / 2, (int)(ply + 0.5f), pw - pad, row_h, U(14), C_PILL, 255);
    for (int i = *top - 1; i <= *top + vis && i < n; i++) {
        if (i < 0) continue;
        int yc = y0 + (i - *top) * row_h + (int)off + row_h / 2, foc = i == sel;
        Col tc = foc ? C_PILLTEXT : dim[i] == 2 ? col_mix(C_SUB, C_BG, 0.55f) : dim[i] ? C_SUB : C_SOFT,
            vc = foc ? col_mix(C_PILL, C_PILLTEXT, 0.72f) : (list_warn >> i & 1) ? (dark ? (Col){255, 190, 90} : (Col){170, 90, 0}) : dim[i] == 2 ? col_mix(C_SUB, C_BG, 0.55f) : C_SUB;
        int lw = 0, tw = 0; TTF_SizeUTF8(F_MENU, lab[i], &lw, NULL); TTF_SizeUTF8(F_MENU, val[i], &tw, NULL);
        int maxw = cw - lw - gap, vr = px + pw - pad;
        text(F_MENU, lab[i], px + pad + list_xoff, yc, tc, 0);
        if (list_spark && i == list_spark_row && list_spark_n > 1) {   /* la tensione degli ultimi minuti, tra l'etichetta e il valore */
            int lx = px + pad + list_xoff + lw + U(36), rx = vr - tw - U(50), gh = row_h * 6 / 10; int mn = list_spark[0], mx = mn;
            for (int k = 1; k < list_spark_n; k++) { if (list_spark[k] < mn) mn = list_spark[k]; if (list_spark[k] > mx) mx = list_spark[k]; }
            if (rx - lx > 60) { if (mx - mn < 40) { mx += 20; mn -= 20; } Col gc = foc ? col_mix(C_PILL, C_PILLTEXT, 0.72f) : C_SUB; SDL_SetRenderDrawColor(R, gc.r, gc.g, gc.b, 255);
                for (int k = 1; k < list_spark_n; k++) { int x0 = lx + (rx - lx) * (k - 1) / (list_spark_n - 1), x1 = lx + (rx - lx) * k / (list_spark_n - 1);
                    int y0 = yc + gh / 2 - gh * (list_spark[k - 1] - mn) / (mx - mn), y1 = yc + gh / 2 - gh * (list_spark[k] - mn) / (mx - mn);
                    SDL_RenderDrawLine(R, x0, y0, x1, y1); SDL_RenderDrawLine(R, x0, y0 + 1, x1, y1 + 1); SDL_RenderDrawLine(R, x0, y0 - 1, x1, y1 - 1); } } }
        if (!val[i][0]) continue;
        const char *after = list_dots && val[i][0] == '<' ? strstr(val[i], ">  ") : NULL;   /* anche senza pallino (non installato) */
        int sw = 0, hw = 0; char head[40] = ""; TTF_Font *hf = F_MENU;
        if (after) {   /* "< scelta >  stato": il pallino sta accanto allo stato; con un font largo (DejaVu) la scelta si rimpicciolisce */
            snprintf(head, sizeof head, "%.*s", (int)(after - val[i]) + 1, val[i]);
            TTF_SizeUTF8(F_MENU, after + 3, &sw, NULL); TTF_SizeUTF8(hf, head, &hw, NULL);
            if (hw + 36 + sw > maxw) { hf = F_ROW; TTF_SizeUTF8(hf, head, &hw, NULL); }
            if (hw + 36 + sw > cw - lw - 12) { hf = F_SMALL; TTF_SizeUTF8(hf, head, &hw, NULL); }
        }
        if (after && hw + 36 + sw <= cw - lw - 12) {   /* qui lo spazio dopo l'etichetta puo' stringersi fino a 12 px */
            text(F_MENU, after + 3, vr, yc, vc, 2); if (list_dots[i]) rrect(vr - sw - 24, yc - 5, 10, 10, 5, list_dots[i] == 1 ? (Col){46, 190, 120} : list_dots[i] == 2 ? (Col){220, 70, 60} : (Col){150, 150, 150}, 255);
            text(hf, head, vr - sw - 36, yc, vc, 2);
        }
        else if (tw <= maxw) { text(F_MENU, val[i], vr, yc, vc, 2); if (i == list_dot) rrect(vr - tw - 14 - 10, yc - 5, 10, 10, 5, (Col){46, 190, 120}, 255); if (list_dots && list_dots[i]) rrect(vr - tw - 14 - 10, yc - 5, 10, 10, 5, list_dots[i] == 1 ? (Col){46, 190, 120} : list_dots[i] == 2 ? (Col){220, 70, 60} : (Col){150, 150, 150}, 255); }
        else if (!foc) {
            char t[96]; snprintf(t, sizeof t, "%s", val[i]);
            for (int k = (int)strlen(t); k > 3; k--) { t[k] = 0; char u[100]; snprintf(u, sizeof u, "%s...", t); TTF_SizeUTF8(F_MENU, u, &tw, NULL); if (tw <= maxw) { text(F_MENU, u, vr, yc, vc, 2); break; } }
        } else {
            int range = tw - maxw, hold = 1400, end = 900, sl = range * 1000 / U(70) + 1, cyc = hold + sl + end + sl;
            int t = (int)(SDL_GetTicks() % (Uint32)cyc), off = t < hold ? 0 : t < hold + sl ? (t - hold) * U(70) / 1000 : t < hold + sl + end ? range : range - (t - hold - sl - end) * U(70) / 1000;
            if (off < 0) off = 0; if (off > range) off = range;
            SDL_Rect cl = {vr - maxw, yc - row_h / 2, maxw, row_h}; SDL_RenderSetClipRect(R, &cl);
            text(F_MENU, val[i], vr - maxw - off, yc, vc, 0);
            SDL_RenderSetClipRect(R, &clip); moving = 1;
        }
    }
    SDL_RenderSetClipRect(R, NULL);
    SDL_SetRenderDrawColor(R, C_SUB.r, C_SUB.g, C_SUB.b, 255);
    if (*top > 0) for (int i = 0; i < U(12); i++) SDL_RenderDrawLine(R, px + pw / 2 - i, y0 - 3 + i - U(12) / 2, px + pw / 2 + i, y0 - 3 + i - U(12) / 2);
    if (*top + vis < n) for (int i = 0; i < U(12); i++) SDL_RenderDrawLine(R, px + pw / 2 - i, y0 + list_rows * row_h + 2 - i + U(12) / 2, px + pw / 2 + i, y0 + list_rows * row_h + 2 - i + U(12) / 2);
    SDL_SetRenderDrawColor(R, C_LINE.r, C_LINE.g, C_LINE.b, 255);   /* sotto le righe: filetto e legenda dei tasti dentro il pannello, come ZyperOS */
    int fry = y0 + list_rows * row_h + pad / 4, fcy = (fry + 2 + py + ph - fr) / 2;   /* al centro tra il filetto e il bordo del pannello */
    SDL_Rect fl = {px + pad, fry, pw - 2 * pad, 2}; SDL_RenderFillRect(R, &fl);
    if (list_bar > 0) {
        rrect(px + pad, fcy - 8, pw - 2 * pad, 16, 8, C_BADGE, 255);
        rrect(px + pad, fcy - 8, 16 + (pw - 2 * pad - 16) * list_bar / 100, 16, 8, list_bar_red ? (Col){235, 60, 45} : C_PILL, 255);
        if (list_bar_text) {   /* scritta dentro la barra: colore del testo sulla parte vuota; su quella riempita on-accent (scuro sul verde), bianca solo sul rosso */
            text(F_TINY, list_bar_text, px + pw / 2, fcy - 2, C_TEXT, 1);
            SDL_Rect clip = {px + pad, fcy - 8, 16 + (pw - 2 * pad - 16) * list_bar / 100, 16};
            SDL_RenderSetClipRect(R, &clip); text(F_TINY, list_bar_text, px + pw / 2, fcy - 2, list_bar_red ? (Col){255, 255, 255} : C_PILLTEXT, 1); SDL_RenderSetClipRect(R, NULL);
        }
    }
    else if (list_keep && list_f1) {
        int ha = list_ha && list_ha[0], hb = list_hb && list_hb[0], hx = list_hx && list_hx[0], hy = list_hy && list_hy[0];   /* solo i tasti che servono, in ordine A B Y X */
        int fx;
        if (hx || hy) { int tot = (ha ? hint_w("A", list_ha) : 0) + (hb ? hint_w("B", list_hb) : 0) + (hy ? hint_w("Y", list_hy) : 0) + (hx ? hint_w("X", list_hx) : 0) + 12 * ((ha + hb + hy + hx) - 1) + 22; fx = px + pw - pad - tot; }
        else fx = px + pw - pad - (ha && hb ? 170 : ha ? 150 : 80);
        char fb1[160] = "", fb2[160] = ""; const char *tf1 = list_f1, *tf2 = list_f2;
        if (hx || hy) { int avail = fx - (px + pad) - 12; if (avail > 40) { fit_text_f(fb1, sizeof fb1, list_f1, avail, F_TINY); tf1 = fb1; if (list_f2) { fit_text_f(fb2, sizeof fb2, list_f2, avail, F_TINY); tf2 = fb2; } } }
        text(F_TINY, tf1, px + pad, list_f2 ? fcy - 8 : fcy, C_SUB, 0); if (tf2) text(F_TINY, tf2, px + pad, fcy + 9, C_SUB, 0);
        if (ha) { hint_at(&fx, fcy, "A", list_ha); if (hx || hy) fx -= 10; }
        if (hb) { hint_at(&fx, fcy, "B", list_hb); if (hx || hy) fx -= 10; }
        if (hy) { hint_at(&fx, fcy, "Y", list_hy); if (hx) fx -= 10; }
        if (hx) hint_at(&fx, fcy, "X", list_hx);
    }
    else if (list_f1 && list_f2) { text(F_TINY, list_f1, px + pw / 2, fcy - 8, C_SUB, 1); text(F_TINY, list_f2, px + pw / 2, fcy + 9, C_SUB, 1); }
    else if (list_f1) text(F_SMALL, list_f1, px + pw / 2, fcy, C_SUB, 1);
    else { int hx = list_hx && list_hx[0]; int fx = px + pw / 2 - (list_ha[0] ? 70 : 20) - (hx ? (hint_w("X", list_hx) + 12) / 2 : 0); if (list_ha[0]) hint(&fx, fcy, "A", list_ha); hint(&fx, fcy, "B", list_hb); if (hx) hint(&fx, fcy, "X", list_hx); }
    if (py_out) *py_out = py + ph;
    return moving;
}
/* ---- installazione / disinstallazione del driver Bluetooth (bt.sh) ---- */
static int kmode = 3;                          /* 3 installa il driver, 4 lo disinstalla */
static char k_stage[16] = "", k_msg[160] = ""; static long k_done = 0, k_total = 0;
static SDL_Thread *k_th = NULL; static volatile int k_state = 0;   /* 0 fermo, 1 in corso, 2 finito */
static int k_ver = 0;
static char k_cmd[520];
static int drv_thread(void *u) { (void)u; int r = system(k_cmd); (void)r; k_state = 2; return 0; }
static void draw_kconf(void) {
    panel("Bluetooth driver");
    int px = 15, py = 40, pw = 610, cx = px + pw / 2;
    Col warn = dark ? (Col){255, 190, 90} : (Col){170, 90, 0};
    if (on_darkos) {
        text(F_MENU, kmode == 3 ? "Install the Bluetooth driver?" : "Uninstall the Bluetooth driver?", cx, py + 120, C_TEXT, 1);
        text(F_SMALL, kmode == 3 ? "Adds the audio driver and two system services." : "Removes the audio driver and its services.", cx, py + 166, C_SUB, 1);
        text(F_SMALL, kmode == 3 ? "The sound goes to the headset when connected." : "Paired headsets are kept by the system.", cx, py + 188, C_SUB, 1);
    } else if (kmode == 3) {
        text(F_MENU, "Install the Bluetooth driver?", cx, py + 120, C_TEXT, 1);
        text(F_SMALL, "It is copied to the SD card and the launcher", cx, py + 166, C_SUB, 1);
        text(F_SMALL, "is patched. Paired headsets are kept.", cx, py + 188, C_SUB, 1);
        if (bt_kern == 3) { text(F_SMALL, "This kernel was not tested. Without a version", cx, py + 226, warn, 1); text(F_SMALL, "check, a change in it could crash the console.", cx, py + 248, warn, 1); }
        else text(F_SMALL, "You are asked to restart when it is done.", cx, py + 226, warn, 1);
    } else if (kmode == 4) {
        text(F_MENU, "Uninstall the Bluetooth driver?", cx, py + 120, C_TEXT, 1);
        text(F_SMALL, "The launcher and startup are put back as they", cx, py + 166, C_SUB, 1);
        text(F_SMALL, "were. Paired headsets are kept for later.", cx, py + 188, C_SUB, 1);
        text(F_SMALL, "You are asked to restart when it is done.", cx, py + 226, warn, 1);
    }
    int fy = foot_cy();
    if (aprog > 0) { rrect(px + 35, fy - 8, pw - 70, 16, 8, C_BADGE, 255); rrect(px + 35, fy - 8, 16 + (pw - 70 - 16) * aprog / 100, 16, 8, C_PILL, 255); }
    else { int fx = px + 120; hint(&fx, fy, "A", "Hold to continue"); hint(&fx, fy, "B", "Cancel"); }
}
/* Install / Uninstall del driver: bt.sh scrive un passo alla volta in /tmp/toolbox-driver.progress (step, total, name, state) */
static void drv_start(int mode) {
    char cmd[500]; kmode = mode;
    remove("/tmp/toolbox-driver.progress");
    k_stage[0] = k_msg[0] = 0; k_done = k_total = 0; k_state = 1; page = P_KDL; k_ver++;
    if (mode == 3) snprintf(cmd, sizeof cmd, "sh '%s/bt/bt.sh' kconfirm >/dev/null 2>&1; sh '%s/bt/bt.sh' install >/dev/null 2>&1", appdir, appdir);   /* kconfirm: ricorda la conferma per quell'Image (se e' "compatible") */
    else snprintf(cmd, sizeof cmd, "sh '%s/bt/bt.sh' uninstall >/dev/null 2>&1", appdir);
    snprintf(k_cmd, sizeof k_cmd, "%s", cmd);
    k_th = SDL_CreateThread(drv_thread, "driver", NULL);
    if (!k_th) drv_thread(NULL);
}
static void drv_poll(void) {
    char ln[200], st[16] = "", nm[160] = ""; long d = 0, t = 0;
    FILE *f = fopen("/tmp/toolbox-driver.progress", "r");
    if (f) {
        while (fgets(ln, sizeof ln, f)) { ln[strcspn(ln, "\r\n")] = 0;
            if (!strncmp(ln, "step=", 5)) d = atol(ln + 5);
            if (!strncmp(ln, "total=", 6)) t = atol(ln + 6);
            if (!strncmp(ln, "name=", 5)) snprintf(nm, sizeof nm, "%s", ln + 5);
            if (!strncmp(ln, "state=", 6)) snprintf(st, sizeof st, "%s", ln + 6); }
        fclose(f);
    }
    if (k_state == 2 && k_th) { SDL_WaitThread(k_th, NULL); k_th = NULL; }
    if (k_state == 2 && strcmp(st, "done") && strcmp(st, "error")) { snprintf(st, sizeof st, "error"); if (!nm[0]) snprintf(nm, sizeof nm, "Starting"); }
    if (!strcmp(st, "running")) st[0] = 0;   /* in corso: la pagina legge k_msg (nome del passo) e k_done/k_total */
    if (strcmp(st, k_stage) || d != k_done || t != k_total || strcmp(nm, k_msg)) { snprintf(k_stage, sizeof k_stage, "%s", st[0] ? st : "step"); k_done = d; k_total = t; snprintf(k_msg, sizeof k_msg, "%s", nm); k_ver++; }
}
static void draw_kdl(void) {
    panel("Bluetooth driver");
    int px = 15, py = 40, pw = 610, cx = px + pw / 2, bx = px + 35, bw = pw - 70, fy = foot_cy(), fx;
    Col warn = dark ? (Col){255, 190, 90} : (Col){170, 90, 0};
    char l[200];
    if (kmode >= 3 && !strcmp(k_stage, "error")) {
        text(F_MENU, "It did not work", cx, py + 120, warn, 1);
        snprintf(l, sizeof l, "Stopped at: %s", k_msg); text(F_SMALL, l, cx, py + 180, C_SUB, 1);
        text(F_SMALL, kmode == 3 ? "Everything was put back as it was." : "Run it again to finish.", cx, py + 222, C_SUB, 1);
        fx = px + 200; hint(&fx, fy, "B", "Back");
    } else if (kmode >= 3 && !strcmp(k_stage, "done")) {
        text(F_MENU, kmode == 3 ? "Bluetooth driver installed" : "Bluetooth driver removed", cx, py + 130, C_TEXT, 1);
        text(F_SMALL, on_darkos ? (kmode == 3 ? "Pair your headset from the Bluetooth page." : "The speaker is the output again.") : "Restart to finish.", cx, py + 190, C_SUB, 1);
        if (aprog > 0) { rrect(bx, fy - 8, bw, 16, 8, C_BADGE, 255); rrect(bx, fy - 8, 16 + (bw - 16) * aprog / 100, 16, 8, C_PILL, 255); }   /* come nella conferma: A tenuto 3 s, la barra riempie il piede */
        else if (on_darkos) { fx = px + 200; hint(&fx, fy, "B", "Back"); }
        else { fx = px + 140; hint(&fx, fy, "A", "Hold to restart"); hint(&fx, fy, "B", "Later"); }
    } else if (kmode >= 3) {
        text(F_MENU, k_msg[0] ? k_msg : "Starting", cx, py + 130, C_TEXT, 1);
        int pct = k_total > 0 ? (int)((k_done - 1) * 100 / k_total) : 0; if (pct < 0) pct = 0;   /* il passo in corso non e' ancora finito */
        rrect(bx, py + 170, bw, 16, 8, C_BADGE, 255);
        rrect(bx, py + 170, 16 + (bw - 16) * pct / 100, 16, 8, C_PILL, 255);
        snprintf(l, sizeof l, "Step %ld of %ld", k_done, k_total); if (k_total > 0) text(F_SMALL, l, bx, py + 208, C_SUB, 0);
        text(F_SMALL, "Do not turn the console off.", cx, py + 256, warn, 1);
    }
}
/* senza driver la pagina mostra solo 4 righe: modulo, kernel, driver, installa */
static const int BT_ORD[12] = {0, 3, 1, 2, 4, 5, 10, 11, 6, 7, 8, 9};   /* ordine a schermo: Kernel al secondo posto */
static int bt_vis(int i) { if (i == 10 || i == 11) return on_darkos && bt_inst; return bt_inst || i == 0 || i == 1 || i == 3 || i == 9; }   /* 10 = Pair a headset, 11 = Forget headset (dArkOS) */
static int bt_step(int d) { int p = 0; while (BT_ORD[p] != btsel) p++; do p = (p + d + 12) % 12; while (!bt_vis(BT_ORD[p])); return BT_ORD[p]; }
static void draw_bt(int sel) {
    if (btplay && btdev && SDL_GetQueuedAudioSize(btdev) == 0) bt_play_stop();   /* il pezzo e' finito */
    static int bttop = 0;
    if (bt_scan_on) {   /* i dispositivi trovati */
        const char *n[16], *v[16]; int d[16], bottom2 = 0; static int ftop = 0;
        for (int i = 0; i < bt_nfound; i++) { n[i] = bt_found[i].name; v[i] = ""; d[i] = 0; }
        list_ha = "Pair"; list_hb = "Back"; list_f1 = list_f2 = NULL;
        bt_need_anim = list_panel("Pair a headset", bt_nfound, n, v, d, bt_fsel, &ftop, &bottom2);
        return;
    }
    const char *lab[12] = {"Bluetooth module", "Driver", "Service", "Kernel", "Bluetooth", "Headset", "Audio codec", "Apply codec", "Test music on headset", bt_inst ? "Uninstall Bluetooth driver" : "Install Bluetooth driver", "Pair a headset", "Forget headset"};
    static const char *SVC[5] = {"Not installed", "Running", "Stopped", "Broken - A to repair", "Starting..."};
    char v2[80], v3[80]; snprintf(v2, sizeof v2, "%s", bt_on ? (bt_hs == 2 && bt_hsname[0] ? "On (connected)" : "On") : "Off");
    if (bt_hs == 2) snprintf(v3, sizeof v3, "< %s - connected >", bt_hsname); else if (bt_hs == 1) snprintf(v3, sizeof v3, "< %s - A to connect >", bt_hsname); else snprintf(v3, sizeof v3, "%s", bt_on ? "None paired" : "");
    char vc4[80]; snprintf(vc4, sizeof vc4, bt_inst ? "< %s >" : "%s", CODEC_NAME[bt_pick]);
    const char *CK = "Checking...";
    /* il codec che gira e' quello negoziato con le cuffie (bluealsa-aplay -l), non per forza quello scelto */
    const char *want = bt_codec <= 2 ? "SBC" : bt_codec == 3 ? "AAC" : "LDAC";
    int mism = bt_active[0] && strcmp(want, bt_active);
    char apply_v[40]; if (bt_pick != bt_codec) snprintf(apply_v, sizeof apply_v, "Reconnects"); else if (!bt_active[0]) snprintf(apply_v, sizeof apply_v, bt_hs == 2 ? "Waiting for audio" : "Headset off"); else if (mism) snprintf(apply_v, sizeof apply_v, "Using %s", bt_active); else snprintf(apply_v, sizeof apply_v, "In use: %s", bt_active);
    const char *val[12] = {!bt_known ? CK : bt_present ? "Present" : "Not found", !bt_known ? CK : bt_inst ? "Installed" : "Not installed", !bt_known ? CK : SVC[bt_svc], !bt_known ? CK : bt_kern == 1 ? "Supported" : bt_kern == 2 ? "Unsupported" : bt_kern == 3 ? "Compatible" : "Unknown", !bt_known ? "" : v2, v3, vc4, apply_v, btplay ? "Playing" : "", "", "", bt_hs ? bt_hsname : ""};
    int dim[12] = {0, 0, bt_svc != 3, 0, !(bt_inst && bt_present), bt_hs == 0, !bt_inst, !bt_inst || bt_pick == bt_codec, bt_hs != 2, !bt_inst && !bt_payload, !bt_on, !bt_hs};
    int bottom = 0;
    list_ha = "Select"; list_hb = "Back";
    list_f1 = list_f2 = NULL;
    char act[80]; snprintf(act, sizeof act, "This headset does not support %s.", want);
    char act2[40]; snprintf(act2, sizeof act2, "Using %s instead.", bt_active);
    if (bt_msg[0]) list_f1 = bt_msg;
    else if (bt_chk == 1) list_f1 = !bt_known ? "Checking the Bluetooth setup..." : bt_svc == 4 ? NULL : "Updating...";
    else if ((sel == 6 || sel == 7) && mism && bt_pick == bt_codec) { list_f1 = act; list_f2 = act2; }
    else if (sel == 6) { list_f1 = CODEC_CAP[bt_pick]; list_f2 = CODEC_CAP2[bt_pick]; }
    list_dot = bt_known && bt_svc == 1 ? 2 : -1;
    int bad = bt_kern == 2 || bt_kern == 0;
    if (!bt_inst) {
        dim[9] = !bt_payload || bad;
    }
    /* dArkOS: EmulationStation tiene aperta l'uscita audio da prima del collegamento, la sua musica resta sulla console */
    if (on_darkos && bt_hs == 2 && !list_f1 && !list_f2) { list_f1 = "EmulationStation may play on the speaker."; list_f2 = "Restart it to move it to the headset."; }
    int m[12], n = 0, vsel = 0;
    for (int q = 0; q < 12; q++) { int i = BT_ORD[q]; if (bt_vis(i)) { if (i == sel) vsel = n; m[n++] = i; } }
    const char *l2[12], *v2p[12]; int d2[12];
    if (list_dot >= 0) { int dv = -1; for (int q = 0; q < n; q++) if (m[q] == 2) dv = q; list_dot = dv; }   /* il pallino segue la riga Service, non la posizione */
    for (int i = 0; i < n; i++) { l2[i] = lab[m[i]]; v2p[i] = val[m[i]]; d2[i] = dim[m[i]]; }
    if (sel == 11 && aprog > 0) { list_bar = aprog; list_bar_text = "Hold to forget"; }
    else { list_bar = 0; list_bar_text = NULL; }
    bt_need_anim = list_panel("Bluetooth", n, l2, v2p, d2, vsel, &bttop, &bottom); list_dot = -1; list_bar = 0; list_bar_text = NULL;
    list_f1 = list_f2 = NULL;
}
/* ---- Startup: diagnosi di cio' che parte all'avvio. Legge e ripara con toolbox/startup.sh (stessi controlli di patch_launcher.py e boot-hook.sh: solo righe nostre). ---- */
enum { ST_OK, ST_MISSING, ST_BROKEN, ST_NONE };   /* ST_NONE: non serve (nessuno script, nessun driver) */
typedef struct { char lab[32], val[28], w1[72], w2[72]; int s, dim; } StRow;
static struct { int hook, bt, syn, nsc, nbk, fixable; char latest[24], restore[300]; char scn[8][40]; int scs[8]; } stc;
static struct { char file[300], stamp[24]; int adds, drops, hook_back, bt_back; } stp;
static int stsel = 0, stsub = 0, stsel2 = 0;   /* stsub: 0 lista, 1 Restore (riepilogo), 2 cosa parte */
static char st_msg[160] = "";   /* due righe separate da \n; sparisce da sola dopo ~3,5 s */
static StRow strows[16]; static int stn = 0, st_n2 = 1;
static int st_run(const char *args, char *out, int n) {   /* esegue startup.sh e ne legge l'uscita; ritorna 0 se il comando e' riuscito */
    char cmd[700]; snprintf(cmd, sizeof cmd, "sh '%s/startup.sh' %s 2>&1", appdir, args);
    out[0] = 0; FILE *f = popen(cmd, "r"); if (!f) return -1;
    size_t k = fread(out, 1, n - 1, f); out[k] = 0; int r = pclose(f);
    return r == -1 ? -1 : (r >> 8) & 255;
}
static const char *st_val(const char *out, const char *key, char *dst, int n) {   /* riga "chiave=valore" */
    size_t kl = strlen(key); dst[0] = 0;
    for (const char *p = out; *p; ) { const char *e = strchr(p, '\n'); size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l > kl && !strncmp(p, key, kl) && p[kl] == '=') { snprintf(dst, n, "%.*s", (int)(l - kl - 1), p + kl + 1); return dst; }
        if (!e) break; p = e + 1; }
    return NULL;
}
static int st_state(const char *v) { return !v ? ST_BROKEN : !strcmp(v, "ok") ? ST_OK : !strcmp(v, "missing") ? ST_MISSING : !strcmp(v, "none") ? ST_NONE : ST_BROKEN; }
static void st_check(void) {
    static char out[4096], v[320]; memset(&stc, 0, sizeof stc);
    st_run("check", out, sizeof out);
    stc.hook = st_state(st_val(out, "hook", v, sizeof v)); stc.bt = st_state(st_val(out, "bt", v, sizeof v));
    stc.syn = st_val(out, "syntax", v, sizeof v) && !strcmp(v, "ok") ? ST_OK : ST_BROKEN;
    stc.nbk = st_val(out, "backups", v, sizeof v) ? atoi(v) : 0;
    if (st_val(out, "latest", v, sizeof v)) snprintf(stc.latest, sizeof stc.latest, "%s", v);
    if (st_val(out, "restore", v, sizeof v)) snprintf(stc.restore, sizeof stc.restore, "%s", v);
    for (const char *p = out; *p && stc.nsc < 8; ) { const char *e = strchr(p, '\n'); size_t l = e ? (size_t)(e - p) : strlen(p);
        if (l > 7 && !strncmp(p, "script=", 7)) { char t[80]; snprintf(t, sizeof t, "%.*s", (int)(l - 7), p + 7); char *c = strrchr(t, ':');
            if (c) { *c = 0; snprintf(stc.scn[stc.nsc], 40, "%s", t); stc.scs[stc.nsc++] = !strcmp(c + 1, "ok") ? ST_OK : ST_BROKEN; } }
        if (!e) break; p = e + 1; }
    stc.fixable = (stc.hook == ST_MISSING) + (stc.bt == ST_MISSING) * 2 > 0 ? (stc.hook == ST_MISSING) + (stc.bt == ST_MISSING) : 0;
}
static void st_date(const char *stamp, char *d, int n) {   /* 20261219-211400 -> "Today" / "19 Dec" */
    static const char *M[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    int y = 0, mo = 0, da = 0; if (sscanf(stamp, "%4d%2d%2d", &y, &mo, &da) != 3 || mo < 1 || mo > 12) { snprintf(d, n, "-"); return; }
    time_t t = time(NULL); struct tm *lt = localtime(&t);
    if (lt && lt->tm_year + 1900 == y && lt->tm_mon + 1 == mo && lt->tm_mday == da) snprintf(d, n, "Today"); else snprintf(d, n, "%d %s", da, M[mo - 1]);
}
static void st_add(const char *lab, const char *val, int s, int dim, const char *w1, const char *w2) {
    StRow *r = &strows[stn++]; snprintf(r->lab, sizeof r->lab, "%s", lab); snprintf(r->val, sizeof r->val, "%s", val);
    snprintf(r->w1, sizeof r->w1, "%s", w1); snprintf(r->w2, sizeof r->w2, "%s", w2); r->s = s; r->dim = dim;
}
static const char *ST_VAL[4] = {"OK", "Missing", "Broken", "Not needed"};
static void st_build(void) {
    stn = 0; int gone = stc.hook == ST_MISSING;
    st_add("Run boot scripts", ST_VAL[stc.hook], stc.hook, stc.hook == ST_NONE, "One line in launch.sh that starts your boot scripts.",
           stc.hook == ST_OK ? "It is in place." : gone ? "An update removed it. Repair puts it back." : stc.hook == ST_BROKEN ? "A line there is not ours. Repair leaves it." : "Nothing uses it yet.");
    if (stc.bt != ST_NONE) st_add("Bluetooth start", ST_VAL[stc.bt], stc.bt, 0, "Two lines in launch.sh start the headset driver.",
           stc.bt == ST_OK ? "Both are in place." : stc.bt == ST_MISSING ? "An update removed them. Repair puts them back." : "A line there is not ours. Repair leaves it.");
    for (int i = 0; i < stc.nsc; i++) st_add(stc.scn[i], stc.scs[i] == ST_OK ? "OK" : "Broken", stc.scs[i], 0,
           stc.scs[i] == ST_OK ? (gone ? "The script is fine, but nothing starts it." : "The script is there, runs and has no errors.") : "The script is not runnable or has an error.",
           stc.scs[i] == ST_OK ? (gone ? "Repair puts that line back." : "It starts at every boot.") : "It will not run at boot.");
    if (!stc.nsc) st_add("Boot scripts", "None", ST_OK, 1, "No script in boot.d.", "Nothing starts from there.");
    int foreign = stc.hook == ST_BROKEN || stc.bt == ST_BROKEN;
    st_add("launch.sh", stc.syn != ST_OK || foreign ? "Broken" : "OK", stc.syn != ST_OK || foreign ? ST_BROKEN : ST_OK, 0,
           stc.syn != ST_OK ? "launch.sh has an error." : foreign ? "launch.sh has a line we did not add." : "launch.sh has no errors.",
           stc.syn != ST_OK ? "Restore last valid can bring it back." : foreign ? "Repair leaves it alone." : "Only our lines are in it.");
    char d[24], v[40]; if (stc.nbk) { st_date(stc.latest, d, sizeof d); snprintf(v, sizeof v, "%d, %s", stc.nbk, d); } else snprintf(v, sizeof v, "None");
    st_add("Backups", v, ST_OK, !stc.nbk, stc.nbk ? "Safety copies of launch.sh, newest kept." : "Copies appear when launch.sh changes.", stc.nbk ? "Restore uses the last good one." : "");
    if (stc.fixable) snprintf(v, sizeof v, "%d to fix", stc.fixable); else snprintf(v, sizeof v, "Nothing to fix");
    st_add("Repair", v, ST_OK, !stc.fixable, "Puts back only the missing lines.", "The rest of launch.sh is not touched.");
    if (stc.restore[0]) { const char *b = strrchr(stc.restore, '.'); (void)b; char st[24]; const char *f = strstr(stc.restore, "launch.sh."); snprintf(st, sizeof st, "%.8s", f ? f + 10 : ""); st_date(st, d, sizeof d); } else snprintf(d, sizeof d, "None");
    st_add("Restore last valid", d, ST_OK, !stc.restore[0], "Puts back the last good copy of launch.sh.", "A shows what changes first.");
    st_add("What starts at boot", "", ST_OK, 0, "Everything that starts at boot.", "Read only.");
}
static void st_say(const char *a, const char *b) { snprintf(st_msg, sizeof st_msg, "%s\n%s", a, b); btver++; }
static void st_refresh(void) { st_check(); st_build(); if (stsel >= stn) stsel = 0; btver++; }
static void st_footer(void) {   /* messaggio dopo A, o la frase d'allarme; i tasti A/B restano */
    static char l1[80], l2[80]; l1[0] = l2[0] = 0;
    if (st_msg[0]) { const char *nl = strchr(st_msg, '\n'); snprintf(l1, sizeof l1, "%.*s", nl ? (int)(nl - st_msg) : (int)strlen(st_msg), st_msg); if (nl) snprintf(l2, sizeof l2, "%s", nl + 1); }
    else if (stc.syn != ST_OK) { snprintf(l1, sizeof l1, "launch.sh has an error."); snprintf(l2, sizeof l2, "The console may not start well."); }
    else if (stc.hook == ST_BROKEN || stc.bt == ST_BROKEN) { snprintf(l1, sizeof l1, "launch.sh has a line we did not add."); snprintf(l2, sizeof l2, "Repair leaves it alone."); }
    else if (stc.hook == ST_MISSING) {
        int pulso = 0; for (int i = 0; i < stc.nsc; i++) if (!strncmp(stc.scn[i], "pulso", 5)) pulso = 1;
        snprintf(l1, sizeof l1, "An update removed the line that runs boot scripts.");
        if (pulso && stc.bt != ST_NONE) snprintf(l2, sizeof l2, "Pulso and Bluetooth will not start at boot.");
        else if (pulso) snprintf(l2, sizeof l2, "Pulso will not start at boot.");
        else if (stc.bt != ST_NONE) snprintf(l2, sizeof l2, "Bluetooth will not start at boot.");
        else snprintf(l2, sizeof l2, "Your boot scripts will not start.");
    }
    else if (stc.bt == ST_MISSING) { snprintf(l1, sizeof l1, "An update removed the Bluetooth start lines."); snprintf(l2, sizeof l2, "The headset will not start at boot."); }
    else for (int i = 0; i < stc.nsc; i++) if (stc.scs[i] != ST_OK) { snprintf(l1, sizeof l1, "%s will not run at boot.", stc.scn[i]); snprintf(l2, sizeof l2, "It is not runnable or has an error."); break; }
    list_f1 = l1[0] ? l1 : NULL; list_f2 = l2[0] ? l2 : NULL; list_keep = 1;
}
static void st_plan(void) {   /* cosa cambierebbe Restore: lo calcola startup.sh, senza scrivere */
    static char out[1024], v[320], arg[400]; memset(&stp, 0, sizeof stp);
    snprintf(arg, sizeof arg, "plan '%s'", stc.restore); if (st_run(arg, out, sizeof out)) return;
    if (st_val(out, "file", v, sizeof v)) snprintf(stp.file, sizeof stp.file, "%s", v);
    if (st_val(out, "stamp", v, sizeof v)) snprintf(stp.stamp, sizeof stp.stamp, "%s", v);
    stp.adds = st_val(out, "adds", v, sizeof v) ? atoi(v) : 0; stp.drops = st_val(out, "drops", v, sizeof v) ? atoi(v) : 0;
    stp.hook_back = st_val(out, "hook_back", v, sizeof v) ? atoi(v) : 0; stp.bt_back = st_val(out, "bt_back", v, sizeof v) ? atoi(v) : 0;
}
static void draw_strestore(void) {
    panel("Restore last valid");
    int px = 15, py = 40, pw = 610, cx = px + pw / 2;
    Col warn = dark ? (Col){255, 190, 90} : (Col){170, 90, 0};
    char l[96], d[24], hh[8] = ""; int y = py + 84;
    st_date(stp.stamp, d, sizeof d); if (strlen(stp.stamp) >= 13) snprintf(hh, sizeof hh, "%.2s:%.2s", stp.stamp + 9, stp.stamp + 11);
    snprintf(l, sizeof l, "Copy of %s, %s", d, hh); text(F_MENU, l, cx, y, C_TEXT, 1);
    text(F_SMALL, "Checked: no errors, our lines are there.", cx, py + 120, C_SUB, 1);
    text(F_SMALL, "launch.sh will change like this:", cx, py + 168, C_SUB, 1);
    char a[96] = ""; if (stp.hook_back) snprintf(a, sizeof a, "Run boot scripts"); if (stp.bt_back) snprintf(a + strlen(a), sizeof a - strlen(a), "%sBluetooth start", a[0] ? ", " : "");
    snprintf(l, sizeof l, "Puts back: %s", a[0] ? a : "none of our lines"); text(F_SMALL, l, cx, py + 206, C_TEXT, 1);
    if (stp.drops) snprintf(l, sizeof l, "Takes away: %d line%s of the current file", stp.drops, stp.drops == 1 ? "" : "s"); else snprintf(l, sizeof l, "Takes away: nothing");
    text(F_SMALL, l, cx, py + 236, stp.drops ? warn : C_TEXT, 1);
    text(F_SMALL, "The current file is saved as a copy first.", cx, py + 290, C_SUB, 1);
    int fy = foot_cy();
    if (aprog > 0) { rrect(px + 35, fy - 8, pw - 70, 16, 8, C_BADGE, 255); rrect(px + 35, fy - 8, 16 + (pw - 70 - 16) * aprog / 100, 16, 8, C_PILL, 255); }
    else { int fx = px + 120; hint(&fx, fy, "A", "Hold to restore"); hint(&fx, fy, "B", "Cancel"); }
}
static void draw_startup(void) {
    static int sttop = 0, sttop2 = 0;
    if (stsub == 1) { draw_strestore(); return; }
    st_build();
    const char *lab[12], *val[12]; int dim[12], bottom = 0;
    list_ha = "Select"; list_hb = "Back"; list_f1 = list_f2 = NULL; list_warn = 0;
    if (stsub == 2) {   /* sola lettura: tutto cio' che parte al boot */
        int n = 0; static char v[10][40]; int gone = stc.hook == ST_MISSING;
        #define BOOTROW(L, S, ST) { lab[n] = (L); snprintf(v[n], 40, "%s", (S)); val[n] = v[n]; dim[n] = 0; if ((ST) != ST_OK) list_warn |= 1 << n; n++; }
        if (stc.hook != ST_NONE) BOOTROW("Run boot scripts", stc.hook == ST_OK ? "launch.sh" : ST_VAL[stc.hook], stc.hook)
        if (stc.bt != ST_NONE) BOOTROW("Bluetooth start", stc.bt == ST_OK ? "launch.sh, 2 lines" : ST_VAL[stc.bt], stc.bt)
        for (int i = 0; i < stc.nsc && n < 10; i++) BOOTROW(stc.scn[i], stc.scs[i] != ST_OK ? "Broken" : gone ? "Not started" : "boot.d", stc.scs[i] != ST_OK ? ST_BROKEN : gone ? ST_MISSING : ST_OK)
        if (!n) { lab[n] = "Nothing starts at boot"; val[n] = ""; dim[n++] = 1; }
        st_n2 = n; if (stsel2 >= n) stsel2 = 0;
        list_ha = ""; list_keep = 0;
        if (gone) { list_f1 = "These do not run now."; list_f2 = "Repair puts that line back."; list_keep = 1; }
        list_panel("What starts at boot", n, lab, val, dim, stsel2, &sttop2, &bottom);
        list_keep = 0; list_warn = 0; list_f1 = list_f2 = NULL; list_ha = "Select";
        return;
    }
    for (int i = 0; i < stn; i++) { lab[i] = strows[i].lab; val[i] = strows[i].val; dim[i] = strows[i].dim; if (strows[i].s == ST_MISSING || strows[i].s == ST_BROKEN) list_warn |= 1 << i; }
    st_footer();
    list_panel("Autostart", stn, lab, val, dim, stsel, &sttop, &bottom);
    list_keep = 0; list_warn = 0; list_f1 = list_f2 = NULL;
}
/* ---- Services: cosa gira ORA. Legge con services.sh check ogni ~2,5 s mentre la pagina e' aperta, in un thread (il disegno non aspetta mai).
 * TOOLBOX_PAGE=services TOOLBOX_SERVICES=ok|boot|stale|off|nothing mostra dati simulati (solo per le immagini di prova). ---- */
enum { SV_NONE, SV_GREEN, SV_RED, SV_GREY };
enum { B_NONE, B_RUN, B_PARTIAL, B_STOP, B_BOOT }; enum { R_NONE, R_OFF, R_RUN, R_STUCK, R_DEAD, R_BOOT };
typedef struct { char lab[32], val[28], w1[80], w2[80]; int dot, dim, our, act; } SvRow;   /* our: 1 = Bluetooth audio, 2 = Battery log; act: Hold A riavvia */
static struct { int known, bt, btwant, reg, regage, sys[7], remoteboot; int wifi, wifidbm, wififreq, roam, roamthr, wifidrv, wifikern, watch, turbo, tlvl, tlvn, tlv[3], glvl, rlvl, base[3], ramoc, rambak; char wifissid[48], wifibssid[24], wifiip[20], wifimod[32], wifipid[12], wifichip[40], watchlog[160]; } svs;   /* wifi: 0 off, 1 scollegata, 2 connessa; roam: 0 non installato, 1 spento, 2 in esecuzione; kern: 0 ignoto, 1 testato, 2 non supportato, 3 compatibile */
static int oc_want; static const char *oc_restart, *oc_done_title; static void oc_load(void); static char oc_act[64];   /* definiti in overclock.h, incluso piu' sotto */
static int svsel = 0, svfake = 0, sv_gen = 0, sv_jobgen = 0, sv_pend = 0; static Uint32 sv_quiet = 0;   /* gen: un riavvio rende vecchi i controlli gia' partiti; pend: riavvio in coda dietro a un controllo; quiet: ~5 s dopo il riavvio niente rosso */
typedef struct { char bssid[24], ssid[48]; int freq, dbm; } WfNet;   /* una rete vista nello scan (stesso SSID, BSSID diversi = i nodi mesh) */
static WfNet wfnet[24]; static int wfn, wf_scan_on, wf_nsel; static char wf_msg[160];
static int sv_busy(void);
 static char sv_msg[200] = "";
static SvRow svrows[16]; static int svn = 0;
static SDL_Thread *sv_th = NULL; static volatile int sv_state = 0, sv_rc = 0; static char sv_out[4096], sv_cmd[500]; static int sv_kind = 0, sv_which = 0; static Uint32 sv_last = 0;   /* sv_state: 0 fermo, 1 in corso, 2 finito; sv_kind: 0 controllo, 1 riavvio, 2 scansione Wi-Fi */
static int thr_pend = 0;   /* soglia roam ancora da salvare (0 = niente); sv_kind 3 = salvataggio */
static int sv_thread(void *u) { (void)u; sv_out[0] = 0; FILE *f = popen(sv_cmd, "r"); int r = -1; if (f) { size_t k = fread(sv_out, 1, sizeof sv_out - 1, f); sv_out[k] = 0; r = pclose(f); r = r == -1 ? -1 : (r >> 8) & 255; } sv_rc = r; sv_state = 2; return 0; }
static void sv_start(const char *args, int kind) {
    if (sv_state == 1) return;
    if (sv_th) { SDL_WaitThread(sv_th, NULL); sv_th = NULL; }
    snprintf(sv_cmd, sizeof sv_cmd, "sh '%s/services.sh' %s 2>&1", appdir, args); sv_kind = kind; sv_jobgen = sv_gen; sv_state = 1;
    sv_th = SDL_CreateThread(sv_thread, "sv", NULL); if (!sv_th) { sv_thread(NULL); }
}
static void sv_restart(int which) {   /* il riavvio non si perde mai: se un controllo e' in corso, aspetta in coda */
    sv_gen++; sv_which = which; sv_msg[0] = 0; sv_pend = 0;
    if (sv_state == 1) sv_pend = which; else sv_start(which == 8 ? "restart turbo" : which == 1 ? "restart bt" : which == 2 ? "restart reg" : which == 3 ? "restart roam" : "restart watch", 1);
    btver++;
}
static int sv_busy(void) { return (sv_state == 1 && sv_kind == 1) || sv_pend; }
static void sv_parse(const char *t) {
    char ln[200]; int bt = B_NONE, reg = R_NONE; memset(&svs.sys, 0, sizeof svs.sys); svs.regage = 0; svs.btwant = 0; svs.remoteboot = 0; svs.glvl = 0; svs.rlvl = 0; memset(svs.base, 0, sizeof svs.base); svs.ramoc = 0; svs.rambak = 0; svs.watchlog[0] = 0;
    svs.wifi = 0; svs.wifidbm = 0; svs.wififreq = 0; svs.roam = 0; svs.roamthr = -78; svs.wifidrv = 0; svs.wifikern = 0; svs.watch = 0; svs.turbo = 0; svs.wifissid[0] = svs.wifibssid[0] = svs.wifiip[0] = svs.wifimod[0] = svs.wifipid[0] = svs.wifichip[0] = 0;
    for (const char *q = t; *q; ) { size_t k = strcspn(q, "\n"); snprintf(ln, sizeof ln, "%.*s", (int)k, q); q += k + (q[k] ? 1 : 0);
        if (!strcmp(ln, "bt=running")) bt = B_RUN; else if (!strcmp(ln, "bt=partial")) bt = B_PARTIAL; else if (!strcmp(ln, "bt=stopped")) bt = B_STOP; else if (!strcmp(ln, "bt=starting")) bt = B_BOOT;
        if (!strcmp(ln, "btwant=1")) svs.btwant = 1;
        if (!strcmp(ln, "reg=running")) reg = R_RUN; else if (!strcmp(ln, "reg=stuck")) reg = R_STUCK; else if (!strcmp(ln, "reg=dead")) reg = R_DEAD; else if (!strcmp(ln, "reg=off")) reg = R_OFF; else if (!strcmp(ln, "reg=booting")) reg = R_BOOT;
        if (!strncmp(ln, "regage=", 7)) svs.regage = atoi(ln + 7);
        if (!strcmp(ln, "wifi=connected")) svs.wifi = 2; else if (!strcmp(ln, "wifi=disconnected")) svs.wifi = 1;
        else if (!strncmp(ln, "wifissid=", 9)) snprintf(svs.wifissid, sizeof svs.wifissid, "%s", ln + 9);
        else if (!strncmp(ln, "wifibssid=", 10)) snprintf(svs.wifibssid, sizeof svs.wifibssid, "%s", ln + 10);
        else if (!strncmp(ln, "wifidbm=", 8)) svs.wifidbm = atoi(ln + 8);
        else if (!strncmp(ln, "wififreq=", 9)) svs.wififreq = atoi(ln + 9);
        else if (!strncmp(ln, "wifiip=", 7)) snprintf(svs.wifiip, sizeof svs.wifiip, "%s", ln + 7);
        else if (!strcmp(ln, "roam=running")) svs.roam = 2; else if (!strcmp(ln, "roam=stopped")) svs.roam = 1;
        else if (!strncmp(ln, "roamthr=", 8)) svs.roamthr = atoi(ln + 8);
        else if (!strncmp(ln, "wifimod=", 8)) snprintf(svs.wifimod, sizeof svs.wifimod, "%s", ln + 8);
        else if (!strcmp(ln, "wifidrv=loaded")) svs.wifidrv = 1;
        else if (!strcmp(ln, "wifikern=tested")) svs.wifikern = 1; else if (!strcmp(ln, "wifikern=supported")) svs.wifikern = 3; else if (!strcmp(ln, "wifikern=unsupported")) svs.wifikern = 2;
        else if (!strncmp(ln, "wifipid=", 8)) snprintf(svs.wifipid, sizeof svs.wifipid, "%s", ln + 8);
        else if (!strncmp(ln, "wifichip=", 9)) snprintf(svs.wifichip, sizeof svs.wifichip, "%s", ln + 9);
        else if (!strcmp(ln, "watch=running")) svs.watch = 2; else if (!strcmp(ln, "watch=stopped")) svs.watch = 1;
        else if (!strncmp(ln, "turbo=", 6)) { static const char *T[6] = {"off", "on", "cooling", "starting", "stopped", "none"}; for (int i = 0; i < 6; i++) if (!strcmp(ln + 6, T[i])) svs.turbo = i; }
        else if (!strncmp(ln, "turbolvl=", 9)) svs.tlvl = atoi(ln + 9);
        else if (!strncmp(ln, "cpubase=", 8)) svs.base[0] = atoi(ln + 8);
        else if (!strncmp(ln, "gpubase=", 8)) svs.base[1] = atoi(ln + 8);
        else if (!strncmp(ln, "rambase=", 8)) svs.base[2] = atoi(ln + 8);
        else if (!strncmp(ln, "gpulvl=", 7)) svs.glvl = atoi(ln + 7);
        else if (!strncmp(ln, "ramlvl=", 7)) svs.rlvl = atoi(ln + 7);
        else if (!strcmp(ln, "ramocbak=1")) svs.rambak = 1; else if (!strcmp(ln, "ramoc=stock")) svs.ramoc = 1; else if (!strcmp(ln, "ramoc=added")) svs.ramoc = 2;
        else if (!strncmp(ln, "turbolvls=", 10)) svs.tlvn = sscanf(ln + 10, "%d %d %d", &svs.tlv[0], &svs.tlv[1], &svs.tlv[2]) > 0 ? sscanf(ln + 10, "%d %d %d", &svs.tlv[0], &svs.tlv[1], &svs.tlv[2]) : 0;
        else if (!strncmp(ln, "watchlog=", 9)) snprintf(svs.watchlog, sizeof svs.watchlog, "%s", ln + 9);
        static const char *SK[7] = {"sys_wpa_supplicant=1", "sys_hwdog=1", "sys_jackswitch=1", "sys_zram=1", "sys_dropbear=1", "sys_samba=1", "sys_filebrowser=1"};
        for (int i = 0; i < 7; i++) if (!strcmp(ln, SK[i])) svs.sys[i] = 1;
        if (!strcmp(ln, "remoteboot=1")) svs.remoteboot = 1; }
    svs.bt = bt; svs.reg = reg; svs.known = 1; btver++;
}
static int sv_step(int d) { return (svsel + d + (svn ? svn : 1)) % (svn ? svn : 1); }
static void sv_age(int s, char *d, int n) { if (s < 120) snprintf(d, n, "%d seconds", s); else snprintf(d, n, "%d minutes", s / 60); }
static void sv_add(const char *lab, const char *val, int dot, int dim, int our, int act, const char *w1, const char *w2) {
    SvRow *r = &svrows[svn++]; snprintf(r->lab, sizeof r->lab, "%s", lab); snprintf(r->val, sizeof r->val, "%s", val);
    snprintf(r->w1, sizeof r->w1, "%s", w1); snprintf(r->w2, sizeof r->w2, "%s", w2); r->dot = dot; r->dim = dim; r->our = our; r->act = act;
}
static void sv_build(void) {   /* righe nostre, poi i servizi nativi di ZyperOS (etichetta piu' chiara, sola lettura) */
    svn = 0; char a[24], l1[80];
    if (!svs.known) { sv_add("Bluetooth audio", "Checking...", SV_NONE, 0, 1, 0, "Checking...", ""); sv_add("Wi-Fi roam", "Checking...", SV_NONE, 0, 3, 0, "Checking...", ""); sv_add("Wi-Fi watch", "Checking...", SV_NONE, 0, 4, 0, "Checking...", ""); sv_add("Battery log", "Checking...", SV_NONE, 0, 2, 0, "Checking...", ""); sv_add("Turbo boost", "Checking...", SV_NONE, 0, 8, 0, "Checking...", ""); }
    else {
        if (svs.bt == B_NONE) sv_add("Bluetooth audio", "Not installed", SV_GREY, 0, 1, 0, "The Bluetooth driver is not installed.", "Install it from the Bluetooth page.");
        else if (svs.bt == B_RUN) sv_add("Bluetooth audio", "Running", SV_GREEN, 0, 1, 1, "bluetoothd and bluealsa are running.", "The headset can connect.");
        else if (svs.bt == B_PARTIAL) sv_add("Bluetooth audio", "Stuck", SV_RED, 0, 1, 1, "bluetoothd or bluealsa is missing.", "Headset audio will not work.");
        else if (svs.bt == B_BOOT && svs.btwant) sv_add("Bluetooth audio", "Starting", SV_GREY, 0, 1, 0, "The console has just started.", "Give it a minute.");
        else if (svs.btwant) sv_add("Bluetooth audio", "Stuck", SV_RED, 0, 1, 1, "It should run but it does not.", "Bluetooth is on in ZyperOS.");
        else sv_add("Bluetooth audio", "Off", SV_GREY, 0, 1, 1, on_darkos ? "Off on purpose: Bluetooth is turned off." : "Off on purpose: Bluetooth is off in ZyperOS.", "Nothing is wrong.");
        { char w1[80];   /* nei Servizi resta solo il servizio roam: lo stato Wi-Fi sta nella sua pagina (tab Toolbox) */
          if (svs.roam == 2) { snprintf(w1, sizeof w1, "Switches to the best known network below %d dBm.", svs.roamthr); sv_add("Wi-Fi roam", "Running", SV_GREEN, 0, 3, 1, w1, "Hold A to restart it."); }
          else if (svs.roam == 1) sv_add("Wi-Fi roam", "Stopped", SV_RED, 0, 3, 1, "Installed but not running.", "Hold A to restart it.");
          else sv_add("Wi-Fi roam", "Not installed", SV_GREY, 0, 3, 0, "Not installed.", "Install it from the Wi-Fi page.");
          if (svs.watch == 2) sv_add("Wi-Fi watch", "Running", SV_GREEN, 0, 4, 1, "Pings the router every 10 s and logs what happens.", "Hold A to restart it.");
          else if (svs.watch == 1) sv_add("Wi-Fi watch", "Stopped", SV_RED, 0, 4, 1, "Installed but not running.", "Hold A to restart it.");
          else sv_add("Wi-Fi watch", "Not installed", SV_GREY, 0, 4, 0, "Not installed.", "Install it from the Wi-Fi page."); }
        sv_age(svs.regage, a, sizeof a);
        if (svs.reg == R_NONE) sv_add("Battery log", "Not installed", SV_GREY, 0, 2, 0, "The battery log is not installed.", "Install it from the Battery page.");
        else if (svs.reg == R_OFF) sv_add("Battery log", "Off", SV_GREY, 0, 2, 0, "The battery log is switched off.", "Turn it on in the Battery page.");
        else if (svs.reg == R_RUN) { snprintf(l1, sizeof l1, "Toolbox battery log. Last line %s ago.", a); sv_add("Battery log", "Running", SV_GREEN, 0, 2, 1, l1, "Expected every minute."); }
        else if (svs.reg == R_BOOT) sv_add("Battery log", "Starting", SV_GREY, 0, 2, 1, "Just started, the first line comes in a minute.", "Expected every minute.");
        else if (svs.reg == R_STUCK) { snprintf(l1, sizeof l1, "Wrote its last line %s ago.", a); sv_add("Battery log", "Stuck", SV_RED, 0, 2, 1, l1, "Expected every minute."); }
        else sv_add("Battery log", "Stuck", SV_RED, 0, 2, 1, "It should run but the process is gone.", "It is turned on.");
        /* Turbo CPU (turbo.sh): our 8, A tenuto lo accende o lo spegne */
        if (svs.turbo == 5) sv_add("Turbo boost", "Not available", SV_GREY, 0, 8, 0, "This kernel has no turbo speed.", "");
        else if (svs.turbo == 0) sv_add("Turbo boost", "Not installed", SV_GREY, 0, 8, 0, "Not installed.", "Install it from Hardware, Frequencies.");
        else if (svs.turbo == 1) sv_add("Turbo boost", "Running", SV_GREEN, 0, 8, 1, "Faster under load, pauses at 84 C, back at 78 C.", "Hold A to restart it.");
        else if (svs.turbo == 2) sv_add("Turbo boost", "Cooling", SV_GREY, 0, 8, 1, "Paused: the CPU is hot. Back at 78 C.", "Hold A to restart it.");
        else if (svs.turbo == 3) sv_add("Turbo boost", "Starting", SV_GREY, 0, 8, 1, "Waits half a minute after the console starts.", "Hold A to restart it.");
        else sv_add("Turbo boost", "Stopped", SV_RED, 0, 8, 1, "Installed but not running.", "Hold A to restart it.");
    }
    double up = 9999; FILE *uf = fopen("/proc/uptime", "r"); if (uf) { if (fscanf(uf, "%lf", &up) != 1) up = 9999; fclose(uf); }
    int early = sn_inst && !sn_run && up < 180;   /* console appena accesa: non e' bloccato, sta partendo */
    sv_add("Temperature log", !sn_inst ? "Not installed" : sn_run ? "Running" : early ? "Starting" : "Stopped", !sn_inst || early ? SV_GREY : sn_run ? SV_GREEN : SV_RED, 0, 0, 0, "Turn it on or off in Sensors.", "One line a minute.");
    /* righe di sistema: ZyperOS ha i suoi demoni; dArkOS i servizi di systemd (gli indici di svs.sys sono quelli di services.sh) */
    static const struct { int i, remote; const char *lab, *why; } ZY[4] = {{1, 0, "Watchdog", "Restarts the console if it hangs."}, {2, 0, "Headphone switch", "Switches sound when headphones plug in."}, {3, 0, "Compressed memory", "Gives the console more memory."}, {4, 0, "SSH", "Lets you log in over the network."}},
        DK[6] = {{1, 0, "NetworkManager", "Connects the console to the network."}, {2, 0, "Hotkeys", "Volume and brightness keys."}, {3, 0, "Compressed memory", "Gives the console more memory."}, {4, 1, "SSH", "Lets you log in over the network."}, {5, 1, "Samba", "Shares the files over the network."}, {6, 1, "File Browser", "Manages the files from a web page."}};
    for (int k = 0; k < (on_darkos ? 6 : 4); k++) {
        int i = on_darkos ? DK[k].i : ZY[k].i, on = svs.sys[i];
        const char *l1 = !on_darkos ? "Native ZyperOS service. Read only." : DK[k].remote && svs.remoteboot ? "Starts at boot with Remote Services." : "System service. Read only.";
        sv_add(on_darkos ? DK[k].lab : ZY[k].lab, !svs.known ? "Checking..." : on ? (i == 3 ? "On" : "Running") : "Off", !svs.known ? SV_NONE : on ? SV_GREEN : SV_GREY, 1, 0, 0, l1, on_darkos ? DK[k].why : ZY[k].why); }
}
static void sv_refresh_poll(void) {   /* dal ciclo principale: raccoglie il risultato, e ogni ~2,5 s lancia un nuovo controllo */
    if (svfake) return;
    if (sv_state == 2) {
        if (sv_th) { SDL_WaitThread(sv_th, NULL); sv_th = NULL; }
        int kind = sv_kind; sv_state = 0; sv_last = SDL_GetTicks();
        if (kind == 2) {   /* scansione Wi-Fi: righe di scan_results, ordinate per segnale */
            wfn = 0;
            for (const char *q = sv_out; *q && wfn < 24; ) { size_t k = strcspn(q, "\n"); char ln[160]; snprintf(ln, sizeof ln, "%.*s", (int)k, q); q += k + (q[k] ? 1 : 0);
                char flags[64] = "", ssid[48] = ""; int fr = 0, db = 0;
                if (sscanf(ln, "%23s %d %d %63s %47[^\n]", wfnet[wfn].bssid, &fr, &db, flags, ssid) >= 3 && strchr(wfnet[wfn].bssid, ':') && db < 0) {
                    wfnet[wfn].freq = fr; wfnet[wfn].dbm = db; snprintf(wfnet[wfn].ssid, sizeof wfnet[wfn].ssid, "%s", ssid); wfn++;
                } }
            for (int i = 0; i < wfn; i++) for (int j = i + 1; j < wfn; j++) if (wfnet[j].dbm > wfnet[i].dbm) { WfNet tmp = wfnet[i]; wfnet[i] = wfnet[j]; wfnet[j] = tmp; }
            wf_scan_on = 1; wf_nsel = 0; wf_msg[0] = 0; sv_last = 0; btver++;
        }
        else if (kind == 0) { if (sv_jobgen == sv_gen) sv_parse(sv_out); if (thr_pend) svs.roamthr = thr_pend; }   /* un controllo partito prima di un riavvio non conta */
        else if (kind == 3) sv_last = 0;   /* soglia salvata: subito un controllo */
        else if ((sv_which == 12 || sv_which == 14) && sv_rc != 0) { oc_writing = 0; oc_want = 0; oc_load(); char *nl = strchr(sv_out, '\n'); if (nl) *nl = 0; snprintf(sv_msg, sizeof sv_msg, "%s", sv_out[0] ? sv_out : "Could not change it."); sv_quiet = SDL_GetTicks() + 5000; btver++; sv_last = 0; }
        else if (sv_which >= 3) { if ((sv_which == 10 || sv_which == 11 || sv_which == 13) && sv_rc != 0) { fq_todo = oc_then = oc_writing = 0; }   /* un livello non e' passato: ci si ferma qui */
            if (sv_which == 12 || sv_which == 14) { oc_want = 0; oc_writing = 0; oc_load(); if (sv_rc == 0 && page == P_OC) { oc_restart = oc_done_title; } }
            if (sv_rc == 0) { int l; if (sscanf(sv_out, "Turbo boost up to %d", &l) == 1) svs.tlvl = l; if (sscanf(sv_out, "GPU up to %d", &l) == 1) svs.glvl = l; if (sscanf(sv_out, "RAM up to %d", &l) == 1) svs.rlvl = l; snprintf(sv_msg, sizeof sv_msg, "%s", sv_out); } else snprintf(sv_msg, sizeof sv_msg, "Could not change %s.\nNothing else changed.", sv_which == 12 || sv_which == 14 ? "the boot file" : sv_which >= 8 ? "Turbo boost" : sv_which == 3 || sv_which == 6 ? "Wi-Fi roam" : "Wi-Fi watch"); if (page == P_WIFI) { snprintf(wf_msg, sizeof wf_msg, "%s", sv_msg); for (char *c = wf_msg; *c; c++) if (*c == '\n') *c = ' '; } sv_quiet = SDL_GetTicks() + 5000; btver++; sv_last = 0; }
        else { char *nl = strchr(sv_out, '\n'); if (nl) *nl = 0; if (sv_rc == 0) snprintf(sv_msg, sizeof sv_msg, "Restarted.\n%s is running again.", sv_which == 1 ? "Bluetooth audio" : "Battery log"); else snprintf(sv_msg, sizeof sv_msg, "Restart failed. Nothing else changed.\nTry it from the %s.", sv_which == 1 ? "Bluetooth page" : "Battery page"); sv_quiet = SDL_GetTicks() + 5000; btver++; sv_last = 0; }
        if (sv_pend && sv_state == 0) { int w = sv_pend; sv_pend = 0; char la[32]; if (w == 13) snprintf(la, sizeof la, "turbo-ram %d000000", fq_rlvl); else if (w == 11) snprintf(la, sizeof la, "turbo-gpu %d000000", fq_glvl); else snprintf(la, sizeof la, "turbo-level %d000", fq_lvl); sv_start((w == 12 || w == 14) && !on_darkos ? oc_act : w == 12 ? (svs.ramoc == 2 ? "ramoc remove" : "ramoc add") : w == 14 ? "ramoc restore" : w == 10 || w == 11 || w == 13 ? la : w == 9 ? "turbo-toggle" : w == 8 ? "restart turbo" : w == 1 ? "restart bt" : w == 2 ? "restart reg" : w == 3 ? "restart roam" : w == 4 ? "restart watch" : w == 6 ? "roam-toggle" : "watch-toggle", 1); }
    }
    if (sv_quiet && SDL_GetTicks() >= sv_quiet) { sv_quiet = 0; btver++; }
    if (fq_todo && sv_state == 0 && !sv_pend) {   /* un livello alla volta */
        int w = fq_todo & 1 ? 10 : fq_todo & 2 ? 11 : 13; char a[32];
        if (w == 10) snprintf(a, sizeof a, "turbo-level %d000", fq_lvl); else if (w == 11) snprintf(a, sizeof a, "turbo-gpu %d000000", fq_glvl); else snprintf(a, sizeof a, "turbo-ram %d000000", fq_rlvl);
        fq_todo &= w == 10 ? ~1 : w == 11 ? ~2 : ~4; sv_gen++; sv_which = w; sv_start(a, 1);
    } else if (oc_then && sv_state == 0 && !sv_pend) { oc_then = 0; sv_gen++; sv_which = 12; sv_start("ramoc add", 1); }
    if (thr_pend && sv_state == 0 && !sv_pend) { char a[32]; snprintf(a, sizeof a, "roam-thr %d", thr_pend); thr_pend = 0; sv_start(a, 3); }
    if ((page == P_SERVICES || page == P_WIFI || page == P_FREQ || page == P_OC) && sv_state == 0 && !sv_pend && (SDL_GetTicks() - sv_last > 2500 || !sv_last)) sv_start("check", 0);
}
static void sv_mask(void) {   /* durante il riavvio e per ~5 s dopo: "Restarting..." in grigio al posto del rosso */
    if (!sv_which || sv_which == 8) return; int act = sv_busy(), q = sv_quiet && SDL_GetTicks() < sv_quiet;
    for (int i = 0; i < svn; i++) if (svrows[i].our == sv_which && (act || (q && svrows[i].dot == SV_RED))) {
        snprintf(svrows[i].val, sizeof svrows[i].val, "Restarting"); snprintf(svrows[i].w1, sizeof svrows[i].w1, "Restarting..."); svrows[i].w2[0] = 0; svrows[i].dot = SV_GREY; svrows[i].act = 0; }
}
/* ---- Wi-Fi: come Bluetooth, le righe di stato; A su una riga ne mostra il dettaglio in calce ---- */
static int wfsel;
/* l'hint di roam e watch: prima i tasti, dopo 1 s fermi sulla riga il testo che dice cosa fa */
static int wf_hint_on(void) {
    static int row = -1; static Uint32 t0 = 0; Uint32 n = SDL_GetTicks();
    int r = page == P_WIFI && !wf_scan_on && (wfsel == 6 || wfsel == 7) ? wfsel : -1;
    if (r != row || wf_msg[0] || aprog > 0) { row = r; t0 = n; }
    return r >= 0 && n - t0 >= 1000;
}
static void draw_wifi(void) {
    static int wftop = 0, nftop = 0; int bottom = 0;
    if (wf_scan_on) {   /* elenco dello scan: una riga per BSSID, anche stesso SSID (i nodi mesh) */
        static char vscan[24][28]; const char *lab[24], *val[24]; int dim[24] = {0};
        int n = wfn ? wfn : 1;
        for (int i = 0; i < wfn; i++) { lab[i] = wfnet[i].ssid[0] ? wfnet[i].ssid : "<hidden network>"; snprintf(vscan[i], sizeof vscan[i], "%d dBm - %d MHz", wfnet[i].dbm, wfnet[i].freq); val[i] = vscan[i]; }
        if (!wfn) { lab[0] = "No networks found"; val[0] = ""; }
        list_ha = "Select"; list_hb = "Back"; list_f1 = wf_msg[0] ? wf_msg : NULL; list_f2 = NULL;
        list_panel("Wi-Fi scan", n, lab, val, dim, wf_nsel, &nftop, &bottom);
        list_f1 = NULL;
        return;
    }
    static char vmod[28], vdrv[28], vkern[28], vsvc[28], vwifi[28], vscanlab[28], vroam[28], vwatch[28];
    const char *lab[8] = {"Module", "Kernel", "Driver", "Service", "Wi-Fi", "Scan networks", "Wi-Fi roam", "Wi-Fi watch"};
    const char *val[8]; int dim[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    if (!svs.known) { snprintf(vmod, sizeof vmod, "Checking..."); snprintf(vkern, sizeof vkern, "Checking..."); snprintf(vdrv, sizeof vdrv, "Checking..."); snprintf(vsvc, sizeof vsvc, "Checking..."); snprintf(vwifi, sizeof vwifi, "Checking..."); snprintf(vscanlab, sizeof vscanlab, "Checking..."); snprintf(vroam, sizeof vroam, "Checking..."); snprintf(vwatch, sizeof vwatch, "Checking..."); }
    else {
        snprintf(vmod, sizeof vmod, "%s", svs.wifimod[0] ? "Present" : "Not found");
        snprintf(vkern, sizeof vkern, "%s", svs.wifikern == 1 ? "Supported" : svs.wifikern == 2 ? "Unsupported" : svs.wifikern == 3 ? "Compatible" : "Unknown");
        snprintf(vdrv, sizeof vdrv, "%s", svs.wifidrv ? "Loaded" : "Not loaded");
        snprintf(vsvc, sizeof vsvc, "%s", svs.sys[0] ? "Running" : "Stopped");
        if (svs.wifi == 2) { int pct = svs.wifidbm <= -100 ? 0 : svs.wifidbm >= -50 ? 100 : (svs.wifidbm + 100) * 2; snprintf(vwifi, sizeof vwifi, "%d dBm - %d%%", svs.wifidbm, pct); }
        else snprintf(vwifi, sizeof vwifi, "%s", svs.wifi == 1 ? "Not connected" : "Off");
        snprintf(vscanlab, sizeof vscanlab, "%s", sv_state == 1 && sv_kind == 2 ? "Scanning..." : wfn ? "A to rescan" : "A to scan");
        if (svs.roam) snprintf(vroam, sizeof vroam, "< %d >  %s", svs.roamthr, svs.roam == 2 ? "Running" : "Stopped");
        else snprintf(vroam, sizeof vroam, "Not installed");   /* la soglia si vede (e si cambia) solo a roam installato */
        snprintf(vwatch, sizeof vwatch, "%s", svs.watch == 2 ? "Running" : svs.watch == 1 ? "Stopped" : "Not installed");
        dim[2] = !svs.wifimod[0];
    }
    { int job = sv_state == 1 && sv_kind == 1 ? sv_which : sv_pend;   /* accensione o spegnimento in corso: lo dice la riga */
      if (job == 6) snprintf(vroam, sizeof vroam, "%s", svs.roam ? "Turning off..." : "Installing...");
      if (job == 7) snprintf(vwatch, sizeof vwatch, "%s", svs.watch ? "Turning off..." : "Installing..."); }
    val[0] = vmod; val[1] = vkern; val[2] = vdrv; val[3] = vsvc; val[4] = vwifi; val[5] = vscanlab; val[6] = vroam; val[7] = vwatch;
    list_ha = "Select"; list_hb = "Back"; static char h2[64]; list_f1 = NULL; list_f2 = NULL; list_keep = 0;
    int hon = wf_hint_on();
    if (hon && wfsel == 6) { snprintf(h2, sizeof h2, "when the signal drops below %d dBm.", svs.roamthr); list_f1 = "Switches to a stronger known network"; list_f2 = h2; }
    if (hon && wfsel == 7) { list_f1 = "Reconnects if the router stops answering."; list_f2 = svs.watchlog[0] ? svs.watchlog : NULL; }
    if (wf_msg[0]) { static char m1[128]; const char *nl = strchr(wf_msg, '\n');
        if (nl) { snprintf(m1, sizeof m1, "%.*s", (int)(nl - wf_msg), wf_msg); list_f1 = m1; list_f2 = nl + 1; } else { list_f1 = wf_msg; list_f2 = NULL; } }   /* come Bluetooth: messaggio centrato al posto dei glifi, via al tasto successivo; sulla riga watch, l'ultima riga di log */
    if ((wfsel == 6 || wfsel == 7) && aprog > 0) { list_bar = aprog; list_bar_text = (wfsel == 6 ? svs.roam : svs.watch) ? "Hold to turn off" : "Hold to turn on"; }
    else { list_bar = 0; list_bar_red = 0; list_bar_text = NULL; }
    int dots[8] = {0, 0, 0, 0, 0, 0, 0, 0};   /* 1 verde, 2 rosso: Service, roam e watch */
    if (svs.known) { dots[3] = svs.sys[0] ? 1 : 0; dots[6] = svs.roam == 2 ? 1 : svs.roam == 1 ? 2 : 0; dots[7] = svs.watch == 2 ? 1 : svs.watch == 1 ? 2 : 0; }
    { int job = sv_state == 1 && sv_kind == 1 ? sv_which : sv_pend; if (job == 6) dots[6] = 0; if (job == 7) dots[7] = 0; }
    list_dots = dots;
    list_panel("Wi-Fi", 8, lab, val, dim, wfsel, &wftop, &bottom);
    list_dots = NULL; list_bar = 0; list_bar_red = 0; list_bar_text = NULL; list_f1 = list_f2 = NULL;
}
static void wifi_key_msg(void) {   /* dettaglio della riga scelta, come i messaggi della pagina Bluetooth */
    if (!svs.known) { snprintf(wf_msg, sizeof wf_msg, "Checking..."); return; }
    switch (wfsel) {
    case 0:   /* come Bluetooth: nome del chip, esito kernel */
        if (!svs.wifimod[0]) snprintf(wf_msg, sizeof wf_msg, "No Wi-Fi chip found.");
        else snprintf(wf_msg, sizeof wf_msg, "%s found. %s", svs.wifichip[0] ? svs.wifichip : svs.wifimod, svs.wifikern == 2 || svs.wifikern == 0 ? "Kernel not compatible." : "Compatible.");
        break;
    case 1:   /* come Bluetooth: stessa forma per tested/compatible/unsupported/unknown */
        snprintf(wf_msg, sizeof wf_msg, "%s", svs.wifikern == 1 ? "This kernel is tested with the Wi-Fi driver." : svs.wifikern == 3 ? "Compatible but not tested." : svs.wifikern == 2 ? "Unsupported: no driver for this chip in this kernel." : "Could not tell which kernel this is.");
        break;
    case 2: snprintf(wf_msg, sizeof wf_msg, "%s", svs.wifidrv ? "Driver bound to wlan0." : "No driver is bound to wlan0."); break;
    case 3: snprintf(wf_msg, sizeof wf_msg, "%s", svs.sys[0] ? "wpa_supplicant is running." : "wpa_supplicant is not running."); if (svs.sys[0] && svs.wifipid[0]) snprintf(wf_msg, sizeof wf_msg, "wpa_supplicant is running (pid %s).", svs.wifipid); break;
    default:
        if (svs.wifi == 2) snprintf(wf_msg, sizeof wf_msg, "Connected: %s (%s), %d MHz, %s.", svs.wifissid[0] ? svs.wifissid : "?", svs.wifibssid[0] ? svs.wifibssid : "?", svs.wififreq, svs.wifiip[0] ? svs.wifiip : "no address yet");
        else snprintf(wf_msg, sizeof wf_msg, "%s", svs.wifi == 1 ? "Wi-Fi is on but not joined to a network." : on_darkos ? "Wi-Fi is off." : "Wi-Fi is off in ZyperOS.");
    }
}

static void draw_services(void) {
    static int svtop = 0; sv_build(); sv_mask();
    const char *lab[16], *val[16]; int dim[16], dots[16], bottom = 0;
    for (int i = 0; i < svn; i++) { lab[i] = svrows[i].lab; val[i] = svrows[i].val; dim[i] = svrows[i].dim; dots[i] = svrows[i].dot; }
    static char l1[100], l2[100]; l1[0] = l2[0] = 0;
    if (sv_busy()) { snprintf(l1, sizeof l1, "Please wait..."); }
    else if (sv_msg[0]) { const char *nl = strchr(sv_msg, '\n'); snprintf(l1, sizeof l1, "%.*s", nl ? (int)(nl - sv_msg) : (int)strlen(sv_msg), sv_msg); if (nl) snprintf(l2, sizeof l2, "%s", nl + 1); }
    else for (int i = 0; i < svn; i++) if (svrows[i].dot == SV_RED) { snprintf(l1, sizeof l1, "%s is stuck.", svrows[i].lab); snprintf(l2, sizeof l2, "Press A to see why."); break; }
    list_ha = "Select"; list_hb = "Back"; list_f1 = l1[0] ? l1 : NULL; list_f2 = l2[0] ? l2 : NULL; list_keep = 1; list_dots = dots; list_bar = aprog;
    if (sv_msg[0] && !sv_busy()) { list_ha = svrows[svsel].act ? (svrows[svsel].our == 3 ? "Hold to confirm" : "Hold to restart") : ""; list_hb = ""; }   /* con il suggerimento: solo A "Hold to restart" sulle righe riavviabili, niente B; nessun tasto sulle altre */
    else if (sv_busy()) { list_ha = ""; list_hb = ""; }
    list_panel("Services", svn, lab, val, dim, svsel, &svtop, &bottom);
    list_keep = 0; list_dots = NULL; list_bar = 0; list_f1 = list_f2 = NULL;
}
static void sv_fake(const char *m) {   /* dati simulati per le immagini di prova */
    memset(&svs, 0, sizeof svs); svfake = 1; svs.known = 1; svs.bt = B_RUN; svs.reg = R_RUN; svs.regage = 41; for (int i = 0; i < 7; i++) svs.sys[i] = 1;
    svs.wifi = 2; svs.wifidbm = -52; svs.wififreq = 2457; svs.roam = 2; svs.roamthr = -78; svs.watch = 2; svs.turbo = 1; snprintf(svs.wifissid, sizeof svs.wifissid, "dd-wrt"); snprintf(svs.wifibssid, sizeof svs.wifibssid, "02:00:00:00:00:01"); snprintf(svs.wifiip, sizeof svs.wifiip, "192.168.1.10");
    snprintf(svs.wifimod, sizeof svs.wifimod, "rtl8xxxu"); snprintf(svs.wifichip, sizeof svs.wifichip, "Realtek RTL8723BU"); svs.wifidrv = 1; svs.wifikern = 1; snprintf(svs.wifipid, sizeof svs.wifipid, "1502"); snprintf(svs.watchlog, sizeof svs.watchlog, "2026-12-29 10:00:00 watch started");
    if (!strcmp(m, "boot")) { svs.reg = R_BOOT; svs.regage = 99999; } else if (!strcmp(m, "stale")) { svs.reg = R_STUCK; svs.regage = 420; } else if (!strcmp(m, "off")) { svs.bt = B_STOP; } else if (!strcmp(m, "nothing")) { svs.bt = B_NONE; svs.reg = R_NONE; }
}
/* ---- Battery: versione semplice di Pulso 36. Legge con battery.sh (now ogni ~3 s, graph ogni ~10 s nel grafico) in un thread: il disegno non aspetta mai.
 * TOOLBOX_PAGE=battery TOOLBOX_BATTERY=ok|charging|nolog|off|notemp mostra dati simulati (solo per le immagini di prova). ---- */
static int batsel = 0, batask = 0, batgraph = 0, batgrpct = 0, batfake = 0; static char bat_msg[160] = "";
static struct { int known, none, charge, mv, ma, temp, charger, log, pts, onmin, lasts; char status[24]; } bw;   /* temp: decimi di grado, -1000 = non c'e'; log: 0 non installato, 1 gira, 2 spento */
#define BG_MAX 240
#include "graph.h"
static int bg_chg[BG_MAX];
static int bg_age[BG_MAX], bg_mv[BG_MAX], bg_pct[BG_MAX], bg_n = 0, bg_span = 3600, bg_found = 0, bg_vlo = 0, bg_vhi = 0, batrange = 0;   /* batrange: 0 1 h, 1 6 h, 2 12 h, 3 24 h, 4 desde la ultima carga completa */
static const char *BG_ARG[5] = {"1h", "6h", "12h", "24h", "full"};
typedef struct { char lab[24], val[28], w1[80], w2[80]; int dot, dim, act; } BatRow;
#define BAT_ROWS 10
static BatRow batrows[BAT_ROWS]; static int batn = 0;
static char bw_gcmd[24]; static int bw_grange = 0;
static SDL_Thread *bw_th = NULL; static volatile int bw_state = 0, bw_rc = 0; static char bw_out[6000], bw_cmd[300], bw_act[16]; static int bw_kind = 0;   /* kind: 0 now, 1 graph, 2 install/remove */ static Uint32 bw_lastn = 0, bw_lastg = 0;
static int bw_thread(void *u) { (void)u; bw_out[0] = 0; FILE *f = popen(bw_cmd, "r"); int r = -1; if (f) { size_t k = fread(bw_out, 1, sizeof bw_out - 1, f); bw_out[k] = 0; r = pclose(f); r = r == -1 ? -1 : (r >> 8) & 255; } bw_rc = r; bw_state = 2; return 0; }
static void bw_start(int kind) {
    if (bw_state == 1) return; if (bw_th) { SDL_WaitThread(bw_th, NULL); bw_th = NULL; }
    if (kind == 2) snprintf(bw_cmd, sizeof bw_cmd, "sh '%s/battery-service.sh' %s 2>&1", appdir, bw_act); else snprintf(bw_cmd, sizeof bw_cmd, "sh '%s/battery.sh' %s 2>&1", appdir, kind ? (snprintf(bw_gcmd, sizeof bw_gcmd, "graph %s", BG_ARG[batrange]), bw_grange = batrange, bw_gcmd) : "now");
    bw_kind = kind; bw_state = 1;
    bw_th = SDL_CreateThread(bw_thread, "bw", NULL); if (!bw_th) bw_thread(NULL);
}
static void bw_parse(const char *t) {
    char ln[80]; bw.none = 0; bw.temp = -1000; bw.onmin = bw.lasts = -1; bw.log = 0; bw.pts = 0; bw.status[0] = 0;
    for (const char *q = t; *q; ) { size_t k = strcspn(q, "\n"); snprintf(ln, sizeof ln, "%.*s", (int)k, q); q += k + (q[k] ? 1 : 0);
        if (!strcmp(ln, "battery=none")) bw.none = 1;
        else if (!strncmp(ln, "charge=", 7)) bw.charge = atoi(ln + 7); else if (!strncmp(ln, "status=", 7)) snprintf(bw.status, sizeof bw.status, "%s", ln + 7);
        else if (!strncmp(ln, "voltage=", 8)) bw.mv = atoi(ln + 8); else if (!strncmp(ln, "current=", 8)) bw.ma = atoi(ln + 8);
        else if (!strncmp(ln, "temp=", 5)) bw.temp = atoi(ln + 5); else if (!strncmp(ln, "chargeron=", 10)) bw.charger = atoi(ln + 10);
        else if (!strcmp(ln, "log=running")) bw.log = 1; else if (!strcmp(ln, "log=off")) bw.log = 2; else if (!strncmp(ln, "graphpts=", 9)) bw.pts = atoi(ln + 9); else if (!strncmp(ln, "onmin=", 6)) bw.onmin = atoi(ln + 6); else if (!strncmp(ln, "lastsmin=", 9)) bw.lasts = atoi(ln + 9); }
    bw.known = 1; btver++;
}
static void bg_parse(const char *t) {
    bg_n = 0; bg_span = 3600; bg_found = 0; bg_vlo = bg_vhi = 0;
    for (const char *q = t; *q && bg_n < BG_MAX; ) { size_t k = strcspn(q, "\n"); char ln[80]; snprintf(ln, sizeof ln, "%.*s", (int)k, q); q += k + (q[k] ? 1 : 0);
        int a, v, p, c = 0; if (!strncmp(ln, "span=", 5)) sscanf(ln + 5, "%d,%d,%d,%d", &bg_span, &bg_found, &bg_vlo, &bg_vhi); else if (sscanf(ln, "%d,%d,%d,%d", &a, &v, &p, &c) >= 3) { bg_chg[bg_n] = c; bg_age[bg_n] = a; bg_mv[bg_n] = v; bg_pct[bg_n++] = p; } }
    btver++;
}
static void bw_poll(void) {
    if (batfake) return;
    if (bw_state == 2) { if (bw_th) { SDL_WaitThread(bw_th, NULL); bw_th = NULL; } bw_state = 0;
        if (bw_kind == 0) bw_parse(bw_out); else if (bw_kind == 1) { if (bw_grange == batrange) bg_parse(bw_out); else bw_lastg = 0; }   /* la lettura era de otro rango: se descarta y se vuelve a pedir */
        else { char *nl = strchr(bw_out, '\n'); if (nl) *nl = 0; int inst = !strcmp(bw_act, "install");
            if (bw_rc == 0 && inst) snprintf(bat_msg, sizeof bat_msg, "Battery log is on.\nIt collects data every minute.");
            else if (bw_rc == 0) snprintf(bat_msg, sizeof bat_msg, "Log turned off.\nYour saved data stays on the SD card.");
            else snprintf(bat_msg, sizeof bat_msg, "%s failed. Nothing else changed.\n%.60s", inst ? "Turning on" : "Turning off", bw_out[0] ? bw_out : "No details.");
            bw_lastn = 0; btver++; } }
    if (page != P_BATTERY || bw_state != 0 || batask) return;
    Uint32 n = SDL_GetTicks();
    if (batgraph && (!bw_lastg || n - bw_lastg > 10000)) { bw_lastg = n; bw_start(1); }
    else if (!bw_lastn || n - bw_lastn > 3000) { bw_lastn = n; bw_start(0); }
}
static void bat_add(const char *lab, const char *val, int dot, int act, const char *w1, const char *w2) {
    if (batn >= BAT_ROWS) return;
    BatRow *r = &batrows[batn++]; snprintf(r->lab, sizeof r->lab, "%s", lab); snprintf(r->val, sizeof r->val, "%s", val);
    snprintf(r->w1, sizeof r->w1, "%s", w1); snprintf(r->w2, sizeof r->w2, "%s", w2); r->dot = dot; r->dim = 0; r->act = act;
}
static void bat_build(void) {   /* Charge, Status, Voltage, Current, Power, Temperature (solo se c'e' il sensore), Graph, Log (tecnica, in fondo) */
    batn = 0; char v[28];
    if (!bw.known) { const char *L[4] = {"Charge", "Status", "Voltage", "Current"}; for (int i = 0; i < 4; i++) { bat_add(L[i], "Checking...", 0, 0, "Checking...", ""); } return; }
    if (bw.none) { bat_add("Battery", "Not found", 0, 0, "No battery in this console.", ""); return; }
    snprintf(v, sizeof v, "%d%%", bw.charge); bat_add("Charge", v, 0, 0, "Battery level, from the fuel gauge.", "");
    const char *st = !strcmp(bw.status, "Charging") ? "Charging" : !strcmp(bw.status, "Discharging") ? "Discharging" : !strcmp(bw.status, "Full") ? "Full" : !strcmp(bw.status, "Not charging") ? "Plugged in" : "-";
    bat_add("Status", st, 0, 0, !strcmp(st, "Charging") ? "A charger is connected." : !strcmp(st, "Discharging") ? "Running on the battery." : !strcmp(st, "Full") ? "The battery is full." : "Connected, not charging.", "ZyperOS reports this wrong, so it is worked out.");
    if (bw.log) {   /* dal registro: tempo acceso a batteria dall'ultima carica piena e durata stimata */
        if (bw.onmin >= 0) snprintf(v, sizeof v, "%dh %02dm", bw.onmin / 60, bw.onmin % 60); else snprintf(v, sizeof v, "No data");
        bat_add("On since full charge", v, 0, 0, bw.onmin >= 0 ? "Time on battery since the last full charge." : "No full charge in the log yet.", bw.onmin >= 0 ? "Off and asleep are not counted." : "Charge to 100% once.");
        int left = bw.lasts > 0 ? bw.lasts * bw.charge / 100 : -1, dis = !strcmp(bw.status, "Discharging");
        if (!dis) snprintf(v, sizeof v, "Charging"); else if (left >= 60) snprintf(v, sizeof v, "about %dh %02dm", left / 60, left % 60); else if (left >= 0) snprintf(v, sizeof v, "about %dm", left); else snprintf(v, sizeof v, "Not yet");
        if (!dis && strcmp(bw.status, "Charging")) snprintf(v, sizeof v, "Plugged in");
        bat_add("Time left", v, 0, 0, !dis ? "Shown while running on the battery." : left >= 0 ? "A guess from this charge only." : "Needs 20% used since a full charge,", !dis ? "" : left >= 0 ? "It changes with what you play." : "with no charging in between.");
    }
    snprintf(v, sizeof v, "%d.%03d V", bw.mv / 1000, bw.mv % 1000); bat_add("Voltage", v, 0, 0, "Battery voltage, now.", "");
    snprintf(v, sizeof v, "%+d mA", bw.ma); bat_add("Current", v, 0, 0, "Minus: the battery is giving power.", "Plus: it is charging.");
    if (bw.mv > 0 && bw.ma != 0) { long mw = (long)bw.mv * bw.ma / 1000; long t = labs(mw) + 50; snprintf(v, sizeof v, "%c%ld.%ld W", mw < 0 ? '-' : '+', t / 1000, (t % 1000) / 100); bat_add("Power", v, 0, 0, "Battery side power (voltage x current).", "The charger input is a bit higher."); }
    if (bw.temp > -1000) { snprintf(v, sizeof v, "%d.%d \xc2\xb0""C", bw.temp / 10, abs(bw.temp % 10)); bat_add("Temperature", v, 0, 0, "Battery temperature.", ""); }
    if (bw.pts < 2) { bat_add("Graph", "History", 0, 0, "No data yet.", "Turn on the log first."); batrows[batn - 1].dim = 1; }
    else bat_add("Graph", "History", 0, 0, "Voltage or charge: 1 h, 12 h, 24 h,", "or since the last full charge. Press A.");
    if (bw.log == 0) bat_add("Service", "Not installed", 3, 1, "Collects battery data every minute.", "Press A to install it.");
    else if (bw.log == 2) bat_add("Service", "Off", 3, 2, "The log is switched off.", "Press A to remove it.");
    else bat_add("Service", "Running", 1, 2, "One line a minute on the SD card.", "Press A to turn it off.");
}
static void bat_fake_graph(void) {   /* datos simulados del grafico para cada rango */
    int chg = bw.charge > 60 && !strcmp(bw.status, "Charging"), n = batrange == 0 ? 60 : 120; bg_n = 0; bg_found = 1;
    bg_span = batrange == 0 ? 3600 : batrange == 1 ? 21600 : batrange == 2 ? 43200 : batrange == 3 ? 86400 : 105664 / 3 * 1;
    for (int i = 0; i < n && bg_n < BG_MAX; i++) {
        int age = bg_span / n * (n - 1 - i); if (getenv("TOOLBOX_PARTIAL") && age > atoi(getenv("TOOLBOX_PARTIAL")) * 3600) continue; if (batrange >= 1 && i > n * 55 / 100 && i < n * 60 / 100) continue;   /* un buco (consola apagada) */
        int pct = batrange == 0 ? (chg ? 40 + i * 32 / 59 : 62 - i * 16 / 59) : 100 - (n - 1 - (n - 1 - i)) * 78 / n + (i * 7 % 5);
        if (pct > 100) pct = 100; if (pct < 8) pct = 8;
        bg_vlo = 3300; bg_vhi = 4100; bg_age[bg_n] = age; bg_pct[bg_n] = pct; bg_mv[bg_n++] = 3300 + pct * 8 + (i * 11 % 7) * 3 - (batrange ? 0 : 0);
    }
    for (int k = 0; k < bg_n; k++) bg_chg[k] = k > bg_n * 2 / 3;
}
static void bat_fake(const char *m) {   /* dati simulati per le immagini di prova */
    memset(&bw, 0, sizeof bw); batfake = 1; bw.known = 1; bw.temp = 312; bw.onmin = getenv("TOOLBOX_ONMIN") ? atoi(getenv("TOOLBOX_ONMIN")) : 88; bw.lasts = getenv("TOOLBOX_LASTS") ? atoi(getenv("TOOLBOX_LASTS")) : 107; bw.log = 1; bw.charge = getenv("TOOLBOX_CHARGE") ? atoi(getenv("TOOLBOX_CHARGE")) : 46; bw.mv = 3498; bw.ma = -626; snprintf(bw.status, sizeof bw.status, "Discharging");
    int chg = !strncmp(m, "charging", 8), nolog = !!strstr(m, "nolog"), off = !strcmp(m, "off");
    if (chg) { bw.charge = 69; bw.mv = 3966; bw.ma = 1023; bw.temp = 346; snprintf(bw.status, sizeof bw.status, "Charging"); bw.charger = 1; }
    if (!strcmp(m, "notemp")) bw.temp = -1000; if (nolog) bw.log = 0; if (off) bw.log = 2;
    bg_n = 0; if (!nolog) for (int i = 0; i < 60; i++) { bg_age[bg_n] = (59 - i) * 60; bg_mv[bg_n] = chg ? 3700 + i * 5 + (i * 7 % 5) * 4 : 3720 - i * 4 - (i * 11 % 7) * 3; bg_pct[bg_n++] = chg ? 40 + i * 32 / 59 : 62 - i * 16 / 59; }
    bw.pts = bg_n; if (getenv("TOOLBOX_RANGE")) batrange = atoi(getenv("TOOLBOX_RANGE")) % 5; if (batrange) bat_fake_graph();
}
static void draw_battery_ask(void) {
    panel("Battery log");
    int px = 15, py = 40, pw = 610, cx = px + pw / 2;
    if (batask == 2) {
        text(F_MENU, "Turn off the battery log?", cx, py + 120, C_TEXT, 1);
        text(F_SMALL, "Stops collecting.", cx, py + 214, C_SUB, 1);
        text(F_SMALL, "Your saved data stays on the SD card.", cx, py + 242, C_SUB, 1);
    } else {
        text(F_MENU, "Collect battery data even", cx, py + 100, C_TEXT, 1);
        text(F_MENU, "when the Toolbox is closed?", cx, py + 140, C_TEXT, 1);
        text(F_SMALL, "The log is written every minute", cx, py + 214, C_SUB, 1);
        text(F_SMALL, "to the SD card. Remove it any time.", cx, py + 242, C_SUB, 1);
    }
    int fy = foot_cy();
    if (aprog > 0) { rrect(px + 35, fy - 8, pw - 70, 16, 8, C_BADGE, 255); rrect(px + 35, fy - 8, 16 + (pw - 70 - 16) * aprog / 100, 16, 8, C_PILL, 255); }
    else { int fx = px + 120; hint(&fx, fy, "A", batask == 2 ? "Hold to turn off" : "Hold to install"); hint(&fx, fy, "B", "Cancel"); }
}
static void draw_battery_graph(void) {
    panel("Battery graph");
    int px = 15, pw = 610, cx = px + pw / 2; const int x0 = GX0, x1 = GX1, y0 = GY0, y1 = GY1;   /* el grafico ocupa casi todo el panel */
    static const char *RL[5] = {"last hour", "last 6 hours", "last 12 hours", "last 24 hours", "since the last full charge"};
    if (bg_n < 2) { text(F_MENU, bg_n || bw.pts ? "Loading..." : "No data yet.", cx, 200, C_TEXT, 1); text(F_SMALL, bg_n || bw.pts ? "" : "Turn on the log first.", cx, 240, C_SUB, 1); }
    else {
        const int *d = batgrpct ? bg_pct : bg_mv; int n = bg_n, mn = d[0], mx = d[0];
        for (int k = 1; k < n; k++) { if (d[k] < mn) mn = d[k]; if (d[k] > mx) mx = d[k]; }
        mn = 0; mx = 100;   /* escala fija (siempre la misma): 0-100 % */
        if (!batgrpct) {   /* tension: del minimo al maximo de TODO el registro (lo da battery.sh), mas una tolerancia de 50 mV; asi la escala no cambia con el rango elegido */
            int lo = bg_vlo > 0 ? bg_vlo : 3300, hi = bg_vhi > 0 ? bg_vhi : 4200;
            lo = (lo - 50) / 50 * 50; hi = (hi + 50 + 49) / 50 * 50;
            if (lo < 3000) lo = 3000; if (hi > 4400) hi = 4400;   /* limites reales de una bateria de litio de estas consolas: 3,0 V minimo absoluto, 4,4 V (alta tension) maximo */
            if (hi - lo < 500) { int c = (hi + lo) / 2; lo = (c - 250) / 50 * 50; hi = lo + 500; }   /* registro recien empezado: no se estira de mas */
            mn = lo; mx = hi; }
        int eff = bg_span, oldest = bg_age[0];
        (void)oldest;   /* el eje es el rango elegido (1 h, 12 h...): lo que falta a la izquierda es tiempo sin registro */
        { char ti[100], so[32] = ""; if (eff < bg_span) { if (eff < 7200) snprintf(so, sizeof so, " (%d min so far)", eff / 60); else snprintf(so, sizeof so, " (%d h so far)", eff / 3600); }
          snprintf(ti, sizeof ti, "%s, %s%s", batgrpct ? "Charge" : "Voltage", batrange == 4 && !bg_found ? "last 3 days (no full charge)" : RL[batrange], so); text(F_SMALL, ti, cx, 110, C_SUB, 1); }
        graph_rows();
        char t[24];
        if (batgrpct) { snprintf(t, sizeof t, "%d%%", mx); text(F_TINY, t, x0 - 10, y0, C_SUB, 2); snprintf(t, sizeof t, "%d%%", mn); text(F_TINY, t, x0 - 10, y1, C_SUB, 2); snprintf(t, sizeof t, "%d%%", (mx + mn) / 2); text(F_TINY, t, x0 - 10, (y0 + y1) / 2, C_SUB, 2); }
        else { snprintf(t, sizeof t, "%d.%03d V", mx / 1000, mx % 1000); text(F_TINY, t, x0 - 10, y0, C_SUB, 2); snprintf(t, sizeof t, "%d.%03d V", mn / 1000, mn % 1000); text(F_TINY, t, x0 - 10, y1, C_SUB, 2); snprintf(t, sizeof t, "%d.%03d V", (mx + mn) / 2000, (mx + mn) / 2 % 1000); text(F_TINY, t, x0 - 10, (y0 + y1) / 2, C_SUB, 2); }
        { int dv0 = d[0] < mn ? mn : d[0] > mx ? mx : d[0];
          graph_no_data(graph_ago_x(bg_age[0], eff), y1 - (y1 - y0) * (dv0 - mn) / (mx - mn), 1); }
        int lx = 0, ly = 0;
        for (int k = 0; k < n; k++) {   /* l'asse x e' il tempo: i buchi (console spenta) si vedono */
            int x = graph_ago_x(bg_age[k], eff), dv = d[k] < mn ? mn : d[k] > mx ? mx : d[k], y = y1 - (y1 - y0) * (dv - mn) / (mx - mn);
            if (k && bg_age[k - 1] - bg_age[k] > graph_gap_limit(eff)) graph_gap(lx, ly, x, y);
            else if (k) bench_line(lx, ly, x, y, C_TEXT, 3);
            lx = x; ly = y;
        }
        graph_dot(lx, ly);
        graph_charge(bg_age, bg_chg, n, eff);   /* quando era in carica */
        { char ax[24]; if (eff < 3600) snprintf(ax, sizeof ax, "-%d min", eff / 60); else if (eff < 7200 && eff % 3600) snprintf(ax, sizeof ax, "-%d min", eff / 60); else if (eff % 3600 == 0 || eff >= 86400 * 2) snprintf(ax, sizeof ax, "-%d h", eff / 3600); else snprintf(ax, sizeof ax, "-%d h %02d min", eff / 3600, eff % 3600 / 60); if (batrange == 4 && bg_found) { char b2[40]; snprintf(b2, sizeof b2, "%s (full)", ax); snprintf(ax, sizeof ax, "%s", b2); } text(F_TINY, ax, x0, y1 + 36, C_SUB, 1); text(F_TINY, "now", x1, y1 + 36, C_SUB, 1); }
    }
    int fy = foot_cy(); int fx = px + 90;
    hint(&fx, fy, "< >", "Time range"); if (bg_n >= 2) hint(&fx, fy, "A", batgrpct ? "Show voltage" : "Show charge"); hint(&fx, fy, "B", "Back");
}
static void draw_battery(void) {
    if (batask) { draw_battery_ask(); return; }
    if (batgraph) { draw_battery_graph(); return; }
    static int battop = 0; bat_build(); if (batsel >= batn) batsel = 0;
    const char *lab[BAT_ROWS], *val[BAT_ROWS]; int dim[BAT_ROWS], dots[BAT_ROWS], bottom = 0;
    for (int i = 0; i < batn; i++) { lab[i] = batrows[i].lab; val[i] = batrows[i].val; dim[i] = batrows[i].dim; dots[i] = batrows[i].dot; }
    static char l1[100], l2[100]; l1[0] = l2[0] = 0;
    if (bat_msg[0]) { const char *nl = strchr(bat_msg, '\n'); snprintf(l1, sizeof l1, "%.*s", nl ? (int)(nl - bat_msg) : (int)strlen(bat_msg), bat_msg); if (nl) snprintf(l2, sizeof l2, "%s", nl + 1); }
    list_ha = "Select"; list_hb = "Back"; list_f1 = l1[0] ? l1 : NULL; list_f2 = l2[0] ? l2 : NULL; list_keep = 1; list_dots = dots; list_bar = aprog;
    if (bw_state == 1 && bw_kind == 2) { snprintf(l1, sizeof l1, "Please wait..."); l2[0] = 0; list_f1 = l1; list_f2 = NULL; list_ha = ""; list_hb = ""; }
    else if (bat_msg[0]) { list_ha = batrows[batsel].act == 1 ? "Install" : batrows[batsel].act == 2 ? "Turn off" : ""; list_hb = ""; }
    else if (batrows[batsel].act) list_ha = batrows[batsel].act == 1 ? "Install" : "Turn off";
    list_panel("Battery", batn, lab, val, dim, batsel, &battop, &bottom);
    list_keep = 0; list_dots = NULL; list_bar = 0; list_f1 = list_f2 = NULL;
}
static void draw_menu(int sel) {
    (void)sel; static int mtop[3] = {0, 0, 0};
    const char *lab[8], *val[8]; int dim[8] = {0};
    for (int i = 0; i < tab_n(tab); i++) { lab[i] = TAB_ROWS[tab][tab_row(tab, i)]; val[i] = ""; dim[i] = os_locked(tab, tab_row(tab, i)); }
    int bottom = 0; list_ha = "Open"; list_hb = "Close"; list_hx = "About";   /* X: scorciatoia da ogni scheda */
    list_f1 = os_locked(tab, tab_row(tab, tsel[tab])) ? ONLY_ZY : tab == 2 && tsel[2] < 2 ? "Changes the boot files" : NULL; list_f2 = NULL;
    list_tabs = TAB_NAME; list_tab_n = 3; list_tab_on = tab;
    list_panel(TAB_NAME[tab], tab_n(tab), lab, val, dim, tsel[tab], &mtop[tab], &bottom);
    list_tabs = NULL; list_f1 = NULL; list_hx = NULL; list_xoff = 0;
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
    int px = 40, py = 22;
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
    for (int k = 0; k < 2 && show_sticks; k++) {
        int sx = px + (k ? 410 : 150), sy = py + 322, r = 30, st = k ? 12 : 11;
        rrect(sx - r, sy - r, 2 * r, 2 * r, r, ON(st) ? C_PILL : C_BADGE, 255);
        int dx = axis_val[k * 2] * (r - 8) / 32768, dy = axis_val[k * 2 + 1] * (r - 8) / 32768;
        rrect(sx + dx - 8, sy + dy - 8, 16, 16, 8, ON(st) ? C_PILLTEXT : C_SUB, 255);
        text(F_SMALL, k ? "R3" : "L3", sx, sy - r - 8, INK(st), 1);
    }
    char l[64];
    if (show_sticks) {
    snprintf(l, sizeof l, "L  X %d  Y %d", axis_val[0], axis_val[1]); text(F_SMALL, l, px + 280, py + 306, C_TEXT, 1);
    snprintf(l, sizeof l, "R  X %d  Y %d", axis_val[2], axis_val[3]); text(F_SMALL, l, px + 280, py + 332, C_TEXT, 1);
    }
    int fx = px + 150, fy = foot_cy();
    if (bprog > 0) {
        rrect(px + 36, fy - 8, 488, 16, 8, C_BADGE, 255);
        rrect(px + 36, fy - 8, 16 + (488 - 16) * bprog / 100, 16, 8, C_PILL, 255);
    } else hint(&fx, fy, "B", "Hold to close");
}

/* prova dello schermo: tinte unite, sfumatura, barre, griglia e scacchiera a un pixel */
static Uint32 screen_t0 = 0;
static int screen_hint_on(void) { return page == P_SCREEN && SDL_GetTicks() - screen_t0 < 3500; }   /* i comandi si vedono per un attimo all ingresso */
/* Screen test: in ordine o a caso, e un tempo di permanenza (Manual, 30 s, 1, 2, 3, 5 min) con avanzamento automatico in loop */
static const int SCR_DW[] = {0, 500, 1000, 2000, 5000, 15000, 30000};   /* ms */
static const char *SCR_DWL[] = {"Manual", "Every 0.5 s", "Every 1 s", "Every 2 s", "Every 5 s", "Every 15 s", "Every 30 s"};
#define SCR_NDW 7
static int scr_dw = 0, scr_rand = 0, scr_bag[NPATTERNS], scr_bi = NPATTERNS, scr_hist[32], scr_nh = 0, scr_lastrem = -1; static Uint32 scr_t_adv = 0;
static void scr_next(void) {
    if (scr_nh < 32) scr_hist[scr_nh++] = pattern; else { memmove(scr_hist, scr_hist + 1, 31 * sizeof(int)); scr_hist[31] = pattern; }
    if (!scr_rand) pattern = (pattern + 1) % NPATTERNS;
    else {   /* a caso, ma senza ripetere finche' non sono passate tutte (e mai la stessa due volte di fila) */
        if (scr_bi >= NPATTERNS) { for (int i = 0; i < NPATTERNS; i++) scr_bag[i] = i; for (int i = NPATTERNS - 1; i > 0; i--) { int j = rand() % (i + 1), t = scr_bag[i]; scr_bag[i] = scr_bag[j]; scr_bag[j] = t; } if (scr_bag[0] == pattern) { int t = scr_bag[0]; scr_bag[0] = scr_bag[1]; scr_bag[1] = t; } scr_bi = 0; }
        pattern = scr_bag[scr_bi++];
    }
    scr_t_adv = SDL_GetTicks();
}
static void scr_prev(void) { if (scr_nh > 0) pattern = scr_hist[--scr_nh]; else pattern = (pattern + NPATTERNS - 1) % NPATTERNS; scr_t_adv = SDL_GetTicks(); }
static void scr_tick(void) {   /* cambio automatico e conto alla rovescia (si ridisegna una volta al secondo mentre la pillola e' visibile) */
    if (page != P_SCREEN || !SCR_DW[scr_dw]) { scr_lastrem = -1; return; }
    int ms = SCR_DW[scr_dw] - (int)(SDL_GetTicks() - scr_t_adv), rem = (ms + 999) / 1000;
    if (ms <= 0) { scr_next(); btver++; return; }
    if (SCR_DW[scr_dw] >= 5000 && screen_hint_on() && rem != scr_lastrem) { scr_lastrem = rem; btver++; }
}
static void scr_key(SDL_Keycode k) {
    if (k == SDLK_RETURN || k == SDLK_RIGHT) scr_next();
    else if (k == SDLK_LEFT) scr_prev();
    else if (k == SDLK_UP && scr_dw < SCR_NDW - 1) { scr_dw++; scr_t_adv = SDL_GetTicks(); }
    else if (k == SDLK_DOWN && scr_dw > 0) { scr_dw--; scr_t_adv = SDL_GetTicks(); }
    else if (k == SDLK_x) { scr_rand = !scr_rand; scr_bi = NPATTERNS; }
    screen_t0 = SDL_GetTicks(); btver++;   /* ogni tasto rimostra le pillole per 3,5 s */
}
static void screen_pattern(void);
static void draw_screen(void) {
    SDL_RenderSetLogicalSize(R, 0, 0); screen_pattern(); SDL_RenderSetLogicalSize(R, 640, 480);   /* il disegno riempie tutti i pixel, i comandi restano sulla tela 640x480 */
    if (screen_hint_on()) {   /* pillola scura, larga quanto serve: A avanti, croce sinistra indietro, B esce */
        static const char *key[5] = {"A", "<", "^", "X", "B"}, *lab[5] = {"Next", "Back", "Time", "Order", "Exit"};
        int lw[5], total = 28, gap = 20, pw = 0, ph = 40;
        for (int i = 0; i < 5; i++) { TTF_SizeUTF8(F_SMALL, lab[i], &lw[i], NULL); total += 22 + 8 + lw[i] + (i ? gap : 0); }
        pw = total + 28;
        int x0 = 320 - pw / 2, y0 = 480 - 24 - ph;
        Col w = {255, 255, 255}, ink = {30, 32, 34};
        rrect(x0 - 1, y0 - 1, pw + 2, ph + 2, ph / 2 + 1, (Col){255, 255, 255}, 60);
        rrect(x0, y0, pw, ph, ph / 2, (Col){22, 24, 26}, 240);
        int x = x0 + 28;
        for (int i = 0; i < 5; i++) {
            rrect(x, y0 + 9, 22, 22, 11, w, 255);
            if (i == 1) {   /* freccia a sinistra */
                SDL_SetRenderDrawColor(R, ink.r, ink.g, ink.b, 255);
                for (int k = 0; k < 6; k++) SDL_RenderDrawLine(R, x + 7 + k, y0 + 20 - k, x + 7 + k, y0 + 20 + k);   /* punta a sinistra */
            } else if (i == 2) {   /* su e giu: due triangolini */
                SDL_SetRenderDrawColor(R, ink.r, ink.g, ink.b, 255);
                for (int k = 0; k < 4; k++) { SDL_RenderDrawLine(R, x + 11 - k, y0 + 13 + k, x + 11 + k, y0 + 13 + k); SDL_RenderDrawLine(R, x + 11 - k, y0 + 27 - k, x + 11 + k, y0 + 27 - k); }
            } else text(F_SMALL, key[i], x + 11, y0 + 20, ink, 1);
            text(F_SMALL, lab[i], x + 30, y0 + 20, w, 0);
            x += 22 + 8 + lw[i] + gap;
        }
        char c[96]; int rem = (SCR_DW[scr_dw] - (int)(SDL_GetTicks() - scr_t_adv) + 999) / 1000;   /* pillola in alto: tempo e ordine, e il conto alla rovescia */
        if (SCR_DW[scr_dw] >= 5000) snprintf(c, sizeof c, "%s  -  %s  -  next in %d s", SCR_DWL[scr_dw], scr_rand ? "Random" : "In order", rem > 0 ? rem : 0);
        else snprintf(c, sizeof c, "%s  -  %s", SCR_DWL[scr_dw], scr_rand ? "Random" : "In order");
        int cw = 0; TTF_SizeUTF8(F_SMALL, c, &cw, NULL); int cx0 = 320 - (cw + 40) / 2;
        rrect(cx0 - 1, 23, cw + 42, 36, 19, (Col){255, 255, 255}, 60); rrect(cx0, 24, cw + 40, 34, 17, (Col){22, 24, 26}, 240);
        text(F_SMALL, c, 320, 41, (Col){255, 255, 255}, 1);
    }
}
static int phys_w = 640, phys_h = 480;   /* risoluzione vera dello schermo: lo Screen test disegna li', non sulla tela 640x480 */
static void pat_raw(int pattern, int W, int H) {
    SDL_SetRenderDrawColor(R, 0, 0, 0, 255); SDL_RenderClear(R);
    if (pattern == 5) for (int x = 0; x < W; x++) { int v = W > 1 ? x * 255 / (W - 1) : 0; SDL_SetRenderDrawColor(R, v, v, v, 255); SDL_RenderDrawLine(R, x, 0, x, H - 1); }
    if (pattern == 6) {
        static const Col bars[] = {{255, 255, 255}, {255, 255, 0}, {0, 255, 255}, {0, 255, 0}, {255, 0, 255}, {255, 0, 0}, {0, 0, 255}, {0, 0, 0}};
        for (int i = 0; i < 8; i++) { SDL_SetRenderDrawColor(R, bars[i].r, bars[i].g, bars[i].b, 255); int x0 = W * i / 8, x1 = W * (i + 1) / 8; SDL_Rect r = {x0, 0, x1 - x0, H}; SDL_RenderFillRect(R, &r); }
    }
    if (pattern == 7) {   /* griglia ogni 32 punti dello schermo vero, con il bordo */
        SDL_SetRenderDrawColor(R, 255, 255, 255, 255);
        for (int x = 0; x < W; x += 32) SDL_RenderDrawLine(R, x, 0, x, H - 1);
        for (int y = 0; y < H; y += 32) SDL_RenderDrawLine(R, 0, y, W - 1, y);
        SDL_RenderDrawLine(R, W - 1, 0, W - 1, H - 1); SDL_RenderDrawLine(R, 0, H - 1, W - 1, H - 1);
    }
}
static void screen_pattern(void) {
    static const Col sol[] = {{255, 255, 255}, {0, 0, 0}, {255, 0, 0}, {0, 255, 0}, {0, 0, 255}};
    if (pattern < 5) { SDL_SetRenderDrawColor(R, sol[pattern].r, sol[pattern].g, sol[pattern].b, 255); SDL_RenderClear(R); return; }
    if (pattern >= 5 && pattern <= 7) {   /* sfumatura, barre e griglia: si disegnano una volta sola in una texture */
        static SDL_Texture *pt[8]; static int ptw[8], pth[8];
        if (pt[pattern] && (ptw[pattern] != phys_w || pth[pattern] != phys_h)) { SDL_DestroyTexture(pt[pattern]); pt[pattern] = NULL; }   /* la risoluzione e' cambiata */
        if (!pt[pattern]) {
            pt[pattern] = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, phys_w, phys_h); ptw[pattern] = phys_w; pth[pattern] = phys_h;
            if (pt[pattern]) { SDL_SetRenderTarget(R, pt[pattern]); pat_raw(pattern, phys_w, phys_h); SDL_SetRenderTarget(R, NULL); }
            else pat_raw(pattern, phys_w, phys_h);
        }
        if (pt[pattern]) SDL_RenderCopy(R, pt[pattern], NULL, NULL);
        return;
    }
    if (pattern == 8) {   /* scacchiera a un pixel: si prepara una volta sola in una texture (150 mila punti uno per uno erano lentissimi) */
        static SDL_Texture *chk = NULL; static int chw, chh;
        if (chk && (chw != phys_w || chh != phys_h)) { SDL_DestroyTexture(chk); chk = NULL; }
        if (!chk) {
            SDL_Surface *su = SDL_CreateRGBSurfaceWithFormat(0, phys_w, phys_h, 32, SDL_PIXELFORMAT_ARGB8888); chw = phys_w; chh = phys_h;
            if (su) {
                Uint32 *px = su->pixels;
                for (int y = 0; y < phys_h; y++) for (int x = 0; x < phys_w; x++) px[y * (su->pitch / 4) + x] = ((x + y) & 1) ? 0xFF000000u : 0xFFFFFFFFu;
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
    int px = 15, py = 40, pw = 610, ph = 400;
    bulb(px + pw / 2, py + 150, 0, C_BADGE);
    if (curcand < 0) { text(F_MENU, "Looking for the light...", px + pw / 2, py + 230, C_TEXT, 1); }
    else {
        char l[96];
        snprintf(l, sizeof l, "Look at the light on your console");
        text(F_MENU, l, px + pw / 2, py + 232, C_TEXT, 1);
        text(F_MENU, ledcombo == 3 ? "Is the light on now?" : "Is the light red now?", px + pw / 2, py + 268, C_TEXT, 1);
        snprintf(l, sizeof l, "Test %d of %d: %s", curcand + 1, ncand, cands[curcand].name);
        text(F_SMALL, l, px + pw / 2, py + 306, C_SUB, 1);
    }
    int fx = px + 120, fy = foot_cy();
    hint(&fx, fy, "A", "Yes"); hint(&fx, fy, "B", "No, try next");
}

static const Col COL_RED = {232, 66, 54}, COL_GREEN = {46, 190, 120}, COL_BLUE = {60, 120, 230};

static void draw_ledask(int sel) {
    panel("LED");
    int px = 15, py = 40, pw = 610;
    text(F_SMALL, "Which colors does your light show?", px + pw / 2, py + 96, C_SUB, 1);
    const char *lab[3] = {"Red and green", "Red and blue", "Only red"};
    Col a[3] = {COL_GREEN, COL_BLUE, COL_RED};
    for (int i = 0; i < 3; i++) {
        int y = py + 112 + i * NROW_H;
        Col tc = C_SOFT;
        if (sel == i) { nrow_bg(px, pw, y, C_PILL); tc = C_PILLTEXT; }
        text(F_MENU, lab[i], px + 35, y + NROW_H / 2, tc, 0);
        rrect(px + pw - 35 - 22 - (i < 2 ? 28 : 0), y + NROW_H / 2 - 11, 22, 22, 11, COL_RED, 255);   /* i colori, come li vedi sulla console */
        if (i < 2) rrect(px + pw - 35 - 22, y + NROW_H / 2 - 11, 22, 22, 11, a[i], 255);
    }
    text(F_SMALL, "The light is red when charging", px + pw / 2, py + 112 + 3 * NROW_H + 22, C_SUB, 1);
    text(F_SMALL, "Saved for ZyperOS too (LED Lights > Color)", px + pw / 2, py + 112 + 3 * NROW_H + 46, C_SUB, 1);
    int fx = px + 120, fy = foot_cy();
    hint(&fx, fy, "A", "Choose"); hint(&fx, fy, "B", "Back");
}

static void draw_ledcolor(int sel) {
    panel("LED");
    int px = 15, py = 40, pw = 610, ph = 400;
    Col other = ledcombo == 2 ? COL_BLUE : COL_GREEN;
    int single = ledcombo == 3, both = 0;   /* "Both" tolto: non funziona su tutte le board */
    Col mix = {(COL_RED.r + other.r) / 2, (COL_RED.g + other.g) / 2, (COL_RED.b + other.b) / 2};
    Col cur = ledval == 2 ? mix : ledval ? COL_RED : single ? C_BADGE : other;
    bulb(px + pw / 2, py + 130, 1, cur);
    const char *lab[3] = {"Red", single ? "Off" : ledcombo == 2 ? "Blue" : "Green", "Both"};
    int n = both ? 3 : 2;
    for (int i = 0; i < n; i++) {
        int y = py + 190 + i * NROW_H;
        Col tc = C_SOFT;
        if (sel == i) { nrow_bg(px, pw, y, C_PILL); tc = C_PILLTEXT; }
        text(F_MENU, lab[i], px + 35, y + NROW_H / 2, tc, 0);
        if (i == 0 || (!single && i == 1)) rrect(px + pw - 35 - 22, y + NROW_H / 2 - 11, 22, 22, 11, i == 0 ? COL_RED : other, 255);
        if (i == 2) { rrect(px + pw - 35 - 50, y + NROW_H / 2 - 11, 22, 22, 11, COL_RED, 255); rrect(px + pw - 35 - 22, y + NROW_H / 2 - 11, 22, 22, 11, other, 255); }
    }
    char l[96]; if (ledmsg[0]) snprintf(l, sizeof l, "%s", ledmsg); else if (on_darkos || zy_one()) snprintf(l, sizeof l, "Chosen: %s", ledin ? "Red" : ledcombo == 2 ? "Blue" : "Green");
    else snprintf(l, sizeof l, "Using: %s", curcand >= 0 ? cands[curcand].name : "-");
    text(F_SMALL, l, px + pw / 2, py + 300, C_SUB, 1);
    int fx = px + 60, fy = foot_cy();
    hint(&fx, fy, "A", "Choose"); if (!on_darkos) hint(&fx, fy, "Start", "Light colors"); hint(&fx, fy, "B", "Back");
}

static void draw_dtb(void) {
    panel(dtbmode ? "Change board" : "Change panel");
    int px = 15, py = 40, pw = 610, ph = 400, rows = 5, rh = NROW_H;
    if (!ndtb) {
        int other = !bootdir[0] && (strstr(dev_name, "Brick") || strstr(dev_name, "Smart Pro") || strstr(dev_name, "Pixel"));   /* queste console non hanno r36s-boot.txt: non e' una partizione che manca */
        text(F_MENU, other ? "Nothing to do here" : bootdir[0] ? "No overlays found" : "The boot partition is not mounted", px + pw / 2, py + 200, C_SUB, 1);
        if (other) text(F_SMALL, "Everything works fine on this console.", px + pw / 2, py + 240, C_SUB, 1);
    }
    if (dtbsel < dtbtop) dtbtop = dtbsel;
    if (dtbsel >= dtbtop + rows) dtbtop = dtbsel - rows + 1;
    for (int i = 0; i < rows && dtbtop + i < ndtb; i++) {
        int k = dtbtop + i, y = py + 82 + i * rh;
        DtbEntry *x = &dtbs[k];
        Col tc = x->same ? C_SOFT : C_BADGE, vc = x->same ? C_SUB : C_BADGE;   /* ingrigito: schermo diverso */
        if (!x->same) { tc = dark ? (Col){90, 94, 92} : (Col){168, 168, 158}; vc = tc; }
        if (k == dtbsel) { nrow_bg(px, pw, y, x->same ? C_PILL : C_BADGE); if (x->same) tc = vc = C_PILLTEXT; }
        text(F_MENU, x->label, px + 35, y + rh / 2, tc, 0);
        char v[48]; if (dtbmode) snprintf(v, sizeof v, "%s%s", k == dtbcur ? "In use  " : "", x->note); else snprintf(v, sizeof v, "%s%dx%d", k == dtbcur ? "In use  " : "", x->w, x->h);
        text(F_MENU, v, px + pw - 35, y + rh / 2, vc, 2);
    }
    SDL_SetRenderDrawColor(R, C_SUB.r, C_SUB.g, C_SUB.b, 255);   /* frecce: c'e' altro sopra o sotto */
    if (dtbtop > 0) for (int i = 0; i < 6; i++) SDL_RenderDrawLine(R, px + pw / 2 - i, py + 76 + i, px + pw / 2 + i, py + 76 + i);
    if (dtbtop + rows < ndtb) for (int i = 0; i < 6; i++) SDL_RenderDrawLine(R, px + pw / 2 - i, py + 82 + rows * rh + 6 - i, px + pw / 2 + i, py + 82 + rows * rh + 6 - i);
    char l[100];
    if (ndtb && !dtbs[dtbsel].same) snprintf(l, sizeof l, "Grey: may stop the console from starting");
    else if (dtbmode) snprintf(l, sizeof l, "This console says: %s", boardseen[0] ? boardseen : "-");
    else snprintf(l, sizeof l, "Change a screen only to match your console");
    int nothing = !ndtb && !bootdir[0] && (strstr(dev_name, "Brick") || strstr(dev_name, "Smart Pro") || strstr(dev_name, "Pixel"));   /* niente da scegliere su questa console */
    if (!nothing) text(F_SMALL, l, px + pw / 2, py + ph - 70, C_SUB, 1);
    int fx = px + (nothing ? 235 : 120), fy = foot_cy();
    if (!nothing) hint(&fx, fy, "A", "Select");
    hint(&fx, fy, "B", "Back");
}

#include "bench.h"
#include "sensors.h"
/* dArkOS: fra RAM e il servizio c'e' la riga del livello, se il kernel ne offre piu' di uno */
static int fq_cpu(void) { return on_darkos && svs.known && svs.tlvn > 1; }
static int fq_gpu(void) { return on_darkos && svs.known && svs.glvl > 0; }
static int fq_ram(void) { return on_darkos && svs.known && svs.rlvl > 0; }
static int fq_rows(void) { return 4; }   /* le velocita' da scegliere stanno in Overclock */
/* Le velocita' fra cui il sistema passa da solo: quelle elencate, dalla minima permessa alla base */
static int fq_steps(char *d, int n, int i, int lo, int base) {
    static const char *L[3] = {BENCH_CPUFREQ "scaling_available_frequencies", "/sys/class/devfreq/ff400000.gpu/available_frequencies", "/sys/class/devfreq/dmc/available_frequencies"};
    char p[300]; snprintf(p, sizeof p, "%s%s", sysroot(), L[i]);
    FILE *f = fopen(p, "r"); int k = 0, len = 0, nv = 0, all[32]; long v; d[0] = 0; if (!f) return 0;
    while (nv < 32 && fscanf(f, "%ld", &v) == 1) { int m = (int)(v / (i ? 1000000 : 1000)); if (i == 1 && !on_darkos && m == 560) m = 480;
        if (m >= lo && m <= base) { int j = nv++; while (j > 0 && all[j - 1] > m) { all[j] = all[j - 1]; j--; } all[j] = m; } }   /* in ordine: certi driver elencano dalla piu' alta */
    for (; k < nv && len < n - 8; k++) len += snprintf(d + len, n - len, "%s%d", k ? ", " : "", all[k]);
    fclose(f); return k;
}
/* Turbo boost: un livello in su o in giu' (kd 1 CPU, 2 GPU, 3 RAM). Qui si sceglie soltanto: vale dopo Apply */
static void fq_step(int kd, int right) {
    if (kd == 1) {
        int cur = fq_lvl ? fq_lvl : svs.tlvl, i = 0; while (i < svs.tlvn - 1 && svs.tlv[i] != cur) i++;
        int j = right ? (i < svs.tlvn - 1 ? i + 1 : i) : (i > 0 ? i - 1 : 0);
        fq_lvl = svs.tlv[j];
    } else if (kd == 2) fq_glvl = right ? 600 : 520;
    else fq_rlvl = right ? 928 : 786;
    sv_msg[0] = 0;
}
/* i livelli scelti che sono diversi da quelli di adesso: bit 1 CPU, 2 GPU, 4 RAM */
static int fq_diff(void) { return (fq_lvl && fq_lvl != svs.tlvl) | (fq_glvl && fq_glvl != svs.glvl) << 1 | (fq_rlvl && fq_rlvl != svs.rlvl) << 2; }
static void fq_hint(int i) {   /* A su una velocita': quanto va di base (minima-massima), fin dove arriva col turbo, o se e' fissa */
    static const char *MIN[3] = {BENCH_CPUFREQ "scaling_min_freq", "/sys/class/devfreq/ff400000.gpu/min_freq", "/sys/class/devfreq/dmc/min_freq"};
    int turbo = 0, base = 0;
    long v = bench_rd(MIN[i]); int lo = v > 0 ? (int)(v / (i ? 1000000 : 1000)) : 0;
    if (i == 0) {
        base = on_darkos ? svs.base[0] : bench_listmax("scaling_available_frequencies");
        turbo = on_darkos ? (fq_cpu() ? svs.tlvl : 0) : bench_listmax("scaling_boost_frequencies");
    } else if (i == 1 && fq_gpu()) { base = svs.base[1]; turbo = svs.glvl; }
    else if (i == 2 && fq_ram()) { base = svs.base[2]; turbo = svs.rlvl; }
    else { v = bench_rd(i == 1 ? "/sys/class/devfreq/ff400000.gpu/max_freq" : "/sys/class/devfreq/dmc/max_freq"); base = v > 0 ? (int)(v / 1000000) : 0; }
    if (i == 1 && !on_darkos) { if (lo == 560) lo = 480; if (base == 560) base = 480; }   /* chiede 560, gira a 480 */
    char b[64]; int steps = fq_steps(b, sizeof b, i, lo, base); if (steps < 1) snprintf(b, sizeof b, "%d", base);
    if (base && turbo > base) snprintf(fq_msg, sizeof fq_msg, "Base: %s MHz.\nWith Turbo boost on, up to %d MHz.", b, turbo);
    else if (steps > 1) snprintf(fq_msg, sizeof fq_msg, "Automatic: %s MHz.", b);
    else if (i == 2 && !on_darkos) snprintf(fq_msg, sizeof fq_msg, "Fixed speed. Raise it in Overclock.");
    else snprintf(fq_msg, sizeof fq_msg, "Fixed speed on this console.");
}
static void draw_freq(void) {   /* Hardware > Frequencies: per ora si cambia solo il turbo della CPU (servizio turbo.sh), il resto si legge */
    static int top = 0; int bottom = 0;
    static const char *T[6] = {"Not installed", "Running", "Cooling", "Starting", "Stopped", "Not available"};
    static char vc[24], vg[24], vr[24], msg[160];
    const BenchNow *now = bench_now();
    bench_mhz(vc, sizeof vc, now->cpu); bench_mhz(vg, sizeof vg, !on_darkos && now->gpu == 560 ? 480 : now->gpu); bench_mhz(vr, sizeof vr, now->ram);
    int n = fq_rows(), tr = n - 1; if (fqsel >= n) fqsel = n - 1;
    const char *lab[8] = {"CPU speed", "GPU speed", "RAM speed"}, *val[8] = {vc, vg, vr};
    int dim[8] = {0}, dots[8] = {0}, k = 3;
    lab[k] = "Turbo boost"; val[k] = svs.known ? T[svs.turbo] : "Checking...";   /* il servizio sta sempre in fondo, come in Wi-Fi */
    if (svs.known) dots[tr] = svs.turbo >= 1 && svs.turbo <= 3 ? 1 : svs.turbo == 4 ? 2 : 0;
    snprintf(msg, sizeof msg, "%s", sv_busy() ? "Working..." : sv_msg[0] ? sv_msg : fq_msg);
    char *m2 = strchr(msg, '\n'); if (m2) { *m2++ = 0; for (char *q = m2; *q; q++) if (*q == '\n') *q = ' '; }
    list_ha = "Select"; list_hb = "Back"; list_f1 = msg[0] ? msg : NULL; list_f2 = m2;
    if (fqsel == tr && aprog > 0) { list_bar = aprog; list_bar_text = svs.turbo ? "Hold to turn off" : "Hold to turn on"; }
    else { list_bar = 0; list_bar_text = NULL; }
    list_dots = dots;
    list_panel("Frequencies", n, lab, val, dim, fqsel, &top, &bottom);
    list_dots = NULL; list_bar = 0; list_bar_text = NULL; list_f1 = list_f2 = NULL;
}
#include "overclock.h"
static void draw(int sel) {
    list_moving = 0; nhq = 0;
    if (page != P_SCREEN) {   /* le bande fuori dalla tela (schermi 16:9, 1:1) non vanno lasciate al caso: sfondo pieno su tutto lo schermo */
        SDL_RenderSetLogicalSize(R, 0, 0); SDL_SetRenderDrawColor(R, C_BG.r, C_BG.g, C_BG.b, 255); SDL_RenderClear(R); SDL_RenderSetLogicalSize(R, 640, 480);
    }
    if (page == P_OC) draw_overclock(); else if (page == P_FREQ) draw_freq(); else if (page == P_MENU) draw_menu(sel); else if (page == P_BUTTONS) draw_buttons(); else if (page == P_LEDFIND) draw_ledfind(); else if (page == P_LEDCOLOR) draw_ledcolor(sel); else if (page == P_DTB) draw_dtb(); else if (page == P_LEDASK) draw_ledask(sel); else if (page == P_CONFIRM) draw_confirm(); else if (page == P_ABOUT) draw_about(); else if (page == P_AUDIO) draw_audio(0); else if (page == P_BT) draw_bt(btsel); else if (page == P_KCONF) draw_kconf(); else if (page == P_KDL) draw_kdl(); else if (page == P_STARTUP) draw_startup(); else if (page == P_SERVICES) draw_services(); else if (page == P_WIFI) draw_wifi(); else if (page == P_BENCH) draw_bench();
    else if (page == P_SENSORS) draw_sensors();
    else if (page == P_BATTERY) draw_battery(); else draw_screen();
    hint_flush();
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
    for (int i = 0; i < 32; i++) jmap[i] = i;
    if (pad_gc) {   /* la mappatura che ZyperOS da' a questa console: se i numeri dei tasti non sono quelli dell'R36S, la schermata li ritrova */
        static const int lg[][2] = {{SDL_CONTROLLER_BUTTON_B, 0}, {SDL_CONTROLLER_BUTTON_A, 1}, {SDL_CONTROLLER_BUTTON_X, 2}, {SDL_CONTROLLER_BUTTON_Y, 3},
            {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 4}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 5}, {SDL_CONTROLLER_BUTTON_BACK, 8}, {SDL_CONTROLLER_BUTTON_START, 9},
            {SDL_CONTROLLER_BUTTON_GUIDE, 10}, {SDL_CONTROLLER_BUTTON_LEFTSTICK, 11}, {SDL_CONTROLLER_BUTTON_RIGHTSTICK, 12},
            {SDL_CONTROLLER_BUTTON_DPAD_UP, 13}, {SDL_CONTROLLER_BUTTON_DPAD_DOWN, 14}, {SDL_CONTROLLER_BUTTON_DPAD_LEFT, 15}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 16}};
        for (int i = 0; i < 32; i++) jmap[i] = 17 + i % 15;   /* quelli che la mappatura non nomina non devono accendere un tasto a caso... */
        jmap[10] = 10;                                        /* ...tranne FN (b10): sull'R36S la mappatura non lo nomina ma e' il suo tasto */
        for (unsigned i = 0; i < sizeof lg / sizeof *lg; i++) {
            SDL_GameControllerButtonBind b = SDL_GameControllerGetBindForButton(pad_gc, (SDL_GameControllerButton)lg[i][0]);
            if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON && b.value.button >= 0 && b.value.button < 32) jmap[b.value.button] = lg[i][1];
        }
        /* dArkOSen: la mappatura del GO-Super non nomina FN; e' l'ultimo tasto del pad (b16), se nessun altro lo usa */
        const char *os = getenv("TOOLBOX_OS");
        if (os && !strcmp(os, "darkos") && SDL_GameControllerGetBindForButton(pad_gc, SDL_CONTROLLER_BUTTON_GUIDE).bindType != SDL_CONTROLLER_BINDTYPE_BUTTON) {
            int last = SDL_JoystickNumButtons(SDL_GameControllerGetJoystick(pad_gc)) - 1;
            if (last >= 0 && last < 32 && jmap[last] >= 17) jmap[last] = 10;
        }
        /* L2 e R2: per SDL sono "grilletti" (assi), ma ZyperOS li lega a un tasto (lefttrigger:b6): si cerca quale */
        static const int ta[][2] = {{SDL_CONTROLLER_AXIS_TRIGGERLEFT, 6}, {SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 7}};
        for (unsigned i = 0; i < 2; i++) {
            SDL_GameControllerButtonBind b = SDL_GameControllerGetBindForAxis(pad_gc, (SDL_GameControllerAxis)ta[i][0]);
            if (b.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON && b.value.button >= 0 && b.value.button < 32) jmap[b.value.button] = ta[i][1];
        }
    }
    { const char *st = getenv("TOOLBOX_STICKS"); if (st && *st) show_sticks = atoi(st) >= 2; }
    { const char *dn = getenv("TOOLBOX_DEVICE"); if (dn) dev_name = dn; fprintf(stderr, "device: %s, sticks %d, video %s\n", *dev_name ? dev_name : "unknown", show_sticks, SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?"); }
    signal(SIGSEGV, on_crash); signal(SIGBUS, on_crash); signal(SIGFPE, on_crash); signal(SIGABRT, on_crash); signal(SIGILL, on_crash);
    led_scan(); led_load(); if (curcand < 0 || !ledcombo) led_autodetect();
    else if (ledcombo != 3 && ledother < 0)   /* scelta salvata: ritrova il secondo LED (blu/verde) per "Both" */
        for (int i = 0; i < ncand; i++) if (cands[i].gpio < 0 && i != curcand && strstr(cands[i].name, ledcombo == 2 ? "blue" : "green")) ledother = i;
    SDL_JoystickEventState(SDL_ENABLE);
    for (int i = 0; i < SDL_NumJoysticks(); i++) { SDL_Joystick *j = SDL_JoystickOpen(i); if (j && SDL_JoystickNumButtons(j) > nbuttons) nbuttons = SDL_JoystickNumButtons(j); }
    const char *shot = getenv("TOOLBOX_SHOT");
    /* sulla console: schermo intero; la tela e' 640x480 e si adatta a schermi di altra forma (R36S Plus, ecc.) */
    int ww = 640, wh = 480; if (shot && getenv("TOOLBOX_PANEL")) sscanf(getenv("TOOLBOX_PANEL"), "%dx%d", &ww, &wh);   /* prova: schermo di un'altra misura */
    SDL_Window *w = SDL_CreateWindow("Toolbox", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, ww, wh,
                                     shot ? SDL_WINDOW_HIDDEN : getenv("TOOLBOX_WINDOW") ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    if (!w) { fprintf(stderr, "finestra: %s\n", SDL_GetError()); return 3; }
    R = shot ? SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE) : SDL_CreateRenderer(w, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!R) R = SDL_CreateRenderer(w, -1, SDL_RENDERER_SOFTWARE);
    if (!R) { fprintf(stderr, "renderer: %s\n", SDL_GetError()); return 3; }
    SDL_GetRendererOutputSize(R, &phys_w, &phys_h); if (phys_w < 1 || phys_h < 1) { phys_w = 640; phys_h = 480; }
    canvas_for(phys_w, phys_h);
    SDL_RenderSetLogicalSize(R, 640, 480);
    SDL_ShowCursor(SDL_DISABLE);
    /* i font sono quelli di ZyperOS (menu.ttf = Lexend Regular, title.ttf = Lexend SemiBold): si usano dal sistema */
    const char *dirs[] = {getenv("TOOLBOX_FONTS"), "/mnt/SDCARD/ZyperOS", "/mnt/sdcard/ZyperOS", "/roms/ports/ZyperOS", "."};
    char p[512];
    for (unsigned i = 0; i < sizeof dirs / sizeof *dirs && !F_ROW; i++) {
        if (!dirs[i]) continue;
        snprintf(p, sizeof p, "%s/title.ttf", dirs[i]); F_TITLE = TTF_OpenFont(p, 30);
        snprintf(p, sizeof p, "%s/menu.ttf", dirs[i]);  F_ROW = TTF_OpenFont(p, 22); F_SMALL = TTF_OpenFont(p, 18); F_TINY = TTF_OpenFont(p, 14); F_LABEL = TTF_OpenFont(p, 34); F_MENU = TTF_OpenFont(p, 31);
    }
    if (!F_ROW) { /* altri sistemi (dArkOS): un font qualunque, ma l'aspetto resta quello di ZyperOS */
        const char *fb = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
        F_TITLE = TTF_OpenFont(fb, 30); F_ROW = TTF_OpenFont(fb, 22); F_SMALL = TTF_OpenFont(fb, 18); F_TINY = TTF_OpenFont(fb, 14); F_LABEL = TTF_OpenFont(fb, 34); F_MENU = TTF_OpenFont(fb, 31);
    }
    if (!F_LABEL) F_LABEL = F_TITLE; if (!F_MENU) F_MENU = F_ROW;
    if (!F_TITLE || !F_ROW || !F_SMALL) { fprintf(stderr, "font non trovato\n"); return 3; }
    int sel = getenv("TOOLBOX_SELECT") ? atoi(getenv("TOOLBOX_SELECT")) : 0;
    { const char *os = getenv("TOOLBOX_OS"); on_darkos = os && !strcmp(os, "darkos"); }
    const char *pg = getenv("TOOLBOX_PAGE");   /* prove: buttons|screen, TOOLBOX_PATTERN=n, TOOLBOX_PRESSED=1,3 */
    if (pg && !strcmp(pg, "buttons")) page = P_BUTTONS;
    if (pg && !strcmp(pg, "screen")) { page = P_SCREEN; scr_t_adv = SDL_GetTicks(); if (getenv("TOOLBOX_SCRDW")) scr_dw = atoi(getenv("TOOLBOX_SCRDW")) % SCR_NDW; if (getenv("TOOLBOX_SCRRAND")) scr_rand = 1; }
    if (getenv("TOOLBOX_SAVELIGHT")) { ledcombo = atoi(getenv("TOOLBOX_SAVELIGHT")); light_save(); page = P_LEDCOLOR; ledval = 1; }   /* prova senza console */
    if (pg && !strcmp(pg, "about")) { page = P_ABOUT; if (getenv("TOOLBOX_REPORT")) { const char *r = getenv("TOOLBOX_REPORT"); rp_kind = 2; if (!strcmp(r, "saved")) snprintf(rp_msg, sizeof rp_msg, "Saved:\nreport/Device report 2026-12-21 14.30.txt"); else if (!strcmp(r, "fail")) snprintf(rp_msg, sizeof rp_msg, "The report failed.\nCannot write the report in /mnt/SDCARD/Roms/Ports/toolbox/report/ (no space left on device)"); else if (!strcmp(r, "making")) { snprintf(rp_msg, sizeof rp_msg, "Making the report..."); rp_state = 1; } else if (!strcmp(r, "hint")) { snprintf(rp_msg, sizeof rp_msg, "Hold to generate"); rp_kind = 1; } else if (!strcmp(r, "bar")) { rp_msg[0] = 0; rp_kind = 0; aprog = getenv("TOOLBOX_APROG") ? atoi(getenv("TOOLBOX_APROG")) : 50; } } }
    if (pg && !strcmp(pg, "startup")) {   /* prove: TOOLBOX_SUB=restore|boot, TOOLBOX_SELECT=riga, TOOLBOX_STMSG=1 (spiegazione), TOOLBOX_APROG; i dati: ZYPEROS_LAUNCH=file USERDATA_PATH=cartella */
        const char *sb = getenv("TOOLBOX_SUB"); stsub = !sb ? 0 : !strcmp(sb, "restore") ? 1 : !strcmp(sb, "boot") ? 2 : 0;
        page = P_STARTUP; stsel = getenv("TOOLBOX_SELECT") ? atoi(getenv("TOOLBOX_SELECT")) : 0; st_refresh();
        if (stsub == 1) { if (stc.restore[0]) st_plan(); else stsub = 0; }
        if (getenv("TOOLBOX_STMSG")) st_say(strows[stsel].w1, strows[stsel].w2);
        if (getenv("TOOLBOX_APROG")) aprog = atoi(getenv("TOOLBOX_APROG"));
    }
    if (pg && !strcmp(pg, "services")) {   /* prove: TOOLBOX_SERVICES=ok|stale|off|nothing (dati simulati); senza, legge davvero (USERDATA_PATH, PATH con un pidof finto...); TOOLBOX_SELECT, TOOLBOX_STMSG=1 */
        page = P_SERVICES; svsel = getenv("TOOLBOX_SELECT") ? atoi(getenv("TOOLBOX_SELECT")) : 0;
        if (getenv("TOOLBOX_SERVICES")) sv_fake(getenv("TOOLBOX_SERVICES"));
        else { sv_start("check", 0); while (sv_state == 1) SDL_Delay(5); if (getenv("SV_DEBUG")) fprintf(stderr, "cmd=%s rc=%d out=[%s]\n", sv_cmd, sv_rc, sv_out); sv_refresh_poll(); }
        if (getenv("TOOLBOX_SERVICES") && !strcmp(getenv("TOOLBOX_SERVICES"), "checking")) svs.known = 0;
        if (getenv("TOOLBOX_RESTARTING")) { sv_which = 2; sv_quiet = SDL_GetTicks() + 600000; }   /* prova: come 5 s dopo un riavvio */
        sv_build();
        if (getenv("TOOLBOX_STMSG")) snprintf(sv_msg, sizeof sv_msg, "%s\n%s", svrows[svsel].w1, svrows[svsel].w2);
    }
    if (pg && !strcmp(pg, "battery")) {   /* prove: TOOLBOX_BATTERY=ok|charging|nolog|off|notemp (simulato); senza, legge davvero (SYS, USERDATA_PATH, PULSO_UD); TOOLBOX_SELECT, TOOLBOX_STMSG=1, TOOLBOX_BATSUB=ask, TOOLBOX_SUB=graph, TOOLBOX_GRAPH=1, TOOLBOX_APROG */
        page = P_BATTERY;
        if (getenv("TOOLBOX_RANGE")) batrange = atoi(getenv("TOOLBOX_RANGE")) % 5;
        if (getenv("TOOLBOX_BATTERY")) bat_fake(getenv("TOOLBOX_BATTERY"));
        else { bw_start(0); while (bw_state == 1) SDL_Delay(5); if (bw_state == 2) { SDL_WaitThread(bw_th, NULL); bw_th = NULL; bw_state = 0; bw_parse(bw_out); }
               bw_start(1); while (bw_state == 1) SDL_Delay(5); if (bw_state == 2) { SDL_WaitThread(bw_th, NULL); bw_th = NULL; bw_state = 0; bg_parse(bw_out); } }
        batsel = getenv("TOOLBOX_SELECT") ? atoi(getenv("TOOLBOX_SELECT")) : 0; bat_build(); if (batsel >= batn) batsel = 0;
        batask = !getenv("TOOLBOX_BATSUB") ? 0 : !strcmp(getenv("TOOLBOX_BATSUB"), "remove") ? 2 : 1; if (getenv("TOOLBOX_SUB") && !strcmp(getenv("TOOLBOX_SUB"), "graph")) { batgraph = 1; batask = 0; } batgrpct = getenv("TOOLBOX_GRAPH") != NULL; if (getenv("TOOLBOX_APROG")) aprog = atoi(getenv("TOOLBOX_APROG"));
        if (getenv("TOOLBOX_STMSG")) snprintf(bat_msg, sizeof bat_msg, "%s\n%s", batrows[batsel].w1, batrows[batsel].w2);
    }
    if (pg && !strcmp(pg, "bt")) { page = P_BT; bt_refresh(); while (bt_chk != 2) SDL_Delay(5); bt_check_poll(); if (getenv("TOOLBOX_INST")) { bt_payload = 1; bt_present = 1;  bt_inst = atoi(getenv("TOOLBOX_INST")); if (bt_inst) bt_svc = 1; } if (getenv("TOOLBOX_KERN")) { bt_kern = atoi(getenv("TOOLBOX_KERN")); } if (getenv("TOOLBOX_SELECT")) btsel = atoi(getenv("TOOLBOX_SELECT")); if (getenv("TOOLBOX_BTSCAN")) { bt_scan_read(); bt_scan_on = bt_nfound > 0; } }
    if (pg && !strcmp(pg, "audio")) page = P_AUDIO;
    if (pg && !strcmp(pg, "sensors")) { page = P_SENSORS; sn_enter(); const char *m = getenv("TOOLBOX_SENSORS"); if (m && !strcmp(m, "graph")) { sn_graph = 1; if (getenv("TOOLBOX_SNVIEW")) sn_view = atoi(getenv("TOOLBOX_SNVIEW")); sn_load(); } }
    if (pg && !strcmp(pg, "wifi")) { page = P_WIFI; if (getenv("TOOLBOX_SERVICES")) sv_fake(getenv("TOOLBOX_SERVICES")); if (getenv("TOOLBOX_WFSEL")) wfsel = atoi(getenv("TOOLBOX_WFSEL")); if (getenv("TOOLBOX_WFMSG")) snprintf(wf_msg, sizeof wf_msg, "%s", getenv("TOOLBOX_WFMSG")); if (getenv("TOOLBOX_WIFISCAN")) { wf_scan_on = 1; wfn = 3;
        snprintf(wfnet[0].bssid, sizeof wfnet[0].bssid, "02:00:00:00:00:01"); snprintf(wfnet[0].ssid, sizeof wfnet[0].ssid, "dd-wrt"); wfnet[0].freq = 2457; wfnet[0].dbm = -52;
        snprintf(wfnet[1].bssid, sizeof wfnet[1].bssid, "02:00:00:00:00:02"); snprintf(wfnet[1].ssid, sizeof wfnet[1].ssid, "dd-wrt"); wfnet[1].freq = 2457; wfnet[1].dbm = -63;
        snprintf(wfnet[2].bssid, sizeof wfnet[2].bssid, "02:00:00:00:00:03"); snprintf(wfnet[2].ssid, sizeof wfnet[2].ssid, "NVR020000000003"); wfnet[2].freq = 2472; wfnet[2].dbm = -78; } }
    if (pg && !strcmp(pg, "overclock")) { page = P_OC; ocsel = getenv("TOOLBOX_SELECT") ? atoi(getenv("TOOLBOX_SELECT")) : 0; oc_load(); if (getenv("TOOLBOX_OCSUB")) { ocsub = 1; ocus = ocsel; } if (getenv("TOOLBOX_ZYWARN")) zy_warn = 1; if (getenv("TOOLBOX_RAMOC")) { svfake = 1; svs.known = 1; svs.ramoc = atoi(getenv("TOOLBOX_RAMOC")); svs.rambak = svs.ramoc == 2; svs.tlvn = 3; svs.tlv[0] = 1416; svs.tlv[1] = 1464; svs.tlv[2] = 1512; svs.tlvl = 1512; svs.glvl = 520; svs.rlvl = svs.ramoc == 2 ? 786 : 0; } oc_want = getenv("TOOLBOX_WANT") != NULL; if (getenv("TOOLBOX_GLVL")) fq_glvl = atoi(getenv("TOOLBOX_GLVL")); oc_restart = getenv("TOOLBOX_OCDONE"); if (getenv("TOOLBOX_APROG")) aprog = atoi(getenv("TOOLBOX_APROG")); }
    if (pg && !strcmp(pg, "freq")) { page = P_FREQ; svfake = 1; svs.known = 1; svs.turbo = getenv("TOOLBOX_TURBO") ? atoi(getenv("TOOLBOX_TURBO")) : 0; if (on_darkos) { svs.tlvl = 1416; svs.tlvn = 3; svs.tlv[0] = 1416; svs.tlv[1] = 1464; svs.tlv[2] = 1512; svs.glvl = 520; svs.rlvl = 786; } if (getenv("TOOLBOX_SELECT")) fqsel = atoi(getenv("TOOLBOX_SELECT")); if (getenv("TOOLBOX_HINT")) { fqsel = atoi(getenv("TOOLBOX_HINT")); fq_hint(fqsel); } }
    if (pg && !strcmp(pg, "bench")) {   /* prove: TOOLBOX_BENCH=run|results */
        const char *m = getenv("TOOLBOX_BENCH"); page = P_BENCH; bench_load();
        if (m && !strcmp(m, "results")) bench_view = 1;
        if (m && !strcmp(m, "set")) { bench_view = 5; bench_sel = 4; }
        if (m && !strcmp(m, "graph") && bn_nhist) { bench_sel = 0; if (bn_nhist > 2) { bench_mark[1] = 1; bench_mark[2] = 1; } if (getenv("TOOLBOX_CLOCK")) graph_clock = atoi(getenv("TOOLBOX_CLOCK")); bench_open_graph(); }
        if (getenv("TOOLBOX_BENCHMARK")) { char *q = strdup(getenv("TOOLBOX_BENCHMARK")); for (char *tok = strtok(q, ","); tok; tok = strtok(NULL, ",")) { int ix = atoi(tok); if (ix >= 0 && ix < bn_nhist) bench_mark[ix] = 1; } }
        if (m && !strcmp(m, "hotnotice")) { bench_view = 3; bn_hot_saved = 1; bn.tmax = BENCH_STOP_T; }
        if (m && !strcmp(m, "extwarn")) { bench_view = 4; bench_sel = 2; if (getenv("TOOLBOX_APROG")) bench_hold_force = atoi(getenv("TOOLBOX_APROG")) / 100.0f; }
        if (m && !strcmp(m, "results") && getenv("TOOLBOX_APROG")) bench_hold_force = atoi(getenv("TOOLBOX_APROG")) / 100.0f;   /* results con "Hold to delete" a meta' */
        if (m && !strcmp(m, "game")) { gm_only = 1; bench_start(4); }
        if (m && !strcmp(m, "run")) { bench_start(0); SDL_Delay(1500); }
        if (m && !strcmp(m, "gamedemo") && gm_load()) { SDL_GetRendererOutputSize(R, &gm_w, &gm_h); gm_init(); gm_now = getenv("TOOLBOX_GMTIME") ? (float)atof(getenv("TOOLBOX_GMTIME")) : 0; gm_pool_start(1); for (int q = 0, m = getenv("TOOLBOX_GMFRAMES") ? atoi(getenv("TOOLBOX_GMFRAMES")) : 20; q < m; q++) { gm_frame(0); if (getenv("TOOLBOX_GMSTEP")) gm_now += 1.0f / 30; } bn.gm = 2; bn.phase = 6; bn.total = 300; bn.left = 212; bn_fps = 247; bn_th = (SDL_Thread *)1; }
    }
    if (pg && !strcmp(pg, "menu") && getenv("TOOLBOX_TAB")) { tab = atoi(getenv("TOOLBOX_TAB")); tsel[tab] = getenv("TOOLBOX_SUBSEL") ? atoi(getenv("TOOLBOX_SUBSEL")) : 0; }
    if (getenv("TOOLBOX_KMODE")) kmode = atoi(getenv("TOOLBOX_KMODE"));
    if (getenv("TOOLBOX_KERN")) bt_kern = atoi(getenv("TOOLBOX_KERN"));
    if (pg && !strcmp(pg, "kconf")) { page = P_KCONF; if (getenv("TOOLBOX_APROG")) aprog = atoi(getenv("TOOLBOX_APROG")); }
    if (pg && !strcmp(pg, "kdl")) { page = P_KDL; snprintf(k_stage, sizeof k_stage, "%s", getenv("TOOLBOX_STAGE") ? getenv("TOOLBOX_STAGE") : "download"); k_total = 8; k_done = atoi(getenv("TOOLBOX_PCT") ? getenv("TOOLBOX_PCT") : "4"); snprintf(k_msg, sizeof k_msg, "%s", getenv("TOOLBOX_MSG") ? getenv("TOOLBOX_MSG") : "Done."); }
    if (pg && !strcmp(pg, "board")) { dtbmode = 1; board_load(); page = P_DTB; }
    if (pg && !strcmp(pg, "dtb")) { dtb_load(); page = P_DTB; if (getenv("TOOLBOX_DTBSEL")) dtbsel = atoi(getenv("TOOLBOX_DTBSEL")); }
    if (getenv("TOOLBOX_CONFIRM")) { cfrow = atoi(getenv("TOOLBOX_CONFIRM")); page = P_CONFIRM; confirm_mode = atoi(getenv("TOOLBOX_CMODE")); if (getenv("TOOLBOX_APPLY")) { apply_choice(); confirm_mode = 3; } }
    if (pg && !strcmp(pg, "ledask")) { page = P_LEDASK; sel = 0; }
    if (pg && !strcmp(pg, "ledfind")) { page = P_LEDFIND; if (curcand < 0 && ncand) curcand = 1; }
    if (pg && !strcmp(pg, "ledcolor")) { page = P_LEDCOLOR; if (curcand < 0 && ncand) curcand = 0; if (getenv("TOOLBOX_LEDVAL")) ledval = atoi(getenv("TOOLBOX_LEDVAL")); if (getenv("TOOLBOX_LEDCOMBO")) ledcombo = atoi(getenv("TOOLBOX_LEDCOMBO")); }
    if (getenv("TOOLBOX_PATTERN")) pattern = atoi(getenv("TOOLBOX_PATTERN")) % NPATTERNS;
    if (getenv("TOOLBOX_PRESSED")) { char *q = strdup(getenv("TOOLBOX_PRESSED")); for (char *k = strtok(q, ","); k; k = strtok(NULL, ",")) pressed[atoi(k) & 31] = 1; snprintf(last, sizeof last, "Button %s", getenv("TOOLBOX_PRESSED")); hat = 1; }
    draw(sel);
    if (shot && getenv("TOOLBOX_WAIT")) { SDL_Delay(500); draw(sel); }   /* prova: la lista scorre fino alla riga scelta prima della foto */
    if (shot) {
        SDL_Surface *s = SDL_CreateRGBSurface(0, phys_w, phys_h, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000);
        SDL_RenderSetLogicalSize(R, 0, 0);   /* si legge tutto lo schermo, non solo la tela 640x480 */
        SDL_RenderReadPixels(R, NULL, s->format->format, s->pixels, s->pitch);
        SDL_SaveBMP(s, shot);
        return 0;
    }
    Uint32 bdown = 0;   /* B tenuto premuto nella prova dei tasti: 1,2 s per uscire (B e' anche un tasto da provare) */
    typedef struct { int bt, st, ovl, page, sel, pattern, hat, ledval, curcand, dtbsel, bprog, pressed[32], axis[8]; char last[64]; } Snap;
    Uint32 adown = 0;   /* A tenuto per confermare un cambio che non corrisponde alla console */
    int escblock = 0;   /* dopo la chiusura col B tenuto, il B ancora giu non deve chiudere anche il programma */
    Snap prev, now;
    memset(&prev, 0xff, sizeof prev);
    if (getenv("TOOLBOX_FLY")) { if (getenv("TOOLBOX_PANEL")) SDL_SetWindowSize(w, 640, 480); gm_fly(); goto quit; }
    for (SDL_Event e;;) {
        cur_page = page;
        int got = SDL_WaitEventTimeout(&e, bench_demo_on() ? 0 : bench_hold_pf() > 0 ? 8 : list_moving ? 8 : 40);   /* in movimento o con A/X premuto ridisegna spesso: la placca e il pulsante scorrono, non saltano */
        { static char lm[120]; static Uint32 lt;   /* i messaggi spariscono da soli e tornano i tasti A e B */
          if (strcmp(lm, bt_msg)) { snprintf(lm, sizeof lm, "%s", bt_msg); lt = SDL_GetTicks(); }
          else if (bt_msg[0] && page == P_BT && !bt_busy && !btplay && SDL_GetTicks() - lt > 3500) { bt_msg[0] = 0; lm[0] = 0; btver++; } }
        { static char lm2[160]; static Uint32 lt2;
          if (strcmp(lm2, st_msg)) { snprintf(lm2, sizeof lm2, "%s", st_msg); lt2 = SDL_GetTicks(); }
          else if (st_msg[0] && page == P_STARTUP && SDL_GetTicks() - lt2 > 3500) { st_msg[0] = 0; lm2[0] = 0; btver++; } }
        { static char lm3[160]; static Uint32 lt3;   /* i messaggi di Services spariscono da soli */
          if (strcmp(lm3, sv_msg)) { snprintf(lm3, sizeof lm3, "%s", sv_msg); lt3 = SDL_GetTicks(); }
          else if (sv_msg[0] && (page == P_SERVICES || page == P_FREQ || page == P_OC) && SDL_GetTicks() - lt3 > 3500) { sv_msg[0] = 0; lm3[0] = 0; btver++; } }
        { static char lm5[160]; static Uint32 lt5;   /* il messaggio del report sparisce da solo (non mentre lavora) */
          if (strcmp(lm5, rp_msg)) { snprintf(lm5, sizeof lm5, "%s", rp_msg); lt5 = SDL_GetTicks(); }
          else if (rp_msg[0] && rp_state != 1 && !adown && SDL_GetTicks() - lt5 > 3500) { rp_msg[0] = 0; rp_kind = 0; lm5[0] = 0; btver++; } }
        { static char lm4[160]; static Uint32 lt4;   /* i messaggi di Battery spariscono da soli */
          if (strcmp(lm4, bat_msg)) { snprintf(lm4, sizeof lm4, "%s", bat_msg); lt4 = SDL_GetTicks(); }
          else if (bat_msg[0] && page == P_BATTERY && SDL_GetTicks() - lt4 > 3500) { bat_msg[0] = 0; lm4[0] = 0; btver++; } }
        int holdms = page == P_STARTUP || page == P_SERVICES || page == P_BATTERY || page == P_ABOUT || page == P_SENSORS ? 3500 : 3000;   /* Startup: A tenuto 3,5 s per Restore */
        aprog = adown ? (int)((SDL_GetTicks() - adown) * 100 / holdms) : 0;
        if ((page == P_SERVICES || page == P_BATTERY || page == P_ABOUT || page == P_SENSORS || page == P_BT || page == P_FREQ || page == P_OC) && adown) { int el = (int)(SDL_GetTicks() - adown); aprog = el < 450 ? 0 : (el - 450) * 100 / (holdms - 450); }   /* Services: la barra parte dopo 450 ms (una pressione breve mostra solo il suggerimento) e va da 0 a 100 fino ai 3,5 s */
        if (aprog > 100) aprog = 100;
        if (adown && SDL_GetTicks() - adown > (Uint32)holdms) { adown = 0; aprog = 0; if (page == P_BT) { if (btsel == 11) { bt_play_stop(); bt_run("forget", "Headset forgotten.", "Could not forget it."); btver++; } } else if (page == P_SENSORS) { sn_action(); btver++; } else if (page == P_KCONF) { drv_start(kmode); } else if (page == P_KDL) { sync(); if (system("reboot")) {} } else if (page == P_BATTERY) { snprintf(bw_act, sizeof bw_act, "%s", batask == 2 ? "remove" : "install"); batask = 0; bat_msg[0] = 0; if (!batfake) bw_start(2); else snprintf(bat_msg, sizeof bat_msg, "Preview only.\nNothing was changed."); btver++; }
        else if (page == P_ABOUT) { rp_start(); btver++; }
        else if (page == P_WIFI && (wfsel == 6 || wfsel == 7)) { sv_gen++; sv_which = wfsel == 6 ? 6 : 7; sv_msg[0] = 0; if (sv_state == 1) sv_pend = sv_which; else sv_start(wfsel == 6 ? "roam-toggle" : "watch-toggle", 1); btver++; }
        else if (page == P_OC && oc_restart) { sync(); if (system("reboot")) {} }
        else if (page == P_OC && oc_hold() && on_darkos && zy_warn && !oc_want) { zy_warn = 0; fq_todo = fq_diff(); btver++; }   /* avviso GPU letto: si applicano i livelli */
        else if (page == P_OC && oc_hold()) { const char *a = oc_action(); oc_done_title = oc_hold() == 2 ? "Original restored" : !on_darkos ? "Frequencies changed" : svs.ramoc == 2 ? "Frequency removed" : "Frequency unlocked"; sv_gen++; sv_which = oc_hold() == 2 ? 14 : 12; sv_msg[0] = 0; zy_warn = 0; oc_writing = 1; if (on_darkos && sv_which == 12 && fq_diff()) { fq_todo = fq_diff(); oc_then = 1; }   /* prima i livelli, poi il file di avvio */
            else if (sv_state == 1) sv_pend = sv_which; else sv_start(a, 1); btver++; }
        else if (page == P_FREQ && fqsel == fq_rows() - 1) { sv_gen++; sv_which = 9; sv_msg[0] = 0; fq_msg[0] = 0; if (sv_state == 1) sv_pend = sv_which; else sv_start("turbo-toggle", 1); btver++; }
        else if (page == P_SERVICES) { sv_build(); if (svrows[svsel].our && svrows[svsel].act) sv_restart(svrows[svsel].our); }
        else if (page == P_STARTUP) {   /* Restore: copia di sicurezza, sostituzione e sh -n li fa startup.sh */
            char out[300], arg[400], *nl; snprintf(arg, sizeof arg, "restore '%s'", stp.file); int rc = st_run(arg, out, sizeof out);
            if ((nl = strchr(out, '\n'))) *nl = 0; stsub = 0; st_refresh();
            if (rc == 0) st_say("Restored.", "The file it replaced is saved as a copy."); else st_say("Restore stopped. Nothing changed.", out); } else { apply_choice(); confirm_mode = 3; } got = 0; }
        bprog = bdown ? (int)((SDL_GetTicks() - bdown) * 100 / 1200) : 0;
        if (bprog > 100) bprog = 100;
        if (bdown && SDL_GetTicks() - bdown > 1200) { page = P_MENU; bdown = 0; bprog = 0; escblock = 1; memset(pressed, 0, sizeof pressed); got = 0; }
        if (page == P_KDL) { drv_poll(); if (k_ver != 0) { btver += k_ver; k_ver = 0; } }
        sv_refresh_poll(); bw_poll(); rp_poll(); scr_tick(); if (bench_poll()) btver++; { static int demo = 0; if (bench_demo_on() != demo) { demo = !demo; bench_vsync(!demo); btver++; } if (demo) draw(tsel[1]); } if (sn_poll()) btver++; { static int hon = 0; int v = wf_hint_on(); if (v != hon) { hon = v; btver++; } }
        if (page == P_BT) { bt_run_poll(); if (bt_need_anim) btver++; }
        if (list_moving) btver++;   /* la placca scivola: ridisegna finche' si muove */
        if (!got) {
            memset(&now, 0, sizeof now);
            now.page = page; now.sel = sel; now.pattern = pattern + 1000 * tsel[tab] + 100000 * tab; now.hat = hat; now.ledval = ledval; now.curcand = curcand; now.dtbsel = dtbsel; now.bprog = bprog / 4 + aprog * 100 / 4 + confirm_mode * 1000 + amode * 100000 + audiosel * 10000000 + iconstyle * 100000000; now.ovl = screen_hint_on();
            now.bt = btsel + 10 * btver; memcpy(now.pressed, pressed, sizeof pressed); memcpy(now.axis, axis_val, sizeof axis_dir); snprintf(now.last, sizeof now.last, "%s", last); now.st = stsel + 16 * stsel2 + 256 * stsub + 4096 * svsel + 65536 * batsel + 1048576 * batask + 2097152 * batgraph + 4194304 * batgrpct;
            if (memcmp(&now, &prev, sizeof now)) { prev = now; draw(sel); }
            continue;
        }
        do {
        if (e.type == SDL_KEYDOWN && (e.key.keysym.sym == SDLK_UP || e.key.keysym.sym == SDLK_DOWN)) {   /* tasto tenuto: la glide si accorcia (120 ms a 90 ms di ripetizione, 66 a 50, 40 a 30) */
            static Uint32 lastnav = 0; Uint32 nw = SDL_GetTicks(), ev = nw - lastnav; lastnav = nw;
            glide_ms = ev >= 90 ? 120 : ev < 30 ? 40 : (int)(120 * ev / 90);
        }
        if (e.type == SDL_KEYUP && page == P_BENCH && (e.key.keysym.sym == SDLK_RETURN || e.key.keysym.sym == SDLK_x || e.key.keysym.sym == SDLK_y)) bench_hold_release();
        if (e.type == SDL_KEYUP && (e.key.keysym.sym == SDLK_RETURN || (page == P_ABOUT && e.key.keysym.sym == SDLK_x))) { adown = 0; aprog = 0; if (page == P_ABOUT) btver++; }
        if (e.type == SDL_KEYUP && e.key.keysym.sym == SDLK_ESCAPE) escblock = 0;
        if (e.type == SDL_JOYBUTTONUP && e.jbutton.button == 0) escblock = 0;
        if (escblock && e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE) continue;
        if (e.type == SDL_QUIT) goto quit;
        if (page == P_BATTERY && bw_state == 1 && bw_kind == 2 && (e.type == SDL_KEYDOWN || e.type == SDL_JOYBUTTONDOWN)) continue;   /* instalacion o baja en curso */
        if (page == P_SERVICES && sv_busy() && (e.type == SDL_KEYDOWN || e.type == SDL_JOYBUTTONDOWN)) continue;   /* riavvio in corso */
        if (page == P_BT && (bt_busy || bt_chk == 1) && (e.type == SDL_KEYDOWN || e.type == SDL_JOYBUTTONDOWN)) continue;   /* un comando e' in corso */
        if (page == P_BUTTONS) {
            if (e.type == SDL_JOYBUTTONDOWN || e.type == SDL_JOYBUTTONUP) {
                int dn = e.type == SDL_JOYBUTTONDOWN;
                pressed[jmap[e.jbutton.button & 31] & 31] = dn;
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
            if (page == P_MENU && k == SDLK_y && !e.key.repeat && gm_down(SDL_CONTROLLER_BUTTON_LEFTSHOULDER) && gm_down(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) {   /* segreto: volo libero */
                gm_fly(); pad_axis[0] = pad_axis[1] = 0; pad_held = 0; btver++; memset(&prev, 0xff, sizeof prev);
            } else
            if (page == P_LEDFIND) {
                if (k == SDLK_RETURN && curcand >= 0) { led_save(curcand); page = P_LEDCOLOR; sel = 0; ledval = 1; if (zy_one()) ledin = zy_led_red(); apply_led(1); }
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
                    if (curcand >= 0) { page = P_LEDCOLOR; sel = 0; ledval = 1; if (zy_one()) ledin = zy_led_red(); apply_led(1); }
                    else if (ncand) { curcand = 0; led_set(0, 1); page = P_LEDFIND; }
                    else page = P_MENU;
                }
            } else if (page == P_DTB) {
                if (k == SDLK_ESCAPE) page = P_MENU;
                int dir = k == SDLK_DOWN ? 1 : k == SDLK_UP ? -1 : 0;   /* si scorre su tutte le righe; quelle in grigio non si potranno scegliere */
                if (dir && dtbsel + dir >= 0 && dtbsel + dir < ndtb) dtbsel += dir;
                if (k == SDLK_RETURN && !e.key.repeat && ndtb && bootdir[0]) {
                    cfrow = dtbsel; aprog = 0; adown = 0; page = P_CONFIRM;
                    if (dtbsel == dtbcur) { confirm_mode = 3; snprintf(cfmsg, sizeof cfmsg, "Already in use."); }
                    else confirm_mode = dtbs[dtbsel].same ? 1 : 2;
                }
            } else if (page == P_BT && bt_scan_on) {
                if (k == SDLK_ESCAPE) { bt_scan_on = 0; btver++; }
                if (k == SDLK_UP) { bt_fsel = (bt_fsel + bt_nfound - 1) % bt_nfound; btver++; }
                if (k == SDLK_DOWN) { bt_fsel = (bt_fsel + 1) % bt_nfound; btver++; }
                if (k == SDLK_RETURN && !e.key.repeat) { char a[40]; snprintf(a, sizeof a, "pair %s", bt_found[bt_fsel].mac); bt_scan_on = 0; btsel = 5; bt_run(a, "Headset paired and connected.", "Could not pair. Still in pairing mode?"); }
            } else if (page == P_BT) {
                if (k == SDLK_ESCAPE && btplay) {   /* con la musica in corso B ferma solo la musica */
                    bt_play_stop(); snprintf(bt_msg, sizeof bt_msg, "Stopped."); btver++;
                    /* chiudere l'audio Bluetooth puo' richiedere un attimo: i B premuti nel frattempo non devono far uscire */
                    SDL_PumpEvents(); SDL_FlushEvent(SDL_KEYDOWN); SDL_FlushEvent(SDL_JOYBUTTONDOWN); SDL_FlushEvent(SDL_CONTROLLERBUTTONDOWN); escblock = 1;
                } else if (k == SDLK_ESCAPE) { page = P_MENU; sel = 3; }
                if (k == SDLK_UP) { btsel = bt_step(-1); bt_msg[0] = 0; adown = 0; aprog = 0; btver++; }
                if (k == SDLK_DOWN) { btsel = bt_step(1); bt_msg[0] = 0; adown = 0; aprog = 0; btver++; }
                if ((k == SDLK_LEFT || k == SDLK_RIGHT) && btsel == 5 && bt_on && bt_hs) { bt_msg[0] = 0; bt_run(k == SDLK_RIGHT ? "pick next" : "pick prev", "", ""); bt_msg[0] = 0; btver++; }
                if ((k == SDLK_LEFT || k == SDLK_RIGHT) && btsel == 6 && bt_inst) { bt_pick = (bt_pick + (k == SDLK_RIGHT ? 1 : NCODEC - 1)) % NCODEC; btver++; }
                if (k == SDLK_RETURN && !e.key.repeat) {
                    if (!bt_inst && (btsel == 1 || btsel == 2)) { snprintf(bt_msg, sizeof bt_msg, "Not installed. Use Install Bluetooth driver below."); btver++; }
                    if (btsel == 0) { snprintf(bt_msg, sizeof bt_msg, bt_present ? on_darkos ? "Bluetooth adapter found." : (bt_kern == 2 || bt_kern == 0 ? "Realtek RTL8723BU found. Kernel not compatible." : "Realtek RTL8723BU found. Compatible.") : "No Bluetooth chip found on the USB port."); btver++; }
                    else if (btsel == 2) {
                        if (bt_svc == 3) bt_run("repair", "Repaired. Restart to use the Bluetooth menu.", "Could not repair it.");
                        else { snprintf(bt_msg, sizeof bt_msg, bt_svc == 0 ? "Install the Bluetooth driver first." : bt_svc == 1 ? "The service is running." : "Turn Bluetooth on to start it."); btver++; }
                    }
                    if (btsel == 3) {   /* Kernel: solo informativa */
                        if (bt_kern == 2) { snprintf(bt_msg, sizeof bt_msg, "Unsupported: %s.", bt_kwhy[0] ? bt_kwhy : "unknown reason"); btver++; }
                        else if (bt_kern == 3) { snprintf(bt_msg, sizeof bt_msg, bt_kok ? "Compatible, and you confirmed it." : "Compatible but not tested. You confirm when you install."); btver++; }
                        else { snprintf(bt_msg, sizeof bt_msg, bt_kern == 1 ? "This kernel is tested with the Bluetooth driver." : "Could not tell which kernel this is%s%s.", bt_kwhy[0] ? ": " : "", bt_kwhy); btver++; }
                    }
                    if (btsel == 4) {
                        if (!bt_inst) { snprintf(bt_msg, sizeof bt_msg, "Install the Bluetooth driver first."); btver++; }
                        else if (!bt_present) { snprintf(bt_msg, sizeof bt_msg, "No Bluetooth chip found on the USB port."); btver++; }
                        else if (bt_on) { bt_play_stop(); bt_run("stop", "Bluetooth is off.", "Could not turn it off."); }
                        else bt_run("start", "Bluetooth is on.", "Could not turn it on.");
                    }
                    if (btsel == 5) {
                        if (bt_hs == 0) { snprintf(bt_msg, sizeof bt_msg, bt_on ? (on_darkos ? "No paired headset. Use Pair a headset." : "No paired headset. Pair one in ZyperOS.") : "Turn Bluetooth on first."); btver++; }
                        else if (bt_hs == 2) { bt_play_stop(); bt_run("disconnect", "Headset disconnected.", "Could not disconnect."); }
                        else bt_run("connect", "Headset connected.", "Could not connect. Is it on?");
                    }
                    if (btsel == 11) {
                        if (bt_hs) { adown = SDL_GetTicks(); snprintf(bt_msg, sizeof bt_msg, "Hold A to forget %.60s.", bt_hsname); }
                        else snprintf(bt_msg, sizeof bt_msg, "No paired headset.");
                        btver++;
                    }
                    if (btsel == 10) {
                        if (!bt_on) { snprintf(bt_msg, sizeof bt_msg, "Turn Bluetooth on first."); btver++; }
                        else { bt_play_stop(); bt_scanning = 1; bt_run("scan", "", "Search failed."); }
                    }
                    if (btsel == 6) { snprintf(bt_msg, sizeof bt_msg, "Use left / right to choose, then Apply codec."); btver++; }
                    if (btsel == 7) {
                        if (!bt_inst) { snprintf(bt_msg, sizeof bt_msg, "Install the Bluetooth driver first."); btver++; }
                        else if (bt_pick == bt_codec) { snprintf(bt_msg, sizeof bt_msg, "This codec is already in use."); btver++; }
                        else { char a[40]; bt_play_stop(); snprintf(a, sizeof a, "codec %s", CODEC_ID[bt_pick]);
                               bt_run(a, "Codec applied. Headset reconnecting...", "Could not change it."); }
                    }
                    if (btsel == 8) {
                        if (bt_hs != 2) { snprintf(bt_msg, sizeof bt_msg, "Connect a headset first."); btver++; }
                        else if (btplay) { bt_play_stop(); snprintf(bt_msg, sizeof bt_msg, "Stopped."); btver++; } else { bt_msg[0] = 0; bt_play_start(); btver++; }
                    }
                    if (btsel == 9) {
                        bt_play_stop();
                        if (bt_inst) { kmode = 4; aprog = 0; adown = 0; page = P_KCONF; }
                        else if (!bt_payload) { snprintf(bt_msg, sizeof bt_msg, "This Toolbox has no driver files."); btver++; }
                        else if (bt_kern == 2) { snprintf(bt_msg, sizeof bt_msg, "Cannot install: %s.", bt_kwhy[0] ? bt_kwhy : "unsupported kernel"); btver++; }
                        else if (bt_kern == 0) { snprintf(bt_msg, sizeof bt_msg, "Could not tell if this kernel works%s%s.", bt_kwhy[0] ? ": " : "", bt_kwhy); btver++; }
                        else { kmode = 3; aprog = 0; adown = 0; page = P_KCONF; }
                    }
                }
            } else if (page == P_SENSORS) {
                sensors_key(k, e.key.repeat, &adown); btver++;
            } else if (page == P_WIFI) {
                if (wf_scan_on) {
                    if (k == SDLK_ESCAPE) { wf_scan_on = 0; wf_msg[0] = 0; }
                    if (k == SDLK_UP && wfn) { wf_nsel = (wf_nsel + wfn - 1) % wfn; wf_msg[0] = 0; }
                    if (k == SDLK_DOWN && wfn) { wf_nsel = (wf_nsel + 1) % wfn; wf_msg[0] = 0; }
                    if (k == SDLK_RETURN && !e.key.repeat && wfn) snprintf(wf_msg, sizeof wf_msg, "%s - %d MHz - %d dBm", wfnet[wf_nsel].bssid, wfnet[wf_nsel].freq, wfnet[wf_nsel].dbm);
                } else {
                    if (k == SDLK_ESCAPE) { page = P_MENU; tsel[0] = 1; wf_msg[0] = 0; }
                    if (k == SDLK_UP) { wfsel = (wfsel + 7) % 8; wf_msg[0] = 0; }
                    if (k == SDLK_DOWN) { wfsel = (wfsel + 1) % 8; wf_msg[0] = 0; }
                    if ((k == SDLK_LEFT || k == SDLK_RIGHT) && wfsel == 6 && svs.roam && !svfake) { svs.roamthr += k == SDLK_RIGHT ? 2 : -2; if (svs.roamthr < -90) svs.roamthr = -90; if (svs.roamthr > -65) svs.roamthr = -65; thr_pend = svs.roamthr; wf_msg[0] = 0; }
                    if (k == SDLK_RETURN && !e.key.repeat) {
                        if (wfsel == 5) { if (sv_state == 0 && !svfake) { sv_start("wifiscan", 2); snprintf(wf_msg, sizeof wf_msg, "Scanning..."); } }
                        else if (wfsel == 6) {
                            snprintf(wf_msg, sizeof wf_msg, "%s", svs.roam == 2 ? "Switches to a stronger known network.\nHold A to turn it off." : svs.roam == 1 ? "Installed but not running.\nHold A to turn it off." : "Switches to a stronger known network.\nHold A to install it.");
                            if (!svfake) adown = SDL_GetTicks();
                        }
                        else if (wfsel == 7) {
                            snprintf(wf_msg, sizeof wf_msg, "%s", svs.watch == 2 ? "Reconnects if the router stops answering.\nHold A to turn it off." : svs.watch == 1 ? "Installed but not running.\nHold A to turn it off." : "Reconnects if the router stops answering.\nHold A to install it.");
                            if (!svfake) adown = SDL_GetTicks();
                        }
                        else wifi_key_msg();
                    }
                }
                btver++;
            } else if (page == P_OC) {
                if (oc_restart) { if (k == SDLK_ESCAPE) { oc_restart = NULL; adown = 0; aprog = 0; sv_msg[0] = 0; } if (k == SDLK_RETURN && !e.key.repeat) adown = SDL_GetTicks(); k = 0; }
                if (oc_writing) k = 0;
                if (zy_warn) { if (k == SDLK_ESCAPE) { zy_warn = 0; adown = 0; aprog = 0; } if (k == SDLK_RETURN && !e.key.repeat) adown = SDL_GetTicks(); k = 0; }
                if ((k == SDLK_LEFT || k == SDLK_RIGHT) && ocsub && !on_darkos && zyoc.ok && !sv_busy()) {
                    if (ou_at() == OU_CPU) zy_cpu = k == SDLK_RIGHT;
                    if (ou_at() == OU_RAM) { zy_ram += k == SDLK_RIGHT ? 1 : -1; if (zy_ram < 0) zy_ram = 0; if (zy_ram > 2) zy_ram = 2; }
                    sv_msg[0] = 0;
                }
                if (k == SDLK_RETURN && !e.key.repeat && ocsub && !on_darkos && zyoc.ok && ou_at() == OU_APPLY) { if (zy_changes() && !sv_busy() && oc_batt_ok()) zy_warn = 1; k = 0; }
                if (k == SDLK_ESCAPE) { oc_want = 0; fq_lvl = fq_glvl = fq_rlvl = 0; zy_load(); page = P_MENU; tab = 2; tsel[2] = 3; adown = 0; aprog = 0; sv_msg[0] = 0; }
                if (k == SDLK_UP || k == SDLK_DOWN) { int id[6], n = ou_rows(id), *p = &ocus; *p = (*p + (k == SDLK_UP ? n - 1 : 1)) % n; adown = 0; aprog = 0; sv_msg[0] = 0; }
                if ((k == SDLK_LEFT || k == SDLK_RIGHT) && ocsub && on_darkos && !fq_todo && !sv_busy()) {
                    int r = ou_at();
                    if (r == OU_CPU) fq_step(1, k == SDLK_RIGHT);
                    else if (r == OU_GPU) fq_step(2, k == SDLK_RIGHT);
                    else if (r == OU_RAM && fq_ram()) fq_step(3, k == SDLK_RIGHT);
                    else if (r == OU_RAM && svs.ramoc == 1) { oc_want = k == SDLK_RIGHT; sv_msg[0] = 0; }
                }   /* agli estremi ci si ferma */
                if (k == SDLK_RETURN && !e.key.repeat && on_darkos && !zy_warn && ou_at() == OU_APPLY && !sv_busy()) {
                    if (oc_want) { if (oc_batt_ok()) zy_warn = 1; }   /* richiede il riavvio: prima l'avviso */
                    else if (oc_gpu600()) zy_warn = 1;
                    else if (!svfake) fq_todo = fq_diff();
                }
                else if (k == SDLK_RETURN && !e.key.repeat && oc_hold() && !svfake && oc_batt_ok()) adown = SDL_GetTicks();
                btver++;
            } else if (page == P_FREQ) {
                if (k == SDLK_ESCAPE) { page = P_MENU; tab = 2; tsel[2] = 2; fq_msg[0] = 0; adown = 0; aprog = 0; }
                if (k == SDLK_UP) { fqsel = (fqsel + fq_rows() - 1) % fq_rows(); fq_msg[0] = 0; adown = 0; aprog = 0; }
                if (k == SDLK_DOWN) { fqsel = (fqsel + 1) % fq_rows(); fq_msg[0] = 0; adown = 0; aprog = 0; }
                if (k == SDLK_RETURN && !e.key.repeat) {
                    if (fqsel < 3) fq_hint(fqsel);
                    else if (!svs.known) snprintf(fq_msg, sizeof fq_msg, "Checking...");
                    else if (svs.turbo == 5) snprintf(fq_msg, sizeof fq_msg, "This kernel has no turbo speed.");
                    else {
                        snprintf(fq_msg, sizeof fq_msg, "%s", svs.turbo ? "Turbo is on. Hold A to turn it off." : "More heat, it may freeze. Hold A to install it.");
                        if (!svfake) adown = SDL_GetTicks();
                    }
                }
                btver++;
            } else if (page == P_BENCH) {
                bench_key(k, e.key.repeat); btver++;
            } else if (page == P_AUDIO) {
                if (k == SDLK_ESCAPE) { audio_close(); page = P_MENU; }
                if (k == SDLK_UP) audiosel = (audiosel + 3) % 4;
                if (k == SDLK_DOWN) audiosel = (audiosel + 1) % 4;
                if (k == SDLK_RETURN && !e.key.repeat && adev) { amode = amode == audiosel + 1 ? 0 : audiosel + 1; at = 0; }
            } else if (page == P_BATTERY) {
                if (batask) {
                    if (k == SDLK_ESCAPE) { batask = 0; adown = 0; aprog = 0; btver++; }
                    else if (k == SDLK_RETURN && !e.key.repeat) adown = SDL_GetTicks();
                } else if (batgraph) {
                    if (k == SDLK_ESCAPE) { batgraph = 0; btver++; }
                    else if (k == SDLK_RETURN && !e.key.repeat) { batgrpct = !batgrpct; btver++; }
                    else if (k == SDLK_LEFT || k == SDLK_RIGHT || k == SDLK_PAGEUP || k == SDLK_PAGEDOWN) { batrange = (batrange + (k == SDLK_LEFT || k == SDLK_PAGEUP ? 4 : 1)) % 5; bg_n = 0; bw_lastg = 0; if (batfake) bat_fake_graph(); btver++; }
                } else {
                    bat_build();
                    if (k == SDLK_ESCAPE) { page = P_MENU; tsel[0] = 3; bat_msg[0] = 0; }
                    if (k == SDLK_UP) { batsel = (batsel + batn - 1) % batn; bat_msg[0] = 0; btver++; }
                    if (k == SDLK_DOWN) { batsel = (batsel + 1) % batn; bat_msg[0] = 0; btver++; }
                    if (k == SDLK_RETURN && !e.key.repeat) { if (!strcmp(batrows[batsel].lab, "Graph") && !batrows[batsel].dim) { batgraph = 1; batgrpct = 0; batrange = 0; bg_n = 0; bat_msg[0] = 0; bw_lastg = 0; if (batfake) bat_fake_graph(); } else if (batrows[batsel].act) { batask = batrows[batsel].act; adown = 0; bat_msg[0] = 0; } else snprintf(bat_msg, sizeof bat_msg, "%s\n%s", batrows[batsel].w1, batrows[batsel].w2); btver++; }
                }
            } else if (page == P_SERVICES) {
                sv_build();
                if (k == SDLK_ESCAPE) { page = P_MENU; tsel[0] = 6; sv_msg[0] = 0; adown = 0; aprog = 0; }
                if (k == SDLK_UP) { svsel = sv_step(-1); sv_msg[0] = 0; btver++; }
                if (k == SDLK_DOWN) { svsel = sv_step(1); sv_msg[0] = 0; btver++; }
                if (k == SDLK_RETURN && !e.key.repeat) { snprintf(sv_msg, sizeof sv_msg, "%s\n%s", svrows[svsel].w1, svrows[svsel].w2); if (svrows[svsel].act && !svfake) adown = SDL_GetTicks(); btver++; }
            } else if (page == P_STARTUP) {
                st_build();
                if (stsub == 0) {
                    if (k == SDLK_ESCAPE) { page = P_MENU; tsel[0] = 5; st_msg[0] = 0; }
                    if (k == SDLK_UP) { stsel = (stsel + stn - 1) % stn; st_msg[0] = 0; btver++; }
                    if (k == SDLK_DOWN) { stsel = (stsel + 1) % stn; st_msg[0] = 0; btver++; }
                    if (k == SDLK_RETURN && !e.key.repeat) {
                        StRow *r = &strows[stsel];
                        if (stsel == stn - 3) {
                            if (!stc.fixable) st_say(stc.hook == ST_BROKEN || stc.bt == ST_BROKEN ? "Nothing to repair here." : "Nothing to repair.", stc.hook == ST_BROKEN || stc.bt == ST_BROKEN ? "A line that is not ours stays as it is." : "All the lines are in place.");
                            else { char out[300], *nl; int rc = st_run("repair", out, sizeof out); if ((nl = strchr(out, '\n'))) *nl = 0; st_refresh();
                                   if (rc == 0) st_say("Repaired.", "Only the missing lines were put back."); else st_say("Repair stopped. Nothing changed.", out); }
                        }
                        else if (stsel == stn - 2) { if (r->dim) st_say("There is no valid copy to restore.", "Copies appear when launch.sh changes."); else { st_plan(); if (stp.file[0]) { stsub = 1; st_msg[0] = 0; adown = 0; btver++; } else st_say("This copy is not valid any more.", "Nothing was changed."); } }
                        else if (stsel == stn - 1) { stsub = 2; stsel2 = 0; st_msg[0] = 0; btver++; }
                        else st_say(r->w1, r->w2);
                    }
                } else if (stsub == 1) {
                    if (k == SDLK_ESCAPE) { stsub = 0; adown = 0; aprog = 0; btver++; }
                    else if (k == SDLK_RETURN && !e.key.repeat) adown = SDL_GetTicks();
                } else {
                    if (k == SDLK_ESCAPE) { stsub = 0; btver++; }
                    if (k == SDLK_UP) { stsel2 = (stsel2 + st_n2 - 1) % st_n2; btver++; }
                    if (k == SDLK_DOWN) { stsel2 = (stsel2 + 1) % st_n2; btver++; }
                }
            } else if (page == P_ABOUT) {
                if (k == SDLK_ESCAPE) { page = P_MENU; sel = 4; adown = 0; aprog = 0; }
                if (k == SDLK_RETURN && !e.key.repeat) { iconstyle = (iconstyle + 1) % 3; icon_apply(); }
                if (k == SDLK_x && !e.key.repeat && rp_state == 0 && on_darkos) { snprintf(rp_msg, sizeof rp_msg, ONLY_ZY); rp_kind = 1; btver++; }
                else if (k == SDLK_x && !e.key.repeat && rp_state == 0) { snprintf(rp_msg, sizeof rp_msg, "Hold to generate"); rp_kind = 1; adown = SDL_GetTicks(); btver++; }
            } else if (page == P_KCONF) {
                if (k == SDLK_ESCAPE) { page = P_BT; adown = 0; aprog = 0; btver++; }
                else if (k == SDLK_RETURN && !e.key.repeat) adown = SDL_GetTicks();
            } else if (page == P_KDL) {
                int fin = !strcmp(k_stage, "done") || !strcmp(k_stage, "error") || !strcmp(k_stage, "cancelled");
                if (!fin) { /* i passi sono brevi e non si interrompono */ }
                else
                if (k == SDLK_ESCAPE) {
                    if (fin) { page = P_BT; bt_known = 0; bt_refresh(); }
                }
                else if (k == SDLK_RETURN && !e.key.repeat && !strcmp(k_stage, "done") && !on_darkos) adown = SDL_GetTicks();
            } else if (page == P_CONFIRM) {
                if (k == SDLK_ESCAPE) { page = P_DTB; adown = 0; aprog = 0; }
                else if (k == SDLK_RETURN && !e.key.repeat) {
                    if (confirm_mode == 3) { page = P_DTB; }
                    else if (confirm_mode == 1) { apply_choice(); confirm_mode = 3; }
                    else adown = SDL_GetTicks();
                }
            } else if (page == P_LEDCOLOR) {
                /* dArkOS: le frecce fanno vedere l'anteprima, A sceglie e salva, B torna al colore scelto */
                if (k == SDLK_RETURN && on_darkos && !e.key.repeat) {
                    ledin = sel == 0;
                    char cmd[420]; snprintf(cmd, sizeof cmd, "sh '%s/darkos/led.sh' %s >/dev/null 2>&1 &", appdir, ledin ? "red" : "green");
                    if (system(cmd)) {}
                    memset(&prev, 0xff, sizeof prev);
                }
                if (k == SDLK_RETURN && !e.key.repeat && zy_one()) {
                    ledin = sel == 0; ledmsg[0] = 0;
                    if (zy_led_save(ledin)) snprintf(ledmsg, sizeof ledmsg, "Could not save the color");
                    else if (trig_taken[curcand]) snprintf(bri_orig[curcand], sizeof bri_orig[0], "%s", ledin ? "1" : "0");   /* uscendo resta il colore scelto */
                    memset(&prev, 0xff, sizeof prev);
                }
                if (k == SDLK_ESCAPE && (on_darkos || zy_one()) && ledval != ledin) { ledval = ledin; apply_led(ledin); }
                if (k == SDLK_ESCAPE) { led_restore(); page = P_MENU; sel = 0; }
                int nsel = 2;
                if (k == SDLK_UP) sel = (sel + nsel - 1) % nsel;
                if (k == SDLK_DOWN) sel = (sel + 1) % nsel;
                if (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_RETURN) { ledval = sel == 0 ? 1 : sel == 1 ? 0 : 2; apply_led(ledval); }
                if (k == SDLK_F1 && !on_darkos) { led_set(curcand, 0); if (ledother >= 0) led_set(ledother, 0); page = P_LEDASK; sel = ledcombo ? ledcombo - 1 : 0; }
            } else if (page == P_SCREEN) {
                if (k == SDLK_ESCAPE) page = P_MENU;
                scr_key(k);
            } else {
                if (k == SDLK_ESCAPE) goto quit;
                if (k == SDLK_x && !e.key.repeat) page = P_ABOUT;
                int n = tab_n(tab);
                if (k == SDLK_UP) tsel[tab] = (tsel[tab] + n - 1) % n;
                if (k == SDLK_DOWN) tsel[tab] = (tsel[tab] + 1) % n;
                if (k == SDLK_LEFT || k == SDLK_PAGEUP) { tab = (tab + 2) % 3; tab_dir = -1; tab_t0 = SDL_GetTicks(); }
                if (k == SDLK_RIGHT || k == SDLK_PAGEDOWN) { tab = (tab + 1) % 3; tab_dir = 1; tab_t0 = SDL_GetTicks(); }
                if (k == SDLK_RETURN && !e.key.repeat) {
                    int r = tab_row(tab, tsel[tab]);
                    if (os_locked(tab, r)) {}
                    else if (tab == 0 && r == 0 && on_darkos) { ledmsg[0] = 0; if (led_darkos_enter()) { page = P_LEDCOLOR; sel = ledval ? 0 : 1; } }
                    else if (tab == 0 && r == 0) { ledmsg[0] = 0; light_load(); if (!ledcombo) { page = P_LEDASK; sel = 0; } else if (curcand >= 0) { page = P_LEDCOLOR; sel = 0; ledval = 1; if (zy_one()) { ledin = ledval = zy_led_red(); sel = !ledin; } apply_led(ledval); } else if (ncand) { curcand = 0; led_set(0, 1); page = P_LEDFIND; } }
                    else if (tab == 0 && r == 1) { page = P_WIFI; wfsel = 0; wf_msg[0] = 0; sv_last = 0; }
                    else if (tab == 0 && r == 2) { page = P_BT; btsel = 0; bt_msg[0] = 0; bt_known = 0; bt_refresh(); }
                    else if (tab == 0 && r == 3) { page = P_BATTERY; batsel = 0; batask = 0; batgraph = 0; bat_msg[0] = 0; bw_lastn = 0; }
                    else if (tab == 0 && r == 4) { page = P_SENSORS; sn_enter(); }
                    else if (tab == 0 && r == 5) { page = P_STARTUP; stsub = 0; stsel = 0; st_msg[0] = 0; st_refresh(); }
                    else if (tab == 0 && r == 6) { page = P_SERVICES; sn_status(); sn_last = SDL_GetTicks(); svsel = 0; sv_msg[0] = 0; sv_last = 0; }   /* il risultato di prima, se c'e', resta a schermo e si aggiorna */
                    else if (tab == 0) page = P_ABOUT;
                    else if (tab == 1 && r == 0) { page = P_AUDIO; audiosel = 0; audio_open(); }
                    else if (tab == 1 && r == 1) { page = P_SCREEN; pattern = 0; screen_t0 = scr_t_adv = SDL_GetTicks(); scr_nh = 0; scr_bi = NPATTERNS; }
                    else if (tab == 1 && r == 3) { page = P_BENCH; bench_view = 0; bench_sel = 0; bn.err[0] = 0; bench_load(); }
                    else if (tab == 1) { page = P_BUTTONS; memset(pressed, 0, sizeof pressed); last[0] = 0; hat = 0; }
                    else if (r == 3) { page = P_OC; ocsel = 0; oc_restart = NULL; ocsub = 0; oc_want = 0; sv_msg[0] = 0; sv_last = 0; oc_load(); }
                    else if (r == 2) { page = P_FREQ; fqsel = 0; fq_msg[0] = 0; sv_msg[0] = 0; sv_last = 0; }
                    else if (r == 0) { dtbmode = 0; dtb_load(); page = P_DTB; }
                    else { dtbmode = 1; board_load(); page = P_DTB; }
                }
            }
        }
        } while (SDL_PollEvent(&e));   /* tutti gli eventi in coda, poi un solo disegno, e solo se qualcosa si vede cambiato */
        memset(&now, 0, sizeof now);
        now.page = page; now.sel = sel; now.pattern = pattern + 1000 * tsel[tab] + 100000 * tab; now.hat = hat; now.ledval = ledval; now.curcand = curcand; now.dtbsel = dtbsel; now.bprog = bprog / 4 + aprog * 100 / 4 + confirm_mode * 1000 + amode * 100000 + audiosel * 10000000 + iconstyle * 100000000; now.ovl = screen_hint_on();
        now.bt = btsel + 10 * btver; memcpy(now.pressed, pressed, sizeof pressed); memcpy(now.axis, axis_val, sizeof axis_dir); snprintf(now.last, sizeof now.last, "%s", last); now.st = stsel + 16 * stsel2 + 256 * stsub + 4096 * svsel + 65536 * batsel + 1048576 * batask + 2097152 * batgraph + 4194304 * batgrpct;
        if (memcmp(&now, &prev, sizeof now)) { prev = now; draw(sel); }
    }
quit:
    if (bn_th) { bench_cancel(); SDL_WaitThread(bn_th, NULL); bn_th = NULL; }
    set_end();   /* chiusa a meta' serie: turbo e CPU mode tornano come prima */
    audio_close();
    led_restore();
#ifdef __linux__
    if (bootmounted) umount("/tmp/toolbox-boot");
#endif
    return 0;
}
