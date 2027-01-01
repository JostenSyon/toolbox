/* Toolbox, pagina Benchmark: CPU (1 core e tutti), RAM, e temperatura/frequenza lette mentre gira.
 * Quick (30 s): punteggio. Standard (circa 5 min): riposo, tutti i core, raffreddamento. Extended (14-21 min): riposo finche' la
 * temperatura e' ferma, punteggio, pausa, 10 minuti di carico, rientro. Serve a confrontare la console prima e dopo una modifica.
 * Risultati in <appdir>/bench.csv; un campione al secondo di ogni prova in bench-<quando>.csv (e dell'ultima in bench-trace.csv).
 * Nel carico di Standard ed Extended gira la demo: grafica (tante figure trasparenti sovrapposte, a tutto schermo), calcolo sugli
 * altri core e copie in RAM; il punteggio e' la media dei fotogrammi al secondo (score = FPS * 10).
 * Game (circa 7 min): vedi game.h. Le righe lng 3 sono della vecchia prova Rocks: si leggono, non si rifanno.
 * I punteggi valgono solo tra prove fatte con la stessa BENCH_VER e sulla stessa console (la scena segue la risoluzione dello schermo). */
#define BENCH_VER 3
#define BENCH_STOP_T 95   /* gradi: sopra, la prova si ferma (il kernel rallenta da 70/85, spegne a 115) */
#define BENCH_MAXCORE 16
#define BENCH_BLOCK 20000
#define BENCH_RAM (16 * 1024 * 1024)

typedef struct { long when; int ver, mod, lng, score, cpu1, cpun, ram, t0, tmin, tavg, tmax, fmin, slow, drop, perf, mhz, rec, over, stop, tstop; } BenchRes;   /* tstop: secondi di carico fino allo stop per calore; 0 quick, 1 standard, 2 extended; rec: secondi per tornare a partenza+2 (-1 non rientrata, -2 saltato); over: gradi ancora sopra; stop: soglia di emergenza che ha fermato la prova (0 = finita) */   /* temp: gradi (-1 = niente sensore); fmin MHz; slow: secondi sotto la frequenza massima; drop: calo % fine/inizio (Long) */
static int bench_stop_t = BENCH_STOP_T;   /* soglia di emergenza: 95 di serie, si puo' abbassare prima del test esteso */
static struct { int phase, left, total, temp, tmax, mhz, stop, gm; char err[80]; } bn;   /* phase: 0 ferma, 1 CPU un core, 2 tutti, 3 RAM, 4 finita; gm: parte della prova Game, 1 solo CPU, 2 solo grafica, 3 gioco */
static SDL_atomic_t bn_run, bn_quit, bn_skip, bn_hot;   /* bn_hot: interrotta per surriscaldamento (>= BENCH_STOP_T), non annullata con B */
static int bn_hot_saved;   /* la prova interrotta per surriscaldamento e' stata salvata lo stesso (vedi bench_thread) */
static SDL_atomic_t bn_count[BENCH_MAXCORE], bn_frames;
static SDL_atomic_t bn_busy;   /* parte solo grafica: millisecondi passati a disegnare (quello che si mostra non conta) */
static int bn_fps = 0;   /* fotogrammi al secondo di adesso, per 10 */
static SDL_Thread *bn_th = NULL;
static BenchRes bn_last, bn_hist[64];
static int bn_nhist = 0, bench_sel = 0, bench_view = 0, bench_mod = 0, bench_perf = 0;   /* view: 0 menu, 1 risultati */
static volatile unsigned bn_sink;
#define BENCH_SAMPLES 1800
typedef struct { int n; short sec[BENCH_SAMPLES], temp[BENCH_SAMPLES], mhz[BENCH_SAMPLES]; unsigned char phase[BENCH_SAMPLES]; short fps[BENCH_SAMPLES]; } BenchTrace;
static BenchTrace bn_tr[6];   /* 0: la prova aperta, 1..4: quelle marcate per confronto */
static int bench_cmp_on = 0, bench_ncmp, bench_cmp_idx[4], graph_clock = 0;   /* X nei grafici: 0 solo temperatura, 1 anche il clock CPU, 2 anche gli FPS (se la prova li ha) */
static int bench_mark[64]; static char bench_msg[160];   /* prove marcate coi Y nei risultati (stesso tipo/versione) */
static const Col BENCH_CMP_COL[4] = {{240, 140, 50}, {80, 170, 255}, {190, 120, 255}, {255, 90, 130}};
static const char *BENCH_CMP_NAME[4] = {"orange", "blue", "purple", "pink"};

#define BENCH_CPUFREQ "/sys/devices/system/cpu/cpu0/cpufreq/"
static void bench_gov(char *out, int n) {   /* il governor in uso, "" se non si legge */
    char p[300], g[32] = ""; snprintf(p, sizeof p, "%s" BENCH_CPUFREQ "scaling_governor", sysroot());
    FILE *f = fopen(p, "r"); if (f) { if (fscanf(f, "%31s", g) != 1) g[0] = 0; fclose(f); }
    snprintf(out, n, "%s", g);
}
static void bench_set_gov(const char *g) { char p[300]; snprintf(p, sizeof p, "%s" BENCH_CPUFREQ "scaling_governor", sysroot()); wfile(p, g); }
static long bench_rd(const char *path) {
    char p[300]; snprintf(p, sizeof p, "%s%s", sysroot(), path);
    FILE *f = fopen(p, "r"); if (!f) return -1;
    long v = -1; if (fscanf(f, "%ld", &v) != 1) v = -1; fclose(f); return v;
}
static int bench_zone(void) {   /* la zona del SoC/CPU; se nessuna si chiama cosi', la prima */
    for (int i = 0; i < 8; i++) {
        char p[300], t[40] = ""; snprintf(p, sizeof p, "%s/sys/class/thermal/thermal_zone%d/type", sysroot(), i);
        FILE *f = fopen(p, "r"); if (!f) continue;
        if (fscanf(f, "%39s", t) != 1) t[0] = 0; fclose(f);
        if (strstr(t, "soc") || strstr(t, "cpu")) return i;
    }
    return 0;
}
static int bench_temp(int zone) {
    char p[80]; snprintf(p, sizeof p, "/sys/class/thermal/thermal_zone%d/temp", zone);
    long v = bench_rd(p); if (v < 0) return -1;
    return (int)(v > 1000 ? (v + 500) / 1000 : v);
}

static int bench_cpu_worker(void *u) {
    int id = (int)(intptr_t)u; unsigned x = 2463534242u + id; float f = 1.0f;
    while (SDL_AtomicGet(&bn_run)) {
        for (int i = 0; i < BENCH_BLOCK; i++) {
            x ^= x << 13; x ^= x >> 17; x ^= x << 5;
            f = f * 1.000001f + (float)(x & 1023) * 0.000001f;
            if (f > 1000.0f) f -= 999.0f;
        }
        bn_sink = x + (unsigned)f;
        SDL_AtomicAdd(&bn_count[id], 1);
    }
    return 0;
}

/* Overclock della CPU: il "boost" del kernel (sulla R36S 1416 MHz). Si scrive solo in sysfs, quindi al riavvio torna spento */
#define BENCH_BOOST "/sys/devices/system/cpu/cpufreq/boost"
static int bench_boost(void) { return (int)bench_rd(BENCH_BOOST); }   /* 1 acceso, 0 spento, -1 non c'e' */
static int bench_listmax(const char *file) {   /* MHz piu' alto in un elenco di frequenze (kHz) di cpufreq; 0 se non c'e' */
    char p[300]; snprintf(p, sizeof p, "%s" BENCH_CPUFREQ "%s", sysroot(), file);
    FILE *f = fopen(p, "r"); if (!f) return 0;
    long v, top = 0; while (fscanf(f, "%ld", &v) == 1) if (v > top) top = v;
    fclose(f); return (int)(top / 1000);
}
/* Spegnere il boost non basta: il limite (scaling_max_freq) puo' restare a 1416 e la CPU ci torna dopo un rallentamento. Si scrive anche quello */
static void bench_set_max(int mhz) { char p[300], v[16]; if (mhz <= 0) return; snprintf(p, sizeof p, "%s" BENCH_CPUFREQ "scaling_max_freq", sysroot()); snprintf(v, sizeof v, "%d", mhz * 1000); wfile(p, v); }
static void bench_cap(void) {   /* boost spento: chiede di nuovo la velocita' normale */
    int nom = bench_listmax("scaling_available_frequencies");
    if (bench_boost() == 0 && nom) bench_set_max(nom);   /* sempre: a boost appena spento il valore letto e' gia' 1296, ma la richiesta rimasta e' 1416 */
}
static void bench_set_boost(int on) {
    char p[300]; snprintf(p, sizeof p, "%s" BENCH_BOOST, sysroot()); wfile(p, on ? "1" : "0");
    if (on) bench_set_max(bench_listmax("scaling_boost_frequencies")); else bench_cap();
}
static int bench_turbo_service(void) { char p[300]; snprintf(p, sizeof p, "%s/tmp/toolbox-turbo.pid", sysroot()); return access(p, F_OK) == 0; }   /* turbo.sh acceso: decide lui, qui non si tocca */
static int bench_has_boost(void) { return !on_darkos && bench_boost() >= 0 && bench_listmax("scaling_boost_frequencies") > 0; }

