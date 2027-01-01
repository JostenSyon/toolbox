/* Toolbox, Benchmark "Game": campo di asteroidi 3D simulato e disegnato da noi.
 * Tre parti: solo CPU (fisica e geometria su tutti i core), solo grafica (scena fissa, tanti strati), gioco (insieme, 5 minuti).
 * Lavoro fisso per fotogramma e seme fisso: cambia solo quanti fotogrammi si riescono a fare. La scena segue la risoluzione dello schermo.
 * La GPU disegna triangoli con SDL_RenderGeometry (SDL >= 2.0.18), cercata a runtime: con una SDL piu' vecchia la prova non parte.
 * In mezzo vola la nostra navicella col pilota automatico: schiva, spara ai massi e li fa esplodere. Tutto dipende dal numero del
 * fotogramma, non dall'orologio, quindi la partita e' sempre la stessa (stelle e scie sono solo disegno).
 * La visuale vira (cambiano pianeti e stelle). A meta' passa un nemico a due scafi che esplode, a tre quarti uno gigantesco:
 * sono legati al tempo (non al fotogramma) e cadono fuori dal primo e dall'ultimo minuto, quelli che fanno il punteggio.
 * Risultato (lng 4): score = FPS*10 dell'ultimo minuto del gioco, ram = FPS*10 del primo, cpu1 = solo CPU, cpun = solo grafica, drop = calo %. */
#ifndef RTLD_DEFAULT
#define RTLD_DEFAULT ((void *)0)
#endif
#define GM_AST 96
#define GM_PART 4000
#define GM_SUB 6          /* passi di fisica per fotogramma: la manopola del carico CPU */
#define GM_VERT 42        /* icosfera con una suddivisione */
#define GM_FACE 80
#define GM_STARS 260
static float gm_speed = 3.0f;   /* costante nella prova; nel volo libero la decide chi guida */
/* volo libero (nascosto): leve, mirino in frazioni di altezza dal centro, sparo tenuto */
static struct { int on, fire; float lx, ly, u, v, aim; } gm_fly_in;   /* aim: a che distanza arrivano i colpi */     /* quanto avanza la navicella: i massi le vengono incontro */
#define GM_SHIPZ 3.4f
#define GM_BOLTS 8
#define GM_BOOMS 6
#define GM_SPARKS 18
#define GM_SPR 360
#define GM_SHIPF 40
#define GM_MAXV (GM_AST * GM_FACE * 3 + GM_PART * 3 + GM_SHIPF * 3 + GM_BOLTS * 3 + GM_BOOMS * GM_SPARKS * 3 + 4200 + 4500 * 3 + 2000)
#define GM_SNAP 420

typedef int (*GmGeo)(SDL_Renderer *, SDL_Texture *, const SDL_Vertex *, int, const int *, int);
typedef struct { float x, y, z, vz, r, ax, ay, sx, sy, cr, cg, cb; } GmAst;
typedef struct { float x, y, z, vx, vy, vz; Uint32 seed; } GmPart;

static GmGeo gm_geo;
static GmAst gm_ast[GM_AST];
static GmPart gm_part[GM_PART];
static float gm_mesh[GM_AST][GM_VERT][3];
static int gm_faces[GM_FACE][3];
static SDL_Vertex gm_scr[GM_AST][GM_FACE * 3], gm_pv[GM_PART * 3], gm_out[2][GM_MAXV];
static int gm_scr_n[GM_AST], gm_nv[2], gm_w = 640, gm_h = 480;
static float gm_stars[GM_STARS][3];
typedef struct { float x, y, z; int target, life; } GmBolt;
typedef struct { float x, y, z, r; int age; } GmBoom;
typedef struct { float x, y, s, ang; Uint8 r, g, b, a, kind; } GmSpr;   /* kind: 0 bagliore, 1 fiamma (additivi), 2 fumo (copre); disegnati in ordine dal ciclo principale */
static GmBolt gm_bolt[GM_BOLTS];
static GmBoom gm_boom[GM_BOOMS];
static GmSpr gm_spr[2][GM_SPR];
static int gm_nspr[2], gm_tick;
static float gm_sx, gm_sy, gm_vx, gm_vy, gm_cx, gm_cy;   /* navicella, sua velocita', camera che la segue */
static Uint32 gm_rng;
static float gm_head, gm_turn, gm_cr = 1, gm_sr = 0;   /* virata: direzione, velocita' di rotazione, rollio della camera */
static float gm_now, gm_total = 300;                   /* secondi di gioco: le scene col nemico partono a una frazione fissa */
static struct { float head, turn, flash, warp; } gm_view[2];   /* warp: 0 stelle ferme, 1 velocita' della luce */
static struct { SDL_sem *go[BENCH_MAXCORE], *done; SDL_Thread *th[BENCH_MAXCORE]; SDL_atomic_t stop; int n; } gp;
static SDL_sem *gm_ready, *gm_free;   /* due buffer: chi calcola ne riempie uno mentre il disegno usa l'altro */
static int gm_wi, gm_ri, gm_front;
static SDL_Texture *gm_glow, *gm_planet, *gm_fire, *gm_smoke, *gm_atlas;
static int gm_only = 0;   /* prove sul computer (TOOLBOX_BENCH=game): subito la parte di gioco */

static int gm_load(void) {
    if (!gm_geo) *(void **)&gm_geo = dlsym(RTLD_DEFAULT, "SDL_RenderGeometry");
    return gm_geo != NULL;
}
static float gm_rand(Uint32 *s) { *s = *s * 1664525u + 1013904223u; return (float)(*s >> 8) / 16777216.0f; }   /* 0..1 */

