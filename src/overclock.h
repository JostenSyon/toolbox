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
static void oc_load(void) {
    oc.now[0] = oc_num("/sys/devices/system/cpu/cpufreq/policy0/scaling_max_freq") / 1000;
    oc.now[1] = oc_num("/sys/class/devfreq/ff400000.gpu/max_freq") / 1000000;
    oc.now[2] = oc_num("/sys/class/devfreq/dmc/max_freq") / 1000000;
    oc.top[0] = oc_top("/proc/device-tree/cpu0-opp-table");
    oc.top[1] = oc_top("/proc/device-tree/gpu-opp-table");
    oc.top[2] = oc_top("/proc/device-tree/dmc-opp-table");
    char path[400], line[1024] = ""; oc_path(path, sizeof path, "/proc/cmdline");
    FILE *f = fopen(path, "r"); if (f) { if (!fgets(line, sizeof line, f)) line[0] = 0; fclose(f); }
    const char *m = strstr(line, "max_cpufreq="); oc.boot = m ? atoi(m + 12) : 0;
    oc.bak = 0; oc_path(path, sizeof path, "/boot");
    DIR *d = opendir(path);
    if (d) { for (struct dirent *e; (e = readdir(d)); ) { size_t k = strlen(e->d_name); if (k > 8 && !strcmp(e->d_name + k - 8, ".dtb.bak")) oc.bak = 1; } closedir(d); }
}
/* Seconda pagina, "Unlock frequencies": cosa si puo' aggiungere al file di avvio. "Built in" = la console lo elenca gia'.
   Si scrive solo dove ramoc.sh dice che si puo' (oggi: RAM 928 su dArkOS); altrove si legge e basta. */