typedef struct { int zone, fmax; long tsum, tn; FILE *trace; Uint32 t_start, t_last; int load; long lsum, ln; Uint32 load_t0; } BenchCtx;   /* load: 1 mentre si carica la CPU (solo li' un clock basso vuol dire rallentare) */
static int bench_devmhz(const char *kind) {   /* clock di un dispositivo devfreq (gpu, dmc = RAM) in MHz; 0 se non c'e' */
    char p[300]; snprintf(p, sizeof p, "%s/sys/class/devfreq", sysroot());
    DIR *d = opendir(p); if (!d) return 0;
    struct dirent *e; long hz = -1;
    while ((e = readdir(d))) if (strstr(e->d_name, kind)) { snprintf(p, sizeof p, "/sys/class/devfreq/%s/cur_freq", e->d_name); hz = bench_rd(p); break; }
    closedir(d); return hz > 0 ? (int)(hz / 1000000) : 0;
}
static void bench_mhz(char *out, int n, int mhz) { if (mhz) snprintf(out, n, "%d MHz", mhz); else snprintf(out, n, "n/a"); }
typedef struct { int temp, gtemp, cpu, gpu, ram; char gov[32]; } BenchNow;
static int sn_temp_of(const char *kind);
static const BenchNow *bench_now(void) {   /* i valori di adesso, riletti al massimo una volta al secondo: a ogni fotogramma ballerebbero */
    static BenchNow v; static Uint32 at = 0; Uint32 t = SDL_GetTicks();
    if (!at || t - at >= 1000) {
        at = t ? t : 1; long khz = bench_rd(BENCH_CPUFREQ "scaling_cur_freq");
        v.temp = bench_temp(bench_zone()); v.gtemp = sn_temp_of("gpu"); v.cpu = khz > 0 ? (int)(khz / 1000) : 0;
        v.gpu = bench_devmhz("gpu"); v.ram = bench_devmhz("dmc"); bench_gov(v.gov, sizeof v.gov);
    }
    return &v;
}
static void bench_sample(BenchCtx *c, BenchRes *r) {   /* una volta al secondo */
    int t = bench_temp(c->zone); long khz = bench_rd("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq");
    int mhz = khz > 0 ? (int)(khz / 1000) : 0;
    if (t >= 0) {
        if (r->tmin < 0 || t < r->tmin) r->tmin = t;
        if (t > r->tmax) r->tmax = t;
        c->tsum += t; c->tn++; if (c->load) { c->lsum += t; c->ln++; }
        if (t >= bench_stop_t) { if (c->load && !r->tstop) r->tstop = (SDL_GetTicks() - c->load_t0) / 1000; snprintf(bn.err, sizeof bn.err, "Overheating: stopped at %d C.", t); SDL_AtomicSet(&bn_hot, 1); SDL_AtomicSet(&bn_quit, 1); }
    }
    if (mhz > r->mhz) r->mhz = mhz;
    if (mhz && c->load) { if (!r->fmin || mhz < r->fmin) r->fmin = mhz; if (c->fmax && mhz < c->fmax) r->slow++; }
    bn.temp = t; bn.tmax = r->tmax; bn.mhz = mhz;
    if (c->trace) fprintf(c->trace, "%u,%d,%d,%d,%d\n", (SDL_GetTicks() - c->t_start) / 1000, bn.phase, t, mhz, bn.phase == 6 ? bn_fps : 0);
}
static long bench_total(int n) { long s = 0; for (int i = 0; i < n; i++) s += SDL_AtomicGet(&bn_count[i]); return s; }

/* gira 'ms' millisecondi su n core; ritorna blocchi al secondo. In head/tail (se non NULL) i primi e ultimi 30 s */
static float bench_cpu(BenchCtx *c, BenchRes *r, int n, int ms, float *head, float *tail) {
    SDL_Thread *th[BENCH_MAXCORE];
    for (int i = 0; i < n; i++) SDL_AtomicSet(&bn_count[i], 0);
    SDL_AtomicSet(&bn_run, 1);
    for (int i = 0; i < n; i++) th[i] = SDL_CreateThread(bench_cpu_worker, "bench", (void *)(intptr_t)i);
    Uint32 t0 = SDL_GetTicks(), now = t0; long at_tail = -1; Uint32 tail_t = 0;
    while (now - t0 < (Uint32)ms && !SDL_AtomicGet(&bn_quit)) {
        SDL_Delay(100); now = SDL_GetTicks();
        if (now - c->t_last >= 1000) { c->t_last = now; bench_sample(c, r); bn.left = (ms - (int)(now - t0) + 999) / 1000; if (bn.left < 0) bn.left = 0; }
        if (head && *head == 0 && now - t0 >= 30000) *head = bench_total(n) * 1000.0f / (now - t0);
        if (tail && at_tail < 0 && now - t0 >= (Uint32)ms - 30000) { at_tail = bench_total(n); tail_t = now; }
    }
    SDL_AtomicSet(&bn_run, 0);
    for (int i = 0; i < n; i++) if (th[i]) SDL_WaitThread(th[i], NULL);
    now = SDL_GetTicks(); long tot = bench_total(n);
    if (tail && at_tail >= 0 && now > tail_t) *tail = (tot - at_tail) * 1000.0f / (now - tail_t);
    return now > t0 ? tot * 1000.0f / (now - t0) : 0;
}
static int bench_ram(BenchCtx *c, BenchRes *r, int ms) {   /* MB/s copiati */
    unsigned char *a = malloc(BENCH_RAM), *b = malloc(BENCH_RAM);
    if (!a || !b) { free(a); free(b); snprintf(bn.err, sizeof bn.err, "Not enough free memory."); return 0; }
    memset(a, 0x5a, BENCH_RAM); memset(b, 0, BENCH_RAM);
    Uint32 t0 = SDL_GetTicks(), now = t0; long copies = 0;
    while (now - t0 < (Uint32)ms && !SDL_AtomicGet(&bn_quit)) {
        memcpy(copies & 1 ? a : b, copies & 1 ? b : a, BENCH_RAM); copies++;
        now = SDL_GetTicks();
        if (now - c->t_last >= 1000) { c->t_last = now; bench_sample(c, r); bn.left = (ms - (int)(now - t0) + 999) / 1000; if (bn.left < 0) bn.left = 0; }
    }
    bn_sink = a[BENCH_RAM / 2] + b[BENCH_RAM / 3];
    free(a); free(b);
    return now > t0 ? (int)(copies * (BENCH_RAM / 1048576) * 1000 / (now - t0)) : 0;
}

static void bench_load(void) {   /* le ultime 64, la piu' recente per prima */
    char p[400], line[200]; snprintf(p, sizeof p, "%s/bench.csv", appdir);
    memset(bench_mark, 0, sizeof bench_mark); bench_msg[0] = 0; bench_ncmp = 0; bench_cmp_on = 0;
    bn_nhist = 0; FILE *f = fopen(p, "r"); if (!f) return;
    while (fgets(line, sizeof line, f)) {
        BenchRes r; r.perf = r.mhz = r.over = r.stop = r.tstop = 0; r.rec = -2;   /* le righe delle prime versioni non hanno le ultime colonne */
        if (sscanf(line, "%ld,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", &r.when, &r.ver, &r.mod, &r.lng, &r.score, &r.cpu1, &r.cpun, &r.ram, &r.t0, &r.tmin, &r.tavg, &r.tmax, &r.fmin, &r.slow, &r.drop, &r.perf, &r.mhz, &r.rec, &r.over, &r.stop, &r.tstop) < 15) continue;
        if (bn_nhist == 64) bn_nhist = 63;
        memmove(bn_hist + 1, bn_hist, bn_nhist * sizeof r); bn_hist[0] = r; bn_nhist++;
    }
    fclose(f);
}

/* fasi: 1 riposo, 2 un core, 3 tutti i core, 4 memoria, 5 pausa, 6 carico, 7 raffreddamento, 8 finita */
static int bench_div(void) { const char *e = getenv("TOOLBOX_BENCHDIV"); int d = e ? atoi(e) : 1; return d > 0 ? d : 1; }   /* prove: accorcia i tempi */
static void bench_tick(BenchCtx *c, BenchRes *r, int left_ms) {
    Uint32 now = SDL_GetTicks();
    if (now - c->t_last >= 1000) { c->t_last = now; bench_sample(c, r); }
    bn.left = left_ms > 0 ? (left_ms + 999) / 1000 : 0;
}
static int bench_ram_worker(void *u) {   /* durante la demo: copie continue, per tenere occupata la memoria */
    (void)u; unsigned char *a = malloc(BENCH_RAM / 2), *b = malloc(BENCH_RAM / 2);
    if (a && b) { memset(a, 0x5a, BENCH_RAM / 2); while (SDL_AtomicGet(&bn_run)) { memcpy(b, a, BENCH_RAM / 2); memcpy(a, b, BENCH_RAM / 2); } bn_sink = a[1]; }
    free(a); free(b); return 0;
}
/* il carico combinato: la grafica la disegna il ciclo principale (SDL non si usa da altri thread), qui girano CPU e RAM e si contano i fotogrammi.
 * Un core resta libero per disegnare. Ritorna gli FPS medi; in head/tail i primi e gli ultimi 30 s */
static float bench_mix(BenchCtx *c, BenchRes *r, int n, int ms, float *head, float *tail) {
    SDL_Thread *th[BENCH_MAXCORE], *mem; int w = n > 1 ? n - 1 : 1;
    for (int i = 0; i < w; i++) SDL_AtomicSet(&bn_count[i], 0);
    SDL_AtomicSet(&bn_frames, 0); SDL_AtomicSet(&bn_run, 1);
    for (int i = 0; i < w; i++) th[i] = SDL_CreateThread(bench_cpu_worker, "bench", (void *)(intptr_t)i);
    mem = SDL_CreateThread(bench_ram_worker, "benchram", NULL);
    Uint32 t0 = SDL_GetTicks(), now = t0, sec = t0, tail_t = 0; int last = 0, at_tail = -1;
    while (now - t0 < (Uint32)ms && !SDL_AtomicGet(&bn_quit)) {
        SDL_Delay(100); now = SDL_GetTicks(); int f = SDL_AtomicGet(&bn_frames);
        if (now - sec >= 1000) { bn_fps = (int)((f - last) * 10000u / (now - sec)); last = f; sec = now; }
        bench_tick(c, r, ms - (int)(now - t0));
        if (*head == 0 && now - t0 >= 30000) *head = f * 1000.0f / (now - t0);
        if (at_tail < 0 && ms > 30000 && now - t0 >= (Uint32)ms - 30000) { at_tail = f; tail_t = now; }
    }
    SDL_AtomicSet(&bn_run, 0);
    for (int i = 0; i < w; i++) if (th[i]) SDL_WaitThread(th[i], NULL);
    if (mem) SDL_WaitThread(mem, NULL);
    now = SDL_GetTicks(); int f = SDL_AtomicGet(&bn_frames);
    if (at_tail >= 0 && now > tail_t) *tail = (f - at_tail) * 1000.0f / (now - tail_t);
    bn_fps = 0;
    return now > t0 ? f * 1000.0f / (now - t0) : 0;
}

