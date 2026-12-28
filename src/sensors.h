/* Toolbox, pagina Sensors: temperature e clock di adesso, grafico del registro (thermals.sh) e acceso/spento del servizio.
 * Usa le letture e le righe del benchmark (bench.h). TOOLBOX_PAGE=sensors, TOOLBOX_SENSORS=graph per le immagini di prova. */
#define SN_MAX 1500
static int sn_sel = 0, sn_ask = 0, sn_graph = 0, sn_range = 0, sn_n = 0;   /* ask: 1 installa, 2 spegni */
static int sn_age[SN_MAX], sn_c[SN_MAX], sn_g[SN_MAX], sn_f[SN_MAX];
static char sn_msg[120];
static Uint32 sn_last = 0;
static const char *SN_RN[4] = {"1 h", "6 h", "12 h", "24 h"}; static const int SN_SEC[4] = {3600, 21600, 43200, 86400};

static char sn_dir[300];   /* la cartella del registro la dice lo script: ogni console ha la sua */
static int sn_script(const char *act, char *out, int n) {
    char cmd[400]; snprintf(cmd, sizeof cmd, "sh '%s/thermals.sh' %s 2>&1", appdir, act);
    FILE *f = popen(cmd, "r"); if (!f) return -1;
    size_t k = fread(out, 1, n - 1, f); out[k] = 0; int r = pclose(f); return r == -1 ? -1 : (r >> 8) & 255;
}
static int sn_has_log = 0;
static void sn_status(void) {   /* all'ingresso e dopo un cambio: chiede allo script, che dice anche dove sta il registro */
    char o[500]; if (sn_script("status", o, sizeof o) != 0) { sn_inst = sn_run = 0; return; }
    sn_inst = strstr(o, "installed=yes") != NULL; sn_run = strstr(o, "running=yes") != NULL;
    char *d = strstr(o, "dir="); if (d) { snprintf(sn_dir, sizeof sn_dir, "%s", d + 4); char *nl = strchr(sn_dir, '\n'); if (nl) *nl = 0; }
}
static void sn_check(void) {   /* mentre la pagina e' aperta: solo file, senza lanciare uno script (farebbe scattare l'interfaccia) */
    char p[360]; const char *e = getenv("TH_PID"); int pid = 0;
    FILE *f = fopen(e && e[0] ? e : "/tmp/toolbox-thermals.pid", "r"); if (f) { if (fscanf(f, "%d", &pid) != 1) pid = 0; fclose(f); }
    sn_run = pid > 0 && kill(pid, 0) == 0;
    snprintf(p, sizeof p, "%s/thermals.sh", sn_dir); sn_inst = access(p, R_OK) == 0;
    snprintf(p, sizeof p, "%s/thermals.csv", sn_dir); sn_has_log = access(p, R_OK) == 0;
}
static void sn_enter(void) { sn_sel = sn_ask = sn_graph = 0; sn_msg[0] = 0; sn_last = 0; sn_status(); sn_check(); }
static void sn_action(void) {   /* dopo A tenuto */
    char o[200]; int rc = sn_script(sn_ask == 2 ? "remove" : "install", o, sizeof o); char *nl = strchr(o, '\n'); if (nl) *nl = 0;
    if (rc == 0) snprintf(sn_msg, sizeof sn_msg, sn_ask == 2 ? "Turned off. The data stays." : strstr(o, "boot=no") ? "Running, but not at startup." : "Installed. It starts with the console.");
    else snprintf(sn_msg, sizeof sn_msg, "%s", o);
    sn_ask = 0; sn_status();
}
static int sn_temp_of(const char *kind) {   /* gradi, -1 se la console non ha quella zona */
    for (int i = 0; i < 8; i++) {
        char p[300], t[40] = ""; snprintf(p, sizeof p, "%s/sys/class/thermal/thermal_zone%d/type", sysroot(), i);
        FILE *f = fopen(p, "r"); if (!f) continue;
        if (fscanf(f, "%39s", t) != 1) t[0] = 0; fclose(f);
        if (strstr(t, kind)) return bench_temp(i);
    }
    return -1;
}
static int sn_lo = 0, sn_hi = 0;   /* minimo e massimo di TUTTO il registro: la scala non cambia con l'intervallo scelto, come nella batteria */
/* la batteria viene dal registro di Pulso 36 (quello della pagina Battery): percentuale e se stava caricando. Vista 2 del grafico */
static int sn_view = 0, sn_bn = 0, sn_bage[SN_MAX], sn_bpct[SN_MAX], sn_bchg[SN_MAX];
static void sn_load_battery(void) {
    char p[700], line[220], dir[300] = "", a[64] = "", b[64] = ""; sn_bn = 0;
    snprintf(p, sizeof p, "%s/../pulso36/registro.conf", sn_dir); FILE *f = fopen(p, "r"); if (!f) return;
    while (fgets(line, sizeof line, f)) if (!strncmp(line, "DIR=", 4)) { line[strcspn(line, "\r\n")] = 0; snprintf(dir, sizeof dir, "%s", line + 4); }
    fclose(f); if (!dir[0]) return;
    DIR *d = opendir(dir); if (!d) return; struct dirent *e;   /* gli ultimi due mesi: l'intervallo puo' passare il cambio di mese */
    while ((e = readdir(d))) { const char *n = e->d_name; if (strncmp(n, "registro-", 9) || !strstr(n, ".csv")) continue;
        if (strcmp(n, b) > 0) { snprintf(a, sizeof a, "%s", b); snprintf(b, sizeof b, "%.63s", n); } else if (strcmp(n, a) > 0) snprintf(a, sizeof a, "%.63s", n); }
    closedir(d);
    time_t now = time(NULL), from = now - SN_SEC[sn_range]; char cut[24]; strftime(cut, sizeof cut, "%Y-%m-%d %H:%M:%S", localtime(&from));
    const char *files[2] = {a, b};
    for (int k = 0; k < 2; k++) {
        if (!files[k][0]) continue; snprintf(p, sizeof p, "%s/%s", dir, files[k]); f = fopen(p, "r"); if (!f) continue;
        while (fgets(line, sizeof line, f)) {
            if (line[0] != '2' || strncmp(line, cut, 19) < 0) continue;
            struct tm t; memset(&t, 0, sizeof t); int pct, mv, ma, ch; char st[24];
            if (sscanf(line, "%d-%d-%d %d:%d:%d,%23[^,],%d,%d,%d,%d", &t.tm_year, &t.tm_mon, &t.tm_mday, &t.tm_hour, &t.tm_min, &t.tm_sec, st, &pct, &mv, &ma, &ch) != 11) continue;
            t.tm_year -= 1900; t.tm_mon -= 1; t.tm_isdst = -1; long age = (long)(now - mktime(&t)); if (age < 0 || age > SN_SEC[sn_range]) continue;
            if (sn_bn == SN_MAX) { memmove(sn_bage, sn_bage + 1, (SN_MAX - 1) * sizeof(int)); memmove(sn_bpct, sn_bpct + 1, (SN_MAX - 1) * sizeof(int)); memmove(sn_bchg, sn_bchg + 1, (SN_MAX - 1) * sizeof(int)); sn_bn--; }
            sn_bage[sn_bn] = (int)age; sn_bpct[sn_bn] = pct; sn_bchg[sn_bn] = ch == 1 && ma > 0; sn_bn++;   /* lo stato del sistema a volte e' sbagliato: conta la corrente */
        }
        fclose(f);
    }
}
static void sn_load(void) {   /* le righe del registro che stanno nell'intervallo scelto */
    sn_load_battery(); if (sn_view == 2 && sn_bn < 2) sn_view = 0;
    char p[340], line[100]; snprintf(p, sizeof p, "%s/thermals.csv", sn_dir); sn_n = 0; sn_lo = 200; sn_hi = 0;
    FILE *f = fopen(p, "r"); if (!f) return;
    long now = (long)time(NULL); int span = SN_SEC[sn_range];
    while (fgets(line, sizeof line, f)) {
        long when; int c, g, mhz; if (sscanf(line, "%ld,%d,%d,%d", &when, &c, &g, &mhz) != 4) continue;
        { int v[2] = {c, g}; for (int k = 0; k < 2; k++) if (v[k] >= 0) { int t = (v[k] + 500) / 1000; if (t < sn_lo) sn_lo = t; if (t > sn_hi) sn_hi = t; } }
        long age = now - when; if (age < 0 || age > span) continue;
        if (sn_n == SN_MAX) { memmove(sn_age, sn_age + 1, (SN_MAX - 1) * sizeof(int)); memmove(sn_c, sn_c + 1, (SN_MAX - 1) * sizeof(int)); memmove(sn_g, sn_g + 1, (SN_MAX - 1) * sizeof(int)); memmove(sn_f, sn_f + 1, (SN_MAX - 1) * sizeof(int)); sn_n--; }
        sn_f[sn_n] = mhz; sn_age[sn_n] = (int)age; sn_c[sn_n] = c < 0 ? -1 : (c + 500) / 1000; sn_g[sn_n] = g < 0 ? -1 : (g + 500) / 1000; sn_n++;
    }
    fclose(f);
}
static int sn_poll(void) {   /* dal ciclo principale: ogni 2 s valori e stato nuovi */
    if (page != P_SENSORS && page != P_SERVICES) return 0;
    Uint32 n = SDL_GetTicks(); if (sn_last && n - sn_last < 2000) return 0; sn_last = n;
    sn_check(); { static Uint32 at = 0; if (sn_graph && (!at || n - at >= 10000)) { at = n; sn_load(); } }
    return 1;
}

