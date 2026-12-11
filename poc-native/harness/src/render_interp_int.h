/* render_interp_int.h - W463 RCORE: interner Header der FPS-INTERP-Module (render_interp*.c).
 * Typen, Konstanten und der modulübergreifende Zustand der ehemals einen Datei render_interp.c
 * (reines Verschieben, keine Verhaltensänderung). Nur von render_interp*.c einbinden; die
 * öffentliche Schnittstelle bleibt in render_int.h / render_qa.h. Modulkarte: docs/RENDER_ARCH.md. */
#ifndef RENDER_INTERP_INT_H
#define RENDER_INTERP_INT_H
#include "render_int.h"
#include "sb_state.h" /* W232: sb_in_mission */
#include <share.h> /* W174: _fsopen/_SH_DENYNO */
#include <d3d11_1.h>
#include "render_qa.h"
#include "sb_perfhud.h" /* W122 PERF-HUD */
#include "render_fx_rem.h" /* W133 REM-FX */
#include "vr.h" /* W134 VR-PROTO */
#include "render_interp_eye.h" /* W448 LOC-CHAFF-LOOK: Netze hinter der Kamera exakt */
#include "render_interp_grain.h" /* W678 MONFX-GRAIN: Monitor-Korn je Zwischenbild */
#include "render_interp_shref.h" /* W361 LOC-INTERP-CRASH: Listen halten ihre Schatten-Views */
#include "render_interp_audit.h" /* W594 INTERP-ALL: Audit + Konstanten-Phase t */
#include "sb_profile.h" /* W323 LOC-INTERP: g_sba_loc */
#include "loc_render.h" /* W323 LOC-INTERP: Missions-Weiche und 20-Hz-Takt */
#include "loc_aim.h" /* W376 LOC-LOCAL-AIM */
#include "loc_aimassist.h" /* W442 LOC-AIMASSIST */
#include "loc_vpf.h" /* W394 LOC-VIEW-PERFRAME */
#include "loc_hud_math.h" /* W394 */
#include "loc_ret_mark.h" /* W444 LOC-RETICLE-MARK */
#include "loc_aim_law.h" /* W376: Kamera-Korrektur la_cam_corr */
#include "loc_smooth.h" /* W385 LOC-SMOOTH */
#include "loc_smooth_math.h"
#include "loc_proj.h" /* W762 PROJ-INTERP */
#include "render_pace.h" /* W393 LOC-PACING */
#include "loc_rollback.h" /* W439: Rollback-Zaehler (DIAG locret_rep.bin) */
/* W394: Matrizen je Wiedergabe: 0 Kamera (W376), 1 Fadenkreuz (W376), 2 + j Marken des VT j, Kompass, Radar, Fadenkreuz exakt,
 * Sicht-Element Verschiebung (W653 Gier, W741 Nicken, W743 beide Achsen), Sicht-Element Drehung (W743), weltfestes 2D-Element
 * (W743) - die Sicht-Elemente
 * bilden ihre Matrix je Draw (ic_view_mat: eigene Faktoren/Drehpunkt), ihr Platz in la_M traegt nur das Bit in la_on */
#define LA_NM (2 + LS_MAXV + 6)
#define IC_NX 3 /* W621: Nebenkameras je Liste (Kamera-Modell R5 Lichtkamera, R8 weitere Ziele) */
#define LA_LAW_CMP (3 + LS_MAXV)
#define LA_LAW_RAD (4 + LS_MAXV)
#define LA_LAW_RETX (5 + LS_MAXV) /* W439: Fadenkreuz-Draw, der im Zwischenbild exakt aus Tick N gezeichnet wird */
#define LA_LAW_SIG (6 + LS_MAXV)  /* W653/W741/W743: Sicht-Element mit Verschiebung (Gier-Leiste waagerecht, Nick-Leiter senkrecht, beide
                                   * Achsen z. B. Querbalken am Fadenkreuz der 2. Generation): Inhalt Tick N, Lage aus der gezeigten Sicht */
#define LA_LAW_SIGR (7 + LS_MAXV) /* W743: Sicht-Element, das sich mit der Sicht-Gier dreht (Sicht-Kegel der Karte): Inhalt Tick N, Drehung aus der gezeigten Sicht */
#define LA_LAW_W2D (8 + LS_MAXV) /* W743: weltfestes 2D-Element der Hauptsicht (folgt der Weltkamera, z. B. Querbalken am Fadenkreuz der
                                  * 2. Generation): Inhalt Tick N, Lage = Sicht-Korrektur C der Welt an seiner Mitte */
#define LA_IS_VIEW(law) ((law) == LA_LAW_SIG || (law) == LA_LAW_SIGR || (law) == LA_LAW_W2D) /* W743: Sicht-Elemente (R7) */
#define LA_IS_RET(law) ((law) == 2 || (law) == LA_LAW_RETX)
#define LA_ON(on, law) ((law) && (((unsigned)(on) >> ((law) - 1)) & 1u))
#include "xdk_hooks.h" /* W376: hooks_frame_count (DIAG) */
#include <math.h>

#define IP_LISTS 4
#define IP_HIST 3
#define IP_DRAW 1
#define IP_CLR_RTV 2
#define IP_CLR_DSV 3
#define IP_COPY 4 /* W340 LOC-FRAMES: Kopie BB-Ausschnitt -> Textur (LoC-Glow-Kette), Wiedergabe Schatten -> Schatten */
#define IP_VERTS_INIT (512u * 1024u)       /* FIX(W746): Tick-VB 20 MB zum Start (LoC-Menue <= 0,4 Mio Vertices/Tick), waechst nach Bedarf */
#define IP_VERTS_MAX (4u * 1024u * 1024u) /* Deckel je Tick (160 MB) -> sonst Tick ohne Interp */
#define IP_OPS_MAX 65536u
#define IP_SH_MAX 64
#define IP_REFS_MAX 64
#define IP_BL_MAX 8   /* W583: Bloom-Draws je Tick mit Konstanten-Kopie (Hauptbild + Kamera je Abklingen/additiv) */
#define IP_BL_NC 32u  /* W583: PS-Konstanten je Shading-Draw (rq_consts pn = 32 float4) */
/* W594 INTERP-ALL: CPU-Spiegel der Shader-Konstanten bzw. Farb-/UV-Hash nur bei Bedarf */
#define IA_MIRROR_ON() (g_cfg.interp_audit || g_cfg.interp_clerp)
#define IA_AHASH_ON() (g_cfg.interp_audit || g_cfg.interp_alerp)
/* Zuordnungs-Ergebnis je Draw (ip_op_t.why) */
#define IP_W_NONE 0
#define IP_W_STATIC 1   /* Welt, unveraendert -> exakt */
#define IP_W_LERP 2     /* Welt, Matrix-Interpolation (gleiche Eingangsdaten) */
#define IP_W_RAWLERP 3  /* Welt, neue Eingangsdaten, Vertex i <-> i */
#define IP_W_NOMATCH 4  /* Welt, kein Partner */
#define IP_W_RAWCHG 5   /* Welt, neue Eingangsdaten ueber der Grenze -> exakt */
#define IP_W_REJECT 6   /* Welt, unplausibler Sprung -> exakt */
#define IP_W_BB2D 7     /* 2D im Backbuffer (HUD) -> exakt */
#define IP_W_RT2DLERP 8 /* 2D in RT, Vertex-Zuordnung */
#define IP_W_RT2DEX 9   /* 2D in RT, exakt (kein Partner/unveraendert/unplausibel) */
#define IP_W_N 10