/* aspetta fino a max_s. until >= 0: finisce appena la temperatura scende a until. stable: finisce, dopo min_s, se in 30 s non si muove di piu' di 1 grado.
 * ritorna i secondi passati; -1 se until non e' stato raggiunto; -2 se saltata con B */
static int bench_wait(BenchCtx *c, BenchRes *r, int min_s, int max_s, int until, int stable) {
    int ring[30], nr = 0, d = bench_div(); Uint32 t0 = SDL_GetTicks(), next = t0;
    for (;;) {
        Uint32 now = SDL_GetTicks(); int ms = (int)(now - t0);
        if (SDL_AtomicGet(&bn_quit)) return -1;
        if (SDL_AtomicGet(&bn_skip)) return -2;
        bench_tick(c, r, max_s * 1000 / d - ms);
        if (until >= 0 && bn.temp >= 0 && bn.temp <= until) return ms / 1000 * d;
        if (stable && now >= next) {
            next = now + 1000 / d; ring[nr++ % 30] = bn.temp;
            if (nr >= 30 && ms >= min_s * 1000 / d) { int lo = ring[0], hi = ring[0]; for (int i = 1; i < 30; i++) { if (ring[i] < lo) lo = ring[i]; if (ring[i] > hi) hi = ring[i]; } if (hi - lo <= 1) return ms / 1000 * d; }
        }
        if (ms >= max_s * 1000 / d) return until >= 0 ? -1 : max_s;
        SDL_Delay(50);
    }
}
static void bench_score(BenchCtx *c, BenchRes *r, int n) {   /* la prova breve: un core, tutti, memoria */
    int d = bench_div();
    c->load = 1;
    bn.phase = 2; r->cpu1 = (int)(bench_cpu(c, r, 1, 10000 / d, NULL, NULL) * 10 + .5f);
    bn.phase = 3; if (!SDL_AtomicGet(&bn_quit)) r->cpun = (int)(bench_cpu(c, r, n, 10000 / d, NULL, NULL) * 10 + .5f);
    c->load = 0;
    bn.phase = 4; if (!SDL_AtomicGet(&bn_quit)) r->ram = bench_ram(c, r, 8000 / d);
}

#include "game.h"

static int bench_thread(void *u) {
    int kind = (int)(intptr_t)u, n = SDL_GetCPUCount(); if (n < 1) n = 1; if (n > BENCH_MAXCORE) n = BENCH_MAXCORE;
    BenchRes r; memset(&r, 0, sizeof r); r.ver = BENCH_VER; r.lng = kind; r.mod = bench_mod; r.tmin = r.tmax = -1; r.rec = -2; r.when = (long)time(NULL);
    BenchCtx c; memset(&c, 0, sizeof c); c.zone = bench_zone();
    bench_cap();
    c.fmax = bench_listmax("scaling_available_frequencies");   /* non cpuinfo_max_freq: resta a 1416 anche a boost spento */
    if (bench_boost() == 1 && bench_listmax("scaling_boost_frequencies") > c.fmax) c.fmax = bench_listmax("scaling_boost_frequencies");
    if (!c.fmax) { long fm = bench_rd(BENCH_CPUFREQ "cpuinfo_max_freq"); c.fmax = fm > 0 ? (int)(fm / 1000) : 0; }
    char p[400]; snprintf(p, sizeof p, "%s/bench-trace.csv", appdir); c.trace = fopen(p, "w"); if (c.trace) fprintf(c.trace, "seconds,phase,temp_c,mhz\n");
    c.t_start = c.t_last = SDL_GetTicks();
    bench_sample(&c, &r);
    char was[32]; bench_gov(was, sizeof was);   /* Performance: solo mentre si carica, a riposo e nel raffreddamento resta com'era */
    if (kind && !(kind == 4 && gm_only)) bench_wait(&c, &r, kind == 2 ? 60 : 20, kind == 2 ? 180 : 20, -1, kind == 2);
    int base = bench_temp(c.zone); r.t0 = base;
    if (bench_perf && was[0]) bench_set_gov("performance");
    char used[32]; bench_gov(used, sizeof used); r.perf = !strcmp(used, "performance");
    if (kind != 1 && kind != 4 && !SDL_AtomicGet(&bn_quit)) bench_score(&c, &r, n);
    if (kind == 4 && !SDL_AtomicGet(&bn_quit)) gm_bench(&c, &r, n);
    if (kind == 2 && !SDL_AtomicGet(&bn_quit)) {
        if (bench_perf && was[0]) bench_set_gov(was);
        bn.phase = 5; bench_wait(&c, &r, 120, 120, -1, 0);
        if (bench_perf && was[0]) bench_set_gov("performance");
    }
    if (kind && kind != 4 && !SDL_AtomicGet(&bn_quit)) {
        float head = 0, tail = 0; c.load = 1; c.load_t0 = SDL_GetTicks(); c.lsum = c.ln = 0; r.slow = 0; r.fmin = 0; bn.phase = 6;
        int ms = (kind == 2 ? 600000 : 180000) / bench_div();
        bn.total = ms / 1000; bn.left = bn.total; float fps = bench_mix(&c, &r, n, ms, &head, &tail); c.load = 0;
        r.drop = head > 0 && tail > 0 && tail < head ? (int)((head - tail) * 100 / head + .5f) : 0;
        r.score = (int)(fps * 10 + .5f);
    }
    if (bench_perf && was[0]) bench_set_gov(was);
    if (!kind) r.score = (r.cpu1 + r.cpun) / 100 + r.ram / 10;
    r.tavg = c.ln ? (int)((c.lsum + c.ln / 2) / c.ln) : -1;
    r.stop = SDL_AtomicGet(&bn_hot) ? bench_stop_t : 0;
    if (kind && !SDL_AtomicGet(&bn_quit)) {   /* il carico e' finito: da qui B salta il raffreddamento e il risultato si salva lo stesso */
        bn.phase = 7;
        int max = kind == 4 ? 60 : kind == 2 ? 300 : 120, s = bench_wait(&c, &r, 0, max, base < 0 ? -1 : base + 2, 0);
        r.rec = base < 0 ? -2 : s; if (r.rec == -1 && bn.temp >= 0) r.over = bn.temp - base;
    }
    if (c.trace) fclose(c.trace);
    char tp[400], keep[400]; snprintf(tp, sizeof tp, "%s/bench-trace.csv", appdir); snprintf(keep, sizeof keep, "%s/bench-%ld.csv", appdir, r.when);
    /* una prova annullata con B non si salva; una interrotta per surriscaldamento si', se il carico era partito (il grafico e' proprio il dato che si vuole confrontare) */
    int keep_result = !SDL_AtomicGet(&bn_quit) && !bn.err[0];
    if (SDL_AtomicGet(&bn_hot) && kind && (r.score > 0 || kind == 4)) keep_result = 1;
    bn_hot_saved = keep_result && SDL_AtomicGet(&bn_hot);
    if (keep_result) copy_file(tp, keep);
    if (keep_result) {
        snprintf(p, sizeof p, "%s/bench.csv", appdir);
        FILE *f = fopen(p, "a");
        if (f) { fprintf(f, "%ld,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", r.when, r.ver, r.mod, r.lng, r.score, r.cpu1, r.cpun, r.ram, r.t0, r.tmin, r.tavg, r.tmax, r.fmin, r.slow, r.drop, r.perf, r.mhz, r.rec, r.over, r.stop, r.tstop); fclose(f); sync(); }
        else snprintf(bn.err, sizeof bn.err, "Could not save the result.");
    }
    bn_last = r; bn.phase = 8;
    return 0;
}

static int bench_running(void) { return bn_th != NULL; }
static int bench_low_batt(void) {   /* 1: batteria sotto il 30% e nessun caricatore collegato (status a volte sbaglia: si guarda online) */
    int cap = -1, plugged = 0; char p[300]; snprintf(p, sizeof p, "%s/sys/class/power_supply", sysroot());
    DIR *d = opendir(p); if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "/sys/class/power_supply/%.60s/online", e->d_name); if (bench_rd(p) == 1) plugged = 1;
        snprintf(p, sizeof p, "/sys/class/power_supply/%.60s/capacity", e->d_name); long v = bench_rd(p); if (v >= 0) cap = (int)v;
    }
    closedir(d); return !plugged && cap >= 0 && cap < 30;
}
static void bench_start(int lng) {
    if (bn_th) return;
    if (lng == 4) {   /* serve la geometria di SDL; la misura dello schermo si legge dal ciclo principale */
        if (!gm_load()) { snprintf(bn.err, sizeof bn.err, "This test needs SDL 2.0.18 or newer."); return; }
        if (!gm_ready) { gm_ready = SDL_CreateSemaphore(0); gm_free = SDL_CreateSemaphore(0); }
        SDL_GetRendererOutputSize(R, &gm_w, &gm_h);
    }
    if (lng && bench_low_batt()) { snprintf(bn.err, sizeof bn.err, "Battery below 30%%: plug in the charger."); return; }
    memset(&bn, 0, sizeof bn); bn.temp = bn.tmax = -1; bn.phase = lng ? 1 : 2; bn.left = 0; SDL_AtomicSet(&bn_skip, 0);
    SDL_AtomicSet(&bn_quit, 0); SDL_AtomicSet(&bn_hot, 0); bn_hot_saved = 0;
    bn_th = SDL_CreateThread(bench_thread, "benchctl", (void *)(intptr_t)lng);
    if (!bn_th) snprintf(bn.err, sizeof bn.err, "Could not start the test.");
}
static void bench_cancel(void) { if (bn_th) SDL_AtomicSet(bn.phase >= 7 ? &bn_skip : &bn_quit, 1); }

