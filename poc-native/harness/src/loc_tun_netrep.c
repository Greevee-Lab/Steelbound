/* loc_tun_netrep.c - W496 NET-TELEMETRY Stufe 2: Netzbericht an steelnet (nur mit Zustimmung des Spielers).
 *
 * Ohne Zustimmung (loctun_cfg.net_report = 0) gibt es keinen Zustand, keine Datei und keine Zeile: nr_start loescht
 * eine alte Warteschlange und die Laufmarke (Zustimmung zurueckgezogen) und laesst t->nr = NULL.
 *
 * Inhalt (steelnet PROTOKOLL.md "W496"): feste Codes und Zahlen - Version, Fassung (community/private), GPU-Hersteller
 * (nur die PCI-ID), Modus (sim/arcade), Netz (syslink/live), Spielerzahl, Dauer, je Mitspieler Ping-Klasse Median/p95
 * und Verlust in %, Rollbacks/s, Desyncs, Neuverbindungen, Trennungsgrund (Client-Sicht), Weg (direkt/Relay), Relayname
 * (der Dienst macht daraus die Region und speichert den Namen nicht), Grund des Endes. Nie: Namen, Adressen, Ports,
 * Konto, Raumcode, Eingaben, Chat.
 *
 * Senden: ueber den angemeldeten Steuerkanal ({"t":"net_report","r":{...}}), nur wenn welcome "netlog":true meldet.
 * Was nicht gesendet werden kann (getrennt, Prozessende), liegt in einer kleinen Warteschlange (hoechstens NR_Q Zeilen,
 * nur Codes) in netrep_dir und geht bei der naechsten Anmeldung raus; danach wird die Datei geloescht. Laufmarke:
 * existiert sie beim Start noch, endete der vorige Lauf ohne geordnetes Ende -> nur der Code "crash" (keine Daten).
 *
 * W757 REPORT-FLUSH: ohne Treffpunkt (LAN/System Link) mit Zustimmung nur der Absturz-Teil (Datensatz/Laufmarke ->
 * Warteschlange, eigene Laufmarke), kein Senden. Die Warteschlange schickt dann der Launcher ueber den Konto-Dienst
 * (POST /v1/net_report, launcher_netrep_q.c), sobald kein Client laeuft und die Stufe steelnet erlaubt ist.
 *
 * Alles im Transport-Thread bzw. unter t->cs, Takt 1 s (nr_tick); kein Einfluss auf Spiel-Thread oder Netz-Timing. */
#include "loc_tun_int.h"
#include "sb_edition.h"
#include "sb_crashtel.h" /* W522 CRASH-TELEMETRY */
#include "sb_perfrep_core.h" /* W768 PERF-REPORT: Warteschlange der Leistungsberichte */

#define NR_Q 4
#define NR_LINE 1000 /* W707: + sgp/sgm/lq (Dienst: Bericht bis 1024 Byte) */
#define NR_PC 6
#define NR_PEERS 9
#define NR_TICK_MS 1000.0

enum { NR_H_NONE = 0, NR_H_HOST, NR_H_DISC };

static const char *const k_pc[NR_PC] = {"lt100", "100_200", "200_300", "300_400", "400_500", "gt500"};

typedef struct tnetrep {
    int srv;            /* welcome: "netlog":true (Dienst nimmt Berichte) */
    int welcomes;       /* Anmeldungen in diesem Lauf (Neuverbindungen = welcomes - 1) */
    int online;         /* angemeldet */
    double on_at;
    int hint;           /* NR_H_*: Grund fuer das naechste Lobby-/Match-Ende */
    char why[12];       /* letzter Trennungsgrund (Client-Sicht) */
    int mode;           /* zuletzt gesehener Lobby-Modus (1 sim, 2 arcade) */
    /* Lobby */
    int lobby, lobby_peak, lobby_id; /* lobby_id: Treffpunkt-Nummer, nur zum Erkennen eines Lobbywechsels (nie gesendet) */
    double lobby_at;
    /* Match */
    int match, np, up_max, peer_lost, path_mask, relay_i;
    int match_done;            /* Match wegen "allein" beendet: neues erst nach dem Missionsende des Spiels */
    double match_at, alone_at; /* alone_at: seit wann kein Mitspieler mehr verbunden ist (0 = verbunden) */
    unsigned rb0, ds0;
    unsigned gh0[5], sh0, sho0, shc0; /* W519: Stand der Stillstandszaehler bei Matchbeginn */
    unsigned lgh0[5], lsh0, lsho0, lshc0; /* W519: ... bei Lobbybeginn */
    unsigned gp0[6], gm0[5], lgp0[6], lgm0[5]; /* W707: Luecken nach Phase/Ursache bzw. Mission nach Laenge (Match/Lobby) */
    unsigned lq0[3];                  /* W707: Leitung (Aussetzer, Sekunden schlecht/unruhig) bei Matchbeginn */
    unsigned ls0[5];                  /* W577: Stand der Lockstep-Zaehler bei Matchbeginn */
    uint32_t cid[TUN_MAX_LINKS];
    unsigned hist[TUN_MAX_LINKS][NR_PC], loss_sum[TUN_MAX_LINKS], loss_n[TUN_MAX_LINKS];
    /* W521 NETPATHS (#118/#119): Wegwechsel, direkte IPv6-Wege und Gruende getrennter Verbindungen im Match */
    LONG psw0;                 /* t->path_sw beim Matchbeginn */
    int plb, plh, plc;         /* getrennt durch BYE des Partners / Lobby-Ende (Host) / eigene Steuerverbindung */
    uint8_t d6[TUN_MAX_LINKS]; /* Mitspieler (Slot wie cid[]) war direkt ueber IPv6 verbunden */
    /* Warteschlange */
    char q[NR_Q][NR_LINE];
    int nq;
    char qpath[300], mpath[300];
    double tick_at;
    int exited;
    int lan;            /* W757: ohne Treffpunkt - nur Absturz-Teil (Datensatz/Laufmarke -> Warteschlange) */
    /* TEST */
    int test_only;      /* loctun_netrep_test aktiv: der Transport-Thread taktet nicht mehr (kein Wettlauf) */
    int test_gi_on;
    loctun_game_info test_gi;
    double test_dt;
} tnetrep;