typedef struct {
    unsigned char kind, cls, flag, taken; /* flag: 0 exakt, 1 lerp */
    unsigned char why;  /* Zuordnungs-Ergebnis IP_W_* (Diagnose/Statistik) */
    unsigned sig0;      /* Signatur ohne Vertexzahl (Diagnose: Partner mit anderem n) */
    unsigned gkey;      /* Geometrie-Schluessel: Ziel, Klasse, Vertexzahl, Eingangs-Hash (ohne Shader/Textur) */
    unsigned pvs, pxp, pps; /* DIAG: Signatur-Bestandteile (VS, Textur, PS) */
    unsigned topo;
    ID3D11RenderTargetView *rtv;
    ID3D11DepthStencilView *dsv;
    ID3D11BlendState *bs;
    float bf[4];
    UINT smask;
    ID3D11DepthStencilState *ds;
    UINT sref;
    ID3D11RasterizerState *rs;
    D3D11_VIEWPORT vp;
    D3D11_RECT sc;
    ID3D11ShaderResourceView *srv;
    /* Schatten-Views (nicht besitzend; Eintraege leben laenger als Listen) */
    ID3D11RenderTargetView *sh_rtv;
    ID3D11DepthStencilView *sh_dsv;
    ID3D11ShaderResourceView *sh_srv;
    float mvp[16];
    unsigned has_tex;
    unsigned vstart, nv;
    unsigned ib1, nsv;  /* W264 DRAW-OPT2: Indexpuffer-Abschnitt+1 (0 = Liste, Draw(nv)); Vertices im Tick-VB (indiziert: Quell-Vertices) */
    float pref[4][4]; /* 4 Bezugs-Vertices (erster, 1/3, 2/3, letzter): Plausibilitaet */
    float rn[4][3];   /* POPIN (W91): deren NDC x/y + w (einmal je Draw, fuer ip_cost) */
    float prefw[4];   /* FIX(W429): echte Clip-w der Bezugs-Vertices bei P2 im RT (Strom schon durch w geteilt) */
    unsigned char p2w; /* W429: 1 = prefw gueltig (w-Nebenpuffer dieses Draws aufgezeichnet) */
    unsigned char pre; /* W759: 1 = Vertices vorab ins Bild transformiert (P2 im RT): mvp ist die Bildabbildung des Ziels, keine Kamera */
    unsigned char sdiv; /* W769 SB-FX-WORLD: Merkmal "Strom geteilt" (P2 im RT, render_im.c teilte vorzeitig durch w, ohne Augenebene
                         * W742): der Zwischenbild-VS mit homogenem Lerp (SB, IP_HW) lerpt mit der echten w und teilt wieder (b1 ip_sdiv) */
    unsigned char p2mv; /* W764: 1 = p2m gueltig (Projektion des Spiels dieses P2-Draws aufgezeichnet), 2 = dazu Bezug zur Kamera seines
                         * Ziels ueber p2m (law 1 bzw. xc, ic_cam_attach) */
    float p2m[16];     /* W764 FX-WORLD-INTERP: Projektion des Spiels dieses P2-Draws, Objekt -> Clip wie gezeichnet (Zeilenvektoren,
                        * = Projektion * Viewport-Schwanz * mvp). Strom = Clip / w: Weltlage belegt, wenn p2m zur Weltkamera passt
                        * (icm_p2_rel, ic_cam_attach0) -> law 1 wie jeder Welt-Draw */
    int exj;           /* W429 DIAG: exakter Durchgang, der die Mehrpass-Konsistenz ausloeste */
    unsigned char exr; /* W429 DIAG: gelerpter Draw nachtraeglich exakt (1 = Mehrpass-Konsistenz, 2 = Ablage Liste/indiziert, 3 = W654 Werfer mit neuen Vertexdaten) */
    unsigned sig, rawhash, outhash;
    int match;
    float col[4]; /* Clear */
    UINT dsflags;
    float z;
    unsigned stencil;
    int rq;                 /* RENDER-QA (W77): Shading-Draw */
    rq_rec_t rqr;           /* dessen Zustand (srv[1..3] mit AddRef) */
    ID3D11ShaderResourceView *rq_shsrv[4]; /* Schatten-SRVs der Stufen 1..3 */
    ID3D11SamplerState *ta_smp; /* FIX(TEXADDR,W84): s0 des alten Draws (NULL = Init-CLAMP; Cache, nicht besitzend) */
    int nolerp;             /* MONITOR-FX (W105): Korn-Wash/Stoerzeilen nie interpolieren (Zufall je Tick) */
    unsigned char grs;      /* W678 MONFX-GRAIN: Bitmaske der Korn-Stufen (sb_grain_stages) -> eigener Versatz je Zwischenbild */
    ID3D11GeometryShader *lgs; /* FIX(ISSUE-EMP,W352) line_scale: Linien-Band wie im Tick-Bild (Cache, nicht besitzend) */
    unsigned fxk;           /* W133 REM-FX: 1 = Effekt-Draw des Spiels, 2 = eigener Zusatz-Draw (Glut/Licht) */
    float fxp[8];           /* W133 REM-FX: Parameter (b2) bei has_tex & FXR_MASK */
    /* W195 PHOTO-MODE: Spiel-Viewport (x,y,w,h) und logische RT-Groesse (w,h) bei RT-Draws (0 = BB/unbekannt)
     * sowie die Spiel-Projektion (m0, m5, m10, m14) zur Zeit des Draws - nur fuer die Foto-Wiedergabe
     * (freie Kamera: Clip -> Sicht -> Clip); kein Einfluss auf Aufzeichnung/Wiedergabe sonst. */
    unsigned short vpg[4], rtl[2];
    float prj[4];
    /* W340 LOC-FRAMES (IP_COPY): Quelle (BB-RTV) und Ziel (Textur-SRV) mit AddRef, Ausschnitt, Schatten-Eintraege
     * (am Swap gesetzt, -1 = keiner -> Op ohne Wirkung). rtv/dsv/srv bleiben NULL (keine Draw-/Clear-Op). */
    ID3D11RenderTargetView *cps;
    ID3D11ShaderResourceView *cpd;
    D3D11_BOX cpbox;
    unsigned cpdx, cpdy; /* W642: Zielversatz des Ausschnitts (Nachkopie an Ort und Stelle), sonst 0 */
    unsigned char aadir; /* W642: Selbst-Sampling-Draw direkt in T statt in den MSAA-Zwilling (aa_direct_begin) */
    int cp_es, cp_ed;
    unsigned char law; /* W618: 1 = Welt-Draw (Weltbezug, Kamera-Modell R1-R3, ic_cam_attach); W376: 2 = Fadenkreuz-Draw (Verschiebung);
                        * W394: 3 + j = HUD-Marke des VT j (Verschiebung), LA_LAW_CMP Kompassband, LA_LAW_RAD Radar */
    unsigned char wlc; /* W412 LOC-WORLD-LAG: Klasse im Weltziel (li_smooth_apply): 1 Welt mit Kamera K, 2 eigener VT,
                        * 3 nicht affin zur Kamera, 4 anderer VT (Versatz X), 5 Welt ohne K (keine Vorhersage),
                        * 6 Himmel (Weltkoordinaten, eigene Tiefe) mit K (W412) */
    unsigned char xc;  /* W621 R5/R8: 1 + k = Draw mit Bezug zur Nebenkamera k der Liste (Lichtkamera des Schattenziels, weitere Ziele) */
    unsigned char kfix; /* R2 im Kameraraum (ip_match, ic_mats): 1 = W628 ruht in seiner Kamera (am Auge fest), 2 = W675 Weltlage
                         * deckte Inhalt hinter dem Auge auf (icm_hold_reveals) */
    unsigned char eye;  /* W645: im Augen-Rahmen der Liste gezeichnet (eigener VT, von der Vorhersage-Kamera W390 ausgenommen,
                         * li_smooth_apply) -> Kamera-Modell lerpt/haelt ihn im Kameraraum, nicht im Weltraum */
    unsigned char lsk; /* W435: 1 = Himmel (Spalten x, y, w = Kamera, eigene Tiefe; law 1, R3) am Swap erkannt (ic_cam_attach) */
    unsigned char jmp; /* W674 Glitch-Radar: gehalten, obwohl der Partner sich in der Welt merklich bewegt (Sprung am Tickwechsel) */
    unsigned char rej; /* W718: Partner vom Bildweg verworfen (Zaehler reject, auch wenn danach gerettet) - Schnitt-Beleg (icm_cut_note) */
    unsigned char vt1; /* W709: 1 + j = Draw gehoert zu VT j (li_smooth_apply, Geometrie im VT-Radius, nicht ortsfest), 0 = Welt */
    unsigned ah;       /* W594 INTERP-ALL: Hash Vertexfarbe/Texturkoordinaten (Stichprobe wie sb_interp_hash), 0 = nicht erfasst */
    float hk;          /* W743: Sicht-Element (LA_IS_VIEW): Faktor waagerecht je rad Gier (NDC/rad) bzw. Drehung (rad/rad), 0 = folgt nicht */
    float hky;         /* W743: Faktor senkrecht je rad Nicken (LA_LAW_SIG), 0 = folgt nicht */
    float hp[2];       /* W743: Drehpunkt (NDC des Teilfensters) bei LA_LAW_SIGR */
    unsigned char w2v; /* W750: eigene letzte Weltfest-Messung ueber die Partnerkette (lh_w2d_own): 0 keine, 1 folgte, 2 widersprach */
    unsigned char hmo; /* W750: eigene letzte Marken-Messung ueber die Partnerkette (lh_mark_own): 0 keine, 1 + j folgte a_j, LH_MK_FIX widersprach */
    unsigned short pj; /* W762 PROJ-INTERP: 1 + k = Draw traegt Geschoss k der Liste an seinem Kopf (pj_e, li_proj_attach), 0 = keins */
    int pjm;           /* W762: Partner im Vortick ueber das Geschoss (ip_proj_reserve), -1 = keiner */
    unsigned long long pjk; /* W762: Bit k = Vertex k gehoert zum Kopf (lpm_head) */
    float pjr;         /* W762: Kopf-Abstand rho */
} ip_op_t;

/* W209: sparse originals, allocated only for CPU-shifted P2 draws. */
typedef struct ip_cp_s {
    struct ip_cp_s *next;
    unsigned start, n;
    float pos[1][4];
} ip_cp_t;