/* Full set: i 4 Quick e poi i 4 Game test, ognuno con turbo spento/acceso e CPU System/Performance, con le pause in mezzo per
   raffreddare. Alla fine (o se si annulla) turbo e CPU mode tornano come prima */
#define SET_N 8
static int set_step = -1, set_perf0 = 0, set_boost0 = 0;   /* step -1: nessuna serie in corso */
static Uint32 set_due = 0;                                 /* in pausa: quando parte comunque la prossima; 0 = non si aspetta */
static Uint32 set_min = 0;                                 /* prima di qui non parte, anche se e' gia' fredda */
static int set_target = 55;                                /* parte appena scende a questa: 5 gradi sopra l'inizio della serie, mai sotto 55 (se no non ci arriva) */
#define SET_PAUSE_MIN 60000
#define SET_PAUSE_MAX 600000
static int set_kind(int i) { return i < 4 ? 0 : 4; }
static int set_turbo(int i) { return (i % 4) >= 2; }
static int set_perf(int i) { return i % 2; }
static void set_end(void) {
    if (set_step < 0) return;
    if (bench_has_boost()) bench_set_boost(set_boost0);
    bench_perf = set_perf0; set_step = -1; set_due = 0;
}
static void set_run(void) {
    set_due = 0; bench_perf = set_perf(set_step);
    if (bench_has_boost()) bench_set_boost(set_turbo(set_step));
    bench_start(set_kind(set_step));
    if (!bn_th) { set_end(); bench_view = 0; }   /* non parte (batteria, SDL): il motivo resta scritto nel menu */
}
static void set_start(void) {
    if (bn_th || set_step >= 0) return;
    if (bench_turbo_service()) { snprintf(bn.err, sizeof bn.err, "Turn off Turbo CPU in Frequencies first."); bench_view = 0; return; }
    set_perf0 = bench_perf; set_boost0 = bench_boost() == 1; set_step = 0;
    set_target = bench_temp(bench_zone()) + 5; if (set_target < 55) set_target = 55; bench_view = 0; set_run();
}
static int set_left(void) { Sint32 ms = (Sint32)(set_due - SDL_GetTicks()); return ms > 0 ? (ms + 999) / 1000 : 0; }
/* pressione prolungata per confermare, come la conferma di ZMigrate: il pulsante si riempie col livello di pressione,
 * al rilascio si svuota in fretta (non di colpo) e resta il suggerimento per un attimo */
#define BENCH_HOLD_MS 1300
static Uint32 bench_hold_t0, bench_rel_t0;
static float bench_rel_f, bench_hold_force = -1;   /* force: solo per le anteprime */
static float bench_hold_pf(void) {
    if (bench_hold_force >= 0) return bench_hold_force;
    if (!bench_hold_t0) {
        if (!bench_rel_t0) return 0;
        float f = bench_rel_f - (SDL_GetTicks() - bench_rel_t0) * 2.6f / BENCH_HOLD_MS;
        if (f <= 0) { bench_rel_t0 = 0; return 0; }
        return f;
    }
    float f = (SDL_GetTicks() - bench_hold_t0) / (float)BENCH_HOLD_MS;
    return f > 1 ? 1 : f;
}
static void bench_hold_release(void) {
    if (bench_hold_t0) { bench_rel_f = bench_hold_pf(); bench_rel_t0 = SDL_GetTicks(); }
    bench_hold_t0 = 0;
}
static void bench_delete_selected(void);   /* definita piu' avanti */
static void bench_hold_tick(void) {   /* dal ciclo principale (bench_poll): pressione abbastanza lunga = confermato */
    if (bench_hold_t0 && SDL_GetTicks() - bench_hold_t0 >= BENCH_HOLD_MS) {
        bench_hold_t0 = 0; bench_rel_t0 = 0;
        if (bench_view == 4) { bench_view = 0; if (bench_sel == 6) bench_set_boost(1); else bench_start(2); }
        else if (bench_view == 1 && !bench_running()) bench_delete_selected();
    }
}


static int bench_poll(void) {   /* dal ciclo principale: 1 se la pagina va ridisegnata */
    static int seen_left = -1, seen_phase = -1;
    bench_hold_tick();
    if (!bn_th && set_due) {   /* pausa della serie */
        static int seen = -1;
        int t = bench_now()->temp, cold = t >= 0 && t <= set_target && (Sint32)(SDL_GetTicks() - set_min) >= 0;
        if (cold || !set_left()) { set_run(); return 1; }
        if (set_left() != seen) { seen = set_left(); return 1; }
        return 0;
    }
    if (!bn_th) return bench_hold_t0 || bench_rel_t0;
    if (bn.phase == 8) {
        SDL_WaitThread(bn_th, NULL); bn_th = NULL; bench_load();
        if (SDL_AtomicGet(&bn_hot)) {   /* interrotta per surriscaldamento: avviso a schermo intero, non si torna e basta al menu */
            bn.err[0] = 0; bench_view = 3; bench_sel = 0;
        } else {
            if (SDL_AtomicGet(&bn_quit) && !bn.err[0]) snprintf(bn.err, sizeof bn.err, "Cancelled. Nothing was saved.");
            if (!bn.err[0]) { bench_view = 1; bench_sel = 0; }
        }
        if (set_step >= 0) {
            if (SDL_AtomicGet(&bn_quit) || SDL_AtomicGet(&bn_hot) || bn.err[0]) set_end();
            else if (++set_step >= SET_N) { set_end(); }
            else {
                if (bench_has_boost()) bench_set_boost(0);   /* in pausa a velocita' normale */
                set_min = SDL_GetTicks() + SET_PAUSE_MIN / bench_div(); set_due = SDL_GetTicks() + SET_PAUSE_MAX / bench_div(); if (!set_due) set_due = 1;
                bench_view = 5;
            }
        }
        seen_left = seen_phase = -1; return 1;
    }
    if (bn.left != seen_left || bn.phase != seen_phase) { seen_left = bn.left; seen_phase = bn.phase; return 1; }
    return 0;
}