static int nr_pclass(double ms)
{
    if (!(ms >= 0.0)) return -1;
    if (ms < 100.0) return 0;
    if (ms < 200.0) return 1;
    if (ms < 300.0) return 2;
    if (ms < 400.0) return 3;
    if (ms < 500.0) return 4;
    return 5;
}

/* Klasse, bei der der kumulierte Anteil pct erreicht (Median 50, p95 95); -1 = keine Probe */
static int nr_hist_q(const unsigned *h, int pct)
{
    unsigned tot = 0, run = 0;
    int i;
    for (i = 0; i < NR_PC; i++) tot += h[i];
    if (!tot) return -1;
    for (i = 0; i < NR_PC; i++) {
        run += h[i];
        if ((double)run * 100.0 >= (double)tot * pct) return i;
    }
    return NR_PC - 1;
}

/* nur [0-9A-Za-z.+-], 1..16 Zeichen (Version) bzw. [A-Za-z0-9_.:-] bis 23 (Relayname); sonst leer */
static void nr_clean(const char *in, char *out, int cap, int relay)
{
    int i, n = 0;
    out[0] = 0;
    for (i = 0; in && in[i]; i++) {
        char ch = in[i];
        int ok = isalnum((unsigned char)ch) || ch == '.' || ch == '-' || (relay ? (ch == '_' || ch == ':') : ch == '+');
        if (!ok || n >= cap - 1) {
            out[0] = 0;
            return;
        }
        out[n++] = ch;
    }
    out[n] = 0;
}

static void nr_save(loctun *t)
{
    tnetrep *r = t->nr;
    FILE *f = NULL;
    int i;
    if (!r->qpath[0]) return;
    if (!r->nq) {
        DeleteFileA(r->qpath);
        return;
    }
    if (fopen_s(&f, r->qpath, "wb") != 0 || !f) return;
    for (i = 0; i < r->nq; i++) fprintf(f, "%s\n", r->q[i]);
    fclose(f);
}

static void nr_load(loctun *t)
{
    tnetrep *r = t->nr;
    FILE *f = NULL;
    char line[NR_LINE + 8];
    if (!r->qpath[0] || fopen_s(&f, r->qpath, "rb") != 0 || !f) return;
    while (r->nq < NR_Q && fgets(line, sizeof line, f)) {
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        /* nur eigene Zeilen (Form pruefen, nichts Fremdes weitersenden; W757: gemeinsame Pruefung mit dem Launcher) */
        if (l < NR_LINE && sbct_qline_ok(line, l)) strcpy_s(r->q[r->nq++], NR_LINE, line);
    }
    fclose(f);
}

static void nr_push(loctun *t, const char *line)
{
    tnetrep *r = t->nr;
    if (r->nq == NR_Q) { /* aelteste verwerfen */
        memmove(r->q[0], r->q[1], sizeof r->q[0] * (NR_Q - 1));
        r->nq--;
    }
    strcpy_s(r->q[r->nq++], NR_LINE, line);
    nr_save(t);
}

static int nr_links(loctun *t, int *up)
{
    int i, n = 0, u = 0;
    for (i = 0; i < TUN_MAX_LINKS; i++) {
        tlink *L = &t->links[i];
        if (!L->used || L->cid == 0) continue;
        n++;
        if (L->up) u++;
    }
    if (up) *up = u;
    return n;
}

/* Bericht bauen und einreihen. kind: lobby|match|disconnect|crash; end/why: Codes (NULL = Feld weglassen) */
/* W519 STALLHOLD: Luecken im Spielstrom nach Laenge und gehaltene Stillstaende seit dem Stand g0/h0 (nur Zaehler) */
/* W707 NET-POLISH: dieselben Luecken nach Phase/Ursache ("sgp": Mission, Uebergang, ausserhalb, Host-Wechsel, Mission mit
 * stiller Leitung, Mission mit stehendem Spiel des Mitspielers) und die Mission-Luecken nach Laenge ("sgm") */
static int nr_stall_fields(char *b, int cap, const loctun_game_info *gi, const unsigned *g0, unsigned h0, unsigned ho0,
                           unsigned hc0, const unsigned *p0, const unsigned *m0)
{
    unsigned d[5], p[6], m[5], hs = gi->st_holds - h0, ho = gi->st_ok - ho0, hc = gi->st_cap - hc0;
    int i;
    if (cap <= 1) return 0;
    for (i = 0; i < 5; i++) {
        d[i] = gi->st_gh[i] - g0[i];
        if (d[i] > 1000) d[i] = 1000;
        m[i] = gi->st_gm[i] - m0[i];
        if (m[i] > 1000) m[i] = 1000;
    }
    for (i = 0; i < 6; i++) {
        p[i] = gi->st_gp[i] - p0[i];
        if (p[i] > 1000) p[i] = 1000;
    }
    i = _snprintf_s(b, (size_t)cap, _TRUNCATE,
                    ",\"sgh\":[%u,%u,%u,%u,%u],\"sh\":%u,\"sho\":%u,\"shc\":%u,\"sgp\":[%u,%u,%u,%u,%u,%u],\"sgm\":[%u,%u,%u,%u,%u]",
                    d[0], d[1], d[2], d[3], d[4], hs > 1000 ? 1000 : hs, ho > 1000 ? 1000 : ho, hc > 1000 ? 1000 : hc, p[0], p[1],
                    p[2], p[3], p[4], p[5], m[0], m[1], m[2], m[3], m[4]);
    return i < 0 ? cap : i; /* abgeschnitten -> der Aufrufer verwirft den Bericht */
}