typedef struct {
    ip_cp_t *cp_original;
    float cp_camera[3]; /* d, k*zoom, zoom of this tick (not a later game frame) */
    ip_op_t *ops;
    unsigned nops, capops;
    unsigned nverts;  /* belegte Vertices im Tick-VB */
    ID3D11Buffer *vb; /* Tick-VB: das Spiel schreibt seine Draws direkt hinein */
    unsigned vbcap, want;
    unsigned frame;   /* Spiel-Present-Nr am Swap */
    unsigned serial;  /* fortlaufend je fertigem Tick */
    unsigned prevser; /* Vortick, gegen den zugeordnet wurde (0 = keiner) */
    int pair_ok;      /* Zuordnung brauchbar (kein Schnitt) */
    int overflow;
    int ready;        /* fertig + gesichert, Wiedergabe moeglich */
    int snap_ok;      /* alle Ressourcen gesichert */
    int refs[IP_REFS_MAX], nrefs; /* benutzte Schatten-Eintraege */
    /* FIX(W361 LOC-INTERP-CRASH): Generation je benutztem Eintrag (beim Sichern) und eigene Referenzen auf
     * dessen Views (rtv/dsv/srv, AddRef beim Sichern, Release in ip_list_reset). Die Ops tragen die Views als
     * rohe Zeiger (sh_rtv/sh_dsv/sh_srv/rq_shsrv); so bleiben sie gueltige Objekte, solange die Liste lebt -
     * auch wenn der Eintrag inzwischen verdraengt/ersetzt wurde (sonst Deferred-Context mit zerstoerter SRV,
     * d3d11 AllocateDependentCLS liest NULL). */
    ip_shref_t refo[IP_REFS_MAX]; /* render_interp_shref.h */
    int bbref;        /* Eintrag des Spiel-BB */
    LONGLONG tstate;  /* Zustandszeit (QPC) */
    LONGLONG tswap;   /* Swap-Zeit (QPC) */
    LONGLONG tvb0;    /* W340 LOC-FRAMES: Feldgrenze beim ersten aufgezeichneten Op (Tick-Anfang), 0 = keiner */
    unsigned ncopy;   /* W340: Anzahl IP_COPY-Ops */
    /* RENDER-QA (W77): Tick-Puffer fuer Stream 2 (Bytes) und Konstanten (float4) */
    ID3D11Buffer *rqx, *rqc;
    ID3D11ShaderResourceView *rqxsrv; /* SHADE-PERF (W80): rqx als Buffer<uint> */
    unsigned rqxcap, rqxpos, rqxwant, rqccap, rqcpos, rqcwant;
    unsigned vneed, rqxneed, rqcneed; /* FIX(W746): im Tick angeforderte Menge (zaehlt nach einem Ueberlauf weiter) */
    unsigned nodisc;  /* PERF(TICK-PERF,W125): Bit 1/2/4 = vb/rqx/rqc frei (GPU-Fence) -> erstes Map NO_OVERWRITE */
    ID3D11SamplerState *smp0; /* PERF(RENDER-THREAD,W126): s0 des Spiels beim Aufnahme-Start (AddRef) - Anfangszustand der Deferred-Wiedergabe */
    /* PERF(PERF-M2,W174) ip_vb_gpu: GPU-Kopien (DEFAULT) von Tick-VB/Stream 2 je Liste (bleiben bei der Liste, nicht im Reserve-Satz) */
    ID3D11Buffer *vbg, *rqxg;
    ID3D11ShaderResourceView *rqxgsrv;
    unsigned vbgcap, rqxgcap;
    unsigned gpu_ok;  /* Bits 1/2: vbg/rqxg tragen den Inhalt dieses Ticks */
    volatile LONG ga_st; /* W174: Anlage im Hilfs-Thread 0 frei, 1 laeuft, 2 fertig (abholen am Swap) */
    ID3D11Buffer *ga_vbg, *ga_rqxg;
    ID3D11ShaderResourceView *ga_srv;
    unsigned ga_vbcap, ga_rqxcap;
    /* FIX(W237/W429): echte Clip-w je Tick-VB-Vertex (1.0 = Strom ist schon homogen) */
    float *ipw;
    unsigned ipwcap;
    int ipw_bad;      /* Luecke/Allokation fehlgeschlagen -> Tick ohne homogenen Lerp */
    ID3D11Buffer *wb; /* GPU-Kopie (Strom 3/4 der Lerp-Draws) */
    unsigned wbcap;
    int wb_ok;        /* wb traegt die w dieses Ticks */
    unsigned rh[6];   /* DIAG(W273) interp_rhash Bit 2: GPU-Inhalt am Swap (vb, vbg, rqx, rqxg, rqc, wb) */
    int ddsel;        /* DIAG(W284) interp_ddfile: Tick gewaehlt -> Draw-ID-Bilder je Wiedergabe */
    int cam_ok;       /* W618 Kamera-Modell: Weltkamera la_vp gueltig, Welt-Draws (law 1) markiert (ic_cam_attach) */
    unsigned cam_nw;  /* W618: Welt-Draws (law 1) */
    ID3D11RenderTargetView *cam_wt; /* W618: Weltziel */
    unsigned cam_nx;  /* W621 R5/R8: Nebenkameras (Ziele ausser Welt und Backbuffer mit eigener haeufigster Matrix) */
    const void *cam_xtk[IC_NX]; /* Ziel (RTV, bei reinen Tiefenpaessen die DSV) */
    double cam_xvp[IC_NX][16];  /* Kamera dieses Ziels (Lichtkamera L bei Schattenzielen) */
    unsigned char cam_xsh[IC_NX]; /* W623: Ziel ist ein Schattenziel (seine Tiefe wird in dieser Liste als Textur gelesen) */
    const void *cam_shsrv[4];     /* W623: Textur-Views (Stufe 1..3), die ein Schattenziel dieser Liste lesen */
    unsigned cam_nshsrv;
    const void *cam_shk[4];       /* W623: Schattenziele (Schluessel wie cam_xtk) */
    unsigned cam_nshk;
    unsigned char cam_shk_srv[4]; /* W654: Index in cam_shsrv der Textur, die Schattenziel k liest */
    unsigned char cam_shhold[4];  /* W654: Schattenkarte (Index wie cam_shsrv) mit Werfern aus Tick N (Vertexdaten neu, ip_match) */
    double cam_vp[16]; /* W618: Weltkamera, mit der die Welt-Draws der Liste gezeichnet sind (la_vp, mit eigener Vorhersage-Kamera W390: K * la_vp) */
    int la_ok;        /* W376 LOC-LOCAL-AIM: Vorhersage-Delta + Weltkamera gueltig */
    float la_d[4];    /* W376: Sicht Gier/Nick, Arm x/y (vorhergesagt minus simuliert, rad) */
    double la_vp[16]; /* W376/W618: Weltkamera der Liste (haeufigste mvp der 3D-Draws im Weltziel) */
    unsigned la_seq;  /* W376: Nummer des Ruhepunkts der Vorhersage */
    unsigned la_nsk; /* W435: Himmel-Draws (R3) der Liste (Zeile INTERP cam himmel/liste) */
    float la_rc[2];   /* W376: Fadenkreuz-Mitte im Weltziel (NDC) laut Simulation */
    float la_rd[2];   /* W376: vorhergesagte Verschiebung des Fadenkreuzes (NDC) */
    int la_ret;       /* W376: Fadenkreuz-Draws markiert (o->law == 2) */
    unsigned la_nret, la_rjmv; /* W439: markierte Fadenkreuz-Draws, wegen Bewegungs-Pruefung verworfene Kandidaten */
    float la_s[2];    /* W394: simulierte Sicht Gier/Nick dieser Liste (rad) */
    /* W394 LOC-HUD-VIEW: je VT simulierte Bildlage a (NDC) und angezeigte Lage als Clip-Vektor c = [q, 1] * VP (q = Lage
     * nach W387-Versatz und W390-Kamera), Marken-Draws je VT; Kompass/Radar: Gier-Abweichung der eigenen Kamera (rad) */
    int hm_ok;
    unsigned hm_vt;   /* Bit j = VT j hat markierte Draws */
    float hm_a[LS_MAXV][2];
    double hm_c[LS_MAXV][4];
    float hm_dyaw;    /* eigene Gier angezeigt - simuliert (W390), rad */
    float hm_gier;    /* eigene simulierte Gier dieser Liste (Kompass-Eichung) */
    int hm_gok;
    unsigned hm_n;    /* markierte Draws (Zaehler) */
    unsigned hm_ncmp; /* Kompass-Draws */
    unsigned hm_nrad; /* Radar-Draws */
    unsigned hm_nsig; /* W653/W743: Sicht-Elemente, die der Gier folgen (LA_LAW_SIG, hk != 0) */
    unsigned hm_nsigp; /* W741/W743: Sicht-Elemente, die dem Nicken folgen (LA_LAW_SIG, hky != 0) */
    unsigned hm_nsigr; /* W743: Draws, die sich mit der Sicht-Gier drehen (LA_LAW_SIGR) */
    unsigned hm_nw2d;  /* W743: weltfeste 2D-Draws der Hauptsicht (LA_LAW_W2D) */
    unsigned vt_ok;   /* W709: Bit j = vt_p[j] gueltig (simulierte Lage je VT dieser Liste, li_smooth_apply) */
    float vt_p[LS_MAXV][3];
    int vt_own;       /* W709: eigener Spielerindex (-1 unbekannt) */
    float vt_off[LS_MAXV][4]; /* W709: Anzeige-Versatz je VT dieser Liste (W385/W387/W390, Spieleinheiten, rad) */
    /* W762 PROJ-INTERP: Geschossliste des Spiels zu dieser Liste (loc_proj_peek am Swap) */
    int pj_ok;        /* 1 = Stand gelesen und Weltkamera gueltig */
    unsigned pj_gt;   /* Spieltick des Stands */
    unsigned pj_n;    /* Eintraege */
    loc_proj_ent_t pj_e[LP_MAX];
    /* W583 LOC-HIFPS-FX: W507-Bloom-Draws dieses Ticks (Abklingen/additiv in 14^2 bzw. 9^2) mit ihren PS-Konstanten
     * (b4-Fenster, 32 float4); das Zwischenbild bindet eine Kopie mit dem Bruchteil des Schritts (render_bloomlag.h). */
    unsigned nbl;
    struct { unsigned op; unsigned char cls; float a, k; float pc[IP_BL_NC * 4]; } bl[IP_BL_MAX];
    /* W594 INTERP-ALL: CPU-Spiegel des Konstanten-Tick-Puffers rqc (gleiche Positionen; Audit und Konstanten-Phase t) */
    float *rqcm;
    unsigned rqcmcap; /* float4 */
    int rqcm_ok;      /* 1 = Spiegel deckt den ganzen Tick ab */
} ip_list_t;

