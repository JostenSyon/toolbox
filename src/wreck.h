/* Portaerei del volo libero: ha un posto fisso nello spazio (ci si avvicina e la si sorvola) e quando esplode i pezzi restano li'.
 * Disegno nostro, a blocchi corti (cosi' l'ordine dal lontano al vicino funziona senza z-buffer), con torrette e antenne. */
#define CV_PIECES 360
#define CV_QUADS 2200
#define CV_TRIS 4500
#define CV_S 3.2f
typedef struct { float c[3], e, v[3], w[2], bias; int first, count; } CvPiece;   /* e: mezzo ingombro; le sue facce sono cm_q[first..] */
typedef struct { float p[4][3], uv[4][2], shade; Uint8 col, cap; } CvQuad;   /* cap: taglio interno, si vede solo quando la nave si rompe */
typedef struct { float key, p[3][2], uv[3][2]; SDL_Color c; Uint8 hull; } CvTri;
static struct { int on, npc, nq, ntri, hits; float o[3], psi, boom, s, sy; } cv;   /* boom: secondi dall'esplosione, < 0 = intera */
static CvPiece cv_pc[CV_PIECES];
static float cv_half[CV_PIECES][3], cv_off[CV_PIECES][3], cv_offv[CV_PIECES][3];   /* ingombro di ogni pezzo; quanto l'ha spostato la navicella */
static CvQuad cm_q[CV_QUADS];
static CvTri cv_tri[CV_TRIS];
static int cv_hull = 1;   /* le facce che si stanno aggiungendo sono della portaerei (i colpi contano solo li') */
static Uint32 cm_rng;

