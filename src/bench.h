/* Toolbox, pagina Benchmark: CPU (1 core e tutti), RAM, e temperatura/frequenza lette mentre gira.
 * Quick (30 s): punteggio. Standard (circa 5 min): riposo, tutti i core, raffreddamento. Extended (14-21 min): riposo finche' la
 * temperatura e' ferma, punteggio, pausa, 10 minuti di carico, rientro. Serve a confrontare la console prima e dopo una modifica.
 * Risultati in <appdir>/bench.csv; un campione al secondo di ogni prova in bench-<quando>.csv (e dell'ultima in bench-trace.csv).
 * Nel carico di Standard ed Extended gira la demo: grafica (tante figure trasparenti sovrapposte, a tutto schermo), calcolo sugli
 * altri core e copie in RAM; il punteggio e' la media dei fotogrammi al secondo (score = FPS * 10).
 * I punteggi valgono solo tra prove fatte con la stessa BENCH_VER e sulla stessa console (la scena segue la risoluzione dello schermo). */
#define BENCH_VER 3
#define BENCH_STOP_T 95   /* gradi: sopra, la prova si ferma (il kernel rallenta da 70/85, spegne a 115) */
#define BENCH_MAXCORE 16
#define BENCH_BLOCK 20000
#define BENCH_RAM (16 * 1024 * 1024)

typedef struct { long when; int ver, mod, lng, score, cpu1, cpun, ram, t0, tmin, tavg, tmax, fmin, slow, drop, perf, mhz, rec, over; } BenchRes;   /* lng: 0 quick, 1 standard, 2 extended; rec: secondi per tornare a partenza+2 (-1 non rientrata, -2 saltato); over: gradi ancora sopra */   /* temp: gradi (-1 = niente sensore); fmin MHz; slow: secondi sotto la frequenza massima; drop: calo % fine/inizio (Long) */
static struct { int phase, left, total, temp, tmax, mhz, stop; char err[80]; } bn;   /* phase: 0 ferma, 1 CPU un core, 2 tutti, 3 RAM, 4 finita */
static SDL_atomic_t bn_run, bn_quit, bn_skip;
static SDL_atomic_t bn_count[BENCH_MAXCORE], bn_frames;
static int bn_fps = 0;   /* fotogrammi al secondo di adesso, per 10 */
static SDL_Thread *bn_th = NULL;
static BenchRes bn_last, bn_hist[64];
static int bn_nhist = 0, bench_sel = 0, bench_view = 0, bench_mod = 0, bench_perf = 0;   /* view: 0 menu, 1 risultati */
static volatile unsigned bn_sink;
#define BENCH_SAMPLES 1800
typedef struct { int n; short sec[BENCH_SAMPLES], temp[BENCH_SAMPLES], mhz[BENCH_SAMPLES]; unsigned char phase[BENCH_SAMPLES]; } BenchTrace;
static BenchTrace bn_tr[2];   /* 0: la prova aperta, 1: quella di confronto */
static int bench_cmp = -1, bench_cmp_on = 0, graph_clock = 0;   /* graph_clock: X mostra il clock CPU nei grafici */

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