typedef struct {
    ID3D11Resource *res; /* Spiel-Ressource (AddRef: Adresse bleibt eindeutig) */
    ID3D11Texture2D *sh;
    ID3D11RenderTargetView *rtv;
    ID3D11DepthStencilView *dsv;
    ID3D11ShaderResourceView *srv;
    ID3D11Texture2D *bak[IP_LISTS];
    unsigned bakser[IP_LISTS];
    unsigned used;
    unsigned gen; /* W361: Generation (beim Anlegen, nie 0; 0 = frei) */
    unsigned pin[3]; /* W361: nach fremder Ueberfreigabe selbst gehaltene Zusatz-Referenzen (rtv/dsv/srv) */
} ip_sh_t;

/* PERF(TICK-PERF,W125) interp_bsets=N: Reserve-Saetze der Tick-Puffer.
 * Ursache (W125_b2/b3, TICKBLK ipmap 5-18 ms/Tick): die Aufnahme nimmt die
 * gerade aus der Historie gefallene Liste; deren Tick-Puffer (40-MB-VB,
 * 64-MB-Stream-2, Konstanten) liest die GPU noch fuer eingereihte
 * Zwischenbilder (Paar A/B); das erste DISCARD-Map je Tick wartet dann bzw.
 * legt neuen Speicher an (W125_n1: auch bei freiem Satz noch 3,5 ms/Tick ->
 * freier Satz wird ab 0 per NO_OVERWRITE beschrieben, interp_bsets_nod). Neu: beim
 * Aufnahme-Start gibt die Liste ihren Satz mit einer Event-Query (= nach allen
 * bisher eingereihten GPU-Befehlen) in die Reserve und nimmt einen Satz, den
 * die GPU fertig gelesen hat (sonst den aeltesten). Inhalt und Lage der Daten
 * je Draw sind unveraendert (gleiche Offsets), nur der Speicher wechselt. */
#define IP_BS_MAX 4
typedef struct {
    ID3D11Buffer *vb, *rqx, *rqc;
    ID3D11ShaderResourceView *rqxsrv;
    unsigned vbcap, rqxcap, rqccap;
    ID3D11Query *ev;  /* Fence: GPU fertig mit allen Befehlen vor der Abgabe */
    unsigned ser;     /* Abgabe-Nr (aeltester = kleinste) */
    int used;
} ip_bset_t;

/* RENDER-QA (W77): Tick-Puffer fuer Stream 2 / Konstanten-Fenster des
 * Shading-Pfads (nur shading=1). 1 = vorhanden. */
#define IP_RQX_INIT (16u << 20) /* FIX(W746): Start 16 MB (LoC-Menue <= 11 MB/Tick), waechst nach Bedarf */
#define IP_RQX_MAX (256u << 20)
#define IP_RQC_INIT (256u * 1024u)
#define IP_RQC_MAX (2048u * 1024u)
/* FIX(W746 INTEL-VA): Tick-Puffer (DYNAMIC + GPU-Kopien) nur anlegen/vergroessern, solange danach mindestens so viel
 * Adressraum des 32-Bit-Prozesses frei bleibt (Treiber, Umbenennungen beim DISCARD-Map, Texturen). */
#define IP_VA_FLOOR_MB 768u
/* DIAG(PERF-M2,W174) ip_gdiag: GPU-Zeit der Kopien am Swap (Timestamps, asynchron) */
#define GC_N 8

/* Partnersuche ueber den ganzen Vortick (W73): Draws von A je Signatur-Eimer
 * in aufsteigender Reihenfolge verkettet. Frueher Fenster von 256 Draws ab dem
 * letzten Treffer - ein im Vortick fehlender/geaenderter Block > 256 Draws
 * (z. B. ein Monitor-Pass, der nur jeden 2. Tick neu gebaut wird) liess alle
 * folgenden Draws des Ticks ohne Partner (W73_d1: ~600 nomatch je 2. Tick). */
#define IP_HBITS 12
#define IP_HB(k) (((k) ^ ((k) >> IP_HBITS) ^ ((k) >> 24)) & ((1u << IP_HBITS) - 1u))

/* PERF(PERF-M2,W174) ip_match_compact: Signatur, Eingangs-Hash und Bezugspunkte der Draws von A
 * dicht gepackt (ip_inst_best lief die Hash-Kette ueber die grossen ip_op_t; 46 % der Swap-Proben
 * in schweren M2-Ticks, W174_r2). Gleiche Vergleiche, gleiche Reihenfolge -> gleiche Zuordnung. */
typedef struct { unsigned sig, rawhash; float rn[4][3]; } ip_ck_t;

/* Geometrie-Partner (W73): gleiche Eingangs-Positionen, gleiches Ziel und
 * gleiche Vertexzahl, aber anderer Shader/andere Textur (W73_d3: Sub-Monitor-
 * Paesse wechseln zwischen Ticks Material/Shader, ~760 Draws ohne Partner).
 * Freie Partner bevorzugt, sonst darf ein schon vergebener Draw des Vorticks
 * ein zweites Mal als Positionsquelle dienen (Farben/UV kommen aus Tick N). */
#define IP_COST_INF 1e9f


/* FIX(W429 M3-ROAD-FIX) interp_p2hom, zweite Stufe (nach der Zuordnung, vor der Mehrpass-Konsistenz): exakte Welt-Draws
 * mit gleichen Eingangsdaten wie ein Vortick-Draw.
 * - reject (Partner gleicher Daten, an ip_plausible und ip_rej_relax gescheitert): Die 4 Bezugs-Vertices des grossen
 *   Bodenstuecks unter dem VT liegen oft alle ausserhalb des Bildes bzw. hinter der Kamera (M3: ~1300-3600 je 300 Ticks).
 * - nomatch mit Geometrie-Partner (gleiche Daten, Vertexzahl, Ziel; andere VS-Signatur) - so faellt der 3D-Pass des
 *   Bodenstuecks oft aus, waehrend der P2-Pass gelerpt wird (bis ~10 px Versatz). Nur ein freier Partner.
 * Ruht der Draw in der Welt, gilt fuer seine Clip-Lagen c_B ~ c_A * D mit der Kamerabewegung D = M_A^-1 * M_B des Ziels
 * (W618: Kamera-Schritt der Listenkameras, ic_tick_cam); geprueft an allen 4 Bezugs-Vertices in x, y, w (auch hinter der Kamera; P2:
 * Clip-Lage aus Bildlage und echter w). Relative Abweichung <= 0,05 -> lerpen (Vertex i <-> i mit den eigenen
 * Matrizen bzw. homogen; nomatch <= 0,02). Die Bodenstuecke weichen ~0,4 % vom Kamera-D ab (gleich fuer P2- und 3D-Pass, daher bleiben
 * W251/W284 mit 1e-3 dort exakt); falsche Instanzen, Schnitte und Spruenge liegen bei O(1). reject zaehlt weiter als
 * reject (Schnitt-Erkennung unveraendert). */
#define P2HC_TOL 0.05f    /* reject: Partner aus der Instanz-Zuordnung */
#define P2HC_TOL_NM 0.02f /* nomatch: Geometrie-Partner nur nach Lage gewaehlt -> strenger */

/* PERF(RENDER-THREAD,W126): Ziel-Context einer Wiedergabe. Immediate (Spiel-
 * Thread, bisheriger Pfad) oder Deferred (Render-Thread, eigene Konstanten-
 * puffer; Zustand beginnt leer, wird nicht gesichert/wiederhergestellt). */
typedef struct {
    ID3D11DeviceContext *c;
    ID3D11DeviceContext1 *c1;
    ID3D11Buffer *cb0, *cb1;
    int deferred;
    ID3D11Buffer *cbl; /* W583: PS-Konstanten (b4) eines Bloom-Draws im Zwischenbild (DYNAMIC, IP_BL_NC float4), NULL = aus */
    int vfy;           /* W674: Pruef-Wiedergabe (interp_verify): Tick-Bild wie gezeichnet, ohne Verschiebung je Bild */
} ip_cx_t;

/* ---------- Wiedergabe (in Schatten-Ziele) ---------- */

