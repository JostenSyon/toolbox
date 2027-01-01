/* Hardware > Overclock (per ora solo dArkOS): SOLO LETTURA. Dice quanto il sistema permette adesso, quanto elenca il device tree
   e se c'e' una copia dei file di avvio. Non scrive niente. Prove: TOOLBOX_OC_ROOT = cartella finta al posto di / */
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
static void draw_overclock(void) {
    static int top = 0; int bottom = 0;
    static char v[4][32];
    for (int i = 0; i < 3; i++) {
        if (oc.now[i] && oc.top[i]) snprintf(v[i], sizeof v[i], "%ld of %ld MHz", oc.now[i], oc.top[i]);
        else snprintf(v[i], sizeof v[i], "n/a");
    }
    if (oc.boot) snprintf(v[3], sizeof v[3], "%d MHz", oc.boot); else snprintf(v[3], sizeof v[3], "n/a");
    const char *lab[5] = {"CPU limit", "GPU limit", "RAM limit", "Boot ceiling", "Boot files backup"};
    const char *val[5] = {v[0], v[1], v[2], v[3], oc.bak ? "Found" : "None"};
    int dim[5] = {0, 0, 0, 0, 0};
    list_ha = "Select"; list_hb = "Back";
    list_f1 = ocsel < 3 ? "Limit now, and the highest this console lists." : ocsel == 3 ? "CPU ceiling set at boot, in boot.ini." : oc.bak ? "A copy of the board file is there." : "No copy of the board file yet.";
    list_f2 = "Read only. Nothing is changed.";
    list_panel("Overclock", 5, lab, val, dim, ocsel, &top, &bottom);
    list_f1 = list_f2 = NULL;
}