/* ---- scena ---- */
static int gm_mid(float (*v)[3], int *nv, int *cache, int a, int b) {
    int k = a < b ? a * 42 + b : b * 42 + a;
    if (cache[k]) return cache[k] - 1;
    float m[3], l = 0;
    for (int i = 0; i < 3; i++) { m[i] = v[a][i] + v[b][i]; l += m[i] * m[i]; }
    l = sqrtf(l);
    for (int i = 0; i < 3; i++) v[*nv][i] = m[i] / l;
    cache[k] = *nv + 1;
    return (*nv)++;
}
static void gm_sphere(float (*v)[3]) {   /* 42 vertici e 80 facce a raggio 1 */
    static const float T = 1.618034f;
    const float base[12][3] = {{-1, T, 0}, {1, T, 0}, {-1, -T, 0}, {1, -T, 0}, {0, -1, T}, {0, 1, T}, {0, -1, -T}, {0, 1, -T}, {T, 0, -1}, {T, 0, 1}, {-T, 0, -1}, {-T, 0, 1}};
    static const int f[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8}, {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    static int cache[42 * 42];
    memset(cache, 0, sizeof cache);
    int nv = 12, nf = 0;
    for (int i = 0; i < 12; i++) { float l = sqrtf(base[i][0] * base[i][0] + base[i][1] * base[i][1] + base[i][2] * base[i][2]); for (int k = 0; k < 3; k++) v[i][k] = base[i][k] / l; }
    for (int i = 0; i < 20; i++) {
        int a = f[i][0], b = f[i][1], c = f[i][2], ab = gm_mid(v, &nv, cache, a, b), bc = gm_mid(v, &nv, cache, b, c), ca = gm_mid(v, &nv, cache, c, a);
        int q[4][3] = {{a, ab, ca}, {b, bc, ab}, {c, ca, bc}, {ab, bc, ca}};
        for (int j = 0; j < 4; j++, nf++) for (int k = 0; k < 3; k++) gm_faces[nf][k] = q[j][k];
    }
}
static void gm_part_new(GmPart *p, int anywhere) {
    p->x = gm_rand(&p->seed) * 20 - 10; p->y = gm_rand(&p->seed) * 14 - 7; p->z = anywhere ? 3 + gm_rand(&p->seed) * 27 : 24 + gm_rand(&p->seed) * 6;
    p->vx = gm_rand(&p->seed) - .5f; p->vy = gm_rand(&p->seed) - .5f; p->vz = -1.5f - gm_rand(&p->seed) * 2;
}
static void db_reset(void);
static void gm_init(void) {
    db_reset();
    Uint32 s = 1234567u;
    float unit[GM_VERT][3];
    gm_sphere(unit);
    for (int i = 0; i < GM_AST; i++) {
        GmAst *a = &gm_ast[i];
        a->x = gm_rand(&s) * 20 - 10; a->y = gm_rand(&s) * 14 - 7; a->z = 4 + gm_rand(&s) * 26; a->vz = .8f + gm_rand(&s) * 2.2f;
        a->r = .22f + gm_rand(&s) * gm_rand(&s) * .9f; a->ax = gm_rand(&s) * 6.28f; a->ay = gm_rand(&s) * 6.28f;
        a->sx = gm_rand(&s) * 1.6f - .8f; a->sy = gm_rand(&s) * 1.6f - .8f;
        float warm = gm_rand(&s);
        a->cr = 130 + warm * 70; a->cg = 118 + warm * 40; a->cb = 112 + (1 - warm) * 40;
        for (int v = 0; v < GM_VERT; v++) { float k = a->r * (.72f + gm_rand(&s) * .5f); for (int c = 0; c < 3; c++) gm_mesh[i][v][c] = unit[v][c] * k; }
    }
    for (int i = 0; i < GM_PART; i++) { gm_part[i].seed = 7654321u + (Uint32)i * 2654435761u; gm_part_new(&gm_part[i], 1); }
    for (int i = 0; i < GM_STARS; i++) { gm_stars[i][0] = gm_rand(&s); gm_stars[i][1] = gm_rand(&s); gm_stars[i][2] = gm_rand(&s); }
    gm_rng = 424242u; gm_tick = 0; gm_sx = 0; gm_sy = .6f; gm_vx = gm_vy = gm_cx = gm_cy = 0;
    memset(gm_bolt, 0, sizeof gm_bolt); memset(gm_boom, 0, sizeof gm_boom);
    for (int i = 0; i < GM_BOOMS; i++) gm_boom[i].age = 99;
    gm_head = gm_turn = gm_sr = 0; gm_cr = 1; gm_now = 0; gm_total = 300;
}
static void gm_proj(float x, float y, float z, float *sx, float *sy) {
    float iz = 1.0f / (z > .3f ? z : .3f);
    float dx = (x - gm_cx) * iz * (float)gm_h, dy = (y - gm_cy) * iz * (float)gm_h;
    *sx = gm_w * .5f + dx * gm_cr + dy * gm_sr; *sy = gm_h * .5f - dx * gm_sr + dy * gm_cr;
}

static void gm_aim(float *x, float *y, float *z) {   /* il punto nello spazio sotto il mirino, a 24 di distanza */
    float X = gm_fly_in.u, Y = gm_fly_in.v;
    float d = gm_fly_in.aim > 1 ? gm_fly_in.aim : 24;
    *z = d; *x = (X * gm_cr - Y * gm_sr) * d + gm_cx; *y = (X * gm_sr + Y * gm_cr) * d + gm_cy;
}
/* ---- la partita: pilota automatico, colpi, esplosioni (un passo per fotogramma, in un solo thread) ---- */
static void db_spawn(float x, float y, float z, float size, int pieces, int col);
static void db_reset(void);
static int wk_dodge(float *tx, float *ty);   /* scansa rottami e pezzi di scafo; 1 se ce ne sono davanti */
static void gm_world(void) {
    const float dt = 1.0f / 30;
    gm_turn = gm_fly_in.on ? gm_fly_in.lx * 1.1f : .17f + .28f * sinf(gm_tick * .011f);
    if (!gm_fly_in.on) {   /* 1 = rotta dritta: dall'avvistamento della portaerei a poco dopo lo scoppio */
        float a = (gm_now - gm_total * .50f) / 4, b = (gm_total * .76f - gm_now) / 4, lock = a < b ? a : b;
        lock = lock < 0 ? 0 : lock > 1 ? 1 : lock;
        gm_turn *= 1 - lock;
    }
    gm_head += gm_turn * dt;
    { float bank = gm_turn * .4f; gm_cr = cosf(bank); gm_sr = sinf(bank); }
    for (int i = 0; i < GM_AST; i++) {
        GmAst *a = &gm_ast[i];
        float x = a->x;
        a->x -= a->z * gm_turn * dt; a->z += x * gm_turn * dt;
        if (a->x < -13) a->x += 26; else if (a->x > 13) a->x -= 26;
        if (a->z > 31) a->z -= 27;
    }
    for (int i = 0; i < GM_BOOMS; i++) gm_boom[i].x -= gm_boom[i].z * gm_turn * dt;
    if (gm_fly_in.on) {   /* volo libero: la leva vira e sale o scende */
        float ox = gm_sx, oy = gm_sy;
        gm_sx += (gm_fly_in.lx * 1.4f - gm_sx) * .08f; gm_sy += gm_fly_in.ly * 2.2f * dt; if (gm_sy < -1.2f) gm_sy = -1.2f; if (gm_sy > 2.0f) gm_sy = 2.0f;
        gm_vx += ((gm_sx - ox) / dt - gm_vx) * .2f; gm_vy += ((gm_sy - oy) / dt - gm_vy) * .2f;
        gm_cx = gm_sx * .5f; gm_cy = (gm_sy - .6f) * .75f;
    } else {
    float tx = sinf(gm_tick * .021f) * 1.5f + sinf(gm_tick * .0083f) * .6f, ty = .6f + sinf(gm_tick * .013f) * .25f;
    for (int i = 0; i < GM_AST; i++) {   /* la rotta si scosta dai massi in arrivo */
        const GmAst *a = &gm_ast[i];
        float ahead = a->z - GM_SHIPZ;
        if (ahead < -.5f || ahead > 7) continue;
        float dx = tx - a->x, dy = ty - a->y, d = sqrtf(dx * dx + dy * dy) + .01f, reach = a->r + 1.0f;
        if (d < reach) { float k = (reach - d) * (1 - ahead / 8); tx += dx / d * k; ty += dy / d * k; }
    }
    int busy = wk_dodge(&tx, &ty);   /* coi rottami davanti si allarga di piu' e reagisce prima */
    float xm = busy ? 3.3f : 2.1f, y0 = busy ? -.9f : .25f, y1 = busy ? 2.1f : .9f, k = busy ? .13f : .09f;
    if (tx < -xm) tx = -xm; if (tx > xm) tx = xm; if (ty < y0) ty = y0; if (ty > y1) ty = y1;
    float ox = gm_sx, oy = gm_sy;
    gm_sx += (tx - gm_sx) * k; gm_sy += (ty - gm_sy) * k;
    gm_vx += ((gm_sx - ox) / dt - gm_vx) * .2f; gm_vy += ((gm_sy - oy) / dt - gm_vy) * .2f;
    gm_cx = gm_sx * .5f; gm_cy = (gm_sy - .6f) * .4f;
    }
    for (int i = 0; i < GM_AST; i++) {   /* chi sta per toccarla viene spinto di lato */
        GmAst *a = &gm_ast[i];
        if (a->z > 9 || a->z < GM_SHIPZ - a->r - .8f) continue;
        float dx = a->x - gm_sx, dy = a->y - gm_sy, d = sqrtf(dx * dx + dy * dy) + .01f, min = a->r + .75f;
        if (d < min) { a->x += dx / d * (min - d) * .22f; a->y += dy / d * (min - d) * .22f; }
    }
    if (gm_fly_in.on) {   /* si spara dove punta il mirino; se li' c'e' un masso il colpo lo insegue */
        if (gm_fly_in.fire && gm_tick % 5 == 0) {
            int best = -1; float bd = .09f * gm_h, px, py, mx = gm_w * .5f + gm_fly_in.u * gm_h, my = gm_h * .5f + gm_fly_in.v * gm_h;
            for (int i = 0; i < GM_AST; i++) {
                const GmAst *a = &gm_ast[i];
                if (a->z < GM_SHIPZ + 1.5f || a->z > 28) continue;
                gm_proj(a->x, a->y, a->z, &px, &py);
                float d = sqrtf((px - mx) * (px - mx) + (py - my) * (py - my)) - a->r / a->z * gm_h;
                if (d < bd) { bd = d; best = i; }
            }
            for (int k = 0, side = -1; side <= 1 && k < GM_BOLTS; k++) if (gm_bolt[k].life <= 0) {
                gm_bolt[k] = (GmBolt){gm_sx + side * .6f, gm_sy + .03f, GM_SHIPZ + .3f, best, 40};
                side += 2;
            }
        }
    } else if (gm_tick % 8 == 0) {   /* spara al masso piu' vicino davanti a se' */
        int best = -1; float bz = 1e9f;
        for (int i = 0; i < GM_AST; i++) {
            const GmAst *a = &gm_ast[i];
            if (a->z < 10 || a->z > 22 || fabsf(a->x - gm_sx) + fabsf(a->y - gm_sy) > 3.4f) continue;
            int taken = 0;
            for (int k = 0; k < GM_BOLTS; k++) if (gm_bolt[k].life > 0 && gm_bolt[k].target == i) taken = 1;
            if (!taken && a->z < bz) { bz = a->z; best = i; }
        }
        for (int k = 0, side = -1; best >= 0 && side <= 1 && k < GM_BOLTS; k++) if (gm_bolt[k].life <= 0) {   /* uno per ala */
            gm_bolt[k] = (GmBolt){gm_sx + side * .6f, gm_sy + .03f, GM_SHIPZ + .3f, best, 40};
            side += 2;
        }
    }
    for (int k = 0; k < GM_BOLTS; k++) {
        GmBolt *b = &gm_bolt[k];
        if (b->life <= 0) continue;
        b->life--;
        if (b->target < 0) {   /* colpo libero: va verso il punto del mirino */
            float tx, ty, tz; gm_aim(&tx, &ty, &tz);
            float dx = tx - b->x, dy = ty - b->y, dz = tz - b->z, d = sqrtf(dx * dx + dy * dy + dz * dz) + .001f, step = 70 * dt;
            if (d > step) { b->x += dx / d * step; b->y += dy / d * step; b->z += dz / d * step; } else b->life = 0;
            continue;
        }
        GmAst *a = &gm_ast[b->target];
        float dx = a->x - b->x, dy = a->y - b->y, dz = a->z - b->z, d = sqrtf(dx * dx + dy * dy + dz * dz) + .001f, step = 18 * dt;
        if (d > step + a->r && a->z > b->z - .5f) { b->x += dx / d * step; b->y += dy / d * step; b->z += dz / d * step; continue; }
        b->life = 0;
        if (d > step + a->r + .6f) continue;
        for (int i = 0; i < GM_BOLTS; i++) if (gm_bolt[i].target == b->target) gm_bolt[i].life = 0;
        int slot = 0;
        for (int i = 1; i < GM_BOOMS; i++) if (gm_boom[i].age > gm_boom[slot].age) slot = i;
        gm_boom[slot] = (GmBoom){a->x, a->y, a->z, a->r, 0};
        db_spawn(a->x, a->y, a->z, a->r, 6, -1);
        a->x = gm_rand(&gm_rng) * 20 - 10; a->y = gm_rand(&gm_rng) * 14 - 7; a->z = 24 + gm_rand(&gm_rng) * 6;   /* rinasce in fondo */
    }
    for (int i = 0; i < GM_BOOMS; i++) if (gm_boom[i].age < 99) { gm_boom[i].age++; gm_boom[i].z -= gm_speed * dt; }
    gm_tick++;
}
/* un solo atlante per tutta la geometria (512x512): cosi' si disegna con una chiamata sola e in ordine di profondita'.
 * Bianco in alto a sinistra, un granello tondo sfumato, la roccia e le lamiere. */
#define GM_WHITE (6.0f / 512)
static void gm_tri(SDL_Vertex *o, const float p[3][2], SDL_Color c) {
    for (int k = 0; k < 3; k++) { o[k].position.x = p[k][0]; o[k].position.y = p[k][1]; o[k].color = c; o[k].tex_coord.x = o[k].tex_coord.y = GM_WHITE; }
}
static void gm_texd(SDL_Vertex *o, const float p[3][2], SDL_Color c, const float uv[3][2]) {
    for (int k = 0; k < 3; k++) { o[k].position.x = p[k][0]; o[k].position.y = p[k][1]; o[k].color = c; o[k].tex_coord.x = uv[k][0]; o[k].tex_coord.y = uv[k][1]; }
}
/* un granello tondo di raggio r: un triangolo che contiene il disco sfumato dell'atlante */
static void gm_dot(SDL_Vertex *o, float x, float y, float r, SDL_Color c) {
    const float p[3][2] = {{x, y - 2 * r}, {x + 1.732f * r, y + r}, {x - 1.732f * r, y + r}};
    static const float uv[3][2] = {{192.0f / 512, 4.0f / 512}, {244.0f / 512, 94.0f / 512}, {140.0f / 512, 94.0f / 512}};
    gm_texd(o, p, c, uv);
}
static void gm_puff(int buf, int kind, float x, float y, float z, float size, int r, int g, int b, int a, float ang) {
    if (gm_nspr[buf] >= GM_SPR || z < .6f || a <= 0) return;
    GmSpr *p = &gm_spr[buf][gm_nspr[buf]++];
    gm_proj(x, y, z, &p->x, &p->y); p->s = size * (float)gm_h / z; p->ang = ang; p->kind = (Uint8)kind;
    p->r = (Uint8)r; p->g = (Uint8)g; p->b = (Uint8)b; p->a = (Uint8)(a > 255 ? 255 : a);
}
static void gm_sprite(int buf, float x, float y, float z, float size, int r, int g, int b) { gm_puff(buf, 0, x, y, z, size, r, g, b, 255, 0); }
static int gm_solid(SDL_Vertex *o, const float (*w)[3], const float (*pr)[2], const Uint8 *F, int nf, const float (*COL)[3]) {
    int order[600]; float depth[600];
    for (int i = 0; i < nf; i++) {
        depth[i] = w[F[i * 4]][2] + w[F[i * 4 + 1]][2] + w[F[i * 4 + 2]][2];
        int j = i;
        while (j > 0 && depth[order[j - 1]] < depth[i]) { order[j] = order[j - 1]; j--; }
        order[j] = i;
    }
    int n = 0;
    for (int i = 0; i < nf; i++) {
        const Uint8 *t = F + order[i] * 4;
        const float *p0 = w[t[0]], *p1 = w[t[1]], *p2 = w[t[2]];
        float ux = p1[0] - p0[0], uy = p1[1] - p0[1], uz = p1[2] - p0[2], vx = p2[0] - p0[0], vy = p2[1] - p0[1], vz = p2[2] - p0[2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        if (nx * (p0[0] - gm_cx) + ny * (p0[1] - gm_cy) + nz * p0[2] > 0) { nx = -nx; ny = -ny; nz = -nz; }   /* normale verso la camera */
        float il = 1.0f / sqrtf(nx * nx + ny * ny + nz * nz + 1e-9f);
        float d = (nx * -.45f + ny * -.82f + nz * -.35f) * il; if (d < 0) d = 0;
        float li = .34f + .66f * d, spec = powf(d, 20) * 60;
        const float *k = COL[t[3]];
        float r = k[0] * li + spec, g = k[1] * li + spec, b = k[2] * li + spec;
        SDL_Color c = {(Uint8)(r > 255 ? 255 : r), (Uint8)(g > 255 ? 255 : g), (Uint8)(b > 255 ? 255 : b), 255};
        const float tri[3][2] = {{pr[t[0]][0], pr[t[0]][1]}, {pr[t[1]][0], pr[t[1]][1]}, {pr[t[2]][0], pr[t[2]][1]}};
        gm_tri(o + n, tri, c); n += 3;
    }
    return n;
}

/* ---- il nemico: due scafi affusolati e la cabina al centro (disegno nostro), piccolo a meta' prova e gigantesco a tre quarti ---- */
typedef struct { int on, big; float x, y, z, scale, boom; } GmFoe;   /* boom: secondi dall'esplosione, < 0 = ancora intero */
static GmFoe gm_foe(void) {
    GmFoe f = {0, 0, 0, 0, 0, 0, -1};
    for (int big = 0; big < 2; big++) {
        if (big && gm_fly_in.on) break;
        float start = gm_total * (big ? .52f : .48f), dur = big ? gm_total * .21f : 3.0f, t = gm_now - start;
        if (t < 0 || t > dur + (big ? 10.0f : 3.0f)) continue;
        float u = t < dur ? t / dur : 1;
        f.on = 1; f.big = big; f.boom = t - dur;
        if (big) { float far = (1 - u) * (1 - u); f.z = 27 + 520 * far; f.x = -.11f * f.z; f.y = -.11f * f.z; f.scale = 1; }   /* da un puntino fino a riempire lo schermo */
        else { f.x = -5 + 5.6f * u; f.y = -.7f + .35f * u; f.z = 11 - 3 * u; f.scale = 1.1f; }
    }
    return f;
}
static int gm_enemy(SDL_Vertex *o, const GmFoe *f) {
    static const float COL[4][3] = {{150, 138, 160}, {175, 48, 58}, {82, 70, 92}, {255, 120, 90}};
    float P[22][3];
    Uint8 F[28][4];
    int nv = 0, nf = 0;
    /* tre fusi a sezione quadrata: scafo sinistro, scafo destro, cabina. Punta, coda e quattro punti di mezzo */
    const float part[3][6] = {{-.82f, .17f, 1.5f, -1.1f, -.1f, 0}, {.82f, .17f, 1.5f, -1.1f, -.1f, 0}, {0, .33f, .6f, -.5f, .05f, 2}};   /* x, raggio, punta, coda, z di mezzo, colore */
    for (int k = 0; k < 3; k++) {
        float x = part[k][0], r = part[k][1];
        const float q[6][3] = {{x, 0, part[k][2]}, {x, 0, part[k][3]}, {x, -r, part[k][4]}, {x + r, 0, part[k][4]}, {x, r, part[k][4]}, {x - r, 0, part[k][4]}};
        memcpy(P[nv], q, sizeof q);
        for (int i = 0; i < 4; i++) for (int e = 0; e < 2; e++, nf++) {
            F[nf][0] = (Uint8)(nv + e); F[nf][1] = (Uint8)(nv + 2 + i); F[nf][2] = (Uint8)(nv + 2 + (i + 1) % 4);
            F[nf][3] = (Uint8)(k == 2 ? (e == 0 && (i == 0 || i == 3) ? 3 : 2) : (e == 0 ? 1 : 0));   /* punte degli scafi rosse, vetro della cabina */
        }
        nv += 6;
    }
    for (int side = -1; side <= 1; side += 2, nv += 2) {   /* i due bracci che reggono gli scafi */
        int hull = side < 0 ? 0 : 6, inner = hull + (side < 0 ? 3 : 5), cab = 12 + (side < 0 ? 5 : 3);
        P[nv][0] = side * .7f; P[nv][1] = 0; P[nv][2] = -.55f;
        P[nv + 1][0] = side * .24f; P[nv + 1][1] = 0; P[nv + 1][2] = -.3f;
        const Uint8 tri[2][4] = {{(Uint8)cab, (Uint8)inner, (Uint8)nv, 2}, {(Uint8)cab, (Uint8)nv, (Uint8)(nv + 1), 2}};
        memcpy(F[nf], tri, sizeof tri); nf += 2;
    }
    float yaw = .85f, roll = .35f * sinf(gm_now * 1.3f), pitch = .5f, cy = cosf(yaw), sy = sinf(yaw), cr = cosf(roll), sr = sinf(roll), cp = cosf(pitch), sp = sinf(pitch), w[22][3], pr[22][2];
    for (int i = 0; i < nv; i++) {
        float x = P[i][0] * cr - P[i][1] * sr, y = P[i][0] * sr + P[i][1] * cr, z = P[i][2];
        float x1 = x * cy + z * sy, z1 = -x * sy + z * cy, y2 = y * cp + z1 * sp, z2 = -y * sp + z1 * cp;   /* di tre quarti, un po' dall'alto */
        w[i][0] = f->x + x1 * f->scale; w[i][1] = f->y + y2 * f->scale; w[i][2] = f->z + z2 * f->scale;
        gm_proj(w[i][0], w[i][1], w[i][2], &pr[i][0], &pr[i][1]);
    }
    return gm_solid(o, (const float (*)[3])w, (const float (*)[2])pr, &F[0][0], nf, COL);
}
/* La portaerei (disegno nostro, della stessa famiglia del caccia a due scafi): due ponti lunghi, spina centrale, torri e motori.
 * Grande quasi come il pianeta. Quando esplode si spezza in due meta' che si allontanano. */
static void gm_carrier_pt(const GmFoe *f, float x, float y, float z, int half, float *out) {
    x *= 1.45f; y *= 1.7f; z *= 1.45f;   /* piu' grande dello schermo */
    float br = f->boom > 1.5f ? f->boom - 1.5f : 0, tilt = half * br * .035f, ct = cosf(tilt), st = sinf(tilt);
    float x1 = x * ct - y * st, y1 = x * st + y * ct;
    x1 += half * br * 1.1f; y1 += br * br * .012f * (half > 0 ? 1.6f : .6f);
    float cy = cosf(.42f), sy = sinf(.42f), x2 = x1 * cy + z * sy, z2 = -x1 * sy + z * cy;   /* di tre quarti */
    float cp = cosf(.30f), sp = sinf(.30f), y3 = y1 * cp + z2 * sp, z3 = -y1 * sp + z2 * cp;
    out[0] = f->x + x2; out[1] = f->y + y3; out[2] = f->z + z3;
}
static int gm_carrier(SDL_Vertex *o, const GmFoe *f);   /* in wreck.h, con la forma */
/* La navicella: x a destra, y in basso, z in avanti. Facce illuminate da tutti e due i lati e ordinate per profondita'. */
static int gm_ship(SDL_Vertex *o) {
    enum { N, T1, L1, B1, R1, T2, L2, B2, R2, RF, RB, RTF, RTB, LF, LB, LTF, LTB, RFU, LFU, C0, CF, CL, CR, CB, FF, FT, FL, FR, RI, LI, RO, LO };
    static const float P[32][3] = {
        {0, 0, .78f}, {0, -.15f, .15f}, {-.15f, 0, .15f}, {0, .09f, .15f}, {.15f, 0, .15f}, {0, -.13f, -.45f}, {-.19f, 0, -.45f}, {0, .09f, -.45f}, {.19f, 0, -.45f},
        {.13f, .01f, .24f}, {.17f, .01f, -.42f}, {.66f, .04f, -.28f}, {.66f, .04f, -.50f}, {-.13f, .01f, .24f}, {-.17f, .01f, -.42f}, {-.66f, .04f, -.28f}, {-.66f, .04f, -.50f},
        {.66f, -.19f, -.54f}, {-.66f, -.19f, -.54f},   /* derive dritte, con spessore: di taglio non spariscono */
        {0, -.21f, .06f}, {0, -.09f, .46f}, {-.09f, -.11f, .08f}, {.09f, -.11f, .08f}, {0, -.14f, -.14f},
        {0, -.13f, -.14f}, {0, -.37f, -.48f}, {-.007f, -.12f, -.46f}, {.007f, -.12f, -.46f}, {.653f, .04f, -.50f}, {-.653f, .04f, -.50f}, {.667f, .04f, -.50f}, {-.667f, .04f, -.50f}};
    static const struct { Uint8 a, b, c, col; } F[] = {
        {N, T1, R1, 0}, {N, R1, B1, 3}, {N, B1, L1, 3}, {N, L1, T1, 0},
        {T1, T2, R2, 0}, {T1, R2, R1, 0}, {R1, R2, B2, 3}, {R1, B2, B1, 3}, {B1, B2, L2, 3}, {B1, L2, L1, 3}, {L1, L2, T2, 0}, {L1, T2, T1, 0},
        {T2, R2, B2, 4}, {T2, B2, L2, 4},
        {RF, RTF, RTB, 1}, {RF, RTB, RB, 1}, {LF, LTF, LTB, 1}, {LF, LTB, LB, 1},
        {RTF, RFU, RI, 2}, {RI, RFU, RTB, 2}, {RTF, RFU, RO, 2}, {RO, RFU, RTB, 2}, {LTF, LFU, LI, 2}, {LI, LFU, LTB, 2}, {LTF, LFU, LO, 2}, {LO, LFU, LTB, 2}, {FF, FT, FL, 2}, {FF, FT, FR, 2}, {FL, FT, FR, 2},
        {CF, CR, C0, 5}, {CF, C0, CL, 5}, {CR, CB, C0, 5}, {CB, CL, C0, 5}};
    static const float COL[6][3] = {{225, 230, 240}, {170, 178, 198}, {245, 135, 45}, {140, 145, 162}, {55, 55, 70}, {70, 185, 255}};
    enum { NF = sizeof F / sizeof F[0] };
    float roll = gm_vx * .32f + gm_turn * 1.1f, pitch = gm_vy * .18f;
    if (roll > .7f) roll = .7f; if (roll < -.7f) roll = -.7f; if (pitch > .3f) pitch = .3f; if (pitch < -.3f) pitch = -.3f;
    float cr = cosf(roll), sr = sinf(roll), cp = cosf(pitch), sp = sinf(pitch), w[32][3], pr[32][2];
    for (int i = 0; i < 32; i++) {
        float x = P[i][0] * cr - P[i][1] * sr, y = P[i][0] * sr + P[i][1] * cr, z = P[i][2];
        float y1 = y * cp + z * sp, z1 = -y * sp + z * cp;
        w[i][0] = x + gm_sx; w[i][1] = y1 + gm_sy; w[i][2] = z1 + GM_SHIPZ;
        gm_proj(w[i][0], w[i][1], w[i][2], &pr[i][0], &pr[i][1]);
    }
    return gm_solid(o, (const float (*)[3])w, (const float (*)[2])pr, &F[0].a, NF, COL);
}
static int gm_foefx(SDL_Vertex *o, int buf, const GmFoe *f) {
    int n = 0;
    float size = f->big ? 1.0f : .34f;
    if (f->boom < 0) {   /* ancora intero: nucleo rosso, raffiche della navicella, colpi a segno */
        gm_sprite(buf, f->x, f->y, f->z - .4f * f->scale, f->scale * .6f, 255, 60, 50);
        for (int k = 0; k < 6; k++) {
            float ph = fmodf(gm_now * 2.6f + k / 6.0f, 1.0f), side = k & 1 ? .6f : -.6f, p[3][2];
            float x0 = gm_sx + side, y0 = gm_sy, z0 = GM_SHIPZ + .3f, x = x0 + (f->x - x0) * ph, y = y0 + (f->y - y0) * ph, z = z0 + (f->z - z0) * ph, back = ph > .12f ? ph - .12f : 0, w = .05f * (float)gm_h / z;
            gm_proj(x0 + (f->x - x0) * back, y0 + (f->y - y0) * back, z0 + (f->z - z0) * back, &p[0][0], &p[0][1]);
            gm_proj(x, y, z, &p[1][0], &p[1][1]);
            p[2][0] = p[1][0] + w; p[2][1] = p[1][1]; p[1][0] -= w;
            gm_tri(o + n, (const float (*)[2])p, (SDL_Color){140, 255, 170, 255}); n += 3;
        }
        for (int k = 0; k < 3; k++) {
            float ph = fmodf(gm_now * 3.1f + k * .37f, 1.0f), a = floorf(gm_now * 3.1f + k * .37f) * 2.39996f + k * 2;
            gm_sprite(buf, f->x + cosf(a) * f->scale * .5f, f->y + sinf(a) * f->scale * .4f, f->z - f->scale * .5f, f->scale * (.3f + ph * .7f), (int)(255 * (1 - ph)), (int)(170 * (1 - ph)), 40);
        }
        if (f->big) for (int k = 0; k < 9; k++) {   /* gli incendi si moltiplicano prima dell'esplosione */
            float t = f->boom + 4.5f - k * .45f, at[3];
            if (t <= 0) continue;
            gm_carrier_pt(f, -11 + ((k * 7) % 9) * 2.6f, k & 1 ? -.6f : .8f, k & 1 ? -1.4f : -4.0f, 0, at);
            for (int i = 0; i < 3; i++) {
                float q = fmodf(t * 1.3f + i / 3.0f, 1.0f);
                gm_puff(buf, 2, at[0] + q * .8f, at[1] - q * 2.2f, at[2], .8f + q * 2, 40, 34, 40, (int)(170 * (1 - q)), i * 100 + t * 20);
                gm_puff(buf, 1, at[0], at[1] - q * .5f, at[2] - .2f, .7f + q * .8f, 255, (int)(200 - 120 * q), 40, (int)(230 * (1 - q)), i * 120 + t * 60);
            }
        }
        return n;
    }
    float len = f->big ? 10.0f : 3.0f, t0 = f->boom;
    if (t0 >= len) return 0;
    int sites = f->big ? 22 : 1, puffs = f->big ? 5 : 12, sparks = f->big ? 260 : 90;
    float end = 1 - t0 / len;
    for (int pass = 2; pass >= 1; pass--)   /* prima il fumo (copre), poi le fiamme (si sommano) */
    for (int k = 0; k < sites; k++) {
        float delay = f->big ? (k % 11) * .28f + (k / 11) * .9f : 0, t = t0 - delay, at[3] = {f->x, f->y, f->z};
        if (t < 0) continue;
        if (f->big) gm_carrier_pt(f, -12 + ((k * 7) % 22) * 1.2f, -.3f + (k % 3) * .7f, -3.2f + (k % 4) * 1.6f, ((k * 7) % 22) < 9 ? -1 : 1, at);
        float base = f->big ? 3.2f : 1.0f;
        for (int i = 0; i < puffs; i++) {
            float a = (k * 13 + i) * 2.39996f, d = base * (.25f + (i % 4) * .22f) * sqrtf(t) * (pass == 2 ? 1.5f : 1.0f), rise = pass == 2 ? -t * base * .12f : 0;
            float life = (pass == 2 ? (f->big ? 6.5f : 2.8f) : (f->big ? 4.2f : 1.5f)) * (.7f + (i % 3) * .2f), q = t / life;
            if (q >= 1) continue;
            float size = base * (pass == 2 ? .9f + q * 2.2f : .6f + sqrtf(q) * 1.6f), ang = a * 57.3f + t * (i & 1 ? 25 : -25);
            float px = at[0] + cosf(a) * d, py = at[1] + sinf(a) * d * .8f + rise;
            if (pass == 2) { int v = 30 + (i % 3) * 14; gm_puff(buf, 2, px, py, at[2] - .2f, size, v + (int)(90 * (1 - q) * (1 - q)), v, v + 6, (int)(210 * (q < .15f ? q / .15f : 1 - q) * (end * 2 > 1 ? 1 : end * 2)), ang); }
            else { float h = 1 - q; gm_puff(buf, 1, px, py, at[2] - .4f, size, 255, (int)(70 + 180 * h * h), (int)(20 + 180 * h * h * h * h), (int)(255 * h), ang); }
        }
        if (t < .45f) gm_sprite(buf, at[0], at[1], at[2] - .5f, base * (2.5f + t * 9), (int)(255 * (1 - t / .45f)), (int)(235 * (1 - t / .45f)), (int)(190 * (1 - t / .45f)));
    }
    if (f->big && t0 > 3.0f) {   /* il reattore: una palla di fuoco grande quanto un pianeta e l'onda d'urto */
        float t = t0 - 3.0f, q = t / 4.5f;
        if (q < 1) {
            float h = 1 - q, grow = 1 - (1 - q) * (1 - q) * (1 - q);
            for (int i = 0; i < 14; i++) {
                float a = i * 2.39996f, d = i ? (1.5f + (i % 4) * 1.1f) * grow * 2 : 0;
                gm_puff(buf, 1, f->x + cosf(a) * d, f->y + sinf(a) * d * .8f, f->z - 1, (i ? 7.0f : 16.0f) + grow * (i ? 8.0f : 14.0f), 255, (int)(60 + 190 * h * h), (int)(15 + 200 * h * h * h), (int)((i ? 210 : 255) * h), a * 57.3f + t * (i & 1 ? 20 : -20));
            }
            float r0 = t * 8.5f, th = .25f + 1.1f * h;
            SDL_Color rc = {255, (Uint8)(150 + 100 * h), (Uint8)(90 + 160 * h), (Uint8)(230 * h)};
            for (int i = 0; i < 64; i++) {
                float v[4][2], p[3][2];
                for (int j = 0; j < 4; j++) { float a = (i + (j & 1)) * 6.28318f / 64, r = r0 + (j & 2 ? th : 0); gm_proj(f->x + cosf(a) * r, f->y + sinf(a) * r * .34f + cosf(a) * r * .1f, f->z - 2, &v[j][0], &v[j][1]); }
                memcpy(p, v, sizeof p); gm_tri(o + n, (const float (*)[2])p, rc); n += 3;
                memcpy(p, v + 1, sizeof p); gm_tri(o + n, (const float (*)[2])p, rc); n += 3;
            }
        }
    }
    for (int k = 0; k < sparks; k++) {   /* scintille: trattini lungo la traiettoria */
        float delay = f->big ? (k % 13) * .25f : 0, t = t0 - delay, life = .8f + (k % 7) * (f->big ? .55f : .25f);
        if (t <= 0 || t >= life) continue;
        float a = k * 2.39996f, el = asinf(((k * 37) % 101) / 50.5f - 1), v = (f->big ? 3.5f : 2.2f) * (.4f + (k % 9) * .17f), q = 1 - t / life, pos[2][3], p[3][2];
        float at[3] = {f->x, f->y, f->z};
        if (f->big) gm_carrier_pt(f, -12 + ((k * 7) % 22) * 1.2f, 0, -2 + (k % 3) * 2.0f, ((k * 7) % 22) < 9 ? -1 : 1, at);
        for (int j = 0; j < 2; j++) {
            float tt = t - j * (f->big ? .22f : .1f); if (tt < 0) tt = 0;
            float d = v * (1 - expf(-tt * 1.1f)) / 1.1f * 2.2f;
            pos[j][0] = at[0] + cosf(a) * cosf(el) * d; pos[j][1] = at[1] + sinf(el) * d + tt * tt * .12f; pos[j][2] = at[2] + sinf(a) * cosf(el) * d * .5f;
        }
        if (pos[0][2] < 1.5f || pos[1][2] < 1.5f) continue;
        float w = 1.0f + (f->big ? .5f : .3f) * (k % 3);
        gm_proj(pos[0][0], pos[0][1], pos[0][2], &p[0][0], &p[0][1]); gm_proj(pos[1][0], pos[1][1], pos[1][2], &p[1][0], &p[1][1]);
        float dx = p[0][0] - p[1][0], dy = p[0][1] - p[1][1], l = sqrtf(dx * dx + dy * dy) + .01f;
        p[2][0] = p[0][0] + dy / l * w; p[2][1] = p[0][1] - dx / l * w; p[0][0] -= dy / l * w; p[0][1] += dx / l * w;
        gm_tri(o + n, (const float (*)[2])p, (SDL_Color){255, (Uint8)(120 + 135 * q), (Uint8)(200 * q * q), 255}); n += 3;
    }
    if (f->big && f->boom < .8f) gm_view[buf].flash = 1 - f->boom / .8f;
    if (f->big && f->boom > 3.2f && f->boom < 4.0f) gm_view[buf].flash = .8f * (1 - (f->boom - 3.2f) / .8f);   /* il reattore */
    return n;
}
static int gm_effects(SDL_Vertex *o, int buf) {   /* colpi, schegge e bagliori */
    int n = 0;
    float flick = 1 + .18f * sinf(gm_tick * 2.1f);
    for (int e = -1; e <= 1; e += 2) {
        gm_sprite(buf, gm_sx + e * .09f, gm_sy, GM_SHIPZ - .5f, .34f * flick, 90, 150, 255);
        gm_sprite(buf, gm_sx + e * .09f, gm_sy, GM_SHIPZ - .5f, .13f, 220, 235, 255);
    }
    for (int k = 0; k < GM_BOLTS; k++) {
        const GmBolt *b = &gm_bolt[k];
        if (b->life <= 0) continue;
        float tx, ty, tzz;
        if (b->target < 0) gm_aim(&tx, &ty, &tzz); else { tx = gm_ast[b->target].x; ty = gm_ast[b->target].y; tzz = gm_ast[b->target].z; }
        float dx = tx - b->x, dy = ty - b->y, dz = tzz - b->z, d = sqrtf(dx * dx + dy * dy + dz * dz) + .001f, len = 2.4f / d;
        float p[3][2], w = .06f * (float)gm_h / b->z, tz = b->z - dz * len;
        if (tz < GM_SHIPZ) { len *= (b->z - GM_SHIPZ) / (b->z - tz + .001f); tz = b->z - dz * len; }
        gm_proj(b->x - dx * len, b->y - dy * len, tz, &p[0][0], &p[0][1]);
        gm_proj(b->x, b->y, b->z, &p[1][0], &p[1][1]);
        p[2][0] = p[1][0] + w; p[2][1] = p[1][1]; p[1][0] -= w;
        gm_tri(o + n, (const float (*)[2])p, (SDL_Color){140, 255, 170, 255}); n += 3;
        gm_sprite(buf, b->x, b->y, b->z, .7f, 60, 255, 130);
    }
    for (int i = 0; i < GM_BOOMS; i++) {
        const GmBoom *x = &gm_boom[i];
        if (x->age > 20 || x->z < 1.5f) continue;
        float fade = 1 - x->age / 21.0f;
        gm_sprite(buf, x->x, x->y, x->z, x->r * (3 + x->age * .35f), (int)(255 * fade), (int)(160 * fade * fade), (int)(60 * fade * fade));
        for (int k = 0; k < GM_SPARKS; k++) {
            float a = k * 2.39996f, el = (k % 5 - 2) * .35f, sp = (.05f + (k % 4) * .022f) * x->age + x->r * .4f, size = x->r * .16f * fade;
            float px = x->x + cosf(a) * cosf(el) * sp, py = x->y + sinf(el) * sp, pz = x->z + sinf(a) * cosf(el) * sp, p[3][2];
            if (pz < 1) continue;
            gm_proj(px, py - size, pz, &p[0][0], &p[0][1]); gm_proj(px + size, py + size, pz, &p[1][0], &p[1][1]); gm_proj(px - size, py + size * .5f, pz, &p[2][0], &p[2][1]);
            gm_tri(o + n, (const float (*)[2])p, (SDL_Color){255, (Uint8)(110 + 130 * fade), (Uint8)(40 * fade), 255}); n += 3;
        }
    }
    return n;
}

/* ---- lavoro CPU di un fotogramma, diviso in fette ---- */
static void gm_particles(int i0, int i1) {
    const float dt = 1.0f / 30 / GM_SUB;
    float f = (float)gm_h;
    for (int i = i0; i < i1; i++) {
        GmPart *p = &gm_part[i];
        { float x = p->x; p->x -= p->z * gm_turn / 30; p->z += x * gm_turn / 30; }
        for (int s = 0; s < GM_SUB; s++) {
            float ax = 0, ay = 0, az = 0; int hit = 0;
            for (int j = 0; j < GM_AST; j++) {
                const GmAst *a = &gm_ast[j];
                float dx = a->x - p->x, dy = a->y - p->y, dz = a->z - p->z, d2 = dx * dx + dy * dy + dz * dz;
                if (d2 < a->r * a->r * .5f) hit = 1;
                d2 += .35f;
                float k = a->r * a->r * a->r * 3.0f / (d2 * sqrtf(d2));
                ax += dx * k; ay += dy * k; az += dz * k;
            }
            p->vx += ax * dt; p->vy += ay * dt; p->vz += az * dt;
            p->x += p->vx * dt; p->y += p->vy * dt; p->z += (p->vz - gm_speed) * dt;
            if (hit || p->z < 2 || p->z > 32 || fabsf(p->x) > 14 || fabsf(p->y) > 10) gm_part_new(p, 0);
        }
        float iz = 1.0f / p->z, sx, sy, sz = f * .03f * iz;
        gm_proj(p->x, p->y, p->z, &sx, &sy);
        if (sz < 1) sz = 1;
        sz *= .9f;
        float li = 1 - p->z / 34;
        SDL_Color c = {(Uint8)(255 * li), (Uint8)(190 * li), (Uint8)(120 * li), 255};
        gm_dot(&gm_pv[i * 3], sx, sy, sz * 1.15f, c);
    }
}
static void gm_rocks(int i0, int i1) {   /* ruota, illumina e proietta; solo le facce verso la camera */
    const float lx = -.55f, ly = -.66f, lz = -.51f;
    for (int i = i0; i < i1; i++) {
        const GmAst *a = &gm_ast[i];
        float cx = cosf(a->ax), sx = sinf(a->ax), cy = cosf(a->ay), sy = sinf(a->ay), w[GM_VERT][3], pr[GM_VERT][2];
        for (int v = 0; v < GM_VERT; v++) {
            float x = gm_mesh[i][v][0], y = gm_mesh[i][v][1], z = gm_mesh[i][v][2];
            float y1 = y * cx - z * sx, z1 = y * sx + z * cx, x2 = x * cy + z1 * sy, z2 = -x * sy + z1 * cy;
            w[v][0] = x2 + a->x; w[v][1] = y1 + a->y; w[v][2] = z2 + a->z;
            gm_proj(w[v][0], w[v][1], w[v][2], &pr[v][0], &pr[v][1]);
        }
        int n = 0;
        float fog = a->z / 34; if (fog > 1) fog = 1;
        for (int t = 0; t < GM_FACE; t++) {
            const float *p0 = w[gm_faces[t][0]], *p1 = w[gm_faces[t][1]], *p2 = w[gm_faces[t][2]];
            float ux = p1[0] - p0[0], uy = p1[1] - p0[1], uz = p1[2] - p0[2], vx = p2[0] - p0[0], vy = p2[1] - p0[1], vz = p2[2] - p0[2];
            float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            if (nx * (p0[0] - a->x) + ny * (p0[1] - a->y) + nz * (p0[2] - a->z) < 0) { nx = -nx; ny = -ny; nz = -nz; }   /* normale verso fuori */
            if (nx * (p0[0] - gm_cx) + ny * (p0[1] - gm_cy) + nz * p0[2] >= 0) continue;
            float il = 1.0f / sqrtf(nx * nx + ny * ny + nz * nz + 1e-9f);
            nx *= il; ny *= il; nz *= il;
            float d = nx * lx + ny * ly + nz * lz; if (d < 0) d = 0;
            float spec = powf(d, 18) * 70, li = .18f + .82f * d;
            float cr = (a->cr * li + spec) * (1 - fog) + 14 * fog, cg = (a->cg * li + spec) * (1 - fog) + 12 * fog, cb = (a->cb * li + spec) * (1 - fog) + 30 * fog;
            cr *= 1.4f; cg *= 1.4f; cb *= 1.4f;   /* la texture scurisce */
            SDL_Color col = {(Uint8)(cr > 255 ? 255 : cr), (Uint8)(cg > 255 ? 255 : cg), (Uint8)(cb > 255 ? 255 : cb), 255};
            int axis;
            { const float *q0 = gm_mesh[i][gm_faces[t][0]], *q1 = gm_mesh[i][gm_faces[t][1]], *q2 = gm_mesh[i][gm_faces[t][2]];
              float mx = fabsf(q0[0] + q1[0] + q2[0]), my = fabsf(q0[1] + q1[1] + q2[1]), mz = fabsf(q0[2] + q1[2] + q2[2]);
              axis = mx > my && mx > mz ? 0 : my > mz ? 1 : 2; }
            for (int k = 0; k < 3; k++, n++) {
                SDL_Vertex *o = &gm_scr[i][n];
                o->position.x = pr[gm_faces[t][k]][0]; o->position.y = pr[gm_faces[t][k]][1]; o->color = col;
                const float *m = gm_mesh[i][gm_faces[t][k]];
                float mu = (axis == 0 ? m[1] : m[0]) / a->r, mv = (axis == 2 ? m[1] : m[2]) / a->r;
                mu = mu * .36f + .5f; mv = mv * .36f + .5f; mu = mu < 0 ? 0 : mu > 1 ? 1 : mu; mv = mv < 0 ? 0 : mv > 1 ? 1 : mv;
                o->tex_coord.x = (2 + mu * 250) / 512; o->tex_coord.y = (258 + mv * 250) / 512;
            }
        }
        gm_scr_n[i] = n;
    }
}
static void gm_slice(int id, int n) {
    gm_particles(GM_PART * id / n, GM_PART * (id + 1) / n);
    gm_rocks(GM_AST * id / n, GM_AST * (id + 1) / n);
}
static int gm_worker(void *u) {
    int id = (int)(intptr_t)u;
    for (;;) {
        SDL_SemWait(gp.go[id]);
        if (SDL_AtomicGet(&gp.stop)) break;
        gm_slice(id, gp.n);
        SDL_SemPost(gp.done);
    }
    return 0;
}
static void gm_pool_stop(void) {
    SDL_AtomicSet(&gp.stop, 1);
    for (int i = 1; i < gp.n; i++) if (gp.th[i]) { SDL_SemPost(gp.go[i]); SDL_WaitThread(gp.th[i], NULL); gp.th[i] = NULL; }
    for (int i = 1; i < gp.n; i++) if (gp.go[i]) { SDL_DestroySemaphore(gp.go[i]); gp.go[i] = NULL; }
    if (gp.done) { SDL_DestroySemaphore(gp.done); gp.done = NULL; }
    gp.n = 1;
}
static void gm_pool_start(int n) {   /* n fette: la prima la fa chi chiama */
    SDL_AtomicSet(&gp.stop, 0);
    gp.done = SDL_CreateSemaphore(0);
    gp.n = n;
    for (int i = 1; i < n; i++) {
        gp.go[i] = SDL_CreateSemaphore(0);
        gp.th[i] = SDL_CreateThread(gm_worker, "game", (void *)(intptr_t)i);
        if (!gp.th[i]) { gp.n = i; break; }
    }
}
#include "wreck.h"
static void gm_frame(int buf) {
    const float dt = 1.0f / 30;
    for (int i = 0; i < GM_AST; i++) {
        GmAst *a = &gm_ast[i];
        a->z -= (a->vz + gm_speed) * dt; a->ax += a->sx * dt; a->ay += a->sy * dt;
        if (a->z < 2.5f + a->r) a->z += 27;
    }
    gm_world();
    for (int i = 1; i < gp.n; i++) SDL_SemPost(gp.go[i]);
    gm_slice(0, gp.n);
    for (int i = 1; i < gp.n; i++) SDL_SemWait(gp.done);
    int order[GM_AST];
    for (int i = 0; i < GM_AST; i++) {   /* dal piu' lontano al piu' vicino */
        int j = i;
        while (j > 0 && gm_ast[order[j - 1]].z < gm_ast[i].z) { order[j] = order[j - 1]; j--; }
        order[j] = i;
    }
    SDL_Vertex *o = gm_out[buf];
    int n = 0;
    for (int i = 0; i < GM_PART; i++) if (gm_part[i].z > 14) { memcpy(o + n, &gm_pv[i * 3], 3 * sizeof *o); n += 3; }
    int drawn = 0, foed = 0;
    GmFoe foe = gm_foe();
    gm_nspr[buf] = 0;
    gm_view[buf].head = gm_head; gm_view[buf].turn = gm_turn; gm_view[buf].flash = 0;
    {   /* velocita' della luce: in volo col gas a fondo; nella prova all'arrivo (primi secondi) e alla partenza (ultimi). Solo disegno */
        float a = (4.5f - gm_now) / 2, b = (gm_now - (gm_total - 4)) / 2, w = gm_fly_in.on ? (gm_speed - 8) / 5 : a > b ? a : b;
        gm_view[buf].warp = w < 0 ? 0 : w > 1 ? 1 : w;
    }
    if (foe.on && foe.big && foe.boom <= 1.5f) { n += gm_carrier(o + n, &foe); foed = 1; }
    int cvn = 0;
    if (!foe.on || foe.boom < 0) db_broke[foe.big ? 1 : 0] = 0;
    else if (!foe.big && !db_broke[0]) { db_spawn(foe.x, foe.y, foe.z, 1.3f, 26, 0); db_spawn(foe.x, foe.y, foe.z, 1.0f, 10, 1); db_broke[0] = 1; }
    else if (foe.big && foe.boom > 1.5f && !db_broke[1]) {   /* la portaerei lascia i suoi pezzi in mezzo al campo */
        for (int k = 0; k < 40; k++) { float w[3]; gm_carrier_pt(&foe, -12 + (k % 20) * 1.35f, (k % 3 - 1) * .6f, k < 20 ? -3.0f : 3.0f, k % 20 < 9 ? -1 : 1, w); db_spawn(w[0], w[1], w[2], 3.0f, 5, k % 7 == 0 ? 1 : k % 3 ? 0 : 2); }
        if (!gm_fly_in.on) {   /* e i pezzi veri dello scafo restano li': ci si passa in mezzo */
            gm_carrier_pt(&foe, 0, 0, 0, 1, cv.o); cv.on = 1; cv.boom = 0; cv.psi = .42f; cv.s = 1.45f; cv.sy = 1.7f;
        }
        db_broke[1] = 1;
    }
    cv_step(dt);
    db_step(dt); cv_build();
    for (int i = 0; i < GM_AST; i++) {
        int a = order[i];
        if (!foed && foe.on && !foe.big && foe.boom < 0 && gm_ast[a].z < foe.z) { n += gm_enemy(o + n, &foe); foed = 1; }
        n += cv_emit(o + n, &cvn, gm_ast[a].z);
        if (!drawn && gm_ast[a].z < GM_SHIPZ) { n += cv_emit(o + n, &cvn, GM_SHIPZ); n += gm_ship(o + n); drawn = 1; }
        memcpy(o + n, gm_scr[a], gm_scr_n[a] * sizeof *o); n += gm_scr_n[a];
    }
    if (!foed && foe.on && !foe.big && foe.boom < 0) n += gm_enemy(o + n, &foe);
    if (!drawn) { n += cv_emit(o + n, &cvn, GM_SHIPZ); n += gm_ship(o + n); }
    n += cv_emit(o + n, &cvn, -1e9f);
    if (gm_fly_in.on) n += cv_fx(o + n, buf);
    if (foe.on) n += gm_foefx(o + n, buf, &foe);
    n += gm_effects(o + n, buf);
    for (int i = 0; i < GM_PART; i++) if (gm_part[i].z <= 14) { memcpy(o + n, &gm_pv[i * 3], 3 * sizeof *o); n += 3; }
    gm_nv[buf] = n;
}

/* ---- disegno (solo dal ciclo principale) ---- */
static SDL_Texture *gm_texture(const Uint32 *px, int side) {
    SDL_Texture *t = SDL_CreateTexture(R, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, side, side);
    if (t) { SDL_UpdateTexture(t, NULL, px, side * 4); SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); }
    return t;
}
static float gm_noise(int x, int y, int cell, int seed) {
    int xi = x / cell, yi = y / cell; float fx = (float)(x % cell) / cell, fy = (float)(y % cell) / cell, v[4];
    for (int i = 0; i < 4; i++) { Uint32 h = (Uint32)(xi + (i & 1)) * 374761393u + (Uint32)(yi + (i >> 1)) * 668265263u + (Uint32)seed * 977u; h = (h ^ (h >> 13)) * 1274126177u; v[i] = (h >> 24) / 255.0f; }
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    return (v[0] * (1 - fx) + v[1] * fx) * (1 - fy) + (v[2] * (1 - fx) + v[3] * fx) * fy;
}
static void gm_textures(void) {
    static Uint32 px[256 * 256];
    for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
        float dx = (x - 63.5f) / 64, dy = (y - 63.5f) / 64, a = 1 - sqrtf(dx * dx + dy * dy);
        if (a < 0) a = 0;
        px[y * 128 + x] = ((Uint32)(a * a * 255) << 24) | 0x00ffffffu;
    }
    gm_glow = gm_texture(px, 128);
    if (gm_glow) SDL_SetTextureBlendMode(gm_glow, SDL_BLENDMODE_ADD);
    for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) {   /* pianeta a bande, illuminato di lato */
        float dx = (x - 127.5f) / 127, dy = (y - 127.5f) / 127, d2 = dx * dx + dy * dy;
        if (d2 > 1) { px[y * 256 + x] = 0; continue; }
        float nz = sqrtf(1 - d2), li = -.55f * dx - .66f * dy + .51f * nz;
        if (li < 0) li = 0;
        float band = .5f + .5f * sinf(dy * 17 + sinf(dx * 6) * 1.4f), edge = (1 - d2) * 40 > 1 ? 1 : (1 - d2) * 40;
        int cr = (int)((60 + 70 * band) * (.08f + li)), cg = (int)((45 + 35 * band) * (.08f + li)), cb = (int)((90 + 30 * band) * (.08f + li));
        px[y * 256 + x] = ((Uint32)(edge * 255) << 24) | ((Uint32)(cr > 255 ? 255 : cr) << 16) | ((Uint32)(cg > 255 ? 255 : cg) << 8) | (Uint32)(cb > 255 ? 255 : cb);
    }
    gm_planet = gm_texture(px, 256);
    {
        static Uint32 at[512 * 512];
        for (int i = 0; i < 512 * 512; i++) at[i] = 0;
        for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) at[y * 512 + x] = 0xffffffffu;
        for (int y = 0; y < 128; y++) for (int x = 128; x < 256; x++) {   /* granello: centro (192, 64), raggio 30 */
            float dx = x - 192.0f, dy = y - 64.0f, a = 1 - sqrtf(dx * dx + dy * dy) / 30;
            a = a < 0 ? 0 : a * 1.8f > 1 ? 1 : a * 1.8f;
            at[y * 512 + x] = ((Uint32)(a * 255) << 24) | 0x00ffffffu;
        }
        float cra[40][3];
        Uint32 rng = 5150u;
        for (int i = 0; i < 40; i++) { cra[i][0] = gm_rand(&rng) * 256; cra[i][1] = gm_rand(&rng) * 256; cra[i][2] = 4 + gm_rand(&rng) * gm_rand(&rng) * 26; }
        for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) {   /* roccia: rumore a ottave e crateri con il bordo in luce */
            float n = gm_noise(x, y, 48, 21) * .4f + gm_noise(x, y, 17, 22) * .3f + gm_noise(x, y, 6, 23) * .2f + gm_noise(x, y, 2, 24) * .1f, v = .42f + n * .85f;
            float crack = fabsf(gm_noise(x, y, 29, 25) - .5f) * 18; if (crack < 1) v *= .62f + .38f * crack;
            for (int i = 0; i < 40; i++) {
                float dx = x - cra[i][0], dy = y - cra[i][1], d = sqrtf(dx * dx + dy * dy) / cra[i][2];
                if (d < 1) v *= .72f + .28f * d * d + (dx + dy) / cra[i][2] * .22f;
                else if (d < 1.3f) v *= 1 - (dx + dy) / (cra[i][2] * d) * .16f * (1.3f - d) / .3f;
            }
            int c = (int)(v * 255); c = c < 30 ? 30 : c > 255 ? 255 : c;
            at[(256 + y) * 512 + x] = 0xff000000u | ((Uint32)c << 16) | ((Uint32)(c * 97 / 100) << 8) | (Uint32)(c * 93 / 100);
        }
        for (int y = 0; y < 256; y++) for (int x = 0; x < 256; x++) {   /* lamiere: pannelli di tono diverso, giunture, rivetti, sporco */
            int row = y / 22, off = (row * 37) % 53, col = (x + off) / 41, lx = (x + off) % 41, ly = y % 22;
            Uint32 h = (Uint32)(col * 73856093) ^ (Uint32)(row * 19349663); h = (h ^ (h >> 13)) * 1274126177u;
            float v = .78f + (h >> 24) / 255.0f * .24f + (gm_noise(x, y, 31, 31) - .5f) * .22f + (gm_noise(x, y, 3, 32) - .5f) * .08f;
            if (lx == 0 || ly == 0) v *= .55f; else if (lx == 1 || ly == 1) v *= 1.18f;
            if ((lx == 4 || lx == 37) && (ly == 4 || ly == 18)) v *= .6f;
            if ((h & 15) == 3 && ly > 6 && ly < 15 && lx > 8 && lx < 30) v *= ly & 2 ? .55f : .8f;   /* griglie */
            v *= 1 - .18f * (gm_noise(x * 5, y / 3, 20, 33) > .72f);   /* colature */
            int c = (int)(v * 240); c = c < 20 ? 20 : c > 255 ? 255 : c;
            at[(256 + y) * 512 + 256 + x] = 0xff000000u | ((Uint32)c << 16) | ((Uint32)c << 8) | (Uint32)c;
        }
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
        gm_atlas = gm_texture(at, 512);
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    }
    for (int k = 0; k < 2; k++) {
        for (int y = 0; y < 128; y++) for (int x = 0; x < 128; x++) {
            float dx = (x - 63.5f) / 64, dy = (y - 63.5f) / 64, n = gm_noise(x, y, 32, k) * .5f + gm_noise(x, y, 16, k + 5) * .3f + gm_noise(x, y, 7, k + 9) * .2f;
            float a = (1 - sqrtf(dx * dx + dy * dy) - (1 - n) * .55f) * 2.4f;
            a = a < 0 ? 0 : a > 1 ? 1 : a;
            int v = (int)(255 * (.45f + .55f * n));
            px[y * 128 + x] = ((Uint32)(a * 255) << 24) | ((Uint32)v << 16) | ((Uint32)v << 8) | (Uint32)v;
        }
        if (k == 0) { gm_fire = gm_texture(px, 128); if (gm_fire) SDL_SetTextureBlendMode(gm_fire, SDL_BLENDMODE_ADD); }
        else gm_smoke = gm_texture(px, 128);
    }
}
static void gm_clouds(int from, int to, int W, int H, float t) {   /* strati additivi grandi: il carico di riempimento della GPU */
    for (int i = from; gm_glow && i < to; i++) {
        float a = i * 2.39996f + t * (.05f + (i % 5) * .012f);
        int s = H + (i % 4) * H / 8;
        SDL_Rect d = {(int)(W * .5f + cosf(a) * W * .28f) - s / 2, (int)(H * .5f + sinf(a * 1.3f) * H * .24f) - s / 2, s, s};
        SDL_SetTextureColorMod(gm_glow, 8 + (i * 37) % 26, 4 + (i * 17) % 14, 16 + (i * 53) % 30);
        SDL_RenderCopy(R, gm_glow, NULL, &d);
    }
}
/* mode: 2 solo grafica (buffer fisso), 3 gioco. Ritorna 1 se il fotogramma e' nuovo e va contato. */
static int gm_draw(int mode) {
    int W = 0, H = 0, fresh = 1, buf = 0;
    if (!gm_glow) gm_textures();
    if (mode == 3) {
        fresh = 0;
        if (SDL_SemWaitTimeout(gm_ready, 200) == 0) {
            if (gm_front >= 0) SDL_SemPost(gm_free);
            gm_front = gm_ri; gm_ri ^= 1; fresh = 1;
        }
        buf = gm_front;
    }
    SDL_RenderSetLogicalSize(R, 0, 0);
    SDL_GetRendererOutputSize(R, &W, &H);
    SDL_SetRenderDrawColor(R, 8, 8, 18, 255); SDL_RenderClear(R);
    float t = SDL_GetTicks() / 1000.0f;
    int layers = mode == 2 ? 18 : 6;
    float head = buf >= 0 ? gm_view[buf].head : 0, turn = buf >= 0 ? gm_view[buf].turn : 0;
    float warp = mode != 2 && buf >= 0 ? gm_view[buf].warp : 0;
    float far = sqrtf((float)W * W + (float)H * H) * .5f, cr = cosf(turn * .4f), sr = sinf(turn * .4f);   /* rollio: come gm_proj */
    float fx = turn * H * .45f;   /* in virata le scie partono dal lato verso cui si va */
    for (int i = 0; i < GM_STARS; i++) {   /* un tratto per stella: puntino fermo nel cielo, oppure scia quando si va alla luce */
        float x0, y0, x1, y1; int v;
        if (gm_stars[i][2] >= warp) {   /* il cielo si ripete ogni 2.7 rad di rotta, cosi' 260 stelle bastano */
            float d = fmodf(gm_stars[i][0] * 2.7f - head, 2.7f);
            if (d < 0) d += 2.7f;
            d -= 1.35f;
            x0 = tanf(d) * H; y0 = (gm_stars[i][1] - .5f) * 1.5f * H / cosf(d);
            x1 = x0 + 1; y1 = y0;
            v = 70 + (int)(gm_stars[i][2] * 150);
        } else {
            float an = gm_stars[i][0] * 6.2832f, ph = fmodf(gm_stars[i][1] + t * (.5f + gm_stars[i][2] * .6f), 1.0f), rad = ph * ph * far * 1.3f, len = 1 + ph * far * .3f * warp, ca = cosf(an), sa = sinf(an);
            x0 = fx + ca * rad; y0 = sa * rad; x1 = x0 + ca * len; y1 = y0 + sa * len;
            v = 60 + (int)(ph * 195);
        }
        SDL_SetRenderDrawColor(R, v, v, v + (v < 225 ? 30 : 255 - v), 255);
        SDL_RenderDrawLine(R, (int)(W * .5f + x0 * cr + y0 * sr), (int)(H * .5f - x0 * sr + y0 * cr), (int)(W * .5f + x1 * cr + y1 * sr), (int)(H * .5f - x1 * sr + y1 * cr));
    }
    static const struct { float az, y, size; Uint8 r, g, b; } PL[3] = {{.55f, .21f, .75f, 255, 255, 255}, {2.6f, .62f, .34f, 255, 175, 110}, {4.5f, .34f, .5f, 110, 230, 215}};
    for (int i = 0; gm_planet && i < 3; i++) {   /* virando se ne vede uno diverso */
        float d = fmodf(PL[i].az - head + 3.14159f + 62.8318f, 6.28318f) - 3.14159f;
        if (fabsf(d) > 1.35f) continue;
        int s = (int)(PL[i].size * H);
        SDL_Rect q = {(int)(W * .5f + tanf(d) * H) - s / 2, (int)(PL[i].y * H) - s / 2, s, s};
        SDL_SetTextureColorMod(gm_planet, PL[i].r, PL[i].g, PL[i].b);
        SDL_RenderCopy(R, gm_planet, NULL, &q);
    }
    gm_clouds(0, layers / 2, W, H, t - head * 8);
    if (buf >= 0 && gm_nv[buf] > 0) {
        if (mode == 2) { SDL_Rect v = {(int)(sinf(t * .7f) * W / 40), (int)(cosf(t * .9f) * H / 40), W, H}; SDL_RenderSetViewport(R, &v); }
        gm_geo(R, gm_atlas, gm_out[buf], gm_nv[buf], NULL, 0);
        for (int i = 0; gm_glow && gm_fire && gm_smoke && i < gm_nspr[buf]; i++) {
            const GmSpr *p = &gm_spr[buf][i];
            SDL_Texture *tx = p->kind == 2 ? gm_smoke : p->kind == 1 ? gm_fire : gm_glow;
            SDL_Rect d = {(int)(p->x - p->s / 2), (int)(p->y - p->s / 2), (int)p->s, (int)p->s};
            SDL_SetTextureColorMod(tx, p->r, p->g, p->b); SDL_SetTextureAlphaMod(tx, p->a);
            SDL_RenderCopyEx(R, tx, NULL, &d, p->ang, NULL, SDL_FLIP_NONE);
        }
        if (gm_glow) SDL_SetTextureAlphaMod(gm_glow, 255);   /* le nubi usano la stessa texture */
        SDL_RenderSetViewport(R, NULL);
    }
    gm_clouds(layers / 2, layers, W, H, t - head * 8);
    if (buf >= 0 && gm_view[buf].flash > 0) {
        int v = (int)(200 * gm_view[buf].flash);
        SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_ADD); SDL_SetRenderDrawColor(R, v, v * 9 / 10, v * 3 / 4, 255); SDL_RenderFillRect(R, NULL);
        SDL_SetRenderDrawBlendMode(R, SDL_BLENDMODE_NONE);
    }
    return fresh;
}