typedef struct {
    ID3D11RenderTargetView *rtv;
    ID3D11DepthStencilView *dsv;
    ID3D11BlendState *bs;
    float bf[4];
    UINT smask;
    ID3D11DepthStencilState *ds;
    UINT sref;
    ID3D11RasterizerState *rs;
    D3D11_VIEWPORT vp;
    UINT nvp;
    D3D11_RECT sc;
    UINT nsc;
    ID3D11ShaderResourceView *srv;
    ID3D11Buffer *vb[2];
    UINT vbs[2], vbo[2];
    ID3D11InputLayout *lay;
    D3D11_PRIMITIVE_TOPOLOGY topo;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
    ID3D11Buffer *vcb[2], *pcb;
    ID3D11SamplerState *smp[4];          /* RENDER-QA: Shading-Wiedergabe setzt s0..s3 */
    ID3D11ShaderResourceView *srvx[3];   /* t1..t3 */
    ID3D11Buffer *vb2; UINT vbs2, vbo2;  /* RENDER-QA: Stream 2 */
    ID3D11Buffer *vcb3, *pcb4;           /* RENDER-QA: Konstanten-Fenster b3/b4 */
    ID3D11ShaderResourceView *vsrv0;     /* SHADE-PERF (W80): Roh-Eingaenge VS-t0 */
    UINT vf3, vn3, pf4, pn4;
} ip_state_t;

/* ---------- PERF(PERF-M2,W174): Konstanten-Ring, Zaehler, Diagnose-Varianten ----------
 * ip_cb_ring=1: Statt je Draw b0 (und b1 bei lerp) per Map(DISCARD) eines
 * 80-Byte-Puffers zu erneuern (3400 Draws -> ~5000 Maps je Wiedergabe), schreibt
 * die Wiedergabe vorab alle Draw-Konstanten in einen Ring-Puffer (ein Map je
 * Wiedergabe, 256-Byte-Plaetze, gleiche aufeinanderfolgende Saetze nur einmal)
 * und bindet je Draw nur den Versatz (VS/PS-SetConstantBuffers1). Gleiche
 * Bytes im gelesenen Bereich (mvp, has_tex bzw. ip_t, cw-Parameter) -> gleiche
 * Bilder. Nicht mit VR-Augen/Diagnosebild (alter Pfad). */
#define IP_RING_SLOT 256u
typedef struct {
    ID3D11Buffer *buf;
    unsigned cap;          /* Plaetze */
    unsigned *ofs;         /* je Op 2 Plaetze (b0, b1); ~0 = keiner */
    unsigned ofscap;
} ip_ring_t;

/* DIAG(PERF-M2,W174) ip_gdiag: Zaehler je Wiedergabe */
typedef struct {
    unsigned nops, ndraw, nlerp, nrq, nclr, nmap, nrtv, nsrv, ncb, slots, var, nverts, rqxb, ring, vbg;
    unsigned long long vbytes;
} ip_rc_t;

/* DIAG(TICK-PERF,W125) perf_gsplit=N: jede N-te Zwischenbild-Wiedergabe mit
 * Timestamps an jedem Zielwechsel; synchron ausgewertet (Diagnose, kostet
 * einen GPU-Sync je Messung). Zeile GPUSPLIT: Summe je Zielgroesse. */
#define IP_GS_MAX 512

/* ---------- W146 GPU-COST: dynamische Render-Skalierung (rt_scale_dyn) ----------
 * GPU-Zeit je Zwischenbild (Wiedergabe + Blit + Nachbearbeitung, asynchrone
 * Timestamps, kein Sync) in 250-ms-Fenstern. Ueber rt_scale_dyn_hi fuer 1 s ->
 * Faktor der Welt-/Monitor-RTs eine Stufe runter (nicht unter rt_scale_dyn_min),
 * unter rt_scale_dyn_lo fuer 8 s -> eine Stufe hoch (nicht ueber den auto-/
 * rt_scale-Faktor). Mindestens 2 s zwischen Wechseln; folgt einem Hochschalten
 * binnen 15 s wieder ein Runterschalten, ruht das Hochschalten 60 s (kein
 * Pendeln). Umgesetzt im Spiel-Thread am Swap-Anfang (sb_rt_dyn_apply). Das
 * Seitenverhaeltnis bleibt (logische RT-Groesse und Abbildung unveraendert). */
#define DY_N 6

/* W183: hoechstens so viele Ops analysiert die VR-Tick-Welt (vt_scan) */
#define CC_MAXOPS 16384
#define IP_PL_SRV0(s) (ip_pl_tex ? sb_tex_pause_map(s) : (s))
#define IP_PL_SRV(s) ip_ph_srv(IP_PL_SRV0(s))
#define IP_DEAD_MAX 8

/* ---------- W439 LOC-RETICLE-JUMP: Messung Fadenkreuz je Wiedergabe ----------
 * Soll = angezeigte Fadenkreuz-Mitte laut Sicht je Bild (bx + rx); gezeichnet = Mitte, wie die Fadenkreuz-Draws dieser
 * Wiedergabe tatsaechlich liegen (Bezugs-Vertex gelerpt bzw. exakt aus Tick N, plus Verschiebung M[1], minus Versatz des
 * Draws zur simulierten Mitte). Nur Spielzustand und Bildlagen, keine Eingaben. */
typedef struct {
    int stage;            /* 0 = nicht in LoC/aus, 1 = B ohne Vorhersage (la_ok 0), 2 = normal */
    int mode;             /* li_vpf_view-Rueckgabe (0..3) */
    double tx, ty;        /* Soll-Mitte (NDC) */
    double bx, by;        /* simulierte Mitte (lerp A/B) */
    double vy, vp;        /* angezeigte Sicht Gier/Nick (rad) */
    double rx, ry;        /* Fadenkreuz-Verschiebung dieser Wiedergabe */
} li_ret_t;

/* ---------- DIAG(W406 M3-ROAD-JITTER): Fugen zwischen Nachbar-Draws im Zwischenbild ----------
 * seam_diag=N (braucht interp_diag>=3, CPU-Kopie der Tick-Vertices): je Tick-Paar alle Welt-Vertices
 * (cls=1) gruppieren, die im Tick-Bild N in DERSELBEN Pixelposition liegen (1/32 px, je Renderziel) und
 * aus VERSCHIEDENEN Draws stammen - gemeinsame Ecken benachbarter Kacheln. Fuer jede Gruppe wird die
 * Lage im Zwischenbild t=0,25 so gerechnet, wie die Wiedergabe sie zeichnet (flag 0: Tick N; flag 1:
 * lerp(c0, c1, t) mit c0 = Vortick-Vertex mit Matrix N-1, W224-Regel bei
 * w-Wechsel). Streuung > 0 = Spalt/Versatz zwischen Nachbarn (Linie, Wackeln). Zusaetzlich die Streuung
 * der Vortick-Lagen bei rein gelerpten Gruppen (sprA: Partner-Vertices zeigen auf verschiedene Weltpunkte).
 * Zeilen SEAM (erste N Ticks mit Fund, mit pf_ring nur in den Bildfolgen), SEAMW (schlimmste Gruppen),
 * SEAMSUM (alle 200 Ticks, je Paar-Klasse). Nur Diagnose, Bild unveraendert. W410: KEIL/KEILSUM (alle 100 Ticks). */
typedef struct { unsigned long long key; unsigned op; float tx, ty, ax, ay, nx, ny, ew0, ew1; unsigned k; unsigned char why, flag, rt; } sd_ent_t; /* W429: ew0/ew1 echte w N-1/N, k Vertex */

/* ---------- W361 LOC-INTERP-CRASH: verzoegerte Freigabe ----------
 * Die Ops der Zwischenbild-Listen tragen RENDER-QA-Shader/Layouts roh (rq_rec_t vs/vsl/lay/layl/ps). Ersetzt
 * render_shade.c einen Cache-Eintrag (Handle mit neuem Programm, Roh-Variante mit anderem Vertex-Format), darf
 * das alte Objekt erst weg, wenn keine Liste es mehr enthalten kann: eine Liste lebt hoechstens Aufnahme (1 Swap)
 * + Historie (IP_HIST Swaps), danach IP_LISTS + 1 Swaps Abstand und vorher den Render-Thread abwarten. Ohne Listen
 * (Zwischenbilder aus, keine Foto-Aufnahme) sofort. Aufruf auch ohne ctx_lock (render_shade gibt ihn beim
 * Erstellen ab) - eigene Sperre. */
typedef struct { IUnknown *u; unsigned due; } ip_rl_t;

/* ---------- PERF(RENDER-THREAD,W126): Wiedergabe auf eigenem Thread ----------
 * render_thread=1: Ein Host-Thread (kein Xbox-Thread, haelt keine Host-Sperre)
 * zeichnet die Zwischenbild-Wiedergaben in einen D3D11-Deferred-Context auf
 * (ip_replay_ex mit eigenem Context und eigenen Konstantenpuffern). Der
 * Spiel-Thread fuehrt bei Faelligkeit nur ExecuteCommandList aus (Blit,
 * Present, Effekte wie bisher). Ein Auftrags-Platz: Nach jedem gezeigten Bild
 * und jedem Swap stellt der Spiel-Thread das naechste faellige Paar (A, B, t)
 * vor (ip_rt_prefetch). Passt es bei Faelligkeit nicht (Swap dazwischen,
 * anderes t), wird es verworfen und ueber denselben Pfad synchron erzeugt
 * (gleiche Bilder in jedem Fall). Die Listen eines offenen Auftrags sind
 * gepinnt: Historien-Abwurf, Reset und Schatten-Verdraengung warten, bis der
 * Render-Thread fertig ist (ip_rt_drop/ip_rt_quiesce). Den Immediate-Context
 * benutzt weiterhin nur der Spiel-Thread. */