#define C_CHG ((Col){52, 199, 89})   /* il verde della carica: fisso, non cambia con il colore del tema */
static void sn_bolt(int cx, int cy, Col c) {   /* la sagoma classica del fulmine, alta 26, riempita riga per riga */
    static const float P[6][2] = {{3, -13}, {-9, 3}, {-1, 3}, {-3, 13}, {9, -3}, {1, -3}};
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
    for (int y = -13; y < 13; y++) {
        float yy = y + .5f, x[6]; int n = 0;
        for (int i = 0; i < 6; i++) { const float *u = P[i], *v = P[(i + 1) % 6]; if ((u[1] <= yy) != (v[1] <= yy)) x[n++] = u[0] + (v[0] - u[0]) * (yy - u[1]) / (v[1] - u[1]); }
        if (n == 2) SDL_RenderDrawLine(R, cx + (int)floorf((x[0] < x[1] ? x[0] : x[1]) + .5f), cy + y, cx + (int)floorf((x[0] > x[1] ? x[0] : x[1]) - .5f), cy + y);
    }
}
static void sn_charge_mark(int x0, int x1, int y) {   /* un tratto in carica: barretta arrotondata, col fulmine al centro se ci sta */
    if (x1 - x0 < 8) x1 = x0 + 8;
    rrect(x0, y - 4, x1 - x0, 8, 4, C_CHG, 255);   /* cicciotta e tonda, come su iPhone */
    if (x1 - x0 < 44) return;
    int cx = (x0 + x1) / 2;
    for (int dx = -5; dx <= 5; dx++) for (int dy = -2; dy <= 2; dy++) sn_bolt(cx + dx, y + dy, C_PANEL);   /* stacco dalla barretta: senza, la forma si perde */
    sn_bolt(cx, y, C_CHG);
}
/* legenda centrata sopra il grafico: un trattino del colore e dello spessore della linea, poi il nome */
static void sn_legend(int n, const char **name, const Col *col, const int *thick) {
    int w[4], tot = 0; for (int i = 0; i < n; i++) { TTF_SizeUTF8(F_SMALL, name[i], &w[i], NULL); tot += 24 + 8 + w[i] + (i ? 24 : 0); }
    int x = 320 - tot / 2;
    for (int i = 0; i < n; i++) { rrect(x, 110 - thick[i] / 2 - 1, 24, thick[i] + 1, 1, col[i], 255); x += 32; text(F_SMALL, name[i], x, 110, C_SOFT, 0); x += w[i] + 24; }
}
static void draw_sensors_graph(void) {
    static const char *RL[4] = {"last hour", "last 6 hours", "last 12 hours", "last 24 hours"};
    char s[100]; panel("Temperature graph");
    int cx = 320, span = SN_SEC[sn_range];
    if (sn_n < 2) { text(F_MENU, sn_run ? "Loading..." : "No data yet.", cx, 200, C_TEXT, 1); text(F_SMALL, sn_run ? "One point a minute." : "Turn on the log first.", cx, 240, C_SUB, 1); }
    else {
        int lo = sn_lo / 5 * 5, hi = (sn_hi / 5 + 1) * 5, top = 0;
        if (hi - lo < 20) hi = lo + 20; if ((hi - lo) % 10) hi += 5;
        if (sn_view == 1) for (int i = 0; i < sn_n; i++) if (sn_f[i] > top) top = sn_f[i];
        {   /* cosa e' cosa: la legenda dice le linee di questa vista, l'intervallo sta nei tasti in basso */
            static char l2[40]; const char *nm[3] = {"CPU", "GPU", l2}; Col col[3] = {C_TEXT, C_SUB, C_PILL}; int th[3] = {3, 1, 3}, n = 2;
            if (top) { snprintf(l2, sizeof l2, "Clock, max %d MHz", top); n = 3; }
            else if (sn_view == 2 && sn_bn) { snprintf(l2, sizeof l2, "Battery %d%%", sn_bpct[sn_bn - 1]); col[2] = C_CHG; n = 3; }
            sn_legend(n, nm, col, th);
        }
        graph_grid(lo, hi);
        int fx0 = GX1 - (GX1 - GX0) * sn_age[0] / span;
        if (fx0 - GX0 > 24) {   /* il registro comincia dopo l'inizio dell'asse: tratteggio e "no data" */
            int y = graph_y(sn_c[0], lo, hi); graph_dash(GX0, fx0, y);
            if (fx0 - GX0 > 90) text(F_TINY, "no data", (GX0 + fx0) / 2, y - 14, C_SUB, 1);
        }
        int lx = 0, ly = 0, lg = 0, lf = 0;
        for (int i = 0; i < sn_n; i++) {   /* l'asse x e' il tempo: i buchi (console spenta) restano tratteggiati */
            int x = GX1 - (GX1 - GX0) * sn_age[i] / span, y = graph_y(sn_c[i], lo, hi), yg = graph_y(sn_g[i], lo, hi), yf = top ? graph_y(sn_f[i], 0, top + 100) : 0;
            int gap = i && sn_age[i - 1] - sn_age[i] > (span / 120 * 3 > 300 ? span / 120 * 3 : 300);
            if (i && gap) {
                int dx = x - lx, dy = y - ly, len = (int)sqrtf((float)(dx * dx + dy * dy)); if (len < 1) len = 1;
                for (int q = 0; q < len; q += 12) { int q2 = q + 6 < len ? q + 6 : len; bench_line(lx + dx * q / len, ly + dy * q / len, lx + dx * q2 / len, ly + dy * q2 / len, C_TEXT, 3); }
            } else if (i) {
                if (top) bench_line(lx, lf, x, yf, C_PILL, 2);
                if (sn_g[i] >= 0 && sn_g[i - 1] >= 0) bench_line(lx, lg, x, yg, C_SUB, 1);
                bench_line(lx, ly, x, y, C_TEXT, 3);
            }
            lx = x; ly = y; lg = yg; lf = yf;
        }
        if (sn_view == 2 && sn_bn) {   /* percentuale sulla sua scala 0-100, scritta a destra in verde; in carica: barretta col fulmine */
            text(F_TINY, "100%", GX1 + 6, GY0, C_CHG, 0); text(F_TINY, "50%", GX1 + 6, (GY0 + GY1) / 2, C_CHG, 0); text(F_TINY, "0%", GX1 + 6, GY1, C_CHG, 0);
            int from = -1, to = -1;
            for (int i = 1; i <= sn_bn; i++) {
                int gap = i == sn_bn || sn_bage[i - 1] - sn_bage[i] > (span / 120 * 3 > 300 ? span / 120 * 3 : 300);
                int x0 = GX1 - (GX1 - GX0) * sn_bage[i - 1] / span, x1 = gap ? x0 : GX1 - (GX1 - GX0) * sn_bage[i] / span;
                if (!gap) bench_line(x0, graph_y(sn_bpct[i - 1], 0, 100), x1, graph_y(sn_bpct[i], 0, 100), C_CHG, 3);
                if (!gap && sn_bchg[i]) { if (from < 0) from = x0; to = x1; }
                else if (from >= 0) { sn_charge_mark(from, to, GY1 + 17); from = -1; }
            }
        }
        rrect(lx - 5, ly - 5, 10, 10, 5, C_PILL, 255);
        snprintf(s, sizeof s, "-%d h", span / 3600); text(F_TINY, s, GX0, GY1 + 36, C_SUB, 1); text(F_TINY, "now", GX1, GY1 + 36, C_SUB, 1);
    }
    int fy = foot_cy(), fx = 105;
    hint(&fx, fy, "< >", "Time range"); if (sn_n >= 2) hint(&fx, fy, "X", sn_view == 0 ? "CPU clock" : sn_view == 1 && sn_bn >= 2 ? "Battery" : "Hide"); hint(&fx, fy, "B", "Back");
}