/* ---- la prova ---- */
static int gm_fps10(const long *f, const Uint32 *t, int a, int b) { return b > a && t[b] > t[a] ? (int)((f[b] - f[a]) * 10000 / (long)(t[b] - t[a])) : 0; }
static void gm_bench(BenchCtx *c, BenchRes *r, int n) {
    int div = bench_div();
    Uint32 t0; int ms;
    if (!gm_only) {
    /* 1: solo CPU, niente disegno: fotogrammi calcolati al secondo */
    gm_init(); gm_pool_start(n);
    bn.gm = 1; bn.phase = 2;
    t0 = SDL_GetTicks(); ms = 30000 / div; long frames = 0;
    bn.total = ms / 1000;
    while ((int)(SDL_GetTicks() - t0) < ms && !SDL_AtomicGet(&bn_quit)) { gm_frame(0); frames++; bench_tick(c, r, ms - (int)(SDL_GetTicks() - t0)); }
    { Uint32 el = SDL_GetTicks() - t0; r->cpu1 = el ? (int)(frames * 10000 / el) : 0; }
    /* 2: solo grafica, scena ferma calcolata una volta */
    if (!SDL_AtomicGet(&bn_quit)) {
        gm_init(); for (int i = 0; i < 20; i++) gm_frame(0);
        SDL_AtomicSet(&bn_frames, 0); SDL_AtomicSet(&bn_busy, 0); bn_fps = 0;
        ms = 30000 / div; bn.total = ms / 1000; bn.left = bn.total;
        bn.gm = 2; bn.phase = 6;
        t0 = SDL_GetTicks(); Uint32 sec = t0; long last = 0, blast = 0;
        while ((int)(SDL_GetTicks() - t0) < ms && !SDL_AtomicGet(&bn_quit)) {
            SDL_Delay(50); Uint32 now = SDL_GetTicks();
            if (now - sec >= 1000) { long f = SDL_AtomicGet(&bn_frames), b = SDL_AtomicGet(&bn_busy), d = b > blast ? b - blast : (long)(now - sec); bn_fps = (int)((f - last) * 10000 / d); last = f; blast = b; sec = now; }
            bench_tick(c, r, ms - (int)(now - t0));
        }
        { long el = SDL_AtomicGet(&bn_busy) > 0 ? SDL_AtomicGet(&bn_busy) : (long)(SDL_GetTicks() - t0); r->cpun = el ? (int)((long)SDL_AtomicGet(&bn_frames) * 10000 / el) : 0; }
        bn.phase = 2; bn.gm = 1; bn_fps = 0; SDL_Delay(200);
    }
    gm_pool_stop();
    }
    /* 3: gioco. Un core resta a chi disegna; il punteggio e' la media dell'ultimo minuto */
    if (!SDL_AtomicGet(&bn_quit)) {
        static long snf[GM_SNAP]; static Uint32 snt[GM_SNAP]; int ns = 0;
        gm_init(); gm_pool_start(n > 1 ? n - 1 : 1);
        while (SDL_SemTryWait(gm_ready) == 0) {}
        while (SDL_SemTryWait(gm_free) == 0) {}
        SDL_SemPost(gm_free); SDL_SemPost(gm_free);
        gm_wi = gm_ri = 0; gm_front = -1; gm_nv[0] = gm_nv[1] = 0;
        SDL_AtomicSet(&bn_frames, 0); bn_fps = 0;
        ms = 300000 / div; bn.total = ms / 1000; bn.left = bn.total;
        bn.gm = 3; bn.phase = 6;
        c->load = 1; c->load_t0 = SDL_GetTicks(); c->lsum = c->ln = 0; r->slow = 0; r->fmin = 0;
        t0 = SDL_GetTicks(); Uint32 sec = t0;
        snf[0] = 0; snt[0] = t0; ns = 1;
        while ((int)(SDL_GetTicks() - t0) < ms && !SDL_AtomicGet(&bn_quit)) {
            if (SDL_SemWaitTimeout(gm_free, 100) == 0) { gm_now = (SDL_GetTicks() - t0) / 1000.0f; gm_total = ms / 1000.0f; gm_frame(gm_wi); gm_wi ^= 1; SDL_SemPost(gm_ready); }
            Uint32 now = SDL_GetTicks();
            if (now - sec >= 1000 && ns < GM_SNAP) {
                snf[ns] = SDL_AtomicGet(&bn_frames); snt[ns] = now; bn_fps = gm_fps10(snf, snt, ns - 1, ns); ns++; sec = now;
            }
            bench_tick(c, r, ms - (int)(now - t0));
        }
        c->load = 0;
        int win = 60 / div > 0 ? 60 / div : 1, a = 0, b, a2;
        while (a < ns - 1 && snt[a] - t0 < (Uint32)(5000 / div)) a++;   /* i primi secondi non contano */
        for (b = a; b < ns - 1 && snt[b] - snt[a] < (Uint32)win * 1000; b++) {}
        for (a2 = ns - 1; a2 > 0 && snt[ns - 1] - snt[a2] < (Uint32)win * 1000; a2--) {}
        int first = gm_fps10(snf, snt, a, b), lastm = gm_fps10(snf, snt, a2, ns - 1);
        r->ram = first; r->score = lastm;
        r->drop = first > 0 && lastm < first ? (int)((first - lastm) * 100 / first) : 0;
        gm_pool_stop();
    }
    bn.phase = 7; bn.gm = 0; bn_fps = 0;
}