#define IP_RT_FREE 0
#define IP_RT_REQ 1
#define IP_RT_DONE 2
typedef struct {
    volatile LONG st;
    int ai, bi;
    unsigned aser, bser;
    float t;
    int vfy;         /* W674: Pruef-Wiedergabe (ip_cx_t.vfy) */
    ID3D11CommandList *cl;
    LONGLONG q0, q1; /* Aufzeichnung Start/Ende (QPC, Render-Thread) */
    ip_rc_t rc;      /* DIAG(PERF-M2,W174): Zaehler der Aufzeichnung */
} ip_rtjob_t;

/* ---------- DIAG(PERF-M2,W174) ip_gdiag: GPU-Zeit je Wiedergabe ----------
 * Timestamps im Immediate-Context um die Wiedergabe (Command-List bzw.
 * direkte Wiedergabe inkl. Startkopien), asynchron gelesen. Je Messung eine
 * Zeile in <SB_OUT_DIR>/ipgpu.csv mit den Zaehlern der Wiedergabe, alle 10 s
 * Zeile IPGPU. Funktioniert mit render_thread=1. */
#define GD_N 16
typedef struct {
    ID3D11Query *dj, *t0, *t1;
    int st; /* 0 frei, 2 wartet */
    ip_rc_t rc;
    unsigned ser;
    float t;
} gd_slot_t;

/* PERF(TICK-PERF,W125) interp_gpu_q=N: Event-Query nach jedem Present; ein
 * Zwischenbild (Wiedergabe t<1) wird nur eingereiht, wenn die GPU das N-letzte
 * gezeigte Bild fertig hat. Ursache (W125_b2/b3): bei GPU-Last stapeln sich
 * Wiedergaben vor den synchronen Stellen des Spiel-Ticks (Sichtbarkeitstest
 * GetVisibilityTestResult wartet blockierend wie das Original, visq 7-29 ms/
 * Tick) -> Tick-Last > 33 ms, Spiel < 30 Ticks/s. Mit der Grenze verfaellt
 * dann ein Zwischenbild statt dass der Tick wartet. */
#define IP_EV_N 8

/* ---------- DIAG(W393 LOC-PACING) pace_diag: Bildtakt je 10 s (Zeile PACE) ----------
 * Je gezeigtem Zwischenbild: Abstand der Presents (QPC vor Present), gezeigte Spielzeit g = Listen-Nummer von A +
 * t (in Ticks), Phase der Faelligkeit im Tick, Latenz-Wechsel. Nur Zaehler/Zeiten, keine Eingaben. */
#define PC_N 4096

void *sb_iml_holder_site(void);                 /* DIAG(LOC-IM-LOCK), d3d11_render.c */
void sb_iml_pd_wait(LONGLONG dq, void *site);
void sb_iml_log(double secs);

/* ctx_lock mit Vortritt nehmen (Takt-Thread). */
#include "hlock.h" /* W168 PERF-TICK pd_gw_nopri */
extern const hlock_t *sb_ctx_hlock(void);

/* ---------- DIAG(W412 LOC-WORLD-LAG) loc_wlag_diag Bit 1 ----------
 * Je Liste (am Swap): Blickrichtung (Gier) der simulierten Kamera VP und der gezeigten Kamera (VP mit K, W390) aus dem
 * Augpunkt und der Bildmitte; Vergleich der gezeigten Gier eines Ticks mit der simulierten Gier s Ticks spaeter
 * (s = -3..+4): kleinster Fehler bei s = Vorsprung. Nach der Zuordnung: Draws des Weltziels je Klasse (o->wlc) und ob sie
 * in den Zwischenbildern gelerpt (mit der Kamera) oder exakt aus Tick N stehen. Zeile LOCWLAG alle 10 s (nur Zaehler,
 * Winkel, keine Eingaben). */
#define WL_SH 8 /* Verschiebungen s = -3..+4 */
#define WL_RING 16u

/* DIAG(LOC-IM-LOCK) imlock_diag=1: Teilzeiten des Swaps unter ctx_lock bis zur Zuordnung (lange > 1 ms summiert).
 * 0 gpu_poll, 1 snap, 2 gpu_copy, 3 w_upload, 4 aim, 5 smooth, 6 bis Freigabe */
#define ISW_N 7
#define ISW(k) do { if (isw_last) { long long t_ = ip_now(); isw_q[k] += t_ - isw_last; isw_last = t_; } } while (0)