static void nr_report(loctun *t, const char *kind, const char *end, const char *why, int np, double dur_ms, int match)
{
    tnetrep *r = t->nr;
    char b[NR_LINE], ver[20], rel[24] = "";
    int o, i, np_out = 0, have = 0;
    unsigned gpu = t->c.gpu_vendor;
    loctun_game_info gi;
    memset(&gi, 0, sizeof gi);
    if (r->test_gi_on) {
        gi = r->test_gi;
        have = 1;
    } else if (t->game_fn) {
        have = t->game_fn(&gi);
    }
    if (have && gi.gpu_vendor) gpu = gi.gpu_vendor;
    nr_clean(tl_myver(t), ver, 17, 0);
    o = _snprintf_s(b, sizeof b, _TRUNCATE, "{\"t\":\"net_report\",\"r\":{\"v\":1,\"kind\":\"%s\"", kind);
    if (ver[0]) o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"ver\":\"%s\"", ver);
    o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"ed\":\"%s\",\"gpu\":%u", SB_EDITION_COMMUNITY ? "community" : "private",
                     gpu & 0xFFFFu);
    if (strcmp(kind, "crash") != 0) {
        o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"net\":\"%s\",\"recon\":%d", t->live ? "live" : "syslink",
                         r->welcomes > 1 ? (r->welcomes - 1 > 100 ? 100 : r->welcomes - 1) : 0);
        if (r->mode) o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"mode\":\"%s\"", r->mode == 2 ? "arcade" : "sim");
        if (np > 0) o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"np\":%d", np > 10 ? 10 : np);
        if (dur_ms >= 0.0) {
            double s = dur_ms / 1000.0;
            o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"dur\":%d", s > 86400.0 ? 86400 : (int)(s + 0.5));
        }
    }
    if (end) o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"end\":\"%s\"", end);
    if (why) o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"why\":\"%s\"", why);
    if (match) {
        o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"peers\":[");
        for (i = 0; i < TUN_MAX_LINKS && np_out < NR_PEERS; i++) {
            int p50 = nr_hist_q(r->hist[i], 50), p95 = nr_hist_q(r->hist[i], 95);
            unsigned loss = r->loss_n[i] ? (r->loss_sum[i] / r->loss_n[i] + 5) / 10 : 0; /* Promille -> % */
            if (p50 < 0 || p95 < 0) continue;
            o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, "%s[\"%s\",\"%s\",%u]", np_out ? "," : "", k_pc[p50], k_pc[p95],
                             loss > 100 ? 100 : loss);
            np_out++;
        }
        o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, "]");
        if (have && dur_ms > 1000.0) {
            double rbs = (double)(gi.rb_total - r->rb0) / (dur_ms / 1000.0);
            unsigned ds = gi.desyncs - r->ds0;
            o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"rbs\":%.1f,\"desync\":%u", rbs > 1000.0 ? 1000.0 : rbs,
                             ds > 100 ? 100 : ds);
        }
        if (have) o += nr_stall_fields(b + o, (int)sizeof b - o, &gi, r->gh0, r->sh0, r->sho0, r->shc0, r->gp0, r->gm0); /* W519 */
        { /* W707: Leitung im Match - Aussetzer >= 1 s, laengster (s, aufgerundet), Sekunden schlecht / unruhig */
            unsigned d0 = t->lq_tot_out - r->lq0[0], d2 = t->lq_tot_poor - r->lq0[1], d3 = t->lq_tot_unst - r->lq0[2];
            unsigned mx = d0 ? (t->lq_out_max + 999u) / 1000u : 0u;
            o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"lq\":[%u,%u,%u,%u]", d0 > 1000u ? 1000u : d0,
                             mx > 3600u ? 3600u : mx, d2 > 86400u ? 86400u : d2, d3 > 86400u ? 86400u : d3);
        }
        if (have && gi.nm >= 1 && gi.nm <= 5) { /* W562: Netzmodus der Mission (feste Codes, aeltere Dienste verwerfen ihn) */
            static const char *const k_nm[6] = {"", "ls_auto", "ls_off", "ls_fb", "rb", "rb_end"};
            o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"nm\":\"%s\"", k_nm[gi.nm]);
        }
        if (have && gi.nm >= 1 && gi.nm <= 3) { /* W577: Lockstep - Aufholen (Phasen, s), Pufferwechsel rauf/runter, Beinahe-Rauswuerfe */
            unsigned d[5];
            d[0] = gi.ls_cu_n - r->ls0[0];
            d[1] = ((gi.ls_cu_f - r->ls0[1]) + 10u) / 20u; /* Bilder (50 ms) -> s */
            d[2] = gi.ls_up - r->ls0[2];
            d[3] = gi.ls_dn - r->ls0[3];
            d[4] = gi.ls_near - r->ls0[4];
            for (i = 0; i < 5; i++)
                if (d[i] > 10000u) d[i] = 10000u;
            o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"ls\":[%u,%u,%u,%u,%u]", d[0], d[1], d[2], d[3], d[4]);
        }
        o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"path\":\"%s\"",
                         r->path_mask == 3 ? "mixed" : r->path_mask == 2 ? "relay" : r->path_mask == 1 ? "direct" : "none");
        if ((r->path_mask & 2) && r->relay_i >= 0 && r->relay_i < t->nrelays) nr_clean(t->relays[r->relay_i].name, rel, 24, 1);
        if (rel[0]) o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"relay\":\"%s\"", rel);
        { /* W521: Wegwechsel, direkte IPv6-Wege, Gruende getrennter Verbindungen (nur Zahlen) */
            LONG sw = t->path_sw - r->psw0;
            int d6 = 0;
            for (i = 0; i < TUN_MAX_LINKS; i++) d6 += r->d6[i];
            o += _snprintf_s(b + o, sizeof b - o, _TRUNCATE, ",\"psw\":%ld,\"d6\":%d,\"plb\":%d,\"plh\":%d,\"plc\":%d",
                             sw < 0 ? 0L : (sw > 100 ? 100L : sw), d6 > 10 ? 10 : d6, r->plb > 10 ? 10 : r->plb,
                             r->plh > 10 ? 10 : r->plh, r->plc > 10 ? 10 : r->plc);
        }
    }
    if (!match && have && strcmp(kind, "lobby") == 0) /* W519: Luecken seit Lobbybeginn */
        o += nr_stall_fields(b + o, (int)sizeof b - o, &gi, r->lgh0, r->lsh0, r->lsho0, r->lshc0, r->lgp0, r->lgm0);
    if (o <= 0 || o >= (int)sizeof b - 3) return; /* abgeschnitten: lieber nichts als ein kaputter Bericht */
    strcat_s(b, sizeof b, "}}");
    nr_push(t, b);
    tl_logf(t, "LOCNETREP: Netzbericht \"%s\" eingereiht (%d in der Warteschlange)", kind, r->nq);
}