/* ---- la forma (una sola, per la prova e per il volo): x verso prua, y in giu', z di lato ---- */
static void cm_begin(float x, float y, float z, float e, float bias) {
    CvPiece *p = &cv_pc[cv.npc];
    p->c[0] = x; p->c[1] = y; p->c[2] = z; p->e = e; p->bias = bias; p->first = cv.nq; p->count = 0;
    float d = sqrtf(x * x + y * y * 4 + z * z) + 1, sp = .5f + gm_rand(&cm_rng) * 1.6f;
    for (int i = 0; i < 3; i++) p->v[i] = p->c[i] / d * sp + (gm_rand(&cm_rng) - .5f) * 1.1f;
    for (int i = 0; i < 2; i++) p->w[i] = (gm_rand(&cm_rng) - .5f) * .9f;
    memset(cv_half[cv.npc], 0, sizeof cv_half[0]);
    if (cv.npc < CV_PIECES - 1) cv.npc++;
}
static void cm_quad(const float *a, const float *b, const float *c, const float *d, int col, float shade, int cap) {
    if (cv.nq >= CV_QUADS) return;
    CvQuad *q = &cm_q[cv.nq++];
    memcpy(q->p[0], a, sizeof q->p[0]); memcpy(q->p[1], b, sizeof q->p[0]); memcpy(q->p[2], c, sizeof q->p[0]); memcpy(q->p[3], d, sizeof q->p[0]);
    q->col = (Uint8)col; q->shade = shade; q->cap = (Uint8)cap; cv_pc[cv.npc - 1].count++;
    for (int i = 0; i < 4; i++) for (int j = 0; j < 3; j++) { float h = fabsf(q->p[i][j] - cv_pc[cv.npc - 1].c[j]); if (h > cv_half[cv.npc - 1][j]) cv_half[cv.npc - 1][j] = h; }
    {   /* lamiere: proiezione piana; il riquadro copre 6 unita' della nave */
        const float *v[4] = {a, b, c, d};
        float nx = fabsf((b[1] - a[1]) * (d[2] - a[2]) - (b[2] - a[2]) * (d[1] - a[1])), ny = fabsf((b[2] - a[2]) * (d[0] - a[0]) - (b[0] - a[0]) * (d[2] - a[2])), nz = fabsf((b[0] - a[0]) * (d[1] - a[1]) - (b[1] - a[1]) * (d[0] - a[0]));
        int iu = nx > ny && nx > nz ? 2 : 0, iv = iu == 2 ? 1 : ny > nz ? 2 : 1;
        float u0 = a[iu] - floorf(a[iu] / 3) * 3, v0 = a[iv] - floorf(a[iv] / 3) * 3;
        for (int i = 0; i < 4; i++) {
            float u = (u0 + v[i][iu] - a[iu] + .02f) / 6, w = (v0 + v[i][iv] - a[iv] + .02f) / 6;
            u = u < 0 ? 0 : u > 1 ? 1 : u; w = w < 0 ? 0 : w > 1 ? 1 : w;
            q->uv[i][0] = (258 + u * 251) / 512; q->uv[i][1] = (258 + w * 251) / 512;
        }
    }
}
/* un tronco a N lati lungo x: sezioni con centro (y, z) e raggi (ry, rz); flat < 1 appiattisce il sopra (il ponte) */
static void cm_loft(float x0, float x1, float cy, float cz, float ry0, float rz0, float ry1, float rz1, int n, float flat, int col, int capa, int capb, float bias) {
    float m = (x1 - x0) * .5f, r = rz0 > rz1 ? rz0 : rz1;
    cm_begin((x0 + x1) * .5f, cy, cz, m + r, bias);
    float a[16][3], b[16][3], ca[3] = {x0, cy, cz}, cb[3] = {x1, cy, cz};
    for (int i = 0; i < n; i++) {
        float t = (i + .5f) * 6.28318f / n, s = sinf(t), c = cosf(t);
        if (s < -flat) s = -flat;
        a[i][0] = x0; a[i][1] = cy + s * ry0; a[i][2] = cz + c * rz0;
        b[i][0] = x1; b[i][1] = cy + s * ry1; b[i][2] = cz + c * rz1;
    }
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        cm_quad(a[i], b[i], b[j], a[j], col, .86f + gm_rand(&cm_rng) * .26f, 0);
        cm_quad(ca, a[i], a[j], a[j], capa ? col : 2, capa ? .9f : .45f, !capa);
        cm_quad(cb, b[j], b[i], b[i], capb ? col : 2, capb ? .9f : .45f, !capb);
    }
}
/* un prisma in piedi (torrette): da y0 (in alto) a y1, col coperchio */
static void cm_drum(float x, float y0, float y1, float z, float r, int n, int col) {
    cm_begin(x, (y0 + y1) * .5f, z, r * 1.5f, .9f);
    float top[3] = {x, y0, z};
    for (int i = 0; i < n; i++) {
        float t = i * 6.28318f / n, u = (i + 1) * 6.28318f / n;
        float a[3] = {x + cosf(t) * r * .75f, y0, z + sinf(t) * r * .75f}, b[3] = {x + cosf(u) * r * .75f, y0, z + sinf(u) * r * .75f}, c[3] = {x + cosf(u) * r, y1, z + sinf(u) * r}, d[3] = {x + cosf(t) * r, y1, z + sinf(t) * r};
        cm_quad(a, b, c, d, col, .9f, 0); cm_quad(top, a, b, b, col, 1.15f, 0);
    }
}
static float cm_prof(float x) {   /* larghezza dello scafo laterale: poppa tronca, fianchi pieni, prua a punta */
    float u = (x + 13) / 28.5f;
    if (u < .12f) return .7f + u * 2.5f;
    if (u < .55f) return 1;
    float k = (u - .55f) / .45f; return 1 - k * k * .97f;
}
static void cm_make(void) {
    cv.npc = 0; cv.nq = 0; cm_rng = 99991u;
    for (int side = -1; side <= 1; side += 2) {   /* i due scafi a barca */
        for (int i = 0; i < 17; i++) {
            float x0 = -13 + i * 28.5f / 17, x1 = -13 + (i + 1) * 28.5f / 17, p0 = cm_prof(x0), p1 = cm_prof(x1);
            cm_loft(x0, x1, 1.15f, side * 3.0f, .8f * p0, 1.05f * p0, .8f * p1, 1.05f * p1, 10, .62f, i % 5 == 3 ? 1 : 0, i == 0, i == 16, 0);
        }
        cm_loft(-14.3f, -13, 1.15f, side * 3.0f, .5f, .65f, .42f, .55f, 10, 1, 2, 1, 0, .3f);   /* ugello grande */
        cm_loft(-13.6f, -12, .1f, side * .75f, .36f, .42f, .5f, .55f, 8, 1, 2, 1, 0, .3f);      /* ugelli piccoli */
        cm_loft(-9, -4, 1.9f, side * 3.0f, .25f, .5f, .18f, .35f, 8, 1, 3, 1, 1, .4f);          /* gondola sotto */
    }
    for (int i = 0; i < 13; i++) {   /* fusoliera centrale, a punta davanti */
        float x0 = -12 + i * 23.0f / 13, x1 = -12 + (i + 1) * 23.0f / 13;
        float p0 = x0 < 2 ? 1 : 1 - (x0 - 2) / 9.6f, p1 = x1 < 2 ? 1 : 1 - (x1 - 2) / 9.6f;
        cm_loft(x0, x1, 0, 0, .75f * p0, 1.3f * p0, .75f * p1, 1.3f * p1, 10, .8f, i == 8 ? 1 : 2, i == 0, i == 12, 0);
    }
    for (int k = 0; k < 2; k++) {   /* le ali che reggono gli scafi, a freccia */
        float x = k ? 2.5f : -8.0f;
        for (int side = -1; side <= 1; side += 2) cm_loft(x, x + 2.4f, .55f, side * 1.75f, .16f, .75f, .1f, .5f, 8, 1, 1, 1, 1, .5f);
    }
    cm_loft(-10, -7.8f, -.9f, 0, .45f, .8f, .7f, .9f, 8, 1, 3, 1, 0, .8f);   /* torre a gradini */
    cm_loft(-7.8f, -5, -.9f, 0, .7f, .9f, .25f, .35f, 8, 1, 3, 0, 1, .8f);
    cm_loft(-8.6f, -7.2f, -1.9f, 0, .5f, .45f, .45f, .4f, 6, 1, 3, 1, 1, 1.2f);
    cm_loft(-8.4f, -7.0f, -2.65f, 0, .2f, 1.25f, .14f, .8f, 8, 1, 1, 1, 1, 1.5f);   /* la plancia larga */
    cm_drum(-7.9f, -4.3f, -2.8f, .35f, .05f, 3, 3); cm_drum(-7.6f, -3.8f, -2.8f, -.45f, .05f, 3, 3);
    cm_loft(5.5f, 7, -.65f, 0, .1f, .2f, .35f, .5f, 8, 1, 3, 1, 0, .8f); cm_loft(7, 9.5f, -.6f, 0, .35f, .5f, .02f, .05f, 8, 1, 1, 0, 1, .8f);   /* cupola */
    for (int side = -1; side <= 1; side += 2)
        for (int i = 0; i < 9; i++) {   /* torrette con la canna sui ponti */
            float x = -11 + i * 2.35f, p = cm_prof(x), top = 1.15f - .8f * p * .62f, z = side * (3.0f + (i & 1 ? .25f : -.2f) * p), r = .28f * (.5f + p * .5f);
            cm_drum(x, top - r * 1.1f, top, z, r, 7, i % 3 ? 3 : 1);
            cm_loft(x + r * .5f, x + r * 3.2f, top - r * .75f, z, .05f, .06f, .035f, .04f, 4, 1, 2, 1, 1, 1.1f);
        }
}