static void draw_sensors(void) {
    if (sn_graph) { draw_sensors_graph(); return; }
    static int top = 0; int bottom = 0;
    static char val[6][40]; const char *lab[6] = {"Temperature", "CPU", "GPU", "RAM", "Graph", "Log"}, *vp[6]; int dim[6] = {0}, dots[6] = {0};
    const BenchNow *now = bench_now(); int has = sn_has_log;
    if (now->temp < 0) snprintf(val[0], 40, "n/a"); else if (now->gtemp < 0) snprintf(val[0], 40, "%d C", now->temp); else snprintf(val[0], 40, "CPU %d, GPU %d C", now->temp, now->gtemp);
    bench_mhz(val[1], 40, now->cpu); if (now->cpu && now->gov[0]) snprintf(val[1], 40, "%d MHz, %s", now->cpu, now->gov);
    bench_mhz(val[2], 40, now->gpu); bench_mhz(val[3], 40, now->ram); dim[2] = !now->gpu; dim[3] = !now->ram;
    snprintf(val[4], 40, "%s", has ? "Open" : "no data"); dim[4] = !has;
    snprintf(val[5], 40, "%s", !sn_inst ? "Not installed" : sn_run ? "Running" : "Stopped"); dots[5] = !sn_inst ? SV_NONE : sn_run ? SV_GREEN : SV_RED;
    for (int i = 0; i < 6; i++) vp[i] = val[i];
    const char *act = sn_sel == 5 ? (sn_inst ? "Turn off" : "Install") : sn_sel == 4 && has ? "Open" : "";
    list_keep = 1; list_dots = dots; list_bar = aprog;
    if (sn_ask) { list_f1 = sn_ask == 2 ? "Hold A to turn it off" : "Hold A to install"; list_f2 = "One reading a minute"; list_ha = "Hold"; list_hb = "Cancel"; }
    else { list_f1 = sn_msg[0] ? sn_msg : NULL; list_f2 = NULL; list_ha = act; list_hb = "Back"; }
    list_panel("Sensors", 6, lab, vp, dim, sn_sel, &top, &bottom);
    list_keep = 0; list_dots = NULL; list_bar = 0; list_f1 = list_f2 = NULL;
}