/* W521 (#118): warum eine Verbindung im Match endete (nur Zaehler, keine Kennung) */
void nr_on_link_drop(loctun *t, const tlink *L, const char *why)
{
    tnetrep *r = t->nr;
    if (!r || !r->match || !L->up || !why) return;
    if (strcmp(why, "Partner hat beendet") == 0) r->plb++;
    else if (strcmp(why, "Lobby geschlossen") == 0) r->plh++;
    else if (strcmp(why, "Treffpunkt getrennt") == 0) r->plc++;
}

/* W522 CRASH-TELEMETRY: Bericht "crash" mit dem Datensatz des abgestuerzten Laufs (sb_crashtel.c, streng gelesen):
 * Version/Fassung/GPU des abgestuerzten Laufs, Klasse, Ausnahmecode, Modul+RVA, Bucket, Phase usw. Ohne Datensatz (nur
 * die Laufmarke) wie bisher nur der Code "crash". */
static void nr_report_crash(loctun *t, const sbct_rec *cr)
{
    char b[NR_LINE];
    /* W757: dieselbe Zeile wie beim Launcher (sb_crashtel.c sbct_report_line); abgeschnitten -> nichts */
    if (sbct_report_line(b, (int)sizeof b, cr, tl_myver(t), t->c.gpu_vendor, SB_EDITION_COMMUNITY ? 1 : 0, sbct_now()) <= 0)
        return;
    nr_push(t, b);
    tl_logf(t, "LOCNETREP: Netzbericht \"crash\" eingereiht (%s, %d in der Warteschlange)",
            cr && sbct_cls_name(cr->cls) ? sbct_cls_name(cr->cls) : "ohne Datensatz", t->nr->nq);
}

const char *tl_drop_code(const char *why)
{
    if (!why) return "error";
    if (strcmp(why, "eof") == 0) return "closed";
    if (strstr(why, "timeout")) return "timeout";
    if (strncmp(why, "tls", 3) == 0) return "tls";
    if (strcmp(why, "connect") == 0) return "refused";
    if (strcmp(why, "upgrade_required") == 0 || strcmp(why, "version_required") == 0 || strcmp(why, "e2e_required") == 0)
        return "version";
    return "error";
}