static int bench_trace_read(const char *name, BenchTrace *t) {
    char p[400], line[80]; snprintf(p, sizeof p, "%s/%s", appdir, name); t->n = 0;
    FILE *f = fopen(p, "r"); if (!f) return 0;
    while (t->n < BENCH_SAMPLES && fgets(line, sizeof line, f)) {
        int sec, ph, temp, mhz, fps = 0; if (sscanf(line, "%d,%d,%d,%d,%d", &sec, &ph, &temp, &mhz, &fps) < 4 || temp < 0) continue;
        t->fps[t->n] = fps;
        t->sec[t->n] = sec; t->phase[t->n] = ph; t->temp[t->n] = temp; t->mhz[t->n] = mhz; t->n++;
    }
    fclose(f); return t->n;
}
static void bench_trace_load(int i, BenchTrace *t) {
    char name[40]; snprintf(name, sizeof name, "bench-%ld.csv", bn_hist[i].when);
    if (!bench_trace_read(name, t) && i == 0) bench_trace_read("bench-trace.csv", t);   /* prove fatte prima: resta solo l'ultima */
}
static void bench_open_graph(void) {   /* grafico della prova scelta, con sopra le prove marcate coi Y (stesso tipo/versione) */
    bench_trace_load(bench_sel, &bn_tr[0]);
    bench_ncmp = 0;
    for (int i = 0; i < bn_nhist && bench_ncmp < 4; i++) {
        if (!bench_mark[i] || i == bench_sel) continue;
        bench_trace_load(i, &bn_tr[1 + bench_ncmp]);
        if (bn_tr[1 + bench_ncmp].n > 1) bench_cmp_idx[bench_ncmp++] = i;
    }
    bench_cmp_on = bench_ncmp > 0;
    bench_view = 2;
}
/* riquadro, righe, linee e fascia del clock stanno in graph.h, comuni a tutti i grafici */
static void bench_curve(const BenchTrace *t, int span, int lo, int hi, Col c, int thick) {
    for (int i = 1; i < t->n; i++)
        bench_line(GX0 + t->sec[i - 1] * (GX1 - GX0) / span, graph_y(t->temp[i - 1], lo, hi), GX0 + t->sec[i] * (GX1 - GX0) / span, graph_y(t->temp[i], lo, hi), c, thick);
}
/* Il clock salta di continuo: con piu' prove insieme si disegna la media dei 15 campioni attorno, se no non si legge */
static void clock_line(const BenchTrace *t, int span, int lo, int hi, int win, Col c) {
    int px = 0, py = 0;
    for (int i = 0; i < t->n; i++) {
        long sum = 0; int n = 0;
        for (int j = i - win / 2; j <= i + win / 2; j++) if (j >= 0 && j < t->n && t->mhz[j] > 0) { sum += t->mhz[j]; n++; }
        if (!n) { px = 0; continue; }
        int v = (int)(sum / n); if (v > hi) v = hi; if (v < lo) v = lo;
        int x = GX0 + t->sec[i] * (GX1 - GX0) / span, y = graph_ck_y(v, lo, hi);
        if (px) bench_line(px, py, x, y, c, 2);
        px = x; py = y;
    }
}
static int trace_has_fps(const BenchTrace *t) { for (int i = 0; i < t->n; i++) if (t->fps[i] > 0) return 1; return 0; }
static void bench_trip(int lo, int hi) {   /* la soglia a cui il kernel comincia a rallentare, tratteggiata */
    char zp[80]; snprintf(zp, sizeof zp, "/sys/class/thermal/thermal_zone%d/trip_point_0_temp", bench_zone()); long trip = bench_rd(zp) / 1000;
    if (trip > lo && trip < hi) graph_dash(GX0, GX1, graph_y((int)trip, lo, hi));
}
static void draw_bench_graph(void) {
    BenchRes *r = &bn_hist[bench_sel]; BenchTrace *a = &bn_tr[0];
    char s[100]; panel("Temperature graph");
    int cx = 320;
    if (a->n < 2) text(F_MENU, "No data for this test.", cx, 200, C_TEXT, 1);
    else {
        int span = 1, lo = 200, hi = 0, top = 0, bot = 0;
        const BenchTrace *tr[6]; int ntr = 1; tr[0] = a;
        if (bench_cmp_on) for (int k = 0; k < bench_ncmp; k++) tr[ntr++] = &bn_tr[1 + k];
        for (int k = 0; k < ntr; k++) if (tr[k]) for (int i = 0; i < tr[k]->n; i++) {
            if (tr[k]->sec[i] > span) span = tr[k]->sec[i];
            if (tr[k]->temp[i] < lo) lo = tr[k]->temp[i];
            if (tr[k]->temp[i] > hi) hi = tr[k]->temp[i];
        }
        graph_scale(lo, hi, &lo, &hi);
        int ftop = 0;
        if (graph_clock == 2) { for (int k = 0; k < ntr; k++) for (int i = 0; i < tr[k]->n; i++) if (tr[k]->fps[i] > ftop) ftop = tr[k]->fps[i];
            if (ftop) ftop = (ftop / 100 + 1) * 10; }
        if (graph_clock == 1) for (int k = 0; k < ntr; k++) for (int i = 0; i < tr[k]->n; i++) { int m = tr[k]->mhz[i];
            if (m > top) top = m; if (m > 0 && (!bot || m < bot)) bot = m; }
        if (top && bot == top) bot = top - 100;
        graph_bot = top ? CK0 - 14 : GY1;
        const char *kind = r->ver < 2 && r->lng ? "5 min test" : r->lng == 4 ? "game test" : r->lng == 3 ? "rocks test" : r->lng == 2 ? "stress test" : r->lng ? "standard test" : "quick test";
        if (top && bench_cmp_on && bench_ncmp) { int o = snprintf(s, sizeof s, "Solid %s clock", r->mod ? "Mod" : "Orig");
            for (int k = 0; k < bench_ncmp && o < (int)sizeof(s) - 24; k++) o += snprintf(s + o, sizeof(s) - o, ", %s %s", bn_hist[bench_cmp_idx[k]].mod ? "Mod" : "Orig", BENCH_CMP_NAME[k]);
            if (o < (int)sizeof(s) - 2) snprintf(s + o, sizeof(s) - o, ", up to %d MHz", top); }
        else if (top) snprintf(s, sizeof s, "Temperature, %s, clock up to %d MHz", kind, top);
        else if (bench_cmp_on && bench_ncmp) { int o = snprintf(s, sizeof s, "Solid %s", r->mod ? "Mod" : "Orig");
            for (int k = 0; k < bench_ncmp && o < (int)sizeof(s) - 24; k++) o += snprintf(s + o, sizeof(s) - o, ", %s %s", bn_hist[bench_cmp_idx[k]].mod ? "Mod" : "Orig", BENCH_CMP_NAME[k]);
            if (o < (int)sizeof(s) - 2) snprintf(s + o, sizeof(s) - o, ", %s", kind); }
        else snprintf(s, sizeof s, "Temperature, %s, %s", r->mod ? "Mod" : "Orig", kind);
        if (ftop) snprintf(s, sizeof s, bench_cmp_on && bench_ncmp ? "Temperature and FPS, %s" : "Temperature and FPS (orange), %s", kind);
        text(F_SMALL, s, cx, 110, C_SUB, 1);
        graph_grid(lo, hi);
        if (ftop) {   /* FPS: scala a destra, da 0 */
            char q[8]; snprintf(q, sizeof q, "%d", ftop); text(F_TINY, q, GX1 + 8, GY0, C_SUB, 0); snprintf(q, sizeof q, "%d", ftop / 2); text(F_TINY, q, GX1 + 8, (GY0 + GY1) / 2, C_SUB, 0); text(F_TINY, "0", GX1 + 8, GY1, C_SUB, 0);
            for (int k = ntr - 1; k >= 0; k--) { const BenchTrace *bt = tr[k]; Col col = k ? BENCH_CMP_COL[k - 1] : (Col){240, 140, 50};
                for (int i = 1; i < bt->n; i++) if (bt->fps[i - 1] > 0 && bt->fps[i] > 0) bench_line(GX0 + bt->sec[i - 1] * (GX1 - GX0) / span, graph_y(bt->fps[i - 1], 0, ftop * 10), GX0 + bt->sec[i] * (GX1 - GX0) / span, graph_y(bt->fps[i], 0, ftop * 10), col, 2); }
        }
        bench_trip(lo, hi);
        static const char *PH[9] = {"", "rest", "test", "", "", "pause", "load", "cool", ""};
        int from = 0;   /* dove inizia ogni fase: le tre parti del punteggio sono una sola */
        for (int i = 1; i <= a->n; i++) {
            int g = a->phase[from] >= 2 && a->phase[from] <= 4;
            if (i < a->n && (a->phase[i] == a->phase[from] || (g && a->phase[i] >= 2 && a->phase[i] <= 4))) continue;
            int x0 = GX0 + a->sec[from] * (GX1 - GX0) / span, x1 = GX0 + a->sec[i < a->n ? i : a->n - 1] * (GX1 - GX0) / span;
            if (from) bench_line(x0, GY0, x0, GY1, C_LINE, 1);
            const char *nm = PH[a->phase[from] < 9 ? a->phase[from] : 0];
            int tw = 0; TTF_SizeUTF8(F_TINY, nm, &tw, NULL);
            if (x1 - x0 > tw + 4) text(F_TINY, nm, (x0 + x1) / 2, GY1 + 36, C_SUB, 1);
            if (i >= a->n) break;
            from = i;
        }
        if (top) {
            graph_ck_axis(bot, top, 1);
            { int seen[4] = {top, bot}, ns = 2;
              for (int k = 0; k < ntr; k++) for (int i = 0; i < tr[k]->n; i++) graph_ck_level(tr[k]->mhz[i], bot, top, seen, &ns); }
            int win = ntr > 1 ? 15 : 1;
            for (int k = ntr - 1; k >= 0; k--) clock_line(tr[k], span, bot, top, win, k ? BENCH_CMP_COL[k - 1] : C_PILL);
        }
        if (bench_cmp_on) for (int k = 0; k < bench_ncmp; k++) {
            bench_curve(&bn_tr[1 + k], span, lo, hi, BENCH_CMP_COL[k], 2);
            if (bn_tr[1 + k].n > 1) rrect(GX0 + bn_tr[1 + k].sec[bn_tr[1 + k].n - 1] * (GX1 - GX0) / span - 4, graph_y(bn_tr[1 + k].temp[bn_tr[1 + k].n - 1], lo, hi) - 4, 8, 8, 4, BENCH_CMP_COL[k], 255);
        }
        bench_curve(a, span, lo, hi, C_TEXT, 3);
        graph_dot(GX0 + a->sec[a->n - 1] * (GX1 - GX0) / span, graph_y(a->temp[a->n - 1], lo, hi));
        snprintf(s, sizeof s, "%d:%02d", span / 60, span % 60); text(F_TINY, s, GX1, GY1 + 36, C_SUB, 1);
        graph_bot = GY1;
    }
    int fy = foot_cy(), fx = 105;
    if (bench_ncmp > 0) hint(&fx, fy, "A", bench_cmp_on ? "Hide" : "Show");
    hint(&fx, fy, "B", "Back");
    hint(&fx, fy, "Y", "Compare");   /* tasto di lato (Y): torna ai risultati, si cambiano le marcate, poi A riapre il grafico */
    if (a->n >= 2) hint(&fx, fy, "X", graph_clock == 0 ? "CPU clock" : graph_clock == 1 ? (trace_has_fps(a) ? "FPS" : "Hide clock") : "Hide FPS");
}

static void bench_deg(char *d, int n, int t) { if (t < 0) snprintf(d, n, "n/a"); else snprintf(d, n, "%d C", t); }