/* ---------- Modulübergreifender Zustand (Definition im genannten Modul) ---------- */
/* render_interp.c */
extern volatile LONG li_cp_rec, li_cp_ok, li_cp_rep;
extern volatile LONG li_cp_seen;
extern unsigned g_ip_skip_tot;
extern unsigned g_ip_sigparts[3];
extern unsigned g_ip_ib1;
extern int g_ip_aadir; /* W642 */
extern float (*ip_cpos[IP_LISTS])[4];
extern const float *g_ip_tw;
extern unsigned g_ip_tw_n, g_ip_tw_prim;
extern ID3D11Texture2D *ip_vstg[2];
/* render_interp_rec.c */
extern float *ip_cw[IP_LISTS];
extern float (*ip_cj[IP_LISTS])[2];
extern unsigned char *ip_cp2[IP_LISTS];
extern unsigned ip_cwcap[IP_LISTS];
extern float (*ip_vpos[IP_LISTS])[4]; /* DIAG(W742) loc_interp_dbg Bit 32: Objekt-Lage aller Vertices je Liste */
extern unsigned ip_vposcap[IP_LISTS];
extern unsigned st_eyex_draws, st_eyex_verts, st_eyex_ln;
extern unsigned st_p2x_draws, st_p2x_verts, st_p2x_hit, st_jmp_verts, st_jmp_fp, st_p2x_ln;
extern unsigned st_p2hom[2];
extern unsigned st_jf[IP_W_N], st_jb[IP_W_N], st_jfd[IP_W_N];
extern unsigned st_wwhy[IP_W_N];
extern unsigned st_ip_va_deny; /* W746: verweigerte Tick-Puffer (Adressraum knapp) */
int sb_interp_va_room(unsigned long long bytes); /* W746: 1 = nach bytes bleiben >= ip_va_floor_mb frei */
extern ip_list_t g_ipl[IP_LISTS];
extern unsigned st_hw_up, st_hw_fail;
extern unsigned st_hw_draws, st_hw_one;
extern ip_sh_t g_ish[IP_SH_MAX];
extern int ip_rec;
extern int ip_hist[IP_HIST], ip_nhist;
extern int ip_init_done, ip_init_fail;
extern ID3D11VertexShader *ip_vs2;
extern ID3D11InputLayout *ip_lay2;
extern ID3D11Buffer *ip_cb0, *ip_cb1;
extern ID3D11Buffer *ip_cbl; /* W583 */
extern ID3D11PixelShader *ip_dbg_ps;
extern ID3D11PixelShader *ip_id_ps;
extern unsigned ip_dd_lo, ip_dd_ser;
extern unsigned ip_dd_stop; /* DIAG(W772) interp_ddop: > 0 = Wiedergabe endet vor Op ip_dd_stop (nur waehrend ip_id_dump gesetzt) */
extern ID3D11Buffer *ip_dbg_cb;
extern LARGE_INTEGER ip_qpf;
extern int ip_K;
extern int ip_live;
extern unsigned st_vbg_copy, st_vbg_fail;
extern double st_vbg_mb;
extern double gc_ms, gc_mx;
extern unsigned gc_n;
extern unsigned st_vbg_async;
/* render_interp_present.c */
extern LONGLONG ip_tnext;
extern LONGLONG ip_dt;
extern LONGLONG ip_lat;
extern unsigned ip_nneed;
extern double ip_rbar;
extern LONGLONG ip_tlast_present;
extern HANDLE pd_wake;
extern unsigned ip_shot_seq, ip_shot_left, ip_shot_next, ip_pairs_total;
extern unsigned ip_shot_ser;
extern unsigned st_ticks, st_pairs, st_presents, st_lerp, st_static, st_nomatch, st_rawchg, st_reject, st_2d, st_cut, st_skip, st_hold, st_late, st_nopair, st_ovf, st_verify, st_verify_bad, st_exact, st_rawlerp, st_rt2d, st_geo, st_cut_cam;
extern unsigned st_imulti, st_iwrong, st_iamb, st_ipass, st_irest; /* W722 */
extern double st_rec_ms, st_rep_ms, st_rep_max, st_pres_ms, st_r_ms, st_r_max, st_lat_ms;
extern unsigned st_r_n, st_rep_n, st_lat_n;
extern LONGLONG st_cap_q, st_t0;
extern double st_gpu_ms, st_gpu_max;
extern unsigned st_gpu_n;
extern int ip_in_rec;
extern int ip_rt_ok, ip_rt_tried;
extern unsigned st_rt_hit, st_rt_miss, st_rt_wait, st_rt_stale, st_rt_n, st_rt_fail, st_rt_exec;
extern double st_rt_ms, st_rt_max, st_rt_wait_ms, st_rt_exec_ms;
extern ip_list_t *ip_rt_nA, *ip_rt_nB;
extern float ip_rt_nt;
extern double ip_r_last_ms;
extern unsigned pc_kept, pc_latchg, pc_ph[12], pc_skip0, pc_lockw1, pc_ts_s, pc_ts_snap, pc_ts_big;
/* render_interp_match.c */
extern unsigned st_w448_eye;
extern unsigned st_rr[4];
extern unsigned st_w506_part, st_w506_keep, st_w506_mov, st_w506_n; /* W506 ISSUE-105 (LOCINTERP baum506) */
extern unsigned st_w561_sl, st_w561_bl, st_w561_tmany, st_w561_ticks, st_w561_still, st_w561_n, st_w561_st, st_w561_lp, st_w561_ex, st_w561_mv; /* W561 TREES-SKY (LOCINTERP baum561) */
extern double st_w561_max;
extern unsigned li_rj_w, li_rj_j[4], li_rj_big, li_rj_n;
extern unsigned st_p2c[5];
extern unsigned st_p2e[6];
extern unsigned st_p2ok[4];
extern long long isw_cp_q, isw_un_q, isw_gr_q;
extern unsigned isw_cp_n, isw_gr_n;
extern volatile LONG st_sh_stale, st_sh_stale_tot;
/* render_interp_shadow.c */
extern const unsigned char *ip_sh_noskip;
extern ip_ring_t ip_ring[2];
extern ip_rc_t ip_rc_ctx[2];
extern ID3D11RenderTargetView *ip_gs_rtv[IP_GS_MAX];
extern unsigned ip_gs_draws[IP_GS_MAX], ip_gs_rq[IP_GS_MAX];
extern int ip_gs_n;
/* render_interp_replay.c */
extern sb_vr_pass_t *ip_vrp;
extern int ip_pl_on;
extern int ip_vfy_on; /* W674: naechste Wiedergabe ist die Pruef-Wiedergabe (interp_verify), Spiel-Thread -> ip_cx_t.vfy */
extern int ip_pl_noshade;
extern unsigned ip_pl_mfx;
extern ID3D11Buffer *ip_pl_cbsrc;
extern ID3D11Buffer *ip_pl_cb;
extern ID3D11Buffer *ip_pl_vb;
extern float (*ip_pl_mvp)[16];
extern unsigned ip_pl_nhook, ip_pl_nmfx, ip_pl_nnoshade;
extern int ip_pl_tex;
extern sb_ph_rep_t ip_ph;
extern unsigned ip_ph_ncam, ip_ph_nred, ip_ph_nclr;
extern unsigned ip_ph_nhud;
extern unsigned ip_ph_nself;
extern unsigned ip_ph_nextra;
extern const ip_list_t *ip_ph_self_L;
extern unsigned ip_ph_ncmfx, ip_ph_ncovl;
extern ID3D11ShaderResourceView *ip_ph_shsrv[8];
extern volatile LONG li_la_rep, li_la_on;
extern volatile LONG li_la_lists, li_la_draws, li_la_rets;
extern volatile LONG li_vpf_n[4];
extern volatile LONG li_vpf_busy; /* W613 */
void li_vpf_smooth_take(unsigned out[3], double *rel_mean); /* W505 ISSUE-106: Zaehler LOCVPF-GLATT holen und nullen */
extern volatile LONG lr_rep, lr_ret, lr_lost, lr_exact, lr_nola, lr_jumps, lr_jumps_all;
extern volatile LONG lr_retx;
extern volatile LONG lr_rjmv;
extern volatile LONG lrm_st_lists, lrm_st_form, lrm_st_pair, lrm_st_seed, lrm_st_fremd, lrm_st_mem;
extern double lr_err_max;
extern volatile LONG li_hm_rep, li_hm_on;
extern volatile LONG li_hm_lists, li_hm_draws, li_hm_cmp, li_hm_near;
extern double li_hm_res_max, li_hm_res_sum;
extern unsigned li_hm_res_n;
extern volatile LONG li_hm_rad;
extern volatile LONG li_hm_cand, li_hm_rej_mv, li_hm_rej_st;
extern double li_rad_k;
extern int li_rad_n;
extern double li_cmp_k;
extern double li_sig_k; extern int li_sig_n; /* W653: Sicht-Leiste NDC je rad Sicht-Gier, Zahl gleicher Eichungen */
extern volatile LONG li_sig_lists, li_sig_rep, li_sig_newid; /* W653: Listen mit Sicht-Leiste, Wiedergaben mit Verschiebung */
extern double li_sigp_k; extern int li_sigp_n; /* W741: Leiste des Sicht-Nickens NDC je rad, Zahl gleicher Eichungen */
extern volatile LONG li_sigp_lists, li_sigp_rep, li_sig_still; /* W741: Listen/Wiedergaben mit Nick-Leiste; Zuege im Teilfenster, die keiner Sicht folgen */
extern double li_sigr_k; extern int li_sigr_n; /* W743: Sicht-Element mit Drehung, rad je rad Sicht-Gier, Zahl gleicher Eichungen */
extern volatile LONG li_sigr_lists, li_sigr_rep, li_sig_cand, li_w2d_lists, li_w2d_rep, li_w2d_held; /* W750: li_w2d_held; W743: Listen/Wiedergaben mit Dreh-Element; gepruefte 2D-Zuege je Liste (Summe) */
extern double li_hm_px_max, li_hm_px_sum;
extern unsigned li_hm_px_n;
/* render_interp_diag.c */
extern volatile LONG st_rc_bad, st_rc_fix, st_rc_dead;
extern ID3D11View *volatile ip_dead_v[IP_DEAD_MAX];
extern volatile LONG ip_dead_n;
extern unsigned li_mid, li_exact, li_same, li_ticks, li_dev2, li_kept;
extern double li_dev_max;
extern unsigned li_last_ser;
extern float li_last_t;
/* render_interp_loc.c */
extern long long isw_q[ISW_N], isw_last;

/* ---------- Modulübergreifende Funktionen (Definition im genannten Modul) ---------- */
/* render_interp.c */
int ip_stage(int k, ID3D11Resource *src);
int ip_gpu_begin(void);
void ip_gpu_end(void);
int ip_list_index(const ip_list_t *L);
/* render_interp_rec.c */
void ip_w_upload(ip_list_t *L);
void ip_hw_bind(ID3D11DeviceContext *c, const ip_list_t *B, const ip_list_t *A, unsigned bstart, unsigned astart);
int ip_dd_on(void);
int ip_ddf_has(unsigned rel);
void ip_list_unref(ip_list_t *L);
void ip_list_reset(ip_list_t *L);
void ip_bset_rotate(ip_list_t *L);
int ip_vb_ensure(ip_list_t *L);
int ip_rq_ensure(ip_list_t *L);
void ip_gpu_copy(ip_list_t *L);
ID3D11Buffer *ip_vbsel(const ip_list_t *L, int g);
int ip_init(void);
int sb_ip_hlerp(void);
/* render_interp_present.c */
int ip_pace_on(void);
double ip_ms(LONGLONG a, LONGLONG b);
LONGLONG ip_now(void);
int ip_tick_hz(void);
LONGLONG ip_vb_get(void);
const ip_cx_t *ip_cx_imm(void);
int ip_rt_active(void);
void ip_rt_quiesce(void);
void ip_rt_drop(int li);
ID3D11CommandList *ip_rt_get(ip_list_t *A, ip_list_t *B, float t);
void ip_rt_prefetch(void);
void ip_rt_exec(ID3D11CommandList *cl);
void ip_show(ip_list_t *A, ip_list_t *B, float t, const char *tag);
void ip_pair_at(LONGLONG due, ip_list_t **pA, ip_list_t **pB, float *pt, int *phold);
void ip_poll(void);
int ip_mission(void);
/* render_interp_match.c */
void ip_clip(const float p[4], const float m[16], float c[4]);
int ip_mvp_affine(const float m[16]);
const char *pr_why(unsigned w);
int ip_match(ip_list_t *A, ip_list_t *B, int log);
void ip_dump(ip_list_t *B);
/* render_interp_shadow.c */
void ip_sh_free(ip_sh_t *e);
void ip_snap_classify(const ip_list_t *L);
void ip_list_snap(ip_list_t *L, int li);
void ip_sh_start(ip_list_t *B, int bi, ip_list_t *A, int ai, const ip_cx_t *x);
void ip_state_save(ip_state_t *s);
void ip_state_restore(ip_state_t *s);
void ip_cb_write(const ip_cx_t *x, ID3D11Buffer *cb, const float m[16], unsigned u, float f, int isf);
void ip_cb_write_g(const ip_cx_t *x, ID3D11Buffer *cb, const float m[16], unsigned u, const ip_list_t *B, unsigned i, float t); /* W678 */
void ip_grain_b0(unsigned char *p, const ip_list_t *B, unsigned i, float t); /* W678: Korn-Felder @68..@79 */
int ip_ring_fill(const ip_cx_t *x, const ip_list_t *B, const ip_list_t *A, int lerp_ok, float t, ip_rc_t *rc,
                        int laOn, float laM[LA_NM][16]);
void ip_ring_bind(const ip_cx_t *x, unsigned slot, int which, unsigned cur[3], ip_rc_t *rc);
void ip_replay(ip_list_t *B, int bi, ip_list_t *A, int ai, float t);
void ip_gs_mark(ID3D11RenderTargetView *rtv);
int ip_gs_begin(float t);
void ip_gs_end(unsigned nops);
/* render_interp_replay.c */
void ip_m4mul(float r[16], const float a[16], const float b[16]);
float ip_ph_near_ref(const ip_op_t *o);
void ip_dead_purge(void);
void ip_replay_ex(ip_list_t *B, int bi, ip_list_t *A, int ai, float t, int dbg, const ip_cx_t *x);
/* render_interp_diag.c */
void ip_rh_take(const ip_list_t *L, unsigned out[6]);
void ip_rh_check(const ip_list_t *L, const char *who, unsigned fr, int k);
void ip_rh_inputs(const ip_list_t *B, int bi, const ip_list_t *A, int ai, float t, const ip_cx_t *x,
                         int vbgA, int vbgB, int ring);