void nr_start(loctun *t)
{
    tnetrep *r;
    char qp[300] = "", mp[300] = "";
    wchar_t cp[700] = L"";
    if (t->c.netrep_dir[0]) {
        _snprintf_s(qp, sizeof qp, _TRUNCATE, "%s\\" SBCT_QFILE, t->c.netrep_dir);
        _snprintf_s(mp, sizeof mp, _TRUNCATE, "%s\\" SBCT_MARK, t->c.netrep_dir);
        sbct_path(cp, 700, t->c.netrep_dir, 0, SBCT_FILE); /* W522: Absturz-Datensatz */
    }
    if (!t->c.net_report) { /* keine Zustimmung (bzw. zurueckgezogen): nichts behalten, nichts senden */
        if (qp[0] && DeleteFileA(qp)) tl_logf(t, "LOCNETREP: Zustimmung aus - alte Warteschlange geloescht");
        if (mp[0]) DeleteFileA(mp);
        if (cp[0] && DeleteFileW(cp)) tl_logf(t, "LOCNETREP: Zustimmung aus - alter Absturz-Datensatz geloescht"); /* W522 */
        if (qp[0]) { /* W757: auch die Versand-Ablage des Launchers */
            char sp[300];
            _snprintf_s(sp, sizeof sp, _TRUNCATE, "%s\\" SBCT_SFILE, t->c.netrep_dir);
            if (DeleteFileA(sp)) tl_logf(t, "LOCNETREP: Zustimmung aus - Versand-Ablage geloescht");
        }
        return;
    }
    r = (tnetrep *)calloc(1, sizeof *r);
    if (!r) return;
    t->nr = r;
    r->relay_i = -1;
    /* W757 REPORT-FLUSH: ohne Treffpunkt (LAN/System Link, Test) nur der Absturz-Teil - Datensatz bzw. Laufmarke des
     * vorigen Laufs einreihen, eigene Laufmarke; keine Lobby-/Match-Berichte, kein Senden (kein Steuerkanal). Die
     * Warteschlange bleibt liegen; der Launcher schickt sie ueber den Konto-Dienst (launcher_netrep_q.c). */
    r->lan = !t->c.lobby[0];
    strcpy_s(r->qpath, sizeof r->qpath, qp);
    strcpy_s(r->mpath, sizeof r->mpath, mp);
    nr_load(t);
    if (mp[0]) {
        FILE *f = NULL;
        sbct_rec cr;
        int crs = cp[0] ? sbct_read(cp, &cr) : 0; /* W522: 1 = gueltiger Datensatz, -1 = verworfen, 0 = keiner */
        if (crs == 1) nr_report_crash(t, &cr);
        else if (GetFileAttributesA(mp) != INVALID_FILE_ATTRIBUTES) nr_report_crash(t, NULL);
        if (crs != 0) DeleteFileW(cp); /* eingereiht (die Warteschlange traegt ihn weiter) bzw. kaputt: weg */
        if (fopen_s(&f, mp, "wb") == 0 && f) {
            fputs("1\n", f);
            fclose(f);
        }
    }
    tl_logf(t, "LOCNETREP: Netzbericht an (Zustimmung%s), %d Eintraege in der Warteschlange",
            r->lan ? ", ohne Treffpunkt: nur Absturz, Versand ueber den Launcher" : "", r->nq);
}

void nr_free(loctun *t)
{
    if (t->nr) {
        SecureZeroMemory(t->nr, sizeof *t->nr);
        free(t->nr);
        t->nr = NULL;
    }
}

void nr_on_welcome(loctun *t, const char *m, const char *e, double now)
{
    tnetrep *r = t->nr;
    const char *v, *ve;
    if (!r) return;
    v = js_get(m, e, "netlog", &ve);
    r->srv = v && ve - v == 4 && memcmp(v, "true", 4) == 0;
    r->welcomes++;
    r->online = 1;
    r->on_at = now;
}

void nr_on_drop(loctun *t, const char *why, double now)
{
    tnetrep *r = t->nr;
    if (!r) return;
    strcpy_s(r->why, sizeof r->why, tl_drop_code(why));
    if (r->online) { /* nur eine stehende Anmeldung zaehlt (keine Berichte fuer jeden gescheiterten Aufbau) */
        r->online = 0;
        r->hint = NR_H_DISC;
        nr_report(t, "disconnect", NULL, r->why, 0, now - r->on_at, 0);
    }
}

void nr_on_host_left(loctun *t)
{
    if (t->nr && t->nr->hint == NR_H_NONE) t->nr->hint = NR_H_HOST;
}

static void nr_match_begin(loctun *t, const loctun_game_info *gi, double now)
{
    tnetrep *r = t->nr;
    int up = 0, n = nr_links(t, &up);
    r->match = 1;
    r->match_at = now;
    r->rb0 = gi->rb_total;
    r->ds0 = gi->desyncs;
    memcpy(r->gh0, gi->st_gh, sizeof r->gh0); /* W519 */
    r->sh0 = gi->st_holds;
    r->sho0 = gi->st_ok;
    r->shc0 = gi->st_cap;
    memcpy(r->gp0, gi->st_gp, sizeof r->gp0); /* W707 */
    memcpy(r->gm0, gi->st_gm, sizeof r->gm0);
    r->lq0[0] = t->lq_tot_out;
    r->lq0[1] = t->lq_tot_poor;
    r->lq0[2] = t->lq_tot_unst;
    r->ls0[0] = gi->ls_cu_n; /* W577 */
    r->ls0[1] = gi->ls_cu_f;
    r->ls0[2] = gi->ls_up;
    r->ls0[3] = gi->ls_dn;
    r->ls0[4] = gi->ls_near;
    r->np = gi->npeers >= 0 ? gi->npeers + 1 : n + 1;
    r->up_max = up;
    r->peer_lost = 0;
    r->alone_at = 0.0;
    r->path_mask = 0;
    r->relay_i = -1;
    memset(r->cid, 0, sizeof r->cid);
    memset(r->hist, 0, sizeof r->hist);
    memset(r->loss_sum, 0, sizeof r->loss_sum);
    memset(r->loss_n, 0, sizeof r->loss_n);
    r->psw0 = t->path_sw; /* W521 */
    r->plb = r->plh = r->plc = 0;
    memset(r->d6, 0, sizeof r->d6);
    if (r->hint == NR_H_HOST) r->hint = NR_H_NONE;
}