typedef struct { int zone, fmax; long tsum, tn; FILE *trace; Uint32 t_start, t_last; int load; long lsum, ln; } BenchCtx;   /* load: 1 mentre si carica la CPU (solo li' un clock basso vuol dire rallentare) */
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
        if (t >= BENCH_STOP_T) { snprintf(bn.err, sizeof bn.err, "Stopped: %d C is too hot.", t); SDL_AtomicSet(&bn_quit, 1); }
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
    bn_nhist = 0; FILE *f = fopen(p, "r"); if (!f) return;
    while (fgets(line, sizeof line, f)) {
        BenchRes r; r.perf = r.mhz = r.over = 0; r.rec = -2;   /* le righe delle prime versioni non hanno le ultime colonne */
        if (sscanf(line, "%ld,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", &r.when, &r.ver, &r.mod, &r.lng, &r.score, &r.cpu1, &r.cpun, &r.ram, &r.t0, &r.tmin, &r.tavg, &r.tmax, &r.fmin, &r.slow, &r.drop, &r.perf, &r.mhz, &r.rec, &r.over) < 15) continue;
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

static int bench_thread(void *u) {
    int kind = (int)(intptr_t)u, n = SDL_GetCPUCount(); if (n < 1) n = 1; if (n > BENCH_MAXCORE) n = BENCH_MAXCORE;
    BenchRes r; memset(&r, 0, sizeof r); r.ver = BENCH_VER; r.lng = kind; r.mod = bench_mod; r.tmin = r.tmax = -1; r.rec = -2; r.when = (long)time(NULL);
    BenchCtx c; memset(&c, 0, sizeof c); c.zone = bench_zone();
    long fm = bench_rd(BENCH_CPUFREQ "cpuinfo_max_freq"); c.fmax = fm > 0 ? (int)(fm / 1000) : 0;
    char p[400]; snprintf(p, sizeof p, "%s/bench-trace.csv", appdir); c.trace = fopen(p, "w"); if (c.trace) fprintf(c.trace, "seconds,phase,temp_c,mhz\n");
    c.t_start = c.t_last = SDL_GetTicks();
    bench_sample(&c, &r);
    char was[32]; bench_gov(was, sizeof was);   /* Performance: solo mentre si carica, a riposo e nel raffreddamento resta com'era */
    if (kind) bench_wait(&c, &r, kind == 2 ? 60 : 20, kind == 2 ? 180 : 20, -1, kind == 2);
    int base = bench_temp(c.zone); r.t0 = base;
    if (bench_perf && was[0]) bench_set_gov("performance");
    char used[32]; bench_gov(used, sizeof used); r.perf = !strcmp(used, "performance");
    if (kind != 1 && !SDL_AtomicGet(&bn_quit)) bench_score(&c, &r, n);
    if (kind == 2 && !SDL_AtomicGet(&bn_quit)) {
        if (bench_perf && was[0]) bench_set_gov(was);
        bn.phase = 5; bench_wait(&c, &r, 120, 120, -1, 0);
        if (bench_perf && was[0]) bench_set_gov("performance");
    }
    if (kind && !SDL_AtomicGet(&bn_quit)) {
        float head = 0, tail = 0; c.load = 1; c.lsum = c.ln = 0; r.slow = 0; r.fmin = 0; bn.phase = 6;
        int ms = (kind == 2 ? 600000 : 180000) / bench_div();
        bn.total = ms / 1000; bn.left = bn.total; float fps = bench_mix(&c, &r, n, ms, &head, &tail); c.load = 0;
        r.drop = head > 0 && tail > 0 && tail < head ? (int)((head - tail) * 100 / head + .5f) : 0;
        r.score = (int)(fps * 10 + .5f);
    }
    if (bench_perf && was[0]) bench_set_gov(was);
    if (!kind) r.score = (r.cpu1 + r.cpun) / 100 + r.ram / 10;
    r.tavg = c.ln ? (int)((c.lsum + c.ln / 2) / c.ln) : -1;
    if (kind && !SDL_AtomicGet(&bn_quit)) {   /* il carico e' finito: da qui B salta il raffreddamento e il risultato si salva lo stesso */
        bn.phase = 7;
        int max = kind == 2 ? 300 : 120, s = bench_wait(&c, &r, 0, max, base < 0 ? -1 : base + 2, 0);
        r.rec = base < 0 ? -2 : s; if (r.rec == -1 && bn.temp >= 0) r.over = bn.temp - base;
    }
    if (c.trace) fclose(c.trace);
    char tp[400], keep[400]; snprintf(tp, sizeof tp, "%s/bench-trace.csv", appdir); snprintf(keep, sizeof keep, "%s/bench-%ld.csv", appdir, r.when);
    if (!SDL_AtomicGet(&bn_quit) && !bn.err[0]) copy_file(tp, keep);
    if (!SDL_AtomicGet(&bn_quit) && !bn.err[0]) {   /* una prova interrotta non si salva: non si potrebbe confrontare */
        snprintf(p, sizeof p, "%s/bench.csv", appdir);
        FILE *f = fopen(p, "a");
        if (f) { fprintf(f, "%ld,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d\n", r.when, r.ver, r.mod, r.lng, r.score, r.cpu1, r.cpun, r.ram, r.t0, r.tmin, r.tavg, r.tmax, r.fmin, r.slow, r.drop, r.perf, r.mhz, r.rec, r.over); fclose(f); sync(); }
        else snprintf(bn.err, sizeof bn.err, "Could not save the result.");
    }
    bn_last = r; bn.phase = 8;
    return 0;
}

static int bench_running(void) { return bn_th != NULL; }
static void bench_start(int lng) {
    if (bn_th) return;
    memset(&bn, 0, sizeof bn); bn.temp = bn.tmax = -1; bn.phase = lng ? 1 : 2; bn.left = 0; SDL_AtomicSet(&bn_skip, 0);
    SDL_AtomicSet(&bn_quit, 0);
    bn_th = SDL_CreateThread(bench_thread, "benchctl", (void *)(intptr_t)lng);
    if (!bn_th) snprintf(bn.err, sizeof bn.err, "Could not start the test.");
}
static void bench_cancel(void) { if (bn_th) SDL_AtomicSet(bn.phase >= 7 ? &bn_skip : &bn_quit, 1); }
static int bench_poll(void) {   /* dal ciclo principale: 1 se la pagina va ridisegnata */
    static int seen_left = -1, seen_phase = -1;
    if (!bn_th) return 0;
    if (bn.phase == 8) {
        SDL_WaitThread(bn_th, NULL); bn_th = NULL; bench_load();
        if (SDL_AtomicGet(&bn_quit) && !bn.err[0]) snprintf(bn.err, sizeof bn.err, "Cancelled. Nothing was saved.");
        if (!bn.err[0]) { bench_view = 1; bench_sel = 0; }
        seen_left = seen_phase = -1; return 1;
    }
    if (bn.left != seen_left || bn.phase != seen_phase) { seen_left = bn.left; seen_phase = bn.phase; return 1; }
    return 0;
}

static int bench_trace_read(const char *name, BenchTrace *t) {
    char p[400], line[80]; snprintf(p, sizeof p, "%s/%s", appdir, name); t->n = 0;
    FILE *f = fopen(p, "r"); if (!f) return 0;
    while (t->n < BENCH_SAMPLES && fgets(line, sizeof line, f)) {
        int sec, ph, temp, mhz; if (sscanf(line, "%d,%d,%d,%d", &sec, &ph, &temp, &mhz) != 4 || temp < 0) continue;
        t->sec[t->n] = sec; t->phase[t->n] = ph; t->temp[t->n] = temp; t->mhz[t->n] = mhz; t->n++;
    }
    fclose(f); return t->n;
}
static void bench_trace_load(int i, BenchTrace *t) {
    char name[40]; snprintf(name, sizeof name, "bench-%ld.csv", bn_hist[i].when);
    if (!bench_trace_read(name, t) && i == 0) bench_trace_read("bench-trace.csv", t);   /* prove fatte prima: resta solo l'ultima */
}
static void bench_open_graph(void) {   /* confronto: la prova dello stesso tipo, meglio se con l'altra scocca */
    BenchRes *r = &bn_hist[bench_sel]; bench_trace_load(bench_sel, &bn_tr[0]);
    bench_cmp = -1; bench_cmp_on = 0;
    for (int pass = 0; pass < 2 && bench_cmp < 0; pass++)
        for (int i = 0; i < bn_nhist; i++) {
            BenchRes *o = &bn_hist[i];
            if (i == bench_sel || o->lng != r->lng || o->ver != r->ver || (!pass && o->mod == r->mod)) continue;
            bench_trace_load(i, &bn_tr[1]); if (bn_tr[1].n > 1) { bench_cmp = i; break; }
        }
    bench_view = 2;
}
/* i grafici delle temperature sono disegnati come quello della batteria (draw_battery_graph): stesso riquadro, stesse righe, linea spessa 3 */
#define GX0 100
#define GX1 589
#define GY0 136
#define GY1 336
static void bench_line(int x0, int y0, int x1, int y1, Col c, int thick) {
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
    for (int k = 0; k < thick; k++) SDL_RenderDrawLine(R, x0, y0 + k - thick / 2, x1, y1 + k - thick / 2);
}
static int graph_y(int v, int lo, int hi) { if (v < lo) v = lo; if (v > hi) v = hi; return GY1 - (GY1 - GY0) * (v - lo) / (hi - lo); }
static void graph_grid(int lo, int hi) {
    SDL_SetRenderDrawColor(R, C_LINE.r, C_LINE.g, C_LINE.b, 255);
    for (int g = 0; g < 3; g++) { SDL_Rect l = {GX0, GY0 + (GY1 - GY0) * g / 2, GX1 - GX0, 1}; SDL_RenderFillRect(R, &l); }
    char t[24];
    snprintf(t, sizeof t, "%d C", hi); text(F_TINY, t, GX0 - 10, GY0, C_SUB, 2);
    snprintf(t, sizeof t, "%d C", lo); text(F_TINY, t, GX0 - 10, GY1, C_SUB, 2);
    snprintf(t, sizeof t, "%d C", (lo + hi) / 2); text(F_TINY, t, GX0 - 10, (GY0 + GY1) / 2, C_SUB, 2);
}
static void graph_dash(int x0, int x1, int y) { for (int q = x0; q < x1; q += 12) bench_line(q, y, q + 6 < x1 ? q + 6 : x1, y, C_SUB, 2); }
static void bench_curve(const BenchTrace *t, int span, int lo, int hi, Col c, int thick) {
    for (int i = 1; i < t->n; i++)
        bench_line(GX0 + t->sec[i - 1] * (GX1 - GX0) / span, graph_y(t->temp[i - 1], lo, hi), GX0 + t->sec[i] * (GX1 - GX0) / span, graph_y(t->temp[i], lo, hi), c, thick);
}
static void draw_bench_graph(void) {
    BenchRes *r = &bn_hist[bench_sel]; BenchTrace *a = &bn_tr[0], *b = bench_cmp_on && bench_cmp >= 0 ? &bn_tr[1] : NULL;
    char s[100]; panel("Temperature graph");
    int cx = 320;
    if (a->n < 2) text(F_MENU, "No data for this test.", cx, 200, C_TEXT, 1);
    else {
        int span = 1, lo = 200, hi = 0, top = 0;
        const BenchTrace *tr[2] = {a, b};
        for (int k = 0; k < 2; k++) if (tr[k]) for (int i = 0; i < tr[k]->n; i++) {
            if (tr[k]->sec[i] > span) span = tr[k]->sec[i];
            if (tr[k]->temp[i] < lo) lo = tr[k]->temp[i];
            if (tr[k]->temp[i] > hi) hi = tr[k]->temp[i];
        }
        lo = lo / 5 * 5; if (hi < 70) hi = 70; hi = (hi / 5 + 1) * 5; if ((hi - lo) % 10) lo -= 5;   /* la soglia dei 70 resta sempre in vista; la riga di mezzo e' un numero tondo */
        if (graph_clock) for (int i = 0; i < a->n; i++) if (a->mhz[i] > top) top = a->mhz[i];
        const char *kind = r->ver < 2 && r->lng ? "5 min test" : r->lng == 2 ? "extended test" : r->lng ? "standard test" : "quick test";
        if (top) snprintf(s, sizeof s, "Temperature, %s, clock up to %d MHz", kind, top);
        else if (b) snprintf(s, sizeof s, "Thick %s, thin %s, %s", r->mod ? "Mod" : "Orig", bn_hist[bench_cmp].mod ? "Mod" : "Orig", kind);
        else snprintf(s, sizeof s, "Temperature, %s, %s", r->mod ? "Mod" : "Orig", kind);
        text(F_SMALL, s, cx, 110, C_SUB, 1);
        graph_grid(lo, hi);
        char zp[80]; snprintf(zp, sizeof zp, "/sys/class/thermal/thermal_zone%d/trip_point_0_temp", bench_zone()); long trip = bench_rd(zp) / 1000;
        if (trip > lo && trip < hi) graph_dash(GX0, GX1, graph_y((int)trip, lo, hi));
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
        if (top) for (int i = 1; i < a->n; i++) bench_line(GX0 + a->sec[i - 1] * (GX1 - GX0) / span, graph_y(a->mhz[i - 1], 0, top + 100), GX0 + a->sec[i] * (GX1 - GX0) / span, graph_y(a->mhz[i], 0, top + 100), C_PILL, 2);
        if (b) bench_curve(b, span, lo, hi, C_SUB, 1);
        bench_curve(a, span, lo, hi, C_TEXT, 3);
        rrect(GX0 + a->sec[a->n - 1] * (GX1 - GX0) / span - 5, graph_y(a->temp[a->n - 1], lo, hi) - 5, 10, 10, 5, C_PILL, 255);
        snprintf(s, sizeof s, "%d:%02d", span / 60, span % 60); text(F_TINY, s, GX1, GY1 + 36, C_SUB, 1);
    }
    int fy = foot_cy(), fx = 105;
    if (bench_cmp >= 0) hint(&fx, fy, "A", bench_cmp_on ? "Hide" : "Compare");
    if (a->n >= 2) hint(&fx, fy, "X", graph_clock ? "Hide clock" : "CPU clock");
    hint(&fx, fy, "B", "Back");
}

static void bench_deg(char *d, int n, int t) { if (t < 0) snprintf(d, n, "n/a"); else snprintf(d, n, "%d C", t); }

/* la scena della demo, disegnata da noi: posizioni che dipendono solo dal tempo, quindi sempre uguale a parita' di schermo */
#define DEMO_SPRITES 420
static SDL_Texture *demo_tex = NULL;
static int bench_demo_on(void) { return bn_th != NULL && bn.phase == 6; }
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
    int W = 0, H = 0; SDL_RenderSetLogicalSize(R, 0, 0); SDL_GetRendererOutputSize(R, &W, &H);
    if (!demo_tex) demo_make();
    SDL_SetRenderDrawColor(R, 12, 14, 22, 255); SDL_RenderClear(R);
    float t = SDL_GetTicks() / 1000.0f; int size = H / 4;
    for (int i = 0; demo_tex && i < DEMO_SPRITES; i++) {
        float a = i * 2.39996f, sp = .15f + (i % 17) * .021f, rad = (.08f + (i % 29) / 40.0f) * H;
        int s = size / 2 + (int)(size * (i % 11) / 10.0f);
        SDL_Rect d = {(int)(W / 2 + cosf(a + t * sp) * rad * W / H) - s / 2, (int)(H / 2 + sinf(a * 1.3f + t * sp * 1.7f) * rad) - s / 2, s, s};
        SDL_SetTextureColorMod(demo_tex, 90 + (i * 37) % 166, 90 + (i * 83) % 166, 90 + (i * 131) % 166);
        SDL_RenderCopyEx(R, demo_tex, NULL, &d, t * 40 * sp + i, NULL, SDL_FLIP_NONE);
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
    SDL_AtomicAdd(&bn_frames, 1);
}

static void draw_bench(void) {
    if (bench_demo_on()) { draw_demo(); return; }
    if (bench_view == 2 && !bench_running()) { draw_bench_graph(); return; }
    static int top = 0; int bottom = 0;
    static char lab[64][32], val[64][48], f1[100], f2[100];
    const char *lp[64], *vp[64]; int dim[64] = {0};
    f1[0] = f2[0] = 0;
    int n = 0;
    if (bench_running()) {
        static const char *PH[9] = {"", "Resting", "CPU, one core", "CPU, all cores", "Memory", "Pause", "Full load", "Cooling down", "Saving"};
        snprintf(lab[n], 32, "Testing"); snprintf(val[n++], 48, "%s", PH[bn.phase]);
        snprintf(lab[n], 32, "Time left"); snprintf(val[n++], 48, "%d:%02d", bn.left / 60, bn.left % 60);
        snprintf(lab[n], 32, "Temperature"); bench_deg(val[n++], 48, bn.temp);
        snprintf(lab[n], 32, "Highest"); bench_deg(val[n++], 48, bn.tmax);
        snprintf(lab[n], 32, "CPU speed"); if (bn.mhz) snprintf(val[n++], 48, "%d MHz", bn.mhz); else snprintf(val[n++], 48, "n/a");
        { const BenchNow *now = bench_now(); snprintf(lab[n], 32, "GPU, RAM speed"); snprintf(val[n++], 48, "%d, %d MHz", now->gpu, now->ram); }
        snprintf(f1, sizeof f1, bn.phase == 7 ? "B skips cooling and keeps the result" : "Do not touch the console");
        list_ha = ""; list_hb = bn.phase == 7 ? "Skip" : "Cancel";
    } else if (bench_view) {
        for (int i = 0; i < bn_nhist && n < 64; i++) {
            BenchRes *r = &bn_hist[i];
            snprintf(lab[n], 32, "%s %s%s", r->mod ? "Mod" : "Orig", r->ver < 2 && r->lng ? "5 min" : r->lng == 2 ? "extended" : r->lng ? "standard" : "quick", r->perf ? " P" : "");
            char sc[20]; if (r->lng && r->ver >= 3) snprintf(sc, sizeof sc, "%d.%d fps", r->score / 10, r->score % 10); else snprintf(sc, sizeof sc, "%d", r->score);
            if (r->tmax >= 0) snprintf(val[n++], 48, "%s  %d C", sc, r->tmax); else snprintf(val[n++], 48, "%s", sc);
        }
        if (bn_nhist) {
            BenchRes *r = &bn_hist[bench_sel];
            if (r->lng) {
                char back[40] = "";
                if (r->rec >= 0) snprintf(back, sizeof back, ", cooled in %d:%02d", r->rec / 60, r->rec % 60);
                else if (r->rec == -1) snprintf(back, sizeof back, ", still +%d C", r->over);
                snprintf(f1, sizeof f1, "Slowed %d s, lost %d%%%s", r->slow, r->drop, back);
            }
            else snprintf(f1, sizeof f1, "1 core %d, all %d, RAM %d MB/s", r->cpu1, r->cpun, r->ram);
            if (r->lng) snprintf(f2, sizeof f2, "Start %d, avg %d, max %d C, %d MHz", r->t0, r->tavg, r->tmax, r->mhz);
            else snprintf(f2, sizeof f2, "Start %d, max %d C, %d MHz", r->t0, r->tmax, r->mhz);
        }
        list_ha = bn_nhist ? "Graph" : ""; list_hb = "Back";
    } else {
        snprintf(lab[n], 32, "Quick test"); snprintf(val[n++], 48, "30 seconds");
        snprintf(lab[n], 32, "Standard test"); snprintf(val[n++], 48, "5 minutes");
        snprintf(lab[n], 32, "Extended test"); snprintf(val[n++], 48, "20 minutes");
        snprintf(lab[n], 32, "CPU mode"); snprintf(val[n++], 48, "%s", bench_perf ? "Performance" : "System");
        snprintf(lab[n], 32, "Console case"); snprintf(val[n++], 48, "%s", bench_mod ? "Modded" : "Original");
        snprintf(lab[n], 32, "Results"); if (bn_nhist) snprintf(val[n++], 48, "%d", bn_nhist); else { dim[n] = 1; snprintf(val[n++], 48, "none"); }
        if (bn.err[0]) snprintf(f1, sizeof f1, "%s", bn.err);
        else if (bench_sel == 2) snprintf(f1, sizeof f1, "Heavy: 10 minutes at full load");
        else if (bench_sel == 3) snprintf(f1, sizeof f1, "Performance: only under load");
        else if (bench_sel == 4) snprintf(f1, sizeof f1, "Set Modded after changing the case");
        else if (bench_sel < 3) snprintf(f1, sizeof f1, "Same room and charger every time");
        const BenchNow *now = bench_now();
        if (now->gov[0]) snprintf(f2, sizeof f2, "%s, CPU %d, GPU %d, RAM %d MHz", now->gov, now->cpu, now->gpu, now->ram);
        if (bench_sel == 2 && !bn.err[0]) {   /* la soglia in cui rallenta si legge dal sistema: non e' uguale su tutte le console */
            char zp[80]; snprintf(zp, sizeof zp, "/sys/class/thermal/thermal_zone%d/trip_point_0_temp", bench_zone()); long trip = bench_rd(zp);
            if (trip > 0) snprintf(f2, sizeof f2, "Slows itself at %ld C, stops at %d C", trip / 1000, BENCH_STOP_T);
            else snprintf(f2, sizeof f2, "Stops by itself at %d C", BENCH_STOP_T);
        }
        list_ha = bench_sel == 3 || bench_sel == 4 ? "Change" : bench_sel == 5 ? "Open" : "Start"; list_hb = "Back";
    }
    for (int i = 0; i < n; i++) { lp[i] = lab[i]; vp[i] = val[i]; }
    list_f1 = f1[0] ? f1 : NULL; list_f2 = f2[0] ? f2 : NULL; list_keep = 1;
    list_panel(bench_view && !bench_running() ? "Results" : "Benchmark", n, lp, vp, dim, bench_running() ? 0 : bench_sel, &top, &bottom);
    list_keep = 0; list_f1 = list_f2 = NULL;
}

static void bench_key(SDL_Keycode k, int repeat) {   /* B indietro / annulla, A sceglie */
    if (bench_running()) { if (k == SDLK_ESCAPE) bench_cancel(); return; }
    if (bench_view == 2) {
        if (k == SDLK_ESCAPE) bench_view = 1;
        else if (k == SDLK_RETURN && !repeat && bench_cmp >= 0) bench_cmp_on = !bench_cmp_on;
        else if (k == SDLK_x && !repeat) graph_clock = !graph_clock;
        return;
    }
    if (bench_view == 1 && k == SDLK_RETURN && !repeat && bn_nhist) { bench_open_graph(); return; }
    int n = bench_view ? bn_nhist : 6; if (n < 1) n = 1;
    if (k == SDLK_UP) { bench_sel = (bench_sel + n - 1) % n; bn.err[0] = 0; }
    if (k == SDLK_DOWN) { bench_sel = (bench_sel + 1) % n; bn.err[0] = 0; }
    if (k == SDLK_ESCAPE) { if (bench_view) { bench_view = 0; bench_sel = 5; } else { page = P_MENU; tab = 1; tsel[1] = 3; } bn.err[0] = 0; }
    if (k == SDLK_RETURN && !repeat && !bench_view) {
        if (bench_sel < 3) bench_start(bench_sel);
        else if (bench_sel == 3) bench_perf = !bench_perf;
        else if (bench_sel == 4) bench_mod = !bench_mod;
        else if (bn_nhist) { bench_view = 1; bench_sel = 0; bn.err[0] = 0; }
    }
}