int ip_list_refs_check(const ip_list_t *L, int li, const char *wo);
int ip_sh_rc_watch(int fix, const ip_list_t *A, const ip_list_t *B, const char *wo);
void ip_diag_tick(ip_list_t *A, int ai, ip_list_t *B, int bi);
void ip_seam_diag(ip_list_t *A, int ai, ip_list_t *B, int bi);
int gd_begin(void);
void gd_end(int k, const ip_rc_t *rc, unsigned ser, float t);
void ip_id_dump(ip_list_t *A, int ai, ip_list_t *B, int bi, float t);
void li_note(const ip_list_t *A, const ip_list_t *B, float t);
void li_sh_dump(const ip_list_t *B, float t);
void ip_stat_log(void);
void ip_hist_clear(void);
/* render_interp_photo.c */
void ip_shots_tick(ip_list_t *B);
int ip_m4inv(float out[16], const float m[16]);
/* render_interp_proj.c (W762 PROJ-INTERP) */
void li_proj_attach(ip_list_t *L);
void ip_proj_reserve(ip_list_t *A, ip_list_t *B);
void ip_proj_note(const ip_list_t *A, const ip_list_t *B);
/* render_interp_loc.c */
ID3D11RenderTargetView *la_world_rtv(const ip_list_t *L, unsigned *split);
void li_aim_diag(const ip_list_t *L);
void li_hud_plain(ip_list_t *L);
void li_wlag_after(const ip_list_t *L);
void li_smooth_apply(ip_list_t *L);
void li_aim_attach(ip_list_t *L);
void li_aim_reticle(ip_list_t *L, const ip_list_t *A);
void isw_end(void);
void isw_log(double secs);
void li_hud_census(const ip_list_t *L);
void li_hud_mark(ip_list_t *L, const ip_list_t *A);

/* W594 INTERP-ALL (render_interp_audit.c) */
void ia_audit_replay(const ip_list_t *B, const ip_list_t *A, int lerp_ok, float t);
void ia_dd_regs(const ip_list_t *B, const ip_list_t *A, unsigned i); /* DIAG(W772) interp_ddreg */
void ia_audit_swap(void);
int ia_clerp_prep(const ip_cx_t *x, const ip_list_t *B, const ip_list_t *A, int lerp_ok, float t, int la_on, float (*la_M)[16]);
/* render_interp_cam.c (W617/W618 Kamera-Modell, docs/KONZEPT_KAMERA_MODELL.md) */
extern LONGLONG ip_lat_frame, ip_due_frame;
int wl_same_view(const float mvp[16], const double VP[16]);
void ic_cam_attach(ip_list_t *L);
int ic_tick_cam(const ip_list_t *X, const ip_list_t *Y, ID3D11RenderTargetView *rtv, double D[16]);
int ic_major_of(const ip_list_t *L, const void *key, unsigned end, float cam[16], unsigned *cnt); /* W693: haeufigste mvp eines Ziels (ohne Tabellengrenze) */
int ic_op_step(const ip_list_t *X, const ip_list_t *Y, const ip_op_t *o, double D[16]); /* W628: Schritt der Kamera des Draws */
typedef struct {
    unsigned char w, x[IC_NX];          /* W718: Kameras eines Paars (Welt, Nebenkameras), einmal je Paar */
    double wE[16], wDi[16], xE[IC_NX][16], xDi[IC_NX][16]; /* W721: Kamera-Schritt N-1 -> N (E1) und zurueck (Di) je Kamera */
} ic_pair_cam_t;
void ic_pair_cam(const ip_list_t *X, const ip_list_t *Y, ic_pair_cam_t *pc); /* W718: wie ic_op_step je Kamera, ohne D */
int ic_op_cam(const ic_pair_cam_t *pc, const ip_list_t *Y, const ip_op_t *o); /* W718: hat Draw o eine Kamera in beiden Listen? */
int ic_op_steps(const ic_pair_cam_t *pc, const ip_list_t *Y, const ip_op_t *o, const double **E1, const double **Di); /* W721: Schritte der Kamera von o */
int ic_shadow_srv(const ip_list_t *L, const void *srv); /* W623: Textur-View liest ein Schattenziel der Liste */
int ic_shadow_hold(ip_list_t *B, const ip_op_t *o); /* W654: Werfer eines Schattenziels mit neuen Vertexdaten -> Tick N */
int ic_shadow_srv_held(const ip_list_t *L, const void *srv); /* W654: liest diese Textur eine Schattenkarte aus Tick N? */
int ic_light_prev(const ip_list_t *B, const ip_list_t *A, unsigned i, double P[16]); /* W623: Schattenmatrix mit L_N */
void ic_prep(int ctx, const ip_list_t *B, const ip_list_t *A, int lerp_ok, float t, int real);
/* W645: Weltkamera dieses Bilds (K(t) des Kamera-Modells, sonst Kamera der Liste B) - Bezug der Sicht-Korrektur C */
void ic_frame_cam(int ctx, const ip_list_t *B, double K[16]);
/* W709: Abbildung Welt -> Clip dieses Bilds fuer Welt-Draws (K(t) bzw. Kamera der Liste, mal Sicht-Korrektur C). */
void ic_frame_view(int ctx, const ip_list_t *B, double V[16]);
void ic_set_corr(int ctx, const double C[16]); /* W656: Sicht-Korrektur C in double (eine Rundung je Zeichenmatrix), NULL = keine */
void ic_set_view(int ctx, double dyaw, double dpitch); /* W743: gezeigte - simulierte Sicht dieser Wiedergabe (rad) fuer die Sicht-Elemente */
int ic_view_mat(int ctx, const ip_op_t *o, double Y[16]); /* W743: Matrix eines Sicht-Elements (LA_IS_VIEW) dieser Wiedergabe; 0 = keine */
int ic_lerp(int ctx, const ip_list_t *B, const ip_list_t *A, unsigned i, int lerp_ok);
int ic_mats(int ctx, const ip_list_t *B, const ip_list_t *A, unsigned i, int lerp, int la_on, float (*la_M)[16], float m0[16],
            float m1[16]);
int ic_draw_matrix(int ctx, const ip_list_t *B, const ip_list_t *A, unsigned i, float t, int la_on, float (*la_M)[16], float out[16]);
/* W674 Glitch-Radar: Ergebnis eines Draws dieses Zwischenbilds (lerp = ic_lerp, k = Rueckgabe von ic_mats) je Draw-Art zaehlen;
 * einzige Zaehlstelle der Wiedergabe (Zeilen INTERP cam/cam2/radar). */
void ic_radar_note(int ctx, const ip_list_t *B, const ip_list_t *A, unsigned i, int lerp, int k, float t); /* W675: A/t Merkmal auge */
extern volatile LONG ic_st_rep, ic_st_fb;
extern volatile LONG ic_st_shhold, ic_st_tgh; /* W654 */
extern volatile LONG ia_st_whold; /* W772: Konstanten-Fenster ganz aus Tick N (Register sprang, Belegung nicht gleich), je geplantem Tick-Paar */
extern volatile LONG ic_st_tgr, ic_st_tgm; /* W623: geplante Schatten-Empfaenger (Tick-Paare) / davon bewegt */
extern volatile LONG ic_st_eyel; /* W721: R1-Bahn kreuzte die Augenebene -> Kameraraum */
extern volatile LONG ic_st_rawfull[3]; /* W744: Vertex-Lerp neuer Eingangsdaten, alle Vertices geprueft: geprueft, gehalten, Vertices */
extern volatile LONG ic_st_p2rest[4]; /* W764: gehaltene P2-Draws mit Partner (Bezug ueber p2m): deutlich (Faktor 4) ruhiger in der Welt bzw. im Kameraraum,
                                       * R2 im Kameraraum W628 (kfix 1) bzw. W675 (kfix 2) - nur Zaehler */
extern volatile LONG64 ic_st_rawfull_q; /* W744: deren Zeit (QPC) */
extern volatile LONG ic_st_rawhold; /* W623: Welt-Draws mit neuen Vertices an anderen Weltpunkten -> R2 statt Vertex-Lerp */
extern volatile LONG ic_st_prest[2], ic_st_prej, ic_st_prh[6]; /* W653: Paare R1 ueber den ruhenden Bezugsraum (Welt/Kamera), abgelehnt, Verteilung */
int ia_clerp_bind(const ip_cx_t *x, const ip_list_t *B, unsigned i, int lerp);
float ia_alerp_a(const ip_list_t *B, const ip_op_t *o, const ip_op_t *a);
void ip_cb_write_a(const ip_cx_t *x, ID3D11Buffer *cb, const float m[16], float t, float ia, int sdiv); /* W769: sdiv = ip_sdiv (@72) */
extern volatile LONG g_ia_cl_draws, g_ia_cl_miss;

#endif /* RENDER_INTERP_INT_H */