/* ---- volo libero, nascosto (L1+R1+Y dal menu principale): gira nel ciclo principale, non misura e non salva niente ---- */
static float gm_stick(SDL_GameControllerAxis a) {
    float v = pad_gc ? SDL_GameControllerGetAxis(pad_gc, a) / 32767.0f : 0;
    return fabsf(v) < .18f ? 0 : v;
}
static int gm_down(SDL_GameControllerButton b) { return pad_gc && SDL_GameControllerGetButton(pad_gc, b); }
static void gm_fly(void) {
    if (!gm_load()) return;
    SDL_RenderSetLogicalSize(R, 0, 0);
    SDL_GetRendererOutputSize(R, &gm_w, &gm_h);
    gm_init(); gm_fly_in.on = 1; gm_fly_in.u = 0; gm_fly_in.v = -.12f; gm_fly_in.aim = 24; cv.on = 0; cv.ntri = 0; db_reset();
    int stick2 = 0;
    int n = SDL_GetCPUCount(); n = n < 2 ? 1 : n > 4 ? 3 : n - 1;
    gm_pool_start(n);
    Uint32 t0 = SDL_GetTicks(); float skip = 0; int run = 1;
    if (getenv("TOOLBOX_FLYCV")) { float z = 60, boom = -1; sscanf(getenv("TOOLBOX_FLYCV"), "%f,%f", &z, &boom); cv_spawn(); cv.o[2] = z; cv.boom = boom; }
    const char *shot = getenv("TOOLBOX_FLY"); int frames = 0; if (shot && !strcmp(shot, "window")) shot = NULL;   /* prova: spara da solo, salva la schermata ed esce */
    while (run) {
        Uint32 f0 = SDL_GetTicks();
        SDL_Event e;
        if (getenv("TOOLBOX_FLYEXIT")) { static int k = 0; if (++k == 10) { SDL_Event b; SDL_zero(b); b.type = SDL_CONTROLLERBUTTONDOWN; b.cbutton.button = SDL_CONTROLLER_BUTTON_B; SDL_PushEvent(&b); } if (k == 80) { fprintf(stderr, "fly: B ignored\n"); run = 0; } if (k < 80 && k > 10 && !run) {} }
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) { run = 0; SDL_PushEvent(&e); break; }
            /* SDL_PollEvent qui e' pad_poll: i tasti del pad arrivano gia' come tasti della tastiera */
            SDL_Keycode k = e.type == SDL_KEYDOWN && !e.key.repeat ? e.key.keysym.sym : 0;
            if (k == SDLK_ESCAPE) { run = 0; if (getenv("TOOLBOX_FLYEXIT")) fprintf(stderr, "fly: B exits\n"); }
            float now = (f0 - t0) / 1000.0f;
            if (k == SDLK_y) skip = 300 * .48f - now;   /* chiama il nemico */
            if (k == SDLK_x) { if (!cv.on) cv_spawn(); else if (cv.boom < 0) cv_detonate(); else cv_spawn(); }   /* portaerei: arriva, esplode, ne arriva un'altra */
        }
        const Uint8 *kb = SDL_GetKeyboardState(NULL);
        float lx = gm_stick(SDL_CONTROLLER_AXIS_LEFTX), ly = gm_stick(SDL_CONTROLLER_AXIS_LEFTY);
        if (kb[SDL_SCANCODE_LEFT] || gm_down(SDL_CONTROLLER_BUTTON_DPAD_LEFT)) lx = -1;
        if (kb[SDL_SCANCODE_RIGHT] || gm_down(SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) lx = 1;
        if (kb[SDL_SCANCODE_UP] || gm_down(SDL_CONTROLLER_BUTTON_DPAD_UP)) ly = -1;
        if (kb[SDL_SCANCODE_DOWN] || gm_down(SDL_CONTROLLER_BUTTON_DPAD_DOWN)) ly = 1;
        gm_fly_in.lx += (lx - gm_fly_in.lx) * .15f; gm_fly_in.ly = ly;
        float rx = gm_stick(SDL_CONTROLLER_AXIS_RIGHTX), ry = gm_stick(SDL_CONTROLLER_AXIS_RIGHTY);
        if (rx != 0 || ry != 0) stick2 = 1;
        if (stick2) { gm_fly_in.u += rx * .025f; gm_fly_in.v += ry * .025f; }
        else { gm_fly_in.u += (lx * .22f - gm_fly_in.u) * .12f; gm_fly_in.v += (-.1f + ly * .2f - gm_fly_in.v) * .12f; }   /* una leva sola: il mirino segue quella */
        float wide = (float)gm_w / gm_h * .48f;
        if (gm_fly_in.u < -wide) gm_fly_in.u = -wide; if (gm_fly_in.u > wide) gm_fly_in.u = wide; if (gm_fly_in.v < -.45f) gm_fly_in.v = -.45f; if (gm_fly_in.v > .45f) gm_fly_in.v = .45f;
        gm_fly_in.fire = shot != NULL || kb[SDL_SCANCODE_SPACE] || gm_down(SDL_CONTROLLER_BUTTON_A) || gm_down(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
        float gas = pad_gc ? SDL_GameControllerGetAxis(pad_gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) / 32767.0f : 0, brake = pad_gc ? SDL_GameControllerGetAxis(pad_gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT) / 32767.0f : 0;
        if (kb[SDL_SCANCODE_W]) gas = 1;
        if (kb[SDL_SCANCODE_S]) brake = 1;
        gm_speed += (3.0f + gas * 11.0f - brake * 3.0f - gm_speed) * .08f;   /* L2 ferma: si resta a guardare il relitto */
        gm_total = 300; gm_now = (f0 - t0) / 1000.0f + skip;
        if (gm_fly_in.fire && gm_tick % 5 == 0) {   /* il mirino sulla portaerei: i colpi la danneggiano, dopo 40 esplode */
            int on = cv.on && cv_under(gm_w * .5f + gm_fly_in.u * gm_h, gm_h * .5f + gm_fly_in.v * gm_h);
            float d = cv.on ? cv.o[2] - 6 : 24;
            gm_fly_in.aim = on && d > 10 ? d > 120 ? 120 : d : 24;
            if (on && cv.boom < 0 && ++cv.hits >= 40) cv_detonate();
        }
        gm_frame(0);
        gm_draw(1);
        int cx = (int)(gm_w * .5f + gm_fly_in.u * gm_h), cy = (int)(gm_h * .5f + gm_fly_in.v * gm_h), q = gm_h / 32;
        SDL_SetRenderDrawColor(R, 140, 255, 170, 255);
        for (int d = 0; d < 2; d++) {
            SDL_RenderDrawLine(R, cx - q, cy + d, cx - q / 3, cy + d); SDL_RenderDrawLine(R, cx + q / 3, cy + d, cx + q, cy + d);
            SDL_RenderDrawLine(R, cx + d, cy - q, cx + d, cy - q / 3); SDL_RenderDrawLine(R, cx + d, cy + q / 3, cx + d, cy + q);
        }
        SDL_RenderSetLogicalSize(R, 640, 480);
        if (f0 - t0 < 8000) text(F_TINY, "B exit    R1 fire    L2/R2 speed    Y fighter    X carrier", 320, 462, (Col){235, 232, 225}, 1);
        if (cv.on) {   /* quanto e' lontana, e da che parte se non si vede */
            float d = sqrtf(cv.o[0] * cv.o[0] + cv.o[1] * cv.o[1] + cv.o[2] * cv.o[2]) * 25;
            char m[60]; const char *side = cv.o[2] > 0 && fabsf(cv.o[0]) < cv.o[2] * .7f ? "" : cv.o[0] < 0 ? "<<  " : ">>  ";
            snprintf(m, sizeof m, "%s%s %.1f km", side, cv.boom < 0 ? "Carrier" : "Wreck", d / 1000);
            text(F_TINY, m, 320, 16, (Col){140, 255, 170}, 1);
        }
        if (shot && ++frames >= 90) { { int W, H; SDL_GetRendererOutputSize(R, &W, &H); SDL_Surface *su = SDL_CreateRGBSurfaceWithFormat(0, W, H, 32, SDL_PIXELFORMAT_ARGB8888); if (su) { SDL_RenderSetLogicalSize(R, 0, 0); SDL_RenderReadPixels(R, NULL, SDL_PIXELFORMAT_ARGB8888, su->pixels, su->pitch); SDL_SaveBMP(su, shot); SDL_FreeSurface(su); } } run = 0; }
        SDL_RenderPresent(R);
        SDL_RenderSetLogicalSize(R, 0, 0);
        Uint32 spent = SDL_GetTicks() - f0; if (spent < 33) SDL_Delay(33 - spent);   /* il mondo avanza a passi di 1/30 */
    }
    gm_pool_stop();
    gm_fly_in.on = 0; gm_fly_in.ly = 0; gm_fly_in.aim = 0; cv.on = 0; cv.ntri = 0; gm_speed = 3.0f;
    SDL_RenderSetLogicalSize(R, 640, 480);
}