/* la scena della demo, disegnata da noi: posizioni che dipendono solo dal tempo, quindi sempre uguale a parita' di schermo */
#define DEMO_SPRITES 420
static SDL_Texture *demo_tex = NULL;
/* Nelle prove grafiche non si aspetta lo schermo: lo si chiede al disegnatore (SDL >= 2.0.18), non solo a OpenGL */
static void bench_vsync(int on) {
#if SDL_VERSION_ATLEAST(2, 0, 18)
    int rc = SDL_RenderSetVSync(R, on);
    fprintf(stderr, "vsync %s: %s\n", on ? "on" : "off", rc ? SDL_GetError() : "ok");
    if (!rc) return;
#endif
    SDL_GL_SetSwapInterval(on);
}
static int bench_demo_on(void) { return bn_th != NULL && (bn.phase == 6 || bn.gm >= 2); }
static void demo_make(void) {   /* un anello morbido, bianco: il colore lo da' la modulazione */
    static Uint32 px[128 * 128];
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
        float dx = x - 63.5f, dy = y - 63.5f, d = sqrtf(dx * dx + dy * dy) / 64.0f; float a = d > 1 ? 0 : (d > .72f ? 1 - (d - .72f) / .28f : .25f + d * d);
        if (a > 1) a = 1; px[y * 128 + x] = ((Uint32)(a * 255) << 24) | 0x00ffffffu;
    }
    demo_tex = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, 128, 128);
    if (demo_tex) { SDL_UpdateTexture(demo_tex, NULL, px, 128 * 4); SDL_SetTextureBlendMode(demo_tex, SDL_BLENDMODE_BLEND); SDL_SetTextureAlphaMod(demo_tex, 110); }
}
static void draw_demo(void) {
    int W = 0, H = 0, fresh = 1;
    if (!demo_tex) demo_make();
    if (bn.gm == 2) {
        /* parte solo grafica: la sincronia con lo schermo non si spegne su tutte le console (KMSDRM) e bloccherebbe il conto a 30 o 60.
         * Si disegna fuori schermo quante piu' volte si puo' e si mostra un'immagine ogni 33 ms: cosi' si misura la GPU. */
        static SDL_Texture *off = NULL; static int ow = 0, oh = 0;
        SDL_RenderSetLogicalSize(R, 0, 0); SDL_GetRendererOutputSize(R, &W, &H);
        if (!off || ow != W || oh != H) { if (off) SDL_DestroyTexture(off); off = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, W, H); ow = W; oh = H; }
        if (off && !SDL_SetRenderTarget(R, off)) {
            Uint32 t0 = SDL_GetTicks(), px;
            SDL_Rect one = {0, 0, 1, 1};
            do {
                gm_draw(2);
                SDL_RenderSetLogicalSize(R, 0, 0); SDL_RenderReadPixels(R, &one, SDL_PIXELFORMAT_ARGB8888, &px, 4);   /* aspetta che la GPU abbia finito davvero */
                SDL_AtomicAdd(&bn_frames, 1);
            } while (SDL_GetTicks() - t0 < 33);
            SDL_AtomicAdd(&bn_busy, (int)(SDL_GetTicks() - t0));
            SDL_SetRenderTarget(R, NULL); SDL_RenderSetLogicalSize(R, 0, 0); SDL_RenderCopy(R, off, NULL, NULL);
            fresh = 0;
        } else fresh = gm_draw(2);
    } else if (bn.gm >= 2) fresh = gm_draw(bn.gm);
    else {
    SDL_RenderSetLogicalSize(R, 0, 0); SDL_GetRendererOutputSize(R, &W, &H);
    SDL_SetRenderDrawColor(R, 12, 14, 22, 255); SDL_RenderClear(R);
    if (demo_tex) SDL_SetTextureAlphaMod(demo_tex, 110);
    float t = SDL_GetTicks() / 1000.0f; int size = H / 4;
    for (int i = 0; demo_tex && i < DEMO_SPRITES; i++) {
        float a = i * 2.39996f, sp = .15f + (i % 17) * .021f, rad = (.08f + (i % 29) / 40.0f) * H;
        int s = size / 2 + (int)(size * (i % 11) / 10.0f);
        SDL_Rect d = {(int)(W / 2 + cosf(a + t * sp) * rad * W / H) - s / 2, (int)(H / 2 + sinf(a * 1.3f + t * sp * 1.7f) * rad) - s / 2, s, s};
        SDL_SetTextureColorMod(demo_tex, 90 + (i * 37) % 166, 90 + (i * 83) % 166, 90 + (i * 131) % 166);
        SDL_RenderCopyEx(R, demo_tex, NULL, &d, t * 40 * sp + i, NULL, SDL_FLIP_NONE);
    }
    }
    SDL_RenderSetLogicalSize(R, 640, 480);
    char s[100]; rrect(16, 12, 300, 96, 14, C_PANEL, 235);
    snprintf(s, sizeof s, "%d.%d FPS", bn_fps / 10, bn_fps % 10); text(F_MENU, s, 32, 34, C_TEXT, 0);
    const BenchNow *now = bench_now();
    snprintf(s, sizeof s, "CPU %d C, GPU %d C, %d MHz", now->temp, now->gtemp, now->cpu); text(F_SMALL, s, 32, 66, C_SOFT, 0);
    snprintf(s, sizeof s, "Time left %d:%02d    B stops", bn.left / 60, bn.left % 60); text(F_SMALL, s, 32, 90, C_SUB, 0);
    if (bn.total > 0) {   /* barra in basso: quanto manca alla fine del carico */
        int done = bn.total - bn.left; if (done < 0) done = 0; if (done > bn.total) done = bn.total;
        rrect(16, 448, 608, 16, 8, C_PANEL, 235);
        int bw = 600 * done / bn.total; if (bw >= 8) rrect(20, 452, bw, 8, 4, C_PILL, 255);
    }
    if (fresh) SDL_AtomicAdd(&bn_frames, 1);
}

static void draw_bench_hot(void) {   /* view 3: la prova si e' interrotta per surriscaldamento */
    panel("Benchmark");
    int cx = 320;
    text(F_MENU, "Test stopped: overheating.", cx, 170, C_TEXT, 1);
    char s[120];
    if (bn_hot_saved) snprintf(s, sizeof s, "Reached %d C. Result and temperature graph saved.", bn.tmax);
    else snprintf(s, sizeof s, "Reached %d C. Nothing was saved.", bn.tmax);
    text(F_SMALL, s, cx, 214, C_SUB, 1);
    text(F_SMALL, "Let it cool down before running another test.", cx, 240, C_SUB, 1);
    int fy = foot_cy(), fx = 105;
    hint(&fx, fy, "A", bn_hot_saved ? "See results" : "OK");
}

static void draw_bench_set(void) {   /* view 5: cosa fara' la serie, oppure la pausa tra una prova e l'altra */
    int cx = 320; char t[80];
    panel("Full set");
    if (set_step < 0) {
        text(F_MENU, "4 Quick tests, then 4 Game tests", cx, 112, C_TEXT, 1);
        text(F_SMALL, "Turbo off and on, CPU mode System and Performance.", cx, 154, C_SUB, 1);
        text(F_SMALL, "Each test starts once the console has cooled down.", cx, 178, C_SUB, 1);
        text(F_SMALL, "Plug in the charger. Start with a cold console.", cx, 214, C_SUB, 1);
        text(F_SMALL, "The turbo makes more heat: your responsibility.", cx, 238, C_SUB, 1);
    } else {
        int left = set_left();
        snprintf(t, sizeof t, "Cooling before test %d of %d", set_step + 1, SET_N); text(F_MENU, t, cx, 130, C_TEXT, 1);
        snprintf(t, sizeof t, "%s test, turbo %s, %s", set_kind(set_step) ? "Game" : "Quick", set_turbo(set_step) && bench_has_boost() ? "on" : "off", set_perf(set_step) ? "Performance" : "System");
        text(F_SMALL, t, cx, 180, C_SUB, 1);
        const BenchNow *now = bench_now(); snprintf(t, sizeof t, "CPU %d C, starts at %d C", now->temp, set_target); text(F_SMALL, t, cx, 210, C_SUB, 1);
        snprintf(t, sizeof t, "or in %d:%02d at the latest", left / 60, left % 60); text(F_SMALL, t, cx, 232, C_SUB, 1);
        text(F_SMALL, "Do not touch the console.", cx, 268, C_SUB, 1);
    }
    int fy = foot_cy(), fx = 200;
    if (set_step < 0) hint(&fx, fy, "A", "Start");
    hint(&fx, fy, "B", set_step < 0 ? "Back" : "Stop set");
}
static void draw_bench_extwarn(void) {   /* view 4: avviso prima del test esteso o dell'overclock (bench_sel 6), si conferma TENENDO premuto A sul pulsante */
    int oc = bench_sel == 6;
    panel(oc ? "CPU overclock" : "Stress test");
    int cx = 320;
    if (oc) {
        char t[64]; snprintf(t, sizeof t, "CPU up to %d MHz.", bench_listmax("scaling_boost_frequencies"));
        text(F_MENU, t, cx, 110, C_TEXT, 1);
        text(F_SMALL, "Above the normal speed: more heat and battery use.", cx, 150, C_SUB, 1);
        text(F_SMALL, "It may freeze or reboot: unsaved progress is lost.", cx, 172, C_SUB, 1);
        text(F_SMALL, "Without a heatsink it gets hot quickly and slows down.", cx, 208, C_SUB, 1);
        text(F_SMALL, "It stays on until you switch it off or reboot.", cx, 230, C_SUB, 1);
        text(F_SMALL, "Holding A: your responsibility. You know what you're doing.", cx, 266, C_SUB, 1);
    } else {
    text(F_MENU, "Extra cooling required.", cx, 110, C_TEXT, 1);
    text(F_SMALL, "For consoles with an added heatsink", cx, 150, C_SUB, 1);
    text(F_SMALL, "(passive or active) only - not stock ones.", cx, 172, C_SUB, 1);
    text(F_SMALL, "If you still want to test what your device can do,", cx, 208, C_SUB, 1);
    text(F_SMALL, "it will stop by itself if the temperature gets too high.", cx, 230, C_SUB, 1);
    text(F_SMALL, "Holding A: your responsibility. You know what you're doing.", cx, 266, C_SUB, 1);
    char s[96], zp[80]; snprintf(zp, sizeof zp, "/sys/class/thermal/thermal_zone%d/trip_point_0_temp", bench_zone()); long trip = bench_rd(zp) / 1000;
    if (trip > 0) snprintf(s, sizeof s, "Emergency stop:  %d C   (Left/Right) - slows at %ld C", bench_stop_t, trip);
    else snprintf(s, sizeof s, "Emergency stop:  %d C   (Left/Right)", bench_stop_t);
    text(F_SMALL, s, cx, 302, C_TEXT, 1);
    }
    /* pulsante: si riempie in rosso con la pressione, la scritta diventa "Hold A" (chiara sulla parte piena);
     * rilasciato, torna subito "Start stress test" col glifo A nel piede */
    int bw = 340, bh = 44, bx = (640 - bw) / 2, by = 326;
    float pf = bench_hold_pf();
    int show_hint = pf > 0;
    rrect(bx, by, bw, bh, bh / 2, C_BADGE, 255);
    if (show_hint && pf > 0) {
        int fw = (int)(bw * pf); if (fw < bh) fw = bh;
        SDL_Rect clip = {bx, by, fw, bh}; SDL_RenderSetClipRect(R, &clip);
        rrect(bx, by, bw, bh, bh / 2, (Col){235, 60, 45}, 255);
        SDL_RenderSetClipRect(R, NULL);
    }
    if (show_hint) {
        int fx2 = bx + (int)(bw * pf);
        SDL_Rect a1 = {bx, by, fx2 - bx, bh}, a2 = {fx2, by, bx + bw - fx2, bh};
        SDL_RenderSetClipRect(R, &a1); text(F_MENU, "Hold A", bx + bw / 2, by + bh / 2, (Col){255, 255, 255}, 1);
        SDL_RenderSetClipRect(R, &a2); text(F_MENU, "Hold A", bx + bw / 2, by + bh / 2, (Col){235, 60, 45}, 1);
        SDL_RenderSetClipRect(R, NULL);
    } else text(F_MENU, oc ? "Switch on" : "Start stress test", bx + bw / 2, by + bh / 2, C_TEXT, 1);
    int fy = foot_cy(), fx = 105;
    if (!show_hint) hint(&fx, fy, "A", oc ? "Switch on" : "Start test");
    hint(&fx, fy, "B", "Back");
}

