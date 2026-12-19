/* slowpc_selftest.c - W859 SLOW-PC (#259): Selbsttest des reinen Kerns loc_slowpc_core (Erkennung mit synthetischen
 * Tick-/Wartezeit-Folgen, Ursache GPU/CPU aus synthetischen Bild-/Tick-Sammlungen, Datei-Zeile, Datei im Temp-Ordner).
 * Ausgabe: "slowpc_selftest: N/M ok", Exitcode 0 = alles bestanden. */
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "loc_slowpc_core.h"

static int g_n, g_ok;
#define CHECK(c, ...) do { g_n++; if (c) g_ok++; else { printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* Simulation: Abtastung alle 250 ms; je Sekunde tps Ticks, stall Stau-Bilder, wait ms zugeordnete Wartezeit */
typedef struct {
    lspc_state st;
    unsigned now;
    double tick, stall, wait, xtra;
    int on_n, off_n, ban_n, sec_n, valid_n;
    unsigned first_on_ms;
    unsigned max_def;
} sim;

static void sim_init(sim *s, unsigned tick0)
{
    memset(s, 0, sizeof *s);
    lspc_reset(&s->st);
    s->now = 100000u;
    s->tick = tick0;
}

static void sim_run(sim *s, double secs, double tps, double stall_ps, double wait_ps, double xtra_ps, int active)
{
    int i, n = (int)(secs * 4.0 + 0.5);
    for (i = 0; i < n; i++) {
        lspc_in in;
        lspc_sec c;
        int ev;
        s->now += 250u;
        s->tick += tps / 4.0;
        s->stall += stall_ps / 4.0;
        s->wait += wait_ps / 4.0;
        s->xtra += xtra_ps / 4.0;
        memset(&in, 0, sizeof in);
        in.now_ms = s->now;
        in.active = active;
        in.tick = (uint32_t)s->tick;
        in.stallf = (uint32_t)s->stall;
        in.wait_ms = (unsigned)s->wait;
        in.xtra = (uint32_t)s->xtra;
        ev = lspc_step(&s->st, &in, &c);
        if (ev & LSPC_F_SEC) {
            s->sec_n++;
            if (c.valid) s->valid_n++;
            if (c.valid && c.def_ms > s->max_def) s->max_def = c.def_ms;
        }
        if (ev & LSPC_F_ON) {
            if (!s->on_n) s->first_on_ms = s->now;
            s->on_n++;
        }
        if (ev & LSPC_F_OFF) s->off_n++;
        if (ev & LSPC_F_BANNER) s->ban_n++;
    }
}

/* Haenger: die Ticks stehen dur s lang (Abtastung laeuft weiter) */
static void sim_hitch(sim *s, double dur)
{
    sim_run(s, dur, 0.0, 0.0, 0.0, 0.0, 1);
}

