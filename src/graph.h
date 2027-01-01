/* Toolbox: i pezzi comuni dei grafici (Benchmark, Sensors, Battery): riquadro, righe, scale, linee, buchi,
 * fascia in basso (clock e batteria) e barretta della carica. Il modello e' il grafico del Benchmark. */
#define GX0 100
#define GX1 589
#define GY0 136
#define GY1 336
#define CK0 (GY1 - 62)   /* fascia in basso: da CK0 a GY1 */
#define C_CHG ((Col){52, 199, 89})   /* il verde della carica: fisso, non cambia con il colore del tema */

static void bench_line(int x0, int y0, int x1, int y1, Col c, int thick) {
    SDL_SetRenderDrawColor(R, c.r, c.g, c.b, 255);
    for (int k = 0; k < thick; k++) SDL_RenderDrawLine(R, x0, y0 + k - thick / 2, x1, y1 + k - thick / 2);
}
static int graph_bot = GY1;   /* fondo del riquadro principale: si alza quando sotto c'e' la fascia */
static int graph_y(int v, int lo, int hi) { if (v < lo) v = lo; if (v > hi) v = hi; return graph_bot - (graph_bot - GY0) * (v - lo) / (hi - lo); }
static void graph_hline(int y) { SDL_SetRenderDrawColor(R, C_LINE.r, C_LINE.g, C_LINE.b, 255); SDL_Rect l = {GX0, y, GX1 - GX0, 1}; SDL_RenderFillRect(R, &l); }
static void graph_rows(void) { for (int g = 0; g < 3; g++) graph_hline(GY0 + (graph_bot - GY0) * g / 2); }
/* scala delle temperature: la soglia dei 70 resta sempre in vista; la riga di mezzo e' un numero tondo */
static void graph_scale(int min, int max, int *lo, int *hi) {
    int l = min / 5 * 5, h = max < 70 ? 70 : max; h = (h / 5 + 1) * 5; if ((h - l) % 10) l -= 5;
    *lo = l; *hi = h;
}
static void graph_grid(int lo, int hi) {
    graph_rows();
    char t[24];
    snprintf(t, sizeof t, "%d C", hi); text(F_TINY, t, GX0 - 10, GY0, C_SUB, 2);
    snprintf(t, sizeof t, "%d C", lo); text(F_TINY, t, GX0 - 10, graph_bot, C_SUB, 2);
    snprintf(t, sizeof t, "%d C", (lo + hi) / 2); text(F_TINY, t, GX0 - 10, (GY0 + graph_bot) / 2, C_SUB, 2);
}
static void graph_dash(int x0, int x1, int y) { for (int q = x0; q < x1; q += 12) bench_line(q, y, q + 6 < x1 ? q + 6 : x1, y, C_SUB, 2); }
static void graph_dot(int x, int y) { rrect(x - 5, y - 5, 10, 10, 5, C_PILL, 255); }

/* ---- asse del tempo "da quanto" (Sensors, Battery): a destra c'e' adesso ---- */
static int graph_ago_x(int age, int span) { return GX1 - (GX1 - GX0) * (age > span ? span : age) / span; }
static int graph_gap_limit(int span) { int g = span / 120 * 3; return g > 300 ? g : 300; }   /* oltre: la console era spenta */
static void graph_gap(int x0, int y0, int x1, int y1) {   /* console spenta: linea a tratti tra i due punti */
    int dx = x1 - x0, dy = y1 - y0, len = (int)sqrtf((float)(dx * dx + dy * dy)); if (len < 1) len = 1;
    for (int q = 0; q < len; q += 12) { int q2 = q + 6 < len ? q + 6 : len; bench_line(x0 + dx * q / len, y0 + dy * q / len, x0 + dx * q2 / len, y0 + dy * q2 / len, C_TEXT, 3); }
}
static void graph_no_data(int fx0, int y, int low) {   /* il registro comincia dopo l'inizio dell'asse; low: il tratteggio un pixel piu' giu' */
    if (fx0 - GX0 <= 24) return;
    graph_dash(GX0, fx0, y + low);
    if (fx0 - GX0 > 90) text(F_TINY, "no data", (GX0 + fx0) / 2, y - 14, C_SUB, 1);
}

/* ---- fascia in basso ---- */
static int graph_ck_y(int v, int lo, int hi) { if (v < lo) v = lo; if (v > hi) v = hi; return GY1 - (GY1 - CK0) * (v - lo) / (hi - lo); }
static void graph_band(void) { graph_hline(CK0); graph_hline(GY1); }
static void graph_ck_axis(int bot, int top, int unit) {   /* i MHz a destra; unit: "MHz" a sinistra */
    char q[12]; graph_band();
    snprintf(q, sizeof q, "%d", top); text(F_TINY, q, GX1 + 4, CK0, C_SUB, 0); snprintf(q, sizeof q, "%d", bot); text(F_TINY, q, GX1 + 4, GY1, C_SUB, 0);
    if (unit) text(F_TINY, "MHz", GX0 - 10, (CK0 + GY1) / 2, C_SUB, 2);
}
/* anche le velocita' in mezzo (1296), con la loro riga, se c'e' posto per il numero; seen parte da {top, bot}, ns da 2 */
static void graph_ck_level(int m, int bot, int top, int seen[4], int *ns) {
    if (m <= 0 || *ns >= 4) return;
    for (int j = 0; j < *ns; j++) if (abs(graph_ck_y(m, bot, top) - graph_ck_y(seen[j], bot, top)) < 15) return;
    seen[(*ns)++] = m; int y = graph_ck_y(m, bot, top); graph_hline(y);
    char q[12]; snprintf(q, sizeof q, "%d", m); text(F_TINY, q, GX1 + 4, y, C_SUB, 0);
}

/* ---- la carica: barretta verde sotto il grafico, col fulmine ---- */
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
static void graph_charge(const int *age, const int *chg, int n, int span) {   /* un buco nel registro interrompe la barretta */
    int from = -1, to = 0, lim = graph_gap_limit(span);
    for (int k = 1; k <= n; k++) {
        if (k < n && chg[k] && age[k - 1] - age[k] <= lim) { if (from < 0) from = graph_ago_x(age[k - 1], span); to = graph_ago_x(age[k], span); }
        else if (from >= 0) { sn_charge_mark(from, to, GY1 + 17); from = -1; }
    }
}