static void nr_match_sample(loctun *t)
{
    tnetrep *r = t->nr;
    int i, up = 0;
    for (i = 0; i < TUN_MAX_LINKS; i++) {
        tlink *L = &t->links[i];
        int k, slot = -1, pc;
        if (!L->used || L->cid == 0 || !L->up) continue;
        up++;
        for (k = 0; k < TUN_MAX_LINKS; k++) {
            if (r->cid[k] == L->cid) {
                slot = k;
                break;
            }
            if (slot < 0 && r->cid[k] == 0) slot = k;
        }
        if (slot < 0) continue;
        r->cid[slot] = L->cid; /* nur die Steuer-Nummer dieser Verbindung, verlaesst den Prozess nie */
        pc = nr_pclass(L->srtt);
        if (pc >= 0) r->hist[slot][pc]++;
        r->loss_sum[slot] += (unsigned)(L->loss_in < 0 ? 0 : L->loss_in);
        r->loss_n[slot]++;
        if (L->path == 1) r->path_mask |= 1;
        if (L->path == 1 && tl_is_v6(&L->direct)) r->d6[slot] = 1; /* W521 */
        if (L->path == 2) {
            r->path_mask |= 2;
            r->relay_i = L->relay_idx;
        }
    }
    if (up < r->up_max) r->peer_lost = 1;
    if (up > r->up_max) r->up_max = up;
    if (up == 0 && r->up_max > 0) {
        if (r->alone_at == 0.0) r->alone_at = r->tick_at;
    } else {
        r->alone_at = 0.0;
    }
}

static void nr_match_end(loctun *t, const loctun_game_info *gi, double now, const char *force_end)
{
    tnetrep *r = t->nr;
    const char *end = force_end;
    if (!end) {
        if (gi && gi->desyncs != r->ds0) end = "desync";
        else if (r->hint == NR_H_DISC) end = "disconnect";
        /* W521 (#118): Lobby-Ende durch den Host trennt alle - das ist "host_left", kein Netzverlust (vorher gewann
         * peer_lost, weil die getrennten Verbindungen im naechsten Takt als verloren zaehlten) */
        else if (r->hint == NR_H_HOST && r->plh > 0) end = "host_left";
        else if (r->peer_lost) end = "peer_lost";
        else if (r->hint == NR_H_HOST) end = "host_left";
        else end = "end";
    }
    nr_report(t, "match", end, NULL, r->np, now - r->match_at, 1);
    r->match = 0;
}

static void nr_tick_in(loctun *t, double now)
{
    tnetrep *r = t->nr;
    loctun_game_info gi;
    int have = 0, joined, up = 0, n;
    if (!r || r->exited) return;
    now += r->test_dt;
    if (now - r->tick_at < NR_TICK_MS) return;
    r->tick_at = now;
    if (r->lan) { /* W757: ohne Treffpunkt nur die Phase fuer den Absturz-Datensatz (W522) */
        memset(&gi, 0, sizeof gi);
        if (r->test_gi_on) {
            gi = r->test_gi;
            have = 1;
        } else if (t->game_fn) {
            have = t->game_fn(&gi);
        }
        sbct_set_phase(have && gi.in_mission ? SBCT_P_MATCH : SBCT_P_MENU);
        return;
    }
    if (t->play_mode) r->mode = (int)t->play_mode;
    /* Lobby */
    joined = t->lb_joined;
    n = nr_links(t, &up);
    if (joined && r->lobby && t->lb_lobby_id != r->lobby_id && !r->match) { /* neue Lobby ohne Pause dazwischen */
        nr_report(t, "lobby", r->hint == NR_H_DISC ? "disconnect" : r->hint == NR_H_HOST ? "host_left" : "left", NULL,
                  r->lobby_peak, now - r->lobby_at, 0);
        r->lobby = 0;
        if (r->hint == NR_H_HOST) r->hint = NR_H_NONE;
    }
    if (joined && !r->lobby) {
        r->lobby_id = t->lb_lobby_id;
        r->lobby = 1;
        r->lobby_at = now;
        r->lobby_peak = n + 1;
        if (r->hint != NR_H_DISC) r->hint = NR_H_NONE;
        { /* W519: Stillstandszaehler bei Lobbybeginn (Bericht "lobby": Luecken in Lobby und Match zusammen) */
            loctun_game_info g0;
            memset(&g0, 0, sizeof g0);
            if (r->test_gi_on) g0 = r->test_gi;
            else if (t->game_fn) t->game_fn(&g0);
            memcpy(r->lgh0, g0.st_gh, sizeof r->lgh0);
            r->lsh0 = g0.st_holds;
            r->lsho0 = g0.st_ok;
            r->lshc0 = g0.st_cap;
            memcpy(r->lgp0, g0.st_gp, sizeof r->lgp0); /* W707 */
            memcpy(r->lgm0, g0.st_gm, sizeof r->lgm0);
        }
    } else if (r->lobby && joined && n + 1 > r->lobby_peak) {
        r->lobby_peak = n + 1;
    }
    /* Match (Spielzustand) */
    memset(&gi, 0, sizeof gi);
    if (r->test_gi_on) {
        gi = r->test_gi;
        have = 1;
    } else if (t->game_fn) {
        have = t->game_fn(&gi);
    }
    if (have && !gi.in_mission) r->match_done = 0;
    if (have && gi.in_mission && !r->match && !r->match_done) nr_match_begin(t, &gi, now);
    if (r->match) nr_match_sample(t);
    /* alle Mitspieler seit 5 s weg (Lobby geschlossen, Abbruch): fuer das Netz ist das Match vorbei, auch wenn das
     * Spiel allein weiterlaeuft - Bericht jetzt (die Anmeldung steht meist noch), nicht erst beim Prozessende */
    if (r->match && r->alone_at > 0.0 && now - r->alone_at >= 5000.0) {
        nr_match_end(t, have ? &gi : NULL, now, NULL);
        r->match_done = 1;
    }
    if (r->match && have && !gi.in_mission) nr_match_end(t, &gi, now, NULL);
    sbct_set_phase(r->match ? SBCT_P_MATCH : (r->lobby || joined) ? SBCT_P_LOBBY : SBCT_P_MENU); /* W522: fuer den Absturz-Datensatz */
    if (r->lobby && !joined && !r->match) {
        nr_report(t, "lobby", r->hint == NR_H_DISC ? "disconnect" : r->hint == NR_H_HOST ? "host_left" : "left", NULL,
                  r->lobby_peak, now - r->lobby_at, 0);
        r->lobby = 0;
        if (r->hint == NR_H_HOST) r->hint = NR_H_NONE;
    }
    if (r->hint == NR_H_DISC && r->online && !r->lobby && !r->match) r->hint = NR_H_NONE;
    /* Senden: angemeldet, Dienst nimmt Berichte */
    if (r->nq && r->online && r->srv && t->my_cid && (t->lb_state == LB_HELLO || t->lb_state == LB_LOBBY)) {
        int i, k = r->nq;
        for (i = 0; i < k; i++) {
            lb_send(t, r->q[i]);
            SecureZeroMemory(r->q[i], sizeof r->q[i]);
        }
        r->nq = 0;
        nr_save(t); /* gesendet -> Datei weg */
        tl_logf(t, "LOCNETREP: %d Netzbericht(e) gesendet", k);
    }
}