static void t_detect(void)
{
    sim s;
    /* gesund: 20 Ticks/s, 3 min */
    sim_init(&s, 0);
    sim_run(&s, 180, 20.0, 0, 0, 0, 1);
    CHECK(s.on_n == 0 && s.ban_n == 0, "gesund: an %d", s.on_n);
    CHECK(s.valid_n >= 165, "gesund: gueltige Sekunden %d (erste 10 s Warmlauf)", s.valid_n);
    CHECK(s.max_def <= 10, "gesund: Rueckstand max %u", s.max_def);

    /* Spitzen: alle 15 s ein Haenger von 1,5 s - jeweils kurz, nicht dauerhaft */
    sim_init(&s, 0);
    sim_run(&s, 20, 20.0, 0, 0, 0, 1);
    {
        int k;
        for (k = 0; k < 10; k++) {
            sim_hitch(&s, 1.5);
            sim_run(&s, 13.5, 20.0, 0, 0, 0, 1);
        }
    }
    CHECK(s.on_n == 0, "Spitzen: an %d (Haenger zaehlen nicht)", s.on_n);
    CHECK(s.max_def == LSPC_SEC_CAP, "Spitzen: Kappung %u", s.max_def);

    /* ein langer Haenger (3 s) */
    sim_init(&s, 0);
    sim_run(&s, 30, 20.0, 0, 0, 0, 1);
    sim_hitch(&s, 3.0);
    sim_run(&s, 30, 20.0, 0, 0, 0, 1);
    CHECK(s.on_n == 0, "Haenger 3 s: an %d", s.on_n);

    /* knapp darunter: 51 ms je Tick (19,6 Ticks/s, GTX 1060 Mission) - kein Banner */
    sim_init(&s, 0);
    sim_run(&s, 120, 1000.0 / 51.0, 0, 0, 0, 1);
    CHECK(s.on_n == 0, "51 ms: an %d", s.on_n);

    /* dauerhaft: 56 ms je Tick (17,9 Ticks/s, GTX 1060 Kampf) */
    sim_init(&s, 0);
    sim_run(&s, 10, 20.0, 0, 0, 0, 1);
    {
        unsigned t0 = s.now;
        sim_run(&s, 60, 1000.0 / 56.0, 0, 0, 0, 1);
        CHECK(s.on_n == 1 && s.ban_n == 1, "56 ms: an %d Banner %d", s.on_n, s.ban_n);
        CHECK(s.first_on_ms - t0 >= 14000u && s.first_on_ms - t0 <= 22000u, "56 ms: an nach %u ms",
              s.first_on_ms - t0);
        CHECK(lspc_ep_tps10(&s.st) >= 175 && lspc_ep_tps10(&s.st) <= 182, "56 ms: Episode %u Ticks/s x10",
              lspc_ep_tps10(&s.st));
    }
    /* Erholung -> aus */
    sim_run(&s, 40, 20.0, 0, 0, 0, 1);
    CHECK(s.off_n == 1, "Erholung: aus %d", s.off_n);
    /* zweite Episode nach 2 min: Datei ja, Banner nein (Sperre 5 min) */
    sim_run(&s, 30, 20.0, 0, 0, 0, 1);
    sim_run(&s, 40, 15.0, 0, 0, 0, 1);
    CHECK(s.on_n == 2 && s.ban_n == 1, "2. Episode in der Sperre: an %d Banner %d", s.on_n, s.ban_n);
    sim_run(&s, 30, 20.0, 0, 0, 0, 1);
    sim_run(&s, 300, 20.0, 0, 0, 0, 1);
    sim_run(&s, 40, 15.0, 0, 0, 0, 1);
    CHECK(s.on_n == 3 && s.ban_n == 2, "3. Episode nach der Sperre: an %d Banner %d", s.on_n, s.ban_n);
    CHECK(s.st.ep_n == 3, "Episoden %u", s.st.ep_n);
    /* Mission vorbei (inaktiv) -> aus */
    sim_run(&s, 2, 15.0, 0, 0, 0, 0);
    CHECK(s.off_n == 3, "inaktiv: aus %d", s.off_n);

    /* Warten auf Mitspieler: 15 Ticks/s, 5 Stau-Bilder/s - nicht die eigene Seite */
    sim_init(&s, 0);
    sim_run(&s, 120, 15.0, 5.0, 0, 0, 1);
    CHECK(s.on_n == 0, "Stau-Bilder: an %d", s.on_n);
    /* Warten laut Zuordnung (W726): 14 Ticks/s, 300 ms/s Wartezeit */
    sim_init(&s, 0);
    sim_run(&s, 120, 14.0, 0, 300.0, 0, 1);
    CHECK(s.on_n == 0, "Wartezeit: an %d", s.on_n);
    /* Wartezeit erklaert nur einen Teil: 14 Ticks/s, 150 ms/s Warten -> 150 ms/s eigener Rueckstand */
    sim_init(&s, 0);
    sim_run(&s, 120, 14.0, 0, 150.0, 0, 1);
    CHECK(s.on_n == 1, "teils Warten: an %d", s.on_n);
    /* Zusatzrahmen (Puffer rauf) zaehlen nicht */
    sim_init(&s, 0);
    sim_run(&s, 120, 18.0, 0, 0, 2.0, 1);
    CHECK(s.on_n == 0, "Zusatzrahmen: an %d", s.on_n);
    /* Aufholen (22 Ticks/s) */
    sim_init(&s, 0);
    sim_run(&s, 120, 22.0, 0, 0, 0, 1);
    CHECK(s.on_n == 0 && s.max_def == 0, "Aufholen: an %d def %u", s.on_n, s.max_def);
    /* kein Netzspiel: nie */
    sim_init(&s, 0);
    sim_run(&s, 120, 10.0, 0, 0, 0, 0);
    CHECK(s.on_n == 0 && s.sec_n == 0, "inaktiv: an %d Sekunden %d", s.on_n, s.sec_n);
    /* Warmlauf: Missionsbeginn zaehlt nicht (10 s langsam laden, danach gesund) */
    sim_init(&s, 0);
    sim_run(&s, 30, 8.0, 0, 0, 0, 1); /* bis Tick 240 */
    sim_run(&s, 60, 20.0, 0, 0, 0, 1);
    CHECK(s.on_n == 0, "Warmlauf: an %d", s.on_n);
    /* neue Mission (Ticks springen zurueck) beendet die Episode */
    sim_init(&s, 0);
    sim_run(&s, 60, 15.0, 0, 0, 0, 1);
    CHECK(s.on_n == 1, "vor neuer Mission: an %d", s.on_n);
    s.tick = 0;
    sim_run(&s, 2, 20.0, 0, 0, 0, 1);
    CHECK(s.off_n == 1, "neue Mission: aus %d", s.off_n);
    /* Abtastluecke (Laden) macht die Sekunde ungueltig */
    sim_init(&s, 1000);
    sim_run(&s, 30, 20.0, 0, 0, 0, 1);
    {
        int v0 = s.valid_n;
        s.now += 4000u; /* 4 s keine Abtastung */
        sim_run(&s, 1, 20.0, 0, 0, 0, 1);
        CHECK(s.valid_n == v0, "Luecke: gueltig %d -> %d", v0, s.valid_n);
    }
}