static void sensors_key(SDL_Keycode k, int repeat, Uint32 *adown) {
    if (sn_ask) {
        if (k == SDLK_ESCAPE) { sn_ask = 0; *adown = 0; aprog = 0; }
        else if (k == SDLK_RETURN && !repeat) *adown = SDL_GetTicks();
        return;
    }
    if (sn_graph) {
        if (k == SDLK_ESCAPE) sn_graph = 0;
        else if (k == SDLK_x && !repeat) { sn_view = (sn_view + 1) % (sn_bn >= 2 ? 3 : 2); }
        else if (k == SDLK_LEFT || k == SDLK_PAGEUP) { sn_range = (sn_range + 3) % 4; sn_load(); }
        else if (k == SDLK_RIGHT || k == SDLK_PAGEDOWN) { sn_range = (sn_range + 1) % 4; sn_load(); }
        return;
    }
    if (k == SDLK_UP) { sn_sel = (sn_sel + 5) % 6; sn_msg[0] = 0; }
    if (k == SDLK_DOWN) { sn_sel = (sn_sel + 1) % 6; sn_msg[0] = 0; }
    if (k == SDLK_ESCAPE) { page = P_MENU; tsel[0] = 3; sn_msg[0] = 0; }
    if (k == SDLK_RETURN && !repeat) {
        if (sn_sel == 4) { sn_graph = 1; sn_range = 0; sn_view = 0; sn_load(); }
        else if (sn_sel == 5) { sn_ask = sn_inst ? 2 : 1; *adown = 0; sn_msg[0] = 0; }
    }
}