/* rottami di meteoriti e caccia: restano nello spazio dove sono finiti; quando sono troppi si ricicla il piu' vecchio */
#define DB_N 280
typedef struct { float p[3], v[3], a[2], w[2], s, k[3]; int col; } Debris;
static Debris db[DB_N];
static int db_n, db_next;
static Uint32 db_rng = 7777u;
static int db_broke[2];   /* caccia e portaerei si rompono una volta sola */
static void db_reset(void) { cv.on = 0; db_n = db_next = 0; db_rng = 7777u; db_broke[0] = db_broke[1] = 0; }
static void db_spawn(float x, float y, float z, float size, int pieces, int col) {
    for (int i = 0; i < pieces; i++) {
        Debris *d = &db[db_next]; db_next = (db_next + 1) % DB_N; if (db_n < DB_N) db_n++;
        float v[3] = {gm_rand(&db_rng) - .5f, gm_rand(&db_rng) - .5f, gm_rand(&db_rng) - .5f};
        d->p[0] = x + v[0] * size; d->p[1] = y + v[1] * size; d->p[2] = z + v[2] * size;
        for (int j = 0; j < 3; j++) { d->v[j] = v[j] * (2 + gm_rand(&db_rng) * 5); d->k[j] = .6f + gm_rand(&db_rng) * .8f; }
        for (int j = 0; j < 2; j++) { d->a[j] = gm_rand(&db_rng) * 6; d->w[j] = (gm_rand(&db_rng) - .5f) * 4; }
        d->s = size * (.07f + gm_rand(&db_rng) * gm_rand(&db_rng) * .26f); d->col = col >= 0 ? col : 4 + (i & 1);
    }
}
static void db_step(float dt) {
    float th = gm_turn * dt, c = cosf(th), s = sinf(th);
    for (int i = 0; i < db_n; i++) {
        Debris *d = &db[i];
        float x = d->p[0], z = d->p[2], vx = d->v[0], vz = d->v[2];
        d->p[0] = x * c - z * s; d->p[2] = x * s + z * c - gm_speed * dt; d->v[0] = vx * c - vz * s; d->v[2] = vx * s + vz * c;
        if (gm_fly_in.on) d->p[1] -= gm_fly_in.ly * 4 * dt;
        else if (d->p[2] < -3) { d->p[2] += 38; d->p[0] = fmodf(d->p[0] + 13000, 26) - 13; d->p[1] = fmodf(d->p[1] + 9000, 18) - 9; }   /* nella prova tornano in campo, come i massi: restano in giro */
        for (int j = 0; j < 3; j++) { d->p[j] += d->v[j] * dt; d->v[j] *= .99f; }
        for (int j = 0; j < 2; j++) { d->a[j] += d->w[j] * dt; d->w[j] *= .995f; }
        float dx = d->p[0] - gm_sx, dy = d->p[1] - gm_sy, dz = d->p[2] - GM_SHIPZ, R = d->s * 1.5f + .6f, az = dz > 0 ? dz * .6f : dz;
        if (fabsf(az) < R && dx * dx + dy * dy < R * R - az * az) {   /* urtano la navicella e rimbalzano di lato, senza attraversarla */
            float q = sqrtf(dx * dx + dy * dy), out = sqrtf(R * R - az * az) - q;
            if (q < .02f) { dx = i & 1 ? 1 : -1; dy = 0; q = 1; } else { dx /= q; dy /= q; }
            if (out > .25f) out = .25f;
            d->p[0] += dx * out; d->p[1] += dy * out;
            float vn = (d->v[0] - gm_vx) * dx + (d->v[1] - gm_vy) * dy, j = (vn < 0 ? -1.6f * vn : 0) + .6f;
            d->v[0] += dx * j; d->v[1] += dy * j; d->w[0] += dy * 2; d->w[1] += dx * 2;
        }
        for (int k = 0; k < GM_AST; k++) {   /* e rimbalzano sui massi */
            const GmAst *a = &gm_ast[k];
            float ex = d->p[0] - a->x, ey = d->p[1] - a->y, ez = d->p[2] - a->z, min = a->r * .85f + d->s, q2 = ex * ex + ey * ey + ez * ez;
            if (q2 >= min * min || q2 < .0001f) continue;
            float q = sqrtf(q2); ex /= q; ey /= q; ez /= q;
            d->p[0] = a->x + ex * min; d->p[1] = a->y + ey * min; d->p[2] = a->z + ez * min;
            float vn = d->v[0] * ex + d->v[1] * ey + (d->v[2] + a->vz) * ez;
            if (vn < 0) { d->v[0] -= 1.6f * vn * ex; d->v[1] -= 1.6f * vn * ey; d->v[2] -= 1.6f * vn * ez; d->w[0] += ey * 2; d->w[1] += ex * 2; }
        }
    }
}

