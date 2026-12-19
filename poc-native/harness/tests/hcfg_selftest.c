/* hcfg_selftest.c - W637 CFG-TABLE: Pruefung der cfg-Schluesseltabelle (ohne Spiel, ohne Fenster).
 *
 * Bindet hcfg.c direkt ein (set_key/Tabelle sind static) und ersetzt die wenigen Fremdfunktionen durch Attrappen.
 * Prueft: Tabelle sortiert und eindeutig, kein Tabellen-Schluessel zusaetzlich in set_key_special, Ziele passen in
 * hcfg_t, Standardwerte der Tabelle = Stand nach hcfg_defaults (keine zweite Quelle im Code), Setter je Typ mit
 * Grenzwerten, fruehere FIX-Schalter (HK_RET) und Launcher-Schluessel (HK_IGN) ohne Wirkung, und dass
 * sb_native.cfg/sb_player.cfg nur bekannte Schluessel enthalten (keine Warnung "unbekannter Key").
 * Exit 0 = alles gut. */
#include "hcfg.c"
#include <stdarg.h>

static char g_log[1 << 16];
static size_t g_logn;

void hlog_msg(int level, const char *fmt, ...)
{
    va_list ap;
    int n;
    (void)level;
    va_start(ap, fmt);
    if (g_logn < sizeof g_log - 512) {
        n = _vsnprintf_s(g_log + g_logn, sizeof g_log - g_logn, _TRUNCATE, fmt, ap);
        if (n > 0) { g_logn += (size_t)n; }
        g_log[g_logn++] = '\n';
        g_log[g_logn] = 0;
    }
    va_end(ap);
}
void hlog_init(const char *p, int l) { (void)p; (void)l; }
void hlog_close(void) {}
void hlog_init_append(const char *p, int l) { (void)p; (void)l; }
void hlog_async_start(void) {}
void hlog_flush(void) {}

/* Attrappen der Fremdmodule (nur fuer das Einbinden von hcfg.c) */
int sb_crash_cfg_key(const char *k, const char *v)
{
    (void)v;
    return strcmp(k, "crash_dump") == 0 || strcmp(k, "hang_report") == 0 || strcmp(k, "hang_secs") == 0 ||
           strcmp(k, "crash_test") == 0 || strcmp(k, "hang_test") == 0;
}
int ijoy_cal_parse(const char *v, unsigned short *vid, unsigned short *pid, int *ax, ijoy_cal_t *c)
{
    (void)v; memset(c, 0, sizeof *c); *vid = 0; *pid = 0; *ax = 0; return 0;
}
int ijoy_cal_set(unsigned short vid, unsigned short pid, int ax, const ijoy_cal_t *c) { (void)vid; (void)pid; (void)ax; (void)c; return 0; }
const char *ijoy_axis_name(int ax) { (void)ax; return "X"; }
int sbc_usb_cal_set(sbc_cal_t *cal, const char *key, const char *val) { (void)cal; (void)key; (void)val; return 1; }
void sb_gfx_loc_default(void) {}
void sb_gfx_loc_msaa_default(void) {}
int sb_gfx_preset_match(void) { return 0; }
sb_ud_mode_t sb_userdata_mode(void) { return (sb_ud_mode_t)0; }
const char *sb_userdata_mode_name(sb_ud_mode_t m) { (void)m; return "legacy"; }
const char *sb_userdata_mode_source(void) { return "test"; }
int sb_userdata_path(sb_ud_kind_t k, char *out, size_t cap) { (void)k; if (cap) { out[0] = 0; } return 0; }
int sb_userdata_path_peek(sb_ud_kind_t k, char *out, size_t cap) { (void)k; if (cap) { out[0] = 0; } return 0; }

static unsigned g_n, g_fail;
#define CHECK(c, ...) do { g_n++; if (!(c)) { g_fail++; if (g_fail <= 40) { printf("FEHLER: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static int field_int(const hcfg_key_t *e) { return *(const int *)((const char *)&g_cfg + e->off); }
static const char *field_str(const hcfg_key_t *e) { return (const char *)&g_cfg + e->off; }