/* ------------------------------------------------------------------ W768 PERF-REPORT */
/* Leistungsberichte des vorigen Laufs (perf_report_q.txt, geschrieben am geordneten Ende, sb_perfrep.c) ueber den
 * angemeldeten Steuerkanal senden: eigene Zustimmung (cfg perf_report, unabhaengig vom Netzbericht), Dienst meldet
 * welcome "perflog":true, nur im Menue (angemeldet, keiner Lobby beigetreten, keine Mission) - nie waehrend eines
 * Matches. Einmal je Lauf; danach ist die Datei weg (neue Zeilen entstehen erst am Ende dieses Laufs und gehen mit dem
 * Launcher bzw. dem naechsten Start raus). Nur Zeilen in eigener Form (sbpr_qline_ok). */
void pq_on_welcome(loctun *t, const char *m, const char *e)
{
    const char *v, *ve;
    v = js_get(m, e, "perflog", &ve);
    t->pq_srv = v && ve - v == 4 && memcmp(v, "true", 4) == 0;
}

static int pq_send(loctun *t, int in_mission)
{
    char (*q)[SBPR_QLINE];
    int i, n;
    if (!t->c.perf_report || !t->pq_srv || t->pq_done || !t->c.netrep_dir[0]) return 0;
    if (!t->my_cid || t->lb_state != LB_HELLO || t->lb_joined || in_mission) return 0;
    t->pq_done = 1;
    q = (char (*)[SBPR_QLINE])calloc(SBPR_Q, SBPR_QLINE);
    if (!q) return 0;
    n = sbpr_q_read(t->c.netrep_dir, 0, SBPR_QFILE, q, SBPR_Q);
    for (i = 0; i < n; i++) lb_send(t, q[i]);
    if (n) {
        sbpr_q_write(t->c.netrep_dir, 0, SBPR_QFILE, q, 0); /* gesendet -> Datei weg */
        tl_logf(t, "LOCNETREP: %d Leistungsbericht(e) gesendet", n);
    }
    SecureZeroMemory(q, (size_t)SBPR_Q * SBPR_QLINE);
    free(q);
    return n;
}

static void pq_tick(loctun *t, double now)
{
    loctun_game_info gi;
    int have = 0;
    if (!t->c.perf_report || t->pq_done || !t->pq_srv || now - t->pq_at < NR_TICK_MS) return;
    t->pq_at = now;
    memset(&gi, 0, sizeof gi);
    if (t->game_fn) have = t->game_fn(&gi);
    pq_send(t, have && gi.in_mission);
}

/* TEST (loc_net_selftest "W768"): op 1 = welcome (a = perflog true/false, angemeldet im Menue), op 2 = senden mit
 * in_mission = a (Rueckgabe gesendete Zeilen, out = Mitschnitt), op 3 = Lobby beigetreten a (1/0), op 4 = pq_done
 * zuruecksetzen. */
int loctun_perfq_test(loctun *t, int op, int a, char *out, int cap)
{
    int ret = 0;
    if (out && cap > 0) out[0] = 0;
    if (!t) return -1;
    EnterCriticalSection(&t->cs);
    t->test_cap = out;
    t->test_cap_len = 0;
    t->test_cap_max = cap;
    switch (op) {
    case 1: {
        char w[40];
        strcpy_s(w, sizeof w, a ? "{\"perflog\":true}" : "{\"perflog\":false}");
        if (!t->my_cid) t->my_cid = 7;
        if (t->lb_state == LB_OFF || t->lb_state == LB_CONNECTING) t->lb_state = LB_HELLO;
        pq_on_welcome(t, w, w + strlen(w));
        break;
    }
    case 2:
        ret = pq_send(t, a);
        break;
    case 3:
        t->lb_joined = a;
        t->lb_state = a ? LB_LOBBY : LB_HELLO;
        break;
    case 4:
        t->pq_done = 0;
        break;
    default:
        ret = -2;
    }
    t->test_cap = NULL;
    LeaveCriticalSection(&t->cs);
    return ret;
}

void nr_tick(loctun *t, double now)
{
    pq_tick(t, now); /* W768: Leistungsberichte (eigene Zustimmung, auch ohne Netzbericht) */
    if (t->nr && !t->nr->test_only) nr_tick_in(t, now);
}