static void cv_spawn(void) {
    cm_make(); cv.on = 1; cv.hits = 0; cv.boom = -1; cv.psi = .55f; cv.s = CV_S; cv.sy = CV_S * 1.1f;
    cv.o[0] = 0; cv.o[1] = 6.0f; cv.o[2] = 170;
}
static void cv_world(float lx, float ly, float lz, float *w) {   /* dal sistema della nave a quello della camera */
    float cy = cosf(cv.psi), sy = sinf(cv.psi);
    w[0] = cv.o[0] + lx * cy + lz * sy; w[1] = cv.o[1] + ly; w[2] = cv.o[2] - lx * sy + lz * cy;
}
static float cv_damp(void) { return cv.boom > 0 ? (1 - expf(-.35f * cv.boom)) / .35f : 0; }   /* i pezzi volano via e poi si fermano */
static void cv_mid(int k, float *m) {   /* dov'e' adesso il centro di un pezzo del relitto */
    const CvPiece *p = &cv_pc[k]; float d = cv_damp();
    cv_world((p->c[0] + p->v[0] * d) * cv.s, (p->c[1] + p->v[1] * d) * cv.sy, (p->c[2] + p->v[2] * d) * cv.s, m);
    for (int i = 0; i < 3; i++) m[i] += cv_off[k][i];
}
static int cv_touch(int k, const float *m, float x, float y, float z, float r) {   /* la sfera (x, y, z, r) tocca il pezzo? */
    const CvPiece *p = &cv_pc[k];
    float rx = x - m[0], ry = y - m[1], rz = z - m[2], reach = p->e * cv.sy + r;
    if (rx * rx + ry * ry + rz * rz > reach * reach) return 0;
    float cy = cosf(cv.psi), sy = sinf(cv.psi), d = cv_damp(), lx = (rx * cy - rz * sy) / cv.s, ly = ry / cv.sy, lz = (rx * sy + rz * cy) / cv.s;
    float ca = cosf(p->w[0] * d), sa = sinf(p->w[0] * d), cb = cosf(p->w[1] * d), sb = sinf(p->w[1] * d);
    float bx = lx * cb + ly * sb, y1 = -lx * sb + ly * cb, by = y1 * ca + lz * sa, bz = -y1 * sa + lz * ca, e = r / cv.s;
    return fabsf(bx) < cv_half[k][0] + e && fabsf(by) < cv_half[k][1] + e && fabsf(bz) < cv_half[k][2] + e;
}
static void cv_bump(float dt) {   /* i pezzi che arrivano addosso alla navicella vengono urtati e scivolano via di lato */
    for (int k = 0; k < cv.npc; k++) {
        float m[3];
        for (int i = 0; i < 3; i++) { cv_off[k][i] += cv_offv[k][i] * dt; cv_offv[k][i] *= .985f; }
        cv_mid(k, m);
        if (!cv_touch(k, m, gm_sx, gm_sy, GM_SHIPZ, .7f) && !cv_touch(k, m, gm_sx, gm_sy, GM_SHIPZ + .9f, .7f)) continue;
        float dx = m[0] - gm_sx, dy = m[1] - gm_sy, q = sqrtf(dx * dx + dy * dy);
        if (q < .05f) { dx = k & 1 ? 1 : -1; dy = 0; q = 1; }
        dx /= q; dy /= q;
        cv_off[k][0] += dx * .22f; cv_off[k][1] += dy * .22f;
        cv_offv[k][0] += dx * .5f; cv_offv[k][1] += dy * .5f;
    }
}
static int wk_dodge(float *tx, float *ty) {   /* il pilota automatico guarda avanti: i pezzi gli vengono incontro */
    int busy = 0;
    for (int i = 0; i < db_n; i++) {
        const Debris *d = &db[i];
        float ahead = d->p[2] - GM_SHIPZ;
        if (d->s < .1f || ahead < -.5f || ahead > 7) continue;
        float dx = *tx - d->p[0], dy = *ty - d->p[1], q = sqrtf(dx * dx + dy * dy) + .01f, reach = d->s * 1.5f + .9f;
        if (q < reach) { float k = (reach - q) * (1 - ahead / 8); *tx += dx / q * k; *ty += dy / q * k; busy = 1; }
    }
    if (!cv.on || cv.boom < 0) return busy;
    for (int k = 0; k < cv.npc; k++) {
        float m[3]; cv_mid(k, m);
        if (m[2] < GM_SHIPZ - 4 || m[2] > GM_SHIPZ + 16) continue;
        for (int a = 0; a < 5; a++) {
            float z = GM_SHIPZ + a * 1.7f;
            if (!cv_touch(k, m, *tx, *ty, z, 1.0f)) continue;
            float dx = *tx - m[0], dy = *ty - m[1], q = sqrtf(dx * dx + dy * dy);
            if (q < .05f) { dx = *tx > 0 ? -1 : 1; dy = 0; q = 1; }
            for (int n = 0; n < 10 && cv_touch(k, m, *tx, *ty, z, 1.0f); n++) { *tx += dx / q * .3f; *ty += dy / q * .3f; }
            busy = 1;
        }
    }
    return busy;
}
static void cv_step(float dt) {
    if (!cv.on) return;
    float th = gm_turn * dt, c = cosf(th), s = sinf(th), x = cv.o[0], z = cv.o[2];
    cv.o[0] = x * c - z * s; cv.o[2] = x * s + z * c - gm_speed * dt; cv.psi -= th;
    cv.o[1] -= gm_fly_in.ly * 4 * dt;
    if (cv.boom >= 0) {
        if (cv.boom == 0) { memset(cv_off, 0, sizeof cv_off); memset(cv_offv, 0, sizeof cv_offv); }
        for (int k = 0; k < cv.npc; k++) { float *v[2] = {cv_off[k], cv_offv[k]}; for (int i = 0; i < 2; i++) { float a = v[i][0], b = v[i][2]; v[i][0] = a * c - b * s; v[i][2] = a * s + b * c; } }
        cv.boom += dt; cv_bump(dt); return;
    }
    float cy = cosf(cv.psi), sy = sinf(cv.psi), rx = gm_sx - cv.o[0], rz = GM_SHIPZ - cv.o[2], lx = rx * cy - rz * sy, lz = rx * sy + rz * cy, ly = gm_sy - cv.o[1];
    float top = (fabsf(lz) < 1.3f * CV_S ? -.7f : .6f) * CV_S * 1.1f - .5f;
    if (lx > -14.2f * CV_S && lx < 14 * CV_S && fabsf(lz) < 3.9f * CV_S && ly > top && ly < 1.9f * CV_S * 1.1f) cv.o[1] = gm_sy - top;   /* si rasenta il ponte, non ci si entra */
}
static int cv_cmp(const void *a, const void *b) { float x = ((const CvTri *)a)->key, y = ((const CvTri *)b)->key; return x < y ? 1 : x > y ? -1 : 0; }
static void cv_face(const float w[4][3], const float *mid, int col, float shade, float bias, const float (*uv)[2], float base) {
    static const float COL[6][3] = {{128, 122, 145}, {165, 55, 62}, {78, 74, 96}, {190, 185, 200}, {150, 124, 108}, {112, 104, 130}};
    float ux = w[1][0] - w[0][0], uy = w[1][1] - w[0][1], uz = w[1][2] - w[0][2], vx = w[3][0] - w[0][0], vy = w[3][1] - w[0][1], vz = w[3][2] - w[0][2];
    float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
    float fx = (w[0][0] + w[2][0]) * .5f, fy = (w[0][1] + w[2][1]) * .5f, fz = (w[0][2] + w[2][2]) * .5f;
    if (nx * (fx - mid[0]) + ny * (fy - mid[1]) + nz * (fz - mid[2]) < 0) { nx = -nx; ny = -ny; nz = -nz; }   /* verso fuori */
    if (nx * (fx - gm_cx) + ny * (fy - gm_cy) + nz * fz >= 0) return;   /* di spalle */
    static const float WH[2] = {GM_WHITE, GM_WHITE};
    float in[8][3], iuv[8][2]; int n = 0;
    for (int i = 0; i < 4; i++) {   /* taglio a z = 1: quello che sta dietro la camera non si proietta */
        const float *a = w[i], *b = w[(i + 1) % 4];
        const float *ua = uv ? uv[i] : WH, *ub = uv ? uv[(i + 1) % 4] : WH;
        if (a[2] >= 1) { memcpy(iuv[n], ua, sizeof iuv[0]); memcpy(in[n++], a, sizeof in[0]); }
        if ((a[2] >= 1) != (b[2] >= 1)) { float k = (1 - a[2]) / (b[2] - a[2]); for (int j = 0; j < 3; j++) in[n][j] = a[j] + (b[j] - a[j]) * k; for (int j = 0; j < 2; j++) iuv[n][j] = ua[j] + (ub[j] - ua[j]) * k; n++; }
    }
    if (n < 3) return;
    float il = 1.0f / sqrtf(nx * nx + ny * ny + nz * nz + 1e-9f), d = (nx * -.45f + ny * -.82f + nz * -.35f) * il, dist = sqrtf(fx * fx + fy * fy + fz * fz);
    if (d < 0) d = 0;
    float li = (.3f + .7f * d) * shade * base, fog = dist / 320; if (fog > .7f) fog = .7f;
    SDL_Color c = {0, 0, 0, 255};
    float r = COL[col][0] * li * (1 - fog) + 22 * fog, g = COL[col][1] * li * (1 - fog) + 16 * fog, bl = COL[col][2] * li * (1 - fog) + 44 * fog;
    c.r = (Uint8)(r > 255 ? 255 : r); c.g = (Uint8)(g > 255 ? 255 : g); c.b = (Uint8)(bl > 255 ? 255 : bl);
    float pr[8][2];
    for (int i = 0; i < n; i++) gm_proj(in[i][0], in[i][1], in[i][2], &pr[i][0], &pr[i][1]);
    for (int i = 1; i + 1 < n && cv.ntri < CV_TRIS; i++) {
        CvTri *t = &cv_tri[cv.ntri++];
        t->key = dist - bias; t->c = c; t->hull = (Uint8)cv_hull;
        memcpy(t->p[0], pr[0], sizeof pr[0]); memcpy(t->p[1], pr[i], sizeof pr[0]); memcpy(t->p[2], pr[i + 1], sizeof pr[0]);
        memcpy(t->uv[0], iuv[0], sizeof iuv[0]); memcpy(t->uv[1], iuv[i], sizeof iuv[0]); memcpy(t->uv[2], iuv[i + 1], sizeof iuv[0]);
    }
}
static void cv_build(void) {   /* le facce visibili, dal lontano al vicino */
    static const Uint8 Q[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
    cv.ntri = 0;
    cv_hull = 0;
    for (int i = 0; i < db_n; i++) {   /* i rottami: piccoli tetraedri */
        const Debris *d = &db[i];
        if (d->p[2] < .5f || d->p[2] > 90) continue;
        static const float V[6][3] = {{1.5f, .1f, 0}, {-1.1f, -.2f, .2f}, {.2f, 1.2f, 0}, {-.1f, -.9f, -.2f}, {0, .2f, 1.3f}, {.2f, 0, -.8f}};
        static const Uint8 F[8][3] = {{0, 2, 4}, {2, 1, 4}, {1, 3, 4}, {3, 0, 4}, {2, 0, 5}, {1, 2, 5}, {3, 1, 5}, {0, 3, 5}};
        float ca = cosf(d->a[0]), sa = sinf(d->a[0]), cb = cosf(d->a[1]), sb = sinf(d->a[1]), w[6][3];
        for (int v = 0; v < 6; v++) {
            float x = V[v][0] * d->s * d->k[0], y = V[v][1] * d->s * d->k[1], z = V[v][2] * d->s * d->k[2], y1 = y * ca - z * sa, z1 = y * sa + z * ca;
            w[v][0] = d->p[0] + x * cb - y1 * sb; w[v][1] = d->p[1] + x * sb + y1 * cb; w[v][2] = d->p[2] + z1;
        }
        for (int f = 0; f < 8; f++) {
            float q[4][3];
            for (int j = 0; j < 4; j++) memcpy(q[j], w[F[f][j < 3 ? j : 2]], sizeof q[0]);
            static const float RK[3][2] = {{20.0f / 512, 280.0f / 512}, {150.0f / 512, 290.0f / 512}, {80.0f / 512, 400.0f / 512}};
            const float ru[4][2] = {{RK[0][0], RK[0][1]}, {RK[1][0], RK[1][1]}, {RK[2][0], RK[2][1]}, {RK[2][0], RK[2][1]}};
            static const float mu[4][2] = {{270.0f / 512, 270.0f / 512}, {330.0f / 512, 275.0f / 512}, {300.0f / 512, 335.0f / 512}, {300.0f / 512, 335.0f / 512}};   /* un pezzo di lamiera */
            cv_face((const float (*)[3])q, d->p, d->col, 1, 0, d->col >= 4 ? ru : mu, 1.35f);
        }
    }
    cv_hull = 1;
    float damp = cv_damp();
    for (int k = 0; cv.on && k < cv.npc; k++) {
        const CvPiece *p = &cv_pc[k];
        float ca = cosf(p->w[0] * damp), sa = sinf(p->w[0] * damp), cb = cosf(p->w[1] * damp), sb = sinf(p->w[1] * damp), mid[3];
        float ox = p->c[0] + p->v[0] * damp, oy = p->c[1] + p->v[1] * damp, oz = p->c[2] + p->v[2] * damp;
        float off[3] = {0, 0, 0}; if (cv.boom >= 0) memcpy(off, cv_off[k], sizeof off);
        cv_world(ox * cv.s, oy * cv.sy, oz * cv.s, mid); for (int i = 0; i < 3; i++) mid[i] += off[i];
        if (mid[2] < -p->e * cv.s - 2) continue;
        for (int f = p->first; f < p->first + p->count; f++) {
            const CvQuad *qd = &cm_q[f];
            if (qd->cap && cv.boom < 0) continue;
            float q[4][3];
            for (int i = 0; i < 4; i++) {
                float x = qd->p[i][0] - p->c[0], y = qd->p[i][1] - p->c[1], z = qd->p[i][2] - p->c[2], y1 = y * ca - z * sa, z1 = y * sa + z * ca, x2 = x * cb - y1 * sb, y2 = x * sb + y1 * cb;
                cv_world((ox + x2) * cv.s, (oy + y2) * cv.sy, (oz + z1) * cv.s, q[i]); for (int j = 0; j < 3; j++) q[i][j] += off[j];
            }
            cv_face((const float (*)[3])q, mid, qd->col, qd->shade * (cv.boom > 0 ? .62f : 1), p->bias * cv.s, qd->uv, 1.3f);   /* dopo l'esplosione e' annerita */
        }
    }
    qsort(cv_tri, (size_t)cv.ntri, sizeof *cv_tri, cv_cmp);
}
static int cv_emit(SDL_Vertex *o, int *next, float farther) {   /* le facce piu' lontane di "farther" */
    int n = 0;
    for (; *next < cv.ntri && cv_tri[*next].key > farther; (*next)++, n += 3) gm_texd(o + n, (const float (*)[2])cv_tri[*next].p, cv_tri[*next].c, (const float (*)[2])cv_tri[*next].uv);
    return n;
}
static int cv_under(float x, float y) {   /* il mirino e' sulla nave? */
    for (int i = 0; i < cv.ntri; i++) {
        if (!cv_tri[i].hull) continue;
        const float (*p)[2] = (const float (*)[2])cv_tri[i].p;
        float a = (p[1][0] - p[0][0]) * (y - p[0][1]) - (p[1][1] - p[0][1]) * (x - p[0][0]), b = (p[2][0] - p[1][0]) * (y - p[1][1]) - (p[2][1] - p[1][1]) * (x - p[1][0]),
              c = (p[0][0] - p[2][0]) * (y - p[2][1]) - (p[0][1] - p[2][1]) * (x - p[2][0]);
        if ((a >= 0 && b >= 0 && c >= 0) || (a <= 0 && b <= 0 && c <= 0)) return 1;
    }
    return 0;
}
static void cv_detonate(void) { if (cv.on && cv.boom < 0) cv.boom = 0; }
static int cv_fx(SDL_Vertex *o, int buf) {   /* finestrini, colpi a segno, scoppio, braci sul relitto */
    int n = 0;
    if (!cv.on) return 0;
    float damp = cv_damp(), t = cv.boom;
    for (int i = 0; i < 200 && t < 0; i++) {   /* finestrini sulle fiancate */
        float ux = -12.5f + (i % 50) * .42f, x = ux * CV_S, y = ((i / 50) & 1 ? 1.02f : 1.32f) * CV_S * 1.1f, z = (i / 100 ? 1 : -1) * (3.04f + 1.05f * cm_prof(ux)) * CV_S, w[3], p[3][2];
        cv_world(x, y, z, w);
        if (w[2] < 1.5f) continue;
        float ny = -cosf(cv.psi), nx = -sinf(cv.psi);
        if (((i / 100 ? -1 : 1) * (nx * (w[0] - gm_cx) + ny * w[2])) >= 0) continue;
        float q = .09f * CV_S * .5f * gm_h / w[2] + .7f;
        gm_proj(w[0], w[1], w[2], &p[0][0], &p[0][1]);
        p[1][0] = p[0][0] + q * 1.6f; p[1][1] = p[0][1]; p[2][0] = p[0][0]; p[2][1] = p[0][1] + q;
        gm_tri(o + n, (const float (*)[2])p, i % 7 ? (SDL_Color){255, 225, 150, 255} : (SDL_Color){150, 220, 255, 255}); n += 3;
    }
    if (t < 0) {   /* motori accesi, e piu' e' colpita piu' incendi */
        for (int k = 0; k < 4; k++) {
            float wp[3];
            cv_world((k < 2 ? -14.4f : -13.7f) * CV_S, (k < 2 ? 1.15f : .1f) * CV_S * 1.1f, (k & 1 ? 1 : -1) * (k < 2 ? 3.0f : .75f) * CV_S, wp);
            if (cosf(cv.psi) * wp[0] - sinf(cv.psi) * wp[2] > 0) gm_puff(buf, 0, wp[0], wp[1], wp[2] - 1, (k < 2 ? 5 : 3) * (1 + .1f * sinf(gm_tick * .7f + k)), 90, 160, 255, 230, 0);
        }
        for (int k = 0; k < cv.hits / 5 && k < 10; k++) {
            float w[3], q = fmodf(gm_tick / 40.0f + k * .37f, 1.0f);
            cv_world((-10 + (k * 7) % 20) * CV_S, (k & 1 ? -.7f : .6f) * CV_S, (k % 3 - 1) * 2.5f * CV_S, w);
            gm_puff(buf, 2, w[0], w[1] - q * 4, w[2], 2 + q * 5, 40, 34, 40, (int)(180 * (1 - q)), k * 90 + q * 60);
            gm_puff(buf, 1, w[0], w[1], w[2] - .5f, 2 + q * 2, 255, (int)(200 - 120 * q), 40, (int)(230 * (1 - q)), k * 70 + q * 200);
        }
        return n;
    }
    for (int k = 0; k < 40; k++) {   /* scoppi a catena, poi braci e fumo che restano sui rottami */
        const CvPiece *p = &cv_pc[(k * 37) % cv.npc];
        float w[3], lt = t - (k % 12) * .22f;
        if (lt < 0) continue;
        cv_world((p->c[0] + p->v[0] * damp) * CV_S, (p->c[1] + p->v[1] * damp) * CV_S * 1.1f, (p->c[2] + p->v[2] * damp) * CV_S, w);
        float a = k * 57.3f + lt * (k & 1 ? 20 : -20);
        if (lt < 2.5f) {
            float q = lt / 2.5f, h = 1 - q;
            gm_puff(buf, 1, w[0], w[1], w[2] - 1, 5 + sqrtf(q) * 14, 255, (int)(70 + 180 * h * h), (int)(20 + 180 * h * h * h), (int)(255 * h), a);
        }
        if (k < 22 && lt > .8f) {
            float q = fmodf(lt * .35f + k * .31f, 1.0f);
            gm_puff(buf, 2, w[0], w[1] - q * 3, w[2], 4 + q * 6, 36, 30, 38, (int)(120 * sinf(q * 3.14159f)), a * .3f);
            gm_puff(buf, 1, w[0], w[1], w[2] - .5f, 1.6f + .6f * sinf(lt * 9 + k), 255, 120, 30, 170, a);
        }
    }
    if (t < 5) {   /* reattore e onda d'urto */
        float q = t / 5, h = 1 - q;
        gm_puff(buf, 1, cv.o[0], cv.o[1], cv.o[2] - 2, 30 + sqrtf(q) * 80, 255, (int)(70 + 180 * h * h), (int)(20 + 190 * h * h * h), (int)(255 * h), t * 15);
        float r0 = t * 28, th = .5f + 3 * h;
        SDL_Color rc = {255, (Uint8)(150 + 100 * h), (Uint8)(90 + 160 * h), (Uint8)(230 * h)};
        for (int i = 0; i < 64; i++) {
            float v[4][3], pr[4][2]; int ok = 1;
            for (int j = 0; j < 4; j++) { float a = (i + (j & 1)) * 6.28318f / 64, r = r0 + (j & 2 ? th : 0); v[j][0] = cv.o[0] + cosf(a) * r; v[j][1] = cv.o[1] + sinf(a) * r * .12f; v[j][2] = cv.o[2] + sinf(a) * r; if (v[j][2] < 1.5f) ok = 0; else gm_proj(v[j][0], v[j][1], v[j][2], &pr[j][0], &pr[j][1]); }
            if (!ok) continue;
            gm_tri(o + n, (const float (*)[2])pr, rc); n += 3;
            gm_tri(o + n, (const float (*)[2])(pr + 1), rc); n += 3;
        }
    }
    if (t < .9f) gm_view[buf].flash = 1 - t / .9f;
    return n;
}

/* la portaerei a tempo della prova: stessa forma, piazzata da gm_carrier_pt (si spezza in due meta') */
static int gm_carrier(SDL_Vertex *o, const GmFoe *f) {
    if (!cv.nq || cv.on) cm_make();
    cv.ntri = 0; cv_hull = 0;
    for (int k = 0; k < cv.npc; k++) {
        const CvPiece *p = &cv_pc[k];
        int half = p->c[0] < -1 ? -1 : 1;
        float mid[3];
        gm_carrier_pt(f, p->c[0], p->c[1], p->c[2], half, mid);
        for (int i = p->first; i < p->first + p->count; i++) {
            const CvQuad *qd = &cm_q[i];
            if (qd->cap && f->boom < 1.5f) continue;
            float q[4][3];
            for (int j = 0; j < 4; j++) gm_carrier_pt(f, qd->p[j][0], qd->p[j][1], qd->p[j][2], half, q[j]);
            cv_face((const float (*)[3])q, mid, qd->col, qd->shade, p->bias * 1.6f, qd->uv, 1.3f);
        }
    }
    qsort(cv_tri, (size_t)cv.ntri, sizeof *cv_tri, cv_cmp);
    int next = 0, n = cv_emit(o, &next, -1e9f);
    cv.ntri = 0; cv_hull = 1;
    float dead = f->boom > 0 ? f->boom : 0;
    for (int i = 0; i < 160; i++) {   /* finestrini: si spengono a mano a mano quando esplode */
        if (dead > 0 && (i % 40) < dead * 9) continue;
        float x = -12.5f + (i % 80) * .27f, y = i < 80 ? 1.02f : 1.32f, z = -(3.04f + 1.05f * cm_prof(x)), w0[3], p[3][2];
        gm_carrier_pt(f, x, y, z, x < -1 ? -1 : 1, w0);
        float q = .07f * (float)gm_h / w0[2] + .6f;
        gm_proj(w0[0], w0[1], w0[2], &p[0][0], &p[0][1]);
        p[1][0] = p[0][0] + q * 1.6f; p[1][1] = p[0][1]; p[2][0] = p[0][0]; p[2][1] = p[0][1] + q;
        gm_tri(o + n, (const float (*)[2])p, i % 7 ? (SDL_Color){255, 225, 150, 255} : (SDL_Color){150, 220, 255, 255}); n += 3;
    }
    return n;
}