static int ocsub = 0, ocus = 0, oc_want = 0;
static const char *oc_restart = NULL;   /* titolo della schermata di riavvio, dopo una scrittura riuscita */
/* il file di avvio e il sistema che gira non dicono la stessa cosa: manca il riavvio */
static int oc_pending(void) { return on_darkos && svs.known && oc.top[2] && ((svs.ramoc == 2 && oc.top[2] < 928) || (svs.ramoc == 1 && oc.top[2] >= 928)); }
static void draw_oc_restart(void) {   /* come a fine installazione del driver Bluetooth: A tenuto riavvia, B rimanda */
    panel("Unlock frequencies");
    int px = 15, py = 40, pw = 610, cx = px + pw / 2, bx = px + 35, bw = pw - 70, fy = foot_cy(), fx;
    text(F_MENU, oc_restart, cx, py + 130, C_TEXT, 1);
    text(F_SMALL, "Restart to finish.", cx, py + 190, C_SUB, 1);
    if (aprog > 0) { rrect(bx, fy - 8, bw, 16, 8, C_BADGE, 255); rrect(bx, fy - 8, 16 + (bw - 16) * aprog / 100, 16, 8, C_PILL, 255); }
    else { fx = px + 140; hint(&fx, fy, "A", "Hold to restart"); hint(&fx, fy, "B", "Later"); }
}
enum { OU_CPU, OU_GPU, OU_RAM, OU_APPLY, OU_RESTORE, OU_NONE };
static int ou_rows(int *id) {
    int n = 0, patch = on_darkos && svs.known && svs.ramoc;
    if (oc.top[0] >= 1512) id[n++] = OU_CPU;
    if (oc.top[1] >= 600) id[n++] = OU_GPU;
    if (patch || oc.top[2] >= 928) id[n++] = OU_RAM;
    if (patch) id[n++] = OU_APPLY;
    if (patch && svs.ramoc == 2 && svs.rambak) id[n++] = OU_RESTORE;
    if (!n) id[n++] = OU_NONE;
    return n;
}
static int ou_at(void) { int id[6], n = ou_rows(id); if (ocus >= n) ocus = n - 1; return id[ocus]; }
static int oc_rows(void) { return 6; }
/* A tenuto: 1 = applica la scelta, 2 = rimetti l'originale */
static int oc_hold(void) {
    if (!ocsub || sv_busy() || !on_darkos || !svs.known || !svs.ramoc) return 0;
    int r = ou_at(); return r == OU_APPLY && oc_want ? 1 : r == OU_RESTORE ? 2 : 0;
}
static const char *oc_action(void) { return ou_at() == OU_RESTORE ? "ramoc restore" : svs.ramoc == 2 ? "ramoc remove" : "ramoc add"; }
static void oc_status(char *m, int n) {   /* sopra il piede: in corso, esito, barra */
    if (sv_busy()) { list_f1 = "Writing..."; list_f2 = "Do not turn off."; }
    else if (sv_msg[0]) { snprintf(m, n, "%s", sv_msg); for (char *q = m; *q; q++) if (*q == '\n') *q = ' '; list_f1 = m; list_f2 = NULL; }
}
static void draw_unlock(void) {
    static int top = 0; int bottom = 0, id[6], n = ou_rows(id), r = ou_at();
    const char *lab[6], *val[6]; int dim[6] = {0}; static char m[160];
    for (int i = 0; i < n; i++) switch (id[i]) {
        case OU_CPU: lab[i] = "CPU up to 1512 MHz"; val[i] = "Built in"; dim[i] = 1; break;
        case OU_GPU: lab[i] = "GPU up to 600 MHz"; val[i] = "Built in"; dim[i] = 1; break;
        case OU_RAM: lab[i] = "RAM up to 928 MHz";
            if (!on_darkos || !svs.known || !svs.ramoc) { val[i] = "Built in"; dim[i] = 1; }
            else val[i] = svs.ramoc == 2 ? (oc_want ? "< Remove >" : "< Unlocked >") : (oc_want ? "< Unlock >" : "< Locked >");
            break;
        case OU_APPLY: lab[i] = "Apply"; val[i] = oc_want ? "1 change" : "No changes"; break;
        case OU_RESTORE: lab[i] = "Restore original"; val[i] = ""; break;
        default: lab[i] = "Nothing to add"; val[i] = ""; break;
    }
    list_ha = "Select"; list_hb = "Back";
    list_f1 = r == OU_RAM && !dim[ocus] ? "Left/Right, then hold A on Apply." : r == OU_APPLY ? (oc_want ? "Hold A. Restart, then pick it in Frequencies." : "Choose a change above first.") : r == OU_RESTORE ? "Hold A: the boot file goes back as it was." : r == OU_NONE ? "No extra frequency is tested here yet." : "Listed by the system already.";
    list_f2 = r == OU_APPLY && oc_want ? "If it does not start you need a computer." : r == OU_RESTORE ? "Chosen frequencies are reset. Restart after." : NULL;
    if (!on_darkos) list_f2 = "Unlocking is not tested on ZyperOS yet.";
    if (oc_pending()) { list_f1 = "Restart the console to finish."; list_f2 = NULL; }
    oc_status(m, sizeof m);
    if (oc_hold() && aprog > 0) { list_bar = aprog; list_bar_text = r == OU_RESTORE ? "Hold to restore" : "Hold to apply"; }
    else { list_bar = 0; list_bar_text = NULL; }
    list_panel("Unlock frequencies", n, lab, val, dim, ocus, &top, &bottom);
    list_bar = 0; list_bar_text = NULL; list_f1 = list_f2 = NULL;
}
static void draw_overclock(void) {
    if (oc_restart) { draw_oc_restart(); return; }
    if (ocsub) { draw_unlock(); return; }
    static int top = 0; int bottom = 0;
    static char v[4][32];
    for (int i = 0; i < 3; i++) {
        if (oc.now[i] && oc.top[i]) snprintf(v[i], sizeof v[i], "%ld of %ld MHz", oc.now[i], oc.top[i]);
        else snprintf(v[i], sizeof v[i], "n/a");
    }
    if (oc.boot) snprintf(v[3], sizeof v[3], "%d MHz", oc.boot); else snprintf(v[3], sizeof v[3], "n/a");
    const char *lab[6] = {"CPU limit", "GPU limit", "RAM limit", "Boot ceiling", "Boot files backup", "Unlock frequencies"};
    const char *val[6] = {v[0], v[1], v[2], v[3], oc.bak ? "Found" : "None", svs.known && svs.ramoc == 2 ? "1 added  >" : ">"};
    int dim[6] = {0};
    if (ocsel >= 6) ocsel = 5;
    list_ha = "Select"; list_hb = "Back";
    list_f1 = ocsel < 3 ? "Limit now, and the highest this console lists." : ocsel == 3 ? "CPU ceiling set at boot, in boot.ini." : ocsel == 4 ? (oc.bak ? "A copy of the board file is there." : "No copy of the board file yet.") : "Higher frequencies than the console offers.";
    list_f2 = ocsel < 5 ? "Read only." : "Press A to see them.";
    if (oc_pending()) { list_f1 = "Restart the console to finish."; list_f2 = NULL; }
    static char m[160]; oc_status(m, sizeof m);
    list_panel("Overclock", 6, lab, val, dim, ocsel, &top, &bottom);
    list_f1 = list_f2 = NULL;
}