/* ---- Ursache */
static void acc_fill(sbpr_acc *a, int secs, double ft, double gpu_ms, double period, double game, double render, double pres)
{
    int i, n = (int)(secs * 1000.0 / ft);
    memset(a, 0, sizeof *a);
    for (i = 0; i < n; i++) {
        sbpr_acc_frame(a, ft, pres, 0, 50.0);
        if (gpu_ms > 0.0) sbpr_acc_gpu(a, gpu_ms);
    }
    n = (int)(secs * 1000.0 / period);
    for (i = 0; i < n; i++) sbpr_acc_tick(a, period, game + render + pres, game, render, 0.0, pres);
    a->secs = secs;
}

static void t_cause(void)
{
    sbpr_acc a;
    int b;
    unsigned cpu, gpu;
    /* GPU-bound ohne Zwischenbilder (GTX 1060: 56 ms je Bild, GPU 53 ms, Spiel 8 ms, Present wartet 40 ms) */
    acc_fill(&a, 20, 56.0, 53.0, 56.0, 6.0, 4.0, 40.0);
    CHECK(lspc_cause(&a, 179, 0, &b, &cpu, &gpu) == LSPC_C_GPU && b == SBPR_B_GPU, "GPU: %d bneck %d gpu %u", b, b, gpu);
    CHECK(gpu >= 90 && cpu <= 25, "GPU: Anteile cpu %u gpu %u", cpu, gpu);
    /* GPU-bound mit Zwischenbildern 120: 9,5 ms je Bild, GPU 9 ms, Tick 60 ms, Spiel-Thread wenig */
    acc_fill(&a, 20, 9.5, 9.0, 60.0, 8.0, 6.0, 10.0);
    CHECK(lspc_cause(&a, 167, 0, &b, &cpu, &gpu) == LSPC_C_GPU, "GPU Zwischenbilder: bneck %d gpu %u", b, gpu);
    /* CPU (Emulation): Tick 60 ms, Spiel 52 ms, Render 4 ms, GPU 5 ms */
    acc_fill(&a, 20, 60.0, 5.0, 60.0, 52.0, 4.0, 1.0);
    CHECK(lspc_cause(&a, 167, 0, &b, &cpu, &gpu) == LSPC_C_CPU && b == SBPR_B_CPU_EMU, "CPU emu: bneck %d", b);
    CHECK(cpu >= 90, "CPU emu: Anteil %u", cpu);
    /* CPU (Renderer im Spiel-Thread): Spiel 15 ms, Render 42 ms */
    acc_fill(&a, 20, 60.0, 6.0, 60.0, 15.0, 42.0, 1.0);
    CHECK(lspc_cause(&a, 167, 0, &b, NULL, NULL) == LSPC_C_CPU && b == SBPR_B_RENDER, "CPU render: bneck %d", b);
    /* CPU durch Bots */
    acc_fill(&a, 20, 60.0, 6.0, 60.0, 52.0, 4.0, 1.0);
    a.ctx_n = 20;
    a.bot_us_sum = 20.0 * 20000.0; /* 20 ms je Tick */
    CHECK(lspc_cause(&a, 167, 0, &b, NULL, NULL) == LSPC_C_CPU && b == SBPR_B_CPU_BOTS, "CPU Bots: bneck %d", b);
    /* unklar (weder GPU noch Rechenarbeit hoch) */
    acc_fill(&a, 20, 60.0, 20.0, 60.0, 20.0, 5.0, 2.0);
    CHECK(lspc_cause(&a, 167, 1, &b, NULL, NULL) == LSPC_C_UNKNOWN && b == SBPR_B_PACING, "unklar: bneck %d", b);
    /* ohne Daten */
    memset(&a, 0, sizeof a);
    CHECK(lspc_cause(&a, 167, 0, &b, NULL, NULL) == LSPC_C_UNKNOWN && b == SBPR_B_NONE, "leer");
    /* bneck bleibt Ursache, nicht Ausloeser: auch eine "fast gesunde" Sammlung wird nie "ok" */
    acc_fill(&a, 20, 50.0, 48.0, 50.0, 4.0, 3.0, 40.0);
    CHECK(lspc_cause(&a, 199, 0, &b, NULL, NULL) == LSPC_C_GPU && b != SBPR_B_OK, "nie ok: bneck %d", b);
    CHECK(strcmp(lspc_cause_name(LSPC_C_GPU), "gpu") == 0 && strcmp(lspc_cause_name(LSPC_C_CPU), "cpu") == 0 &&
              lspc_cause_name(9) == NULL, "Namen");
}