static void draw_bench(void) {
    if (bench_demo_on()) { draw_demo(); return; }
    if (bench_view == 2 && !bench_running()) { draw_bench_graph(); return; }
    if (bench_view == 3 && !bench_running()) { draw_bench_hot(); return; }
    if (bench_view == 4 && !bench_running()) { draw_bench_extwarn(); return; }
    if (bench_view == 5 && !bench_running()) { draw_bench_set(); return; }
    static int top = 0; int bottom = 0;
    static char lab[64][32], val[64][48], f1[100], f2[100];
    const char *lp[64], *vp[64]; int dim[64] = {0};
    f1[0] = f2[0] = 0;
    int n = 0;
    if (bench_running()) {
        static const char *PH[9] = {"", "Resting", "CPU, one core", "CPU, all cores", "Memory", "Pause", "Full load", "Cooling down", "Saving"};
        snprintf(lab[n], 32, "Testing"); snprintf(val[n++], 48, "%s", bn.gm == 1 ? "CPU only" : bn.gm == 2 ? "Graphics" : bn.gm == 3 ? "Game" : PH[bn.phase]);
        snprintf(lab[n], 32, "Time left"); snprintf(val[n++], 48, "%d:%02d", bn.left / 60, bn.left % 60);
        snprintf(lab[n], 32, "Temperature"); bench_deg(val[n++], 48, bn.temp);
        snprintf(lab[n], 32, "Highest"); bench_deg(val[n++], 48, bn.tmax);
        snprintf(lab[n], 32, "CPU speed"); if (bn.mhz) snprintf(val[n++], 48, "%d MHz", bn.mhz); else snprintf(val[n++], 48, "n/a");
        { const BenchNow *now = bench_now(); snprintf(lab[n], 32, "GPU, RAM speed"); snprintf(val[n++], 48, "%d, %d MHz", now->gpu, now->ram); }
        snprintf(f1, sizeof f1, bn.phase == 7 ? "B skips cooling and keeps the result" : "Do not touch the console");
        list_ha = ""; list_hb = bn.phase == 7 ? "Skip" : "Cancel";
    } else if (bench_view) {
        int have_mark = 0, ref_lng = 0, ref_ver = 0;
        for (int j = 0; j < bn_nhist; j++) if (bench_mark[j]) { have_mark = 1; ref_lng = bn_hist[j].lng; ref_ver = bn_hist[j].ver; break; }
        int nominal = bench_listmax("scaling_available_frequencies");
        for (int i = 0; i < bn_nhist && n < 64; i++) {
            BenchRes *r = &bn_hist[i];
            if (have_mark && (r->lng != ref_lng || r->ver != ref_ver)) dim[n] = 2;   /* di un altro tipo: non si possono confrontare (dim 2 = ben spenta) */
            if (r->stop > 0) snprintf(lab[n], 32, "%s%s %s%s (%d)", bench_mark[i] ? "* " : "", r->mod ? "Mod" : "Orig", r->ver < 2 && r->lng ? "5 min" : r->lng == 4 ? "game" : r->lng == 3 ? "rocks" : r->lng == 2 ? "stress" : r->lng ? "standard" : "quick", r->perf ? " P" : "", r->stop);
            else snprintf(lab[n], 32, "%s%s %s%s", bench_mark[i] ? "* " : "", r->mod ? "Mod" : "Orig", r->ver < 2 && r->lng ? "5 min" : r->lng == 4 ? "game" : r->lng == 3 ? "rocks" : r->lng == 2 ? "stress" : r->lng ? "standard" : "quick", r->perf ? " P" : "");
            if (nominal && r->mhz > nominal) { char *par = strstr(lab[n], " ("); if (par) *par = 0; int l = (int)strlen(lab[n]); snprintf(lab[n] + l, 32 - l, " OC"); }   /* al posto della soglia di stop, che resta scritta in calce: insieme non ci stanno */
            char sc[20]; if (r->lng == 4) { if (r->score > 0) snprintf(sc, sizeof sc, "%d.%d fps", r->score / 10, r->score % 10); else snprintf(sc, sizeof sc, "--"); } else if (r->lng == 3) snprintf(sc, sizeof sc, "%d steps/s", r->score); else if (r->lng && r->ver >= 3) snprintf(sc, sizeof sc, "%d.%d fps", r->score / 10, r->score % 10); else snprintf(sc, sizeof sc, "%d", r->score);
            if (r->tmax >= 0) snprintf(val[n++], 48, "%s  %d C", sc, r->tmax); else snprintf(val[n++], 48, "%s", sc);
        }
        if (bn_nhist) {
            BenchRes *r = &bn_hist[bench_sel];
            if (r->lng == 4 && r->score <= 0) snprintf(f1, sizeof f1, "Stopped before the game part");
            else if (r->lng == 4 && r->stop > 0 && r->tstop < 125) snprintf(f1, sizeof f1, "%d C after %d:%02d, too short to rate", r->stop, r->tstop / 60, r->tstop % 60);   /* primo e ultimo minuto si sovrappongono */
            else if (r->lng == 4 && r->stop > 0) snprintf(f1, sizeof f1, "%d C after %d:%02d, stable %d%%", r->stop, r->tstop / 60, r->tstop % 60, 100 - r->drop);
            else if (r->lng == 4) snprintf(f1, sizeof f1, "CPU %d.%d, GFX %d.%d, stable %d%%", r->cpu1 / 10, r->cpu1 % 10, r->cpun / 10, r->cpun % 10, 100 - r->drop);
            else if (r->lng == 3) snprintf(f1, sizeof f1, "Physics %d steps/s, graphics %d.%d fps", r->cpu1, r->cpun / 10, r->cpun % 10);
            else if (r->lng) {
                char back[40] = "";
                if (r->rec >= 0) snprintf(back, sizeof back, ", cooled in %d:%02d", r->rec / 60, r->rec % 60);
                else if (r->rec == -1) snprintf(back, sizeof back, ", still +%d C", r->over);
                if (r->stop > 0 && r->tstop > 0) snprintf(f1, sizeof f1, "%d C after %d:%02d, slowed %d s, lost %d%%", r->stop, r->tstop / 60, r->tstop % 60, r->slow, r->drop);
                else if (r->stop > 0) snprintf(f1, sizeof f1, "Stopped at %d C. Slowed %d s, lost %d%%%s", r->stop, r->slow, r->drop, back);
                else snprintf(f1, sizeof f1, "Slowed %d s, lost %d%%%s", r->slow, r->drop, back);
            }
            else snprintf(f1, sizeof f1, "1 core %d - all %d - RAM %d", r->cpu1, r->cpun, r->ram);
            if (r->lng) snprintf(f2, sizeof f2, "T0 %d, avg %d, max %d C, %d MHz", r->t0, r->tavg, r->tmax, r->mhz);
            else snprintf(f2, sizeof f2, "T0 %d, max %d C, %d MHz", r->t0, r->tmax, r->mhz);

            { int nm = 0; for (int i = 0; i < bn_nhist; i++) nm += bench_mark[i];
              if (bench_msg[0]) snprintf(f1, sizeof f1, "%s", bench_msg);
              else if (nm && !bench_mark[bench_sel]) snprintf(f1, sizeof f1, "%d marked. A compares with them.", nm); }
        }
        list_ha = bn_nhist ? "Graph" : ""; list_hb = "Back";
    } else {
        snprintf(lab[n], 32, "Quick test"); snprintf(val[n++], 48, "30 seconds");
        snprintf(lab[n], 32, "Standard test"); snprintf(val[n++], 48, "5 minutes");
        snprintf(lab[n], 32, "Stress test"); snprintf(val[n++], 48, "up to 20 min");
        snprintf(lab[n], 32, "Game test"); snprintf(val[n++], 48, "about 7 minutes");
        snprintf(lab[n], 32, "Full set"); snprintf(val[n++], 48, "40 to 80 minutes");
        snprintf(lab[n], 32, "CPU mode"); snprintf(val[n++], 48, "%s", bench_perf ? "Performance" : "System");
        { int has = bench_has_boost(); dim[n] = !has; snprintf(lab[n], 32, "CPU overclock"); snprintf(val[n++], 48, "%s", !has ? "n/a" : bench_turbo_service() ? "Service" : bench_boost() == 1 ? "On" : "Off"); }
        snprintf(lab[n], 32, "Console case"); snprintf(val[n++], 48, "%s", bench_mod ? "Modded" : "Original");
        snprintf(lab[n], 32, "Results"); if (bn_nhist) snprintf(val[n++], 48, "%d", bn_nhist); else { dim[n] = 1; snprintf(val[n++], 48, "none"); }
        if (bn.err[0]) snprintf(f1, sizeof f1, "%s", bn.err);
        else if (bench_sel == 2) snprintf(f1, sizeof f1, "Extra cooling required: hold A to confirm");
        else if (bench_sel == 3) snprintf(f1, sizeof f1, "3D asteroids: CPU, graphics, 5 min game");
        else if (bench_sel == 4) snprintf(f1, sizeof f1, "Every mode, with pauses. Plug in the charger");
        else if (bench_sel == 5) snprintf(f1, sizeof f1, "Performance: only under load");
        else if (bench_sel == 6) snprintf(f1, sizeof f1, on_darkos ? ONLY_ZY : !bench_has_boost() ? "Not available on this kernel" : bench_turbo_service() ? "Turn it on or off in Frequencies" : "Off again after a reboot");
        else if (bench_sel == 7) snprintf(f1, sizeof f1, "Set Modded after changing the case");
        else if (bench_sel < 3) snprintf(f1, sizeof f1, "Same room and charger every time");
        const BenchNow *now = bench_now();
        if (now->gov[0]) snprintf(f2, sizeof f2, "%s, CPU %d, GPU %d, RAM %d MHz", now->gov, now->cpu, now->gpu, now->ram);
        if (bench_sel == 2 && !bn.err[0]) {   /* la soglia in cui rallenta si legge dal sistema: non e' uguale su tutte le console */
            char zp[80]; snprintf(zp, sizeof zp, "/sys/class/thermal/thermal_zone%d/trip_point_0_temp", bench_zone()); long trip = bench_rd(zp);
            if (trip > 0) snprintf(f2, sizeof f2, "Slows itself at %ld C, stops at %d C", trip / 1000, bench_stop_t);
            else snprintf(f2, sizeof f2, "Stops by itself at %d C", bench_stop_t);
        }
        list_ha = bench_sel >= 5 && bench_sel <= 7 ? "Change" : bench_sel == 8 ? "Open" : "Start"; list_hb = "Back";
    }
    for (int i = 0; i < n; i++) { lp[i] = lab[i]; vp[i] = val[i]; }
    list_f1 = f1[0] ? f1 : NULL; list_f2 = f2[0] ? f2 : NULL; list_keep = 1;
    if (bench_view == 1 && !bench_running() && bn_nhist) { float pf = bench_hold_pf(); list_bar = (int)(pf * 100 + 0.5f); list_bar_red = 1;
        { static char delbar[32]; int nm = 0; for (int i = 0; i < bn_nhist; i++) nm += bench_mark[i];
          list_bar_text = list_bar > 0 ? (nm > 1 ? (snprintf(delbar, sizeof delbar, "Hold to delete %d", nm), delbar) : "Hold to delete") : NULL; }
        list_hx = "Delete"; /* niente glifo Y qui: i valori in calce devono restare leggibili */ }
    else { list_bar = 0; list_bar_red = 0; list_bar_text = NULL; list_hx = NULL; list_hy = NULL; }
    char title[32]; snprintf(title, sizeof title, "%s", bench_view && !bench_running() ? "Results" : "Benchmark");
    if (set_step >= 0) snprintf(title, sizeof title, "Full set  %d of %d", set_step + 1, SET_N);
    if (bench_view && !bench_running() && bench_sel < bn_nhist) { time_t tw = (time_t)bn_hist[bench_sel].when; struct tm *tl = localtime(&tw); if (tl) strftime(title, sizeof title, "Results  %d/%m %H:%M", tl); }   /* quando e' stata fatta la prova scelta */
    list_panel(title, n, lp, vp, dim, bench_running() ? 0 : bench_sel, &top, &bottom);
    list_keep = 0; list_f1 = list_f2 = NULL; list_bar = 0; list_bar_red = 0; list_bar_text = NULL; list_hx = NULL; list_hy = NULL;
}