static void check_cfg_file(const char *path, int optional)
{
    char *p;
    unsigned unknown = 0;
    g_logn = 0; g_log[0] = 0;
    hcfg_defaults();
    if (optional && GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) { return; } /* Community-Baum: nur sb_native.cfg */
    CHECK(hcfg_parse_file(path, 0) == 0, "%s nicht lesbar", path);
    for (p = strstr(g_log, "unbekannter Key"); p; p = strstr(p + 1, "unbekannter Key")) {
        char *e = strchr(p, '\n');
        if (e) { *e = 0; }
        printf("  %s: %s\n", path, p);
        unknown++;
        if (e) { *e = '\n'; }
    }
    CHECK(unknown == 0, "%s: %u unbekannte Schluessel", path, unknown);
}

int main(void)
{
    size_t i;
    unsigned nt[HK_RETIRED + 1] = { 0 };
    static hcfg_t def, before;

    /* 1. sortiert, eindeutig, Ziele im Struct, Typgroessen */
    for (i = 0; i < HCFG_NKEYS; i++) {
        const hcfg_key_t *e = &g_cfg_keys[i];
        nt[e->type]++;
        if (i) { CHECK(strcmp(g_cfg_keys[i - 1].key, e->key) < 0, "Tabelle nicht sortiert/eindeutig bei %s", e->key); }
        CHECK(hcfg_key_find(e->key) == e, "bsearch findet %s nicht", e->key);
        if (e->type <= HK_HEX) { CHECK(e->size == sizeof(int), "%s: Zahlenziel mit %u Byte", e->key, e->size); }
        if (e->type == HK_STR || e->type == HK_STRT) { CHECK(e->size > 1, "%s: Zeichenkettenziel zu klein", e->key); }
        if (e->type < HK_IGNORE) { CHECK(e->off + e->size <= sizeof(hcfg_t), "%s: Ziel ausserhalb hcfg_t", e->key); }
        if (e->type == HK_CLAMP) { CHECK(e->lo < e->hi, "%s: Bereich leer", e->key); }
    }
    CHECK(hcfg_key_find("gibt_es_nicht") == NULL, "unbekannter Schluessel gefunden");

    /* 2. kein Tabellen-Schluessel zusaetzlich in set_key_special */
    for (i = 0; i < HCFG_NKEYS; i++) {
        hcfg_defaults();
        CHECK(!set_key_special(g_cfg_keys[i].key, "1"), "%s steht in Tabelle und set_key_special", g_cfg_keys[i].key);
    }

    /* 3. Standardwerte der Tabelle = Stand nach hcfg_defaults */
    hcfg_defaults();
    def = g_cfg;
    for (i = 0; i < HCFG_NKEYS; i++) {
        const hcfg_key_t *e = &g_cfg_keys[i];
        if (e->type <= HK_HEX) {
            CHECK(field_int(e) == e->def, "%s: Standard %d in hcfg_defaults, Tabelle %d", e->key, field_int(e), e->def);
        } else if (e->type == HK_STR || e->type == HK_STRT) {
            CHECK(strcmp(field_str(e), e->sdef ? e->sdef : "") == 0, "%s: Standard '%s', Tabelle '%s'", e->key,
                  field_str(e), e->sdef ? e->sdef : "");
        }
    }

    /* 4. Setter je Typ, Grenzwerte; HK_RET/HK_IGN ohne Wirkung und ohne Log */
    for (i = 0; i < HCFG_NKEYS; i++) {
        const hcfg_key_t *e = &g_cfg_keys[i];
        char buf[64], lng[600];
        g_cfg = def;
        switch (e->type) {
        case HK_INT:
            set_key(e->key, "123"); CHECK(field_int(e) == 123, "%s: 123", e->key);
            set_key(e->key, "-7"); CHECK(field_int(e) == -7, "%s: -7", e->key);
            break;
        case HK_BOOL:
            set_key(e->key, "5"); CHECK(field_int(e) == 1, "%s: 5 -> 1", e->key);
            set_key(e->key, "0"); CHECK(field_int(e) == 0, "%s: 0 -> 0", e->key);
            set_key(e->key, "x"); CHECK(field_int(e) == 0, "%s: x -> 0", e->key);
            break;
        case HK_CLAMP:
            sprintf_s(buf, sizeof buf, "%d", e->lo - 1); set_key(e->key, buf); CHECK(field_int(e) == e->lo, "%s: unter lo", e->key);
            sprintf_s(buf, sizeof buf, "%d", e->hi + 1); set_key(e->key, buf); CHECK(field_int(e) == e->hi, "%s: ueber hi", e->key);
            sprintf_s(buf, sizeof buf, "%d", e->lo); set_key(e->key, buf); CHECK(field_int(e) == e->lo, "%s: lo", e->key);
            sprintf_s(buf, sizeof buf, "%d", e->hi); set_key(e->key, buf); CHECK(field_int(e) == e->hi, "%s: hi", e->key);
            break;
        case HK_UINT:
            set_key(e->key, "3840"); CHECK(field_int(e) == 3840, "%s: 3840", e->key);
            break;
        case HK_HEX:
            set_key(e->key, "0x1F"); CHECK(field_int(e) == 0x1F, "%s: 0x1F", e->key);
            set_key(e->key, "17"); CHECK(field_int(e) == 17, "%s: 17", e->key);
            break;
        case HK_STR:
            set_key(e->key, "abc"); CHECK(strcmp(field_str(e), "abc") == 0, "%s: abc", e->key);
            break;
        case HK_STRT:
            memset(lng, 'q', sizeof lng - 1); lng[sizeof lng - 1] = 0;
            set_key(e->key, lng);
            CHECK(strlen(field_str(e)) == (e->size - 1 < sizeof lng - 1 ? e->size - 1 : sizeof lng - 1), "%s: gekuerzt", e->key);
            break;
        default:
            before = g_cfg; g_logn = 0;
            set_key(e->key, "1");
            CHECK(memcmp(&before, &g_cfg, sizeof g_cfg) == 0 && g_logn == 0, "%s: HK_RET/HK_IGN mit Wirkung", e->key);
            break;
        }
    }
    g_logn = 0;
    set_key("gibt_es_nicht", "1");
    CHECK(strstr(g_log, "unbekannter Key 'gibt_es_nicht'") != NULL, "Warnung fuer unbekannten Schluessel fehlt");

    /* W887 ROLLBACK-AUSBAU: alte Rollback-Schluessel aus Datei bzw. --set still ohne Wirkung (keine Warnung, kein Feld) */
    {
        static const char *const k_old[][2] = {
            {"loc_rb_input", "1"}, {"loc_rb_input", "0"}, {"loc_net_mode", "lockstep"}, {"loc_net_mode", "rollback"},
            {"loc_net_mode", "auto"}, {"loc_net_auto", "0"}, {"loc_auto_ls_rtt", "-1"}, {"loc_rb_test", "1"},
            {"loc_rb_opts", "lowd=0"}, {"loc_rb_delay", "2"}, {"loc_own_predict", "0"}, {"loc_smooth_opp", "2"},
            {"loc_rb_smooth", "0"}, {"loc_sndloop_fix", "0"}, {"loc_pd_spec", "0"}, {"loc_rb", "1"}, {"loc_rb_spike", "2"}};
        char line[96];
        for (i = 0; i < sizeof k_old / sizeof k_old[0]; i++) {
            g_cfg = def;
            before = g_cfg;
            g_logn = 0;
            set_key(k_old[i][0], k_old[i][1]); /* Weg einer cfg-Datei (hcfg_parse_file -> set_key) */
            CHECK(memcmp(&before, &g_cfg, sizeof g_cfg) == 0 && g_logn == 0, "W887: %s=%s aus Datei nicht still ignoriert",
                  k_old[i][0], k_old[i][1]);
            g_logn = 0;
            g_log[0] = 0;
            sprintf_s(line, sizeof line, "%s=%s", k_old[i][0], k_old[i][1]);
            hcfg_apply_set(line, "selftest"); /* Start-Parameter: nur die uebliche Zeile "cfg: Override" */
            CHECK(memcmp(&before, &g_cfg, sizeof g_cfg) == 0 && !strstr(g_log, "unbekannter Key"),
                  "W887: %s=%s ueber --set nicht still ignoriert", k_old[i][0], k_old[i][1]);
        }
        g_cfg = def;
    }

    /* W886 KORN-GIF-INGAME: grain_gif_size/_secs mit derselben Regel wie Launcher und Foto-Panel (sb_ggif_opts.h) */
    {
        static const struct { const char *v; int size; } kSz[] = { { "360", 360 }, { "540", 540 }, { "720", 720 },
            { "1080", 1080 }, { "0", 0 }, { "900", 540 }, { "4320", 540 }, { "-1", 540 }, { "x", 0 }, { "120", 540 } };
        static const struct { const char *v; int secs; } kSe[] = { { "1", 1 }, { "2", 2 }, { "3", 3 }, { "0", 1 },
            { "4", 1 }, { "-2", 1 } };
        int i;
        hcfg_defaults();
        CHECK(g_cfg.grain_gif_size == 540 && g_cfg.grain_gif_secs == 1, "W886 Standard Korn-GIF 540 / 1 s");
        for (i = 0; i < (int)(sizeof kSz / sizeof kSz[0]); i++) {
            set_key("grain_gif_size", kSz[i].v);
            CHECK(g_cfg.grain_gif_size == kSz[i].size && g_cfg.grain_gif_size == sb_ggif_size_clamp(atoi(kSz[i].v)),
                  "W886 grain_gif_size %s -> %d (ist %d)", kSz[i].v, kSz[i].size, g_cfg.grain_gif_size);
        }
        for (i = 0; i < (int)(sizeof kSe / sizeof kSe[0]); i++) {
            set_key("grain_gif_secs", kSe[i].v);
            CHECK(g_cfg.grain_gif_secs == kSe[i].secs, "W886 grain_gif_secs %s -> %d (ist %d)", kSe[i].v, kSe[i].secs,
                  g_cfg.grain_gif_secs);
        }
        /* Panel-Schritte im Kreis in Launcher-Reihenfolge 360 -> 540 -> 720 -> 1080 -> Full -> 360 */
        CHECK(sb_ggif_size_step(1080, 1) == 0 && sb_ggif_size_step(0, 1) == 360 && sb_ggif_size_step(360, -1) == 0 &&
              sb_ggif_size_step(900, 1) == 720, "W886 Stufen-Schritte im Kreis");
        CHECK(sb_ggif_secs_step(3, 1) == 1 && sb_ggif_secs_step(1, -1) == 3 && sb_ggif_secs_step(2, 1) == 3,
              "W886 Dauer-Schritte im Kreis");
        hcfg_defaults();
    }

    /* 5. mitgelieferte cfg-Dateien nur mit bekannten Schluesseln */
    check_cfg_file(HCFG_SELFTEST_DIR "/sb_native.cfg", 0);
    check_cfg_file(HCFG_SELFTEST_DIR "/sb_player.cfg", 1);

    printf("hcfg_selftest: Tabelle %u (Zahl %u, 0/1 %u, Bereich %u, unsigned %u, hex %u, Text %u, Text gekuerzt %u, "
           "Launcher %u, ohne Wirkung %u), Sonderschluessel per Code\n", (unsigned)HCFG_NKEYS, nt[HK_INT], nt[HK_BOOL],
           nt[HK_CLAMP], nt[HK_UINT], nt[HK_HEX], nt[HK_STR], nt[HK_STRT], nt[HK_IGNORE], nt[HK_RETIRED]);
    printf("hcfg_selftest: %u Pruefungen, %u Fehler -> %s\n", g_n, g_fail, g_fail ? "FEHLER" : "OK");
    return g_fail ? 1 : 0;
}