/* ---- Zeile und Datei */
static void t_file(void)
{
    lspc_rec r, q;
    char line[400], dir[MAX_PATH], tmp[MAX_PATH];
    int n;
    memset(&r, 0, sizeof r);
    r.t = 1797071003ull;
    r.dur = 63;
    r.n = 2;
    r.tps10 = 176;
    r.fps10 = 176;
    r.cause = LSPC_C_GPU;
    r.bneck = SBPR_B_GPU;
    r.cpu = 21;
    r.gpu = 96;
    r.pre = 5;
    r.ipf = 0;
    r.w = 1920;
    r.h = 1080;
    r.rs = 0;
    n = lspc_line(line, sizeof line, &r);
    CHECK(n > 0 && strcmp(line, "v=1;t=1797071003;dur=63;n=2;tps=176;fps=176;cause=gpu;bn=gpu;cpu=21;gpu=96;pre=5;ipf=0;"
                                "w=1920;h=1080;rs=0") == 0, "Zeile %s", line);
    CHECK(lspc_parse(line, &q) == 1 && memcmp(&q, &r, sizeof q) == 0, "Rueckrichtung");
    r.pre = -1;
    r.bneck = SBPR_B_NONE;
    r.cause = LSPC_C_UNKNOWN;
    lspc_line(line, sizeof line, &r);
    CHECK(lspc_parse(line, &q) == 1 && q.pre == -1 && q.bneck == SBPR_B_NONE && q.cause == LSPC_C_UNKNOWN, "pre -1: %s",
          line);
    {
        static const char *const bad[] = {
            "",
            "v=2;t=1;dur=1;n=1;tps=1;fps=1;cause=gpu;bn=gpu;cpu=1;gpu=1;pre=1;ipf=0;w=1;h=1;rs=0",
            "v=1;t=1;dur=1;n=1;tps=1;fps=1;cause=gpu;bn=gpu;cpu=1;gpu=1;pre=1;ipf=0;w=1;h=1",
            "v=1;t=1;dur=1;n=1;tps=1;fps=1;cause=gpu;bn=gpu;cpu=1;gpu=1;pre=1;ipf=0;w=1;h=1;rs=0;x=1",
            "v=1;t=1;dur=1;n=1;tps=9999;fps=1;cause=gpu;bn=gpu;cpu=1;gpu=1;pre=1;ipf=0;w=1;h=1;rs=0",
            "v=1;t=1;dur=1;n=1;tps=1;fps=1;cause=gpux;bn=gpu;cpu=1;gpu=1;pre=1;ipf=0;w=1;h=1;rs=0",
            "v=1;t=1;dur=1;n=1;tps=1;fps=1;cause=gpu;bn=fast;cpu=1;gpu=1;pre=1;ipf=0;w=1;h=1;rs=0",
            "v=1;dur=1;t=1;n=1;tps=1;fps=1;cause=gpu;bn=gpu;cpu=1;gpu=1;pre=1;ipf=0;w=1;h=1;rs=0",
            "v=1;t=-1;dur=1;n=1;tps=1;fps=1;cause=gpu;bn=gpu;cpu=1;gpu=1;pre=1;ipf=0;w=1;h=1;rs=0",
            "v=1;t=1;dur=1;n=1;tps=1;fps=1;cause=gpu;bn=gpu;cpu=101;gpu=1;pre=1;ipf=0;w=1;h=1;rs=0",
        };
        int i;
        for (i = 0; i < (int)(sizeof bad / sizeof bad[0]); i++) CHECK(lspc_parse(bad[i], &q) == 0, "schlecht %d", i);
    }
    /* Datei (eigener Temp-Ordner) */
    GetTempPathA(MAX_PATH, tmp);
    _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sslowpc_selftest_%lu", tmp, GetCurrentProcessId());
    CreateDirectoryA(dir, NULL);
    r.pre = 2;
    r.cause = LSPC_C_CPU;
    r.bneck = SBPR_B_CPU_EMU;
    CHECK(lspc_file_read(dir, 0, &q) == 0, "Datei fehlt");
    CHECK(lspc_file_write(dir, 0, &r) == 1, "Datei schreiben");
    CHECK(lspc_file_read(dir, 0, &q) == 1 && memcmp(&q, &r, sizeof q) == 0, "Datei lesen");
    r.n = 3;
    CHECK(lspc_file_write(dir, 0, &r) == 1 && lspc_file_read(dir, 0, &q) == 1 && q.n == 3, "Datei ersetzen");
    CHECK(lspc_file_delete(dir, 0) == 1 && lspc_file_read(dir, 0, &q) == 0, "Datei loeschen");
    CHECK(lspc_file_delete(dir, 0) == 1, "Datei loeschen (fehlt schon)");
    RemoveDirectoryA(dir);
}

int main(void)
{
    t_detect();
    t_cause();
    t_file();
    printf("slowpc_selftest: %d/%d ok\n", g_ok, g_n);
    return g_ok == g_n ? 0 : 1;
}