static void bench_delete_selected(void) {   /* cancella le prove marcate coi Y, o solo quella scelta se non c'e' nessuna marcatura */
    if (!bn_nhist || bench_sel < 0 || bench_sel >= bn_nhist) return;
    long del[64]; int ndel = 0, was_first = 0;
    for (int i = 0; i < bn_nhist; i++) if (bench_mark[i]) del[ndel++] = bn_hist[i].when;
    if (!ndel) del[ndel++] = bn_hist[bench_sel].when;
    for (int i = 0; i < ndel; i++) if (del[i] == bn_hist[0].when) was_first = 1;
    char p[400], tmp[400], line[200];
    snprintf(p, sizeof p, "%s/bench.csv", appdir);
    FILE *f = fopen(p, "r"); if (!f) return;
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *o = fopen(tmp, "w"); if (!o) { fclose(f); return; }
    while (fgets(line, sizeof line, f)) {
        long w; int drop = 0;
        if (sscanf(line, "%ld", &w) == 1) for (int i = 0; i < ndel; i++) if (w == del[i]) drop = 1;
        if (!drop) fputs(line, o);
    }
    fclose(f); fclose(o); rename(tmp, p); sync();
    for (int i = 0; i < ndel; i++) { snprintf(p, sizeof p, "%s/bench-%ld.csv", appdir, del[i]); remove(p); }
    if (was_first) { snprintf(p, sizeof p, "%s/bench-trace.csv", appdir); remove(p); }   /* l'ultima prova e' andata: niente grafico residuo sulla nuova prima */
    bench_load();
    if (bench_sel >= bn_nhist) bench_sel = bn_nhist ? bn_nhist - 1 : 0;
    if (!bn_nhist) { bench_view = 0; bench_sel = 8; }
}

static void bench_key(SDL_Keycode k, int repeat) {   /* B indietro / annulla, A sceglie */
    if (bench_running()) { if (k == SDLK_ESCAPE) bench_cancel(); return; }
    if (bench_view == 4) {   /* avviso esteso: A tenuto sul pulsante lo avvia (completa bench_poll) */
        if (k == SDLK_ESCAPE) { bench_view = 0; bench_hold_release(); }
        else if (k == SDLK_RETURN && !repeat && !bench_hold_t0) bench_hold_t0 = SDL_GetTicks();
        else if (k == SDLK_LEFT && bench_sel == 2) { if (bench_stop_t > 70) bench_stop_t -= 5; bench_hold_release(); }
        else if (k == SDLK_RIGHT && bench_sel == 2) { if (bench_stop_t < BENCH_STOP_T) bench_stop_t += 5; bench_hold_release(); }
        return;
    }
    if (bench_view == 5 && !bench_running()) {
        if (k == SDLK_ESCAPE) { set_end(); bench_view = 0; }
        else if (k == SDLK_RETURN && !repeat && set_step < 0) set_start();
        return;
    }
    if (bench_view == 3) { if (k == SDLK_RETURN || k == SDLK_ESCAPE) bench_view = 1; return; }
    if (bench_view == 2) {
        if (k == SDLK_ESCAPE) bench_view = 1;
        else if (k == SDLK_RETURN && !repeat && bench_ncmp > 0) bench_cmp_on = !bench_cmp_on;
        else if (k == SDLK_y && !repeat) {   /* tasto di lato (Y): Compare, torna ai risultati con questa prova gia' selezionata e marcata */
            bench_view = 1;
            int bad = 0;
            for (int j = 0; j < bn_nhist; j++) if (bench_mark[j] && (bn_hist[j].lng != bn_hist[bench_sel].lng || bn_hist[j].ver != bn_hist[bench_sel].ver)) bad = 1;
            if (bad) { memset(bench_mark, 0, sizeof bench_mark); snprintf(bench_msg, sizeof bench_msg, "Marks cleared: different test type."); }
            bench_mark[bench_sel] = 1;
        }
        else if (k == SDLK_x && !repeat) graph_clock = graph_clock == 0 ? 1 : graph_clock == 1 && trace_has_fps(&bn_tr[0]) ? 2 : 0;   /* tasto in alto (X): clock CPU, FPS, niente */
        return;
    }
    if (bench_view == 1 && k == SDLK_RETURN && !repeat && bn_nhist) { bench_open_graph(); return; }
    if (bench_view == 1 && k == SDLK_x && !repeat && bn_nhist && !bench_hold_t0) { bench_hold_t0 = SDL_GetTicks(); return; }   /* tasto in alto (X): tenuto si riempie di rosso, rilasciato si svuota (elimina) */
    if (bench_view == 1 && k == SDLK_y && !repeat && bn_nhist) {   /* tasto di lato (Y): marca/smarca la prova per il confronto (solo stesso tipo e versione) */
        int i = bench_sel;
        if (bench_mark[i]) bench_mark[i] = 0;
        else {
            int cnt = 0, bad = 0;
            for (int j = 0; j < bn_nhist; j++) if (bench_mark[j]) { cnt++; if (bn_hist[j].lng != bn_hist[i].lng || bn_hist[j].ver != bn_hist[i].ver) bad = 1; }
            if (bad) snprintf(bench_msg, sizeof bench_msg, "Only tests of the same type can be compared.");
            else if (cnt >= 4) snprintf(bench_msg, sizeof bench_msg, "Already 4 tests marked.");
            else bench_mark[i] = 1;
        }
        btver++; return;
    }
    int n = bench_view ? bn_nhist : 9; if (n < 1) n = 1;
    if (k == SDLK_UP) { bench_sel = (bench_sel + n - 1) % n; bn.err[0] = 0; if (bench_view == 1) bench_msg[0] = 0; }
    if (k == SDLK_DOWN) { bench_sel = (bench_sel + 1) % n; bn.err[0] = 0; if (bench_view == 1) bench_msg[0] = 0; }
    if (k == SDLK_ESCAPE) { if (bench_view) { bench_view = 0; bench_sel = 8; } else { page = P_MENU; tab = 1; tsel[1] = 3; } bn.err[0] = 0; }
    if (k == SDLK_RETURN && !repeat && !bench_view) {
        if (bench_sel == 2) { bench_view = 4; bn.err[0] = 0; }   /* esteso: prima l'avviso, si parte solo tenendo premuto */
        else if (bench_sel == 3) bench_start(4);   /* Game: parte subito */
        else if (bench_sel < 3) bench_start(bench_sel);
        else if (bench_sel == 4) { bench_view = 5; bn.err[0] = 0; }
        else if (bench_sel == 5) bench_perf = !bench_perf;
        else if (bench_sel == 6) { if (bench_turbo_service()) {} else if (bench_boost() == 1) bench_set_boost(0); else if (bench_has_boost()) { bench_view = 4; bn.err[0] = 0; } }   /* spegnere e' subito, accendere passa dall'avviso */
        else if (bench_sel == 7) bench_mod = !bench_mod;
        else if (bn_nhist) { bench_view = 1; bench_sel = 0; bn.err[0] = 0; }
    }
}
