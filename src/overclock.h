/* Hardware > Overclock: quanto il sistema permette adesso, quanto elenca il device tree e se c'e' una copia dei file di avvio.
   La prima pagina non scrive niente. Prove: TOOLBOX_OC_ROOT = cartella finta al posto di / */
#include <dirent.h>
static int ocsel = 0;
static struct { long now[3], top[3]; int boot, bak; } oc;   /* CPU, GPU, RAM in MHz; 0 = non letto */

static void oc_path(char *d, int n, const char *p) { const char *r = getenv("TOOLBOX_OC_ROOT"); snprintf(d, n, "%s%s", r ? r : "", p); }
static long oc_num(const char *p) {
    char path[400]; oc_path(path, sizeof path, p);
    long v = 0; FILE *f = fopen(path, "r"); if (f) { if (fscanf(f, "%ld", &v) != 1) v = 0; fclose(f); } return v;
}
static long oc_top(const char *table) {   /* la frequenza piu' alta della tabella: i nodi si chiamano opp-<Hz> */
    char path[400]; oc_path(path, sizeof path, table);
    long long best = 0; DIR *d = opendir(path); if (!d) return 0;
    for (struct dirent *e; (e = readdir(d)); ) { long long hz; if (sscanf(e->d_name, "opp-%lld", &hz) == 1 && hz > best) best = hz; }
    closedir(d); return (long)(best / 1000000);
}
/* la frequenza piu' alta che il sistema elenca: prima le tabelle del device tree con i nomi BSP (dArkOS, con anche quelle
   spente); senza (ZyperOS, kernel mainline, altri nomi) i valori di cpufreq e devfreq */
static long oc_list_top(const char *p, long div) {   /* il numero piu' alto di una riga di frequenze separate da spazi */
    char path[400]; oc_path(path, sizeof path, p);
    long v, best = 0; FILE *f = fopen(path, "r"); while (f && fscanf(f, "%ld", &v) == 1) if (v > best) best = v;
    if (f) fclose(f);
    return best / div;
}
/* ZyperOS: che cosa e' sbloccato (zyperos/oc.sh status) e la scelta in corso */
static struct { int ok, ram, cpu, bak; } zyoc;
static int zy_ram = 0, zy_cpu = 0, zy_warn = 0;   /* zy_ram: 0 di serie, 1 = 666, 2 = 786 */
static const int ZY_RAM[3] = {0, 666, 786};
static char oc_act[64];
static void zy_load(void) {
    memset(&zyoc, 0, sizeof zyoc); zy_ram = zy_cpu = zy_warn = 0;
    if (on_darkos) return;
    char cmd[420], l[64]; snprintf(cmd, sizeof cmd, "sh '%s/zyperos/oc.sh' status 2>/dev/null", appdir);
    FILE *p = popen(cmd, "r"); if (!p) return;
    while (fgets(l, sizeof l, p)) {
        if (!strncmp(l, "zyoc=ok", 7)) zyoc.ok = 1;
        else if (!strncmp(l, "zyram=", 6)) zyoc.ram = atoi(l + 6);
        else if (!strncmp(l, "zycpu=", 6)) zyoc.cpu = atoi(l + 6);
        else if (!strncmp(l, "zybak=1", 7)) zyoc.bak = 1;
    }
    pclose(p);
    zy_ram = zyoc.ram == 666 ? 1 : zyoc.ram == 786 ? 2 : 0; zy_cpu = zyoc.cpu != 0;
}
static int zy_changes(void) { return (ZY_RAM[zy_ram] != zyoc.ram) + (zy_cpu != (zyoc.cpu != 0)); }
static void oc_load(void) {
    zy_load();
    oc.now[0] = oc_num("/sys/devices/system/cpu/cpufreq/policy0/scaling_max_freq") / 1000;
    oc.now[1] = oc_num("/sys/class/devfreq/ff400000.gpu/max_freq") / 1000000;
    oc.now[2] = oc_num("/sys/class/devfreq/dmc/max_freq") / 1000000;
    oc.top[0] = oc_top("/proc/device-tree/cpu0-opp-table");
    oc.top[1] = oc_top("/proc/device-tree/gpu-opp-table");
    oc.top[2] = oc_top("/proc/device-tree/dmc-opp-table");
    if (!oc.top[0]) oc.top[0] = oc_list_top("/sys/devices/system/cpu/cpufreq/policy0/cpuinfo_max_freq", 1000);
    if (!oc.top[1]) oc.top[1] = oc_list_top("/sys/class/devfreq/ff400000.gpu/available_frequencies", 1000000);
    if (!oc.top[2]) oc.top[2] = oc_list_top("/sys/class/devfreq/dmc/available_frequencies", 1000000);
    char path[400], line[1024] = ""; oc_path(path, sizeof path, "/proc/cmdline");
    FILE *f = fopen(path, "r"); if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    const char *m = strstr(line, "max_cpufreq="); oc.boot = m ? atoi(m + 12) : 0;
    oc.bak = 0; oc_path(path, sizeof path, "/boot");
    DIR *d = opendir(path);
    if (d) { for (struct dirent *e; (e = readdir(d)); ) { size_t k = strlen(e->d_name); if (k > 8 && !strcmp(e->d_name + k - 8, ".dtb.bak")) oc.bak = 1; } closedir(d); }
    if (zyoc.bak) oc.bak = 1;
}
/* Seconda pagina, "Unlock frequencies": cosa si puo' aggiungere al file di avvio. "Built in" = la console lo elenca gia'.
   Si scrive solo dove ramoc.sh dice che si puo' (oggi: RAM 928 su dArkOS); altrove si legge e basta. */