void nr_exit(loctun *t)
{
    tnetrep *r = t->nr;
    double now;
    if (!r || r->exited) return;
    now = tl_now(t) + r->test_dt;
    if (r->match) nr_match_end(t, NULL, now, "quit");
    else if (r->lobby) nr_report(t, "lobby", "quit", NULL, r->lobby_peak, now - r->lobby_at, 0);
    r->lobby = r->match = 0;
    nr_save(t);
    if (r->mpath[0]) DeleteFileA(r->mpath); /* geordnetes Ende: keine "crash"-Meldung beim naechsten Start */
    r->exited = 1;
}

void loctun_set_game_fn(loctun *t, loctun_game_fn fn)
{
    if (t) t->game_fn = fn;
}

int loctun_netrep_test(loctun *t, int op, int a, int b, int c, const char *s, char *out, int cap)
{
    tnetrep *r;
    int ret = 0;
    if (out && cap > 0) out[0] = 0;
    if (!t) return -1;
    EnterCriticalSection(&t->cs);
    r = t->nr;
    if (!r) {
        LeaveCriticalSection(&t->cs);
        return -1;
    }
    t->test_cap = out;
    t->test_cap_len = 0;
    t->test_cap_max = cap;
    r->test_only = 1;
    switch (op) {
    case 1:
        r->test_gi_on = 1;
        r->test_gi.in_mission = a;
        r->test_gi.rb_total = (unsigned)b;
        r->test_gi.desyncs = (unsigned)c;
        r->test_gi.npeers = -1;
        break;
    case 8: /* W519: Luecke der Laengenklasse a (0..4) um b erhoehen */
        if (a >= 0 && a < 5) r->test_gi.st_gh[a] += (unsigned)b;
        break;
    case 23: /* W577: Netzmodus a (1..5), Aufhol-Phasen + b, Bilder im Aufholen + c, Pufferwechsel rauf/runter/Beinahe +1/+0/+0
              * je Aufruf mit s == "up", "dn" bzw. "near" */
        r->test_gi.nm = a;
        r->test_gi.ls_cu_n += (unsigned)b;
        r->test_gi.ls_cu_f += (unsigned)c;
        if (s && strcmp(s, "up") == 0) r->test_gi.ls_up++;
        if (s && strcmp(s, "dn") == 0) r->test_gi.ls_dn++;
        if (s && strcmp(s, "near") == 0) r->test_gi.ls_near++;
        break;
    case 24: /* W707: Luecke der Phase a (0..5) um b erhoehen, bei a == 0 zusaetzlich Mission-Laenge c (0..4) */
        if (a >= 0 && a < 6) r->test_gi.st_gp[a] += (unsigned)b;
        if (a == 0 && c >= 0 && c < 5) r->test_gi.st_gm[c] += (unsigned)b;
        break;
    case 25: /* W707: Leitung - a Aussetzer (laengster 1,5 s), b Sekunden schlecht, c Sekunden unruhig */
        t->lq_tot_out += (unsigned)a;
        t->lq_out_n += (unsigned)a;
        if (a > 0 && t->lq_out_max < 1500u) t->lq_out_max = 1500u;
        t->lq_tot_poor += (unsigned)b;
        t->lq_tot_unst += (unsigned)c;
        break;
    case 9: /* W519: gehalten/fortgesetzt/Obergrenze um a/b/c erhoehen */
        r->test_gi.st_holds += (unsigned)a;
        r->test_gi.st_ok += (unsigned)b;
        r->test_gi.st_cap += (unsigned)c;
        break;
    case 2:
        r->test_dt += (double)a;
        nr_tick_in(t, tl_now(t));
        ret = r->nq;
        break;
    case 3: {
        char w[40];
        strcpy_s(w, sizeof w, a ? "{\"netlog\":true}" : "{\"netlog\":false}");
        if (!t->my_cid) t->my_cid = 7;
        if (t->lb_state == LB_OFF || t->lb_state == LB_CONNECTING) t->lb_state = LB_HELLO;
        nr_on_welcome(t, w, w + strlen(w), tl_now(t) + r->test_dt);
        break;
    }
    case 4:
        nr_on_drop(t, s, tl_now(t) + r->test_dt);
        t->lb_state = LB_OFF;
        t->lb_joined = 0;
        break;
    case 5:
        t->lb_joined = a;
        if (a && t->lb_state == LB_HELLO) t->lb_state = LB_LOBBY;
        if (!a && t->lb_state == LB_LOBBY) t->lb_state = LB_HELLO;
        break;
    case 6:
        ret = r->nq;
        t->test_cap = NULL;
        if (r->nq && out && cap > 0) strcpy_s(out, (size_t)cap, r->q[0]);
        break;
    case 7:
        nr_exit(t);
        ret = r->nq;
        break;
    case 21: /* W521: getrennte Verbindungen im Match (a: 1 BYE, 2 Lobby-Ende, 3 eigene Steuerverbindung; b Anzahl;
             * c = 1: als verloren zaehlen wie nr_match_sample) */
        if (r->match) {
            if (a == 1) r->plb += b;
            if (a == 2) r->plh += b;
            if (a == 3) r->plc += b;
            if (c) r->peer_lost = 1;
        }
        break;
    case 22: /* W521: Lobby vom Host geschlossen (lobby_closed) */
        nr_on_host_left(t);
        break;
    default:
        ret = -2;
    }
    t->test_cap = NULL;
    LeaveCriticalSection(&t->cs);
    return ret;
}