static int ocsub = 0, ocus = 0, oc_want = 0;
static const char *oc_restart = NULL;   /* titolo della schermata di riavvio, dopo una scrittura riuscita */
/* il file di avvio e il sistema che gira non dicono la stessa cosa: manca il riavvio */
static int oc_pending(void) {
    if (!on_darkos && zyoc.ok && oc.top[0] && oc.top[2]) return (zyoc.ram ? oc.top[2] != zyoc.ram : oc.top[2] > 528) || ((zyoc.cpu != 0) != (oc.top[0] >= 1512));
    return on_darkos && svs.known && oc.top[2] && ((svs.ramoc == 2 && oc.top[2] < 928) || (svs.ramoc == 1 && oc.top[2] >= 928));
}
static void draw_oc_restart(void) {   /* come a fine installazione del driver Bluetooth: A tenuto riavvia, B rimanda */
    panel("Overclock");
    int px = 15, py = 40, pw = 610, cx = px + pw / 2, bx = px + 35, bw = pw - 70, fy = foot_cy(), fx;
    text(F_MENU, oc_restart, cx, py + 130, C_TEXT, 1);
    text(F_SMALL, "Restart to finish.", cx, py + 190, C_SUB, 1);
    if (aprog > 0) { rrect(bx, fy - 8, bw, 16, 8, C_BADGE, 255); rrect(bx, fy - 8, 16 + (bw - 16) * aprog / 100, 16, 8, C_PILL, 255); }
    else { fx = px + 140; hint(&fx, fy, "A", "Hold to restart"); hint(&fx, fy, "B", "Later"); }
}
/* GPU 600: si tratta come i valori del file di avvio, prima di applicarla si conferma l'avviso (la riuscita dipende dalla console) */
static int oc_gpu600(void) { return on_darkos && fq_glvl == 600 && svs.glvl != 600; }
static void draw_zy_warn(void) {   /* prima di scrivere: come l'avviso del test esteso; A tenuto applica, B torna */
    panel("Overclock");
    int px = 15, py = 40, pw = 610, cx = px + pw / 2, bx = px + 35, bw = pw - 70, fy = foot_cy(), fx;
    text(F_MENU, "Extra cooling required.", cx, py + 90, C_TEXT, 1);
    text(F_SMALL, "For consoles with an added heatsink", cx, py + 130, C_SUB, 1);
    text(F_SMALL, "(passive or active) only - not stock ones.", cx, py + 152, C_SUB, 1);
    if (!(on_darkos && !oc_want)) {   /* solo se si scrive il file di avvio (la GPU 600 no) */
        text(F_SMALL, "It may freeze or not start: then you need a computer.", cx, py + 192, C_SUB, 1);
        text(F_SMALL, on_darkos ? "A copy of the boot files is kept: Restore original." : "The copy is r36s-boot.txt.pre-oc, on the boot drive.", cx, py + 214, C_SUB, 1);
    } else {   /* GPU 600: il risultato cambia da chip a chip */
        text(F_SMALL, "Chips differ: on some consoles this speed works,", cx, py + 192, C_SUB, 1);
        text(F_SMALL, "on others it freezes (turn it off and on again).", cx, py + 214, C_SUB, 1);
    }
    text(F_SMALL, "Holding A: your responsibility. You know what you're doing.", cx, py + 262, C_SUB, 1);
    if (aprog > 0) { rrect(bx, fy - 8, bw, 16, 8, C_BADGE, 255); rrect(bx, fy - 8, 16 + (bw - 16) * aprog / 100, 16, 8, (Col){235, 60, 45}, 255); }
    else { fx = px + 150; hint(&fx, fy, "A", "Hold to apply"); hint(&fx, fy, "B", "Back"); }
}
enum { OU_CPU, OU_GPU, OU_RAM, OU_APPLY, OU_RESTORE, OU_NONE };
static int oc_ndiff(void) { int d = fq_diff(); return (d & 1) + (d >> 1 & 1) + (d >> 2 & 1) + oc_want; }   /* dArkOS: quante scelte non ancora applicate */
static int ou_rows(int *id) {
    int n = 0, patch = on_darkos && svs.known && svs.ramoc;
    if (!on_darkos && zyoc.ok) {
        id[n++] = OU_CPU; id[n++] = OU_RAM; if (zy_changes()) id[n++] = OU_APPLY;
        if (zyoc.ram || zyoc.cpu) id[n++] = OU_RESTORE;
        return n;
    }
    if (fq_cpu()) id[n++] = OU_CPU;
    if (fq_gpu()) id[n++] = OU_GPU;
    if (fq_ram() || patch) id[n++] = OU_RAM;
    if (oc_ndiff()) id[n++] = OU_APPLY;
    if (patch && svs.ramoc == 2 && svs.rambak) id[n++] = OU_RESTORE;
    if (!n) id[n++] = OU_NONE;
    return n;
}
static int ou_at(void) { int id[6], n = ou_rows(id); if (ocus >= n) ocus = n - 1; return id[ocus]; }
/* La stessa soglia degli script (oc.sh, ramoc.sh): sotto il 30% e senza caricabatteria non si scrive. Lo si dice prima */
static int oc_batt_ok(void) {
    char p[300], st[32] = ""; long c = oc_num("/sys/class/power_supply/battery/capacity");
    oc_path(p, sizeof p, "/sys/class/power_supply/battery/status"); FILE *f = fopen(p, "r"); if (f) { if (!fgets(st, sizeof st, f)) st[0] = 0; fclose(f); }
    if (c >= 30 || !strncmp(st, "Charging", 8) || !strncmp(st, "Full", 4)) return 1;
    snprintf(sv_msg, sizeof sv_msg, "Battery below 30%%: plug in the charger."); return 0;
}
/* A tenuto: 1 = applica la scelta, 2 = rimetti l'originale */
static int oc_hold(void) {
    if (!on_darkos && zyoc.ok) { if (!ocsub || sv_busy()) return 0; return zy_warn ? 1 : ou_at() == OU_RESTORE ? 2 : 0; }
    if (!ocsub || sv_busy() || !on_darkos || !svs.known) return 0;
    if (zy_warn) return 1;
    if (!svs.ramoc) return 0;
    int r = ou_at();      /* per aggiungere serve l'avviso, per togliere basta tenere A */
    return r == OU_RESTORE ? 2 : 0;
}
static const char *oc_action(void) {
    if (!on_darkos && zyoc.ok) {
        if (ou_at() == OU_RESTORE) snprintf(oc_act, sizeof oc_act, "zyoc restore");
        else snprintf(oc_act, sizeof oc_act, "zyoc set %d %d", ZY_RAM[zy_ram], zy_cpu ? 1375 : 0);
        return oc_act;
    }
    return ou_at() == OU_RESTORE ? "ramoc restore" : svs.ramoc == 2 ? "ramoc remove" : "ramoc add";
}
static void oc_status(char *m, int n) {   /* sopra il piede: in corso, esito, barra */
    if (sv_msg[0]) { snprintf(m, n, "%s", sv_msg); for (char *q = m; *q; q++) if (*q == '\n') *q = ' '; list_f1 = m; list_f2 = NULL; }
}
static void draw_unlock(void) {
    static int top = 0; int bottom = 0, id[6], n = ou_rows(id), r = ou_at();
    const char *lab[6], *val[6]; int dim[6] = {0}; static char m[160];
    int zy = !on_darkos && zyoc.ok; static char rv[32], cv[32], gv[32], mv[32], av[32];
    for (int i = 0; i < n; i++) if (zy && id[i] == OU_CPU) { lab[i] = zy_cpu != (zyoc.cpu != 0) ? "CPU turbo up to *" : "CPU turbo up to"; val[i] = zy_cpu ? "< 1512 MHz >" : "< 1416 MHz >"; }
        else if (zy && id[i] == OU_RAM) { snprintf(rv, sizeof rv, "< %d MHz >", zy_ram ? ZY_RAM[zy_ram] : 528); lab[i] = (zy_ram ? ZY_RAM[zy_ram] : 0) != zyoc.ram ? "RAM fixed at *" : "RAM fixed at"; val[i] = rv; }
        else if (zy && id[i] == OU_APPLY) { lab[i] = "Apply and restart"; val[i] = zy_changes() == 2 ? "2 changes" : "1 change"; }
        else switch (id[i]) {
        case OU_CPU: snprintf(cv, sizeof cv, "< %d MHz >", fq_lvl ? fq_lvl : svs.tlvl); lab[i] = "CPU turbo up to"; val[i] = cv; break;
        case OU_GPU: snprintf(gv, sizeof gv, "< %d MHz >", fq_glvl ? fq_glvl : svs.glvl); lab[i] = (fq_glvl ? fq_glvl : svs.glvl) == 600 ? "GPU turbo up to *" : "GPU turbo up to"; val[i] = gv; break;
        case OU_RAM:
            if (fq_ram()) { snprintf(mv, sizeof mv, "< %d MHz >", fq_rlvl ? fq_rlvl : svs.rlvl); lab[i] = "RAM turbo up to"; val[i] = mv; }
            else if (svs.ramoc == 2) { lab[i] = "RAM turbo up to"; val[i] = "After restart"; dim[i] = 1; }
            else { lab[i] = oc_want ? "RAM turbo up to *" : "RAM turbo up to"; val[i] = oc_want ? "< 928 MHz >" : "< 786 MHz >"; }
            break;
        case OU_APPLY: lab[i] = oc_want ? "Apply and restart" : "Apply"; snprintf(av, sizeof av, oc_ndiff() > 1 ? "%d changes" : "%d change", oc_ndiff()); val[i] = av; break;
        case OU_RESTORE: lab[i] = "Restore original"; val[i] = ""; break;
        default: lab[i] = "Nothing to add here"; val[i] = ""; break;
    }
    list_ha = "Select"; list_hb = "Back";
    list_f2 = NULL;
    const char *boost = on_darkos && !svs.turbo ? "Used when Turbo boost is on." : "Used only when busy, with Turbo boost on.";
    int star = zy ? (r == OU_CPU ? zy_cpu != (zyoc.cpu != 0) : r == OU_RAM && (zy_ram ? ZY_RAM[zy_ram] : 0) != zyoc.ram) : r == OU_RAM && oc_want;
    int pending = zy ? zy_changes() : oc_ndiff();
    if (r == OU_APPLY) list_f1 = zy || oc_want || oc_gpu600() ? "Press A to read the warning." : "Press A to apply.";
    else if (r == OU_RESTORE) { list_f1 = "Hold A: back to the normal frequencies."; list_f2 = "Restart after."; }
    else if (r == OU_NONE) list_f1 = "Nothing to raise here.";
    else {
        list_f1 = r == OU_RAM && zy ? "Fixed: the RAM always runs at this speed." : boost;
        if (star) list_f2 = "* Needs a restart.";
        else if (pending) list_f2 = "Not applied yet.";
        else if (r == OU_GPU) list_f2 = "520 is standard.";
        else if (r == OU_RAM && !zy) list_f2 = "786 is standard.";
    }
    if (fq_todo || oc_then) { list_f1 = "Applying..."; list_f2 = NULL; }
    if (oc_pending()) { list_f1 = "Restart the console to finish."; list_f2 = NULL; }
    oc_status(m, sizeof m);
    if (oc_hold() && aprog > 0) { list_bar = aprog; list_bar_text = r == OU_RESTORE ? "Hold to restore" : "Hold to apply"; }
    else { list_bar = 0; list_bar_text = NULL; }
    list_panel("Overclock", n, lab, val, dim, ocus, &top, &bottom);
    list_bar = 0; list_bar_text = NULL; list_f1 = list_f2 = NULL;
}
static void draw_overclock(void) {
    if (oc_restart) { draw_oc_restart(); return; }
    if (oc_writing) { panel("Overclock"); text(F_MENU, "Writing...", 320, 200, C_TEXT, 1); text(F_SMALL, "Do not turn off.", 320, 250, C_SUB, 1); return; }
    if (zy_warn) { draw_zy_warn(); return; }
    ocsub = 1; draw_unlock();
}
