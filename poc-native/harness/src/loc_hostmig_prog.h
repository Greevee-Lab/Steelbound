/* loc_hostmig_prog.h - W520 HOSTMIG: eingebaute Neuaufbau-Ablaeufe und ihr Zerleger (rein, ohne Spielzugriff; auch im
 * loc_net_selftest geprueft: Schrittzahlen, Sprungziele, Abschluss). Nur von loc_hostmig.c und dem Selbsttest einbinden. */
#pragma once
#include <stdlib.h>
#include <string.h>

typedef struct {
    int kind;           /* HM_K_* */
    int arg, delay, btn, len, to, to_j;
} hm_step;
enum { HM_K_F, HM_K_LS, HM_K_LSN, HM_K_RX, HM_K_TX, HM_K_J, HM_K_MN0 };
enum { HM_B_NONE = 0, HM_B_SHOT = -1 };

/* Abläufe (Schritt;Schritt…): AUSLOESER[+N][/T=J]>TASTE[,Bilder]. Ausloeser: f (sofort), ls=0xNN (Lobby-Zustand),
 * ls!=0xNN (Zustand verlassen), mn0=V (Menuewort 0), rx:0xTT / tx:0xTT (Rahmentyp seit Ablaufbeginn gesehen),
 * j=J (Sprung). Taste: U D L R A B S, 0 = keine, * = Bild (nur TEST). /T=J: kommt der Ausloeser nicht binnen T
 * Bildern, weiter bei Schritt J (1-basiert); J = 99 = Ablauf gescheitert. Werte aus den Testfolgen (LOC_BOOT §30.2). */
static const char HM_PROG_HOST[] =
    "ls=0x31+60>A,8;ls!=0x31/900=99+90>0;f+30>D,8;f+30>A,8;mn0=0/600=99+60>A,8;f+60>U,8;f+40>A,8;"
    "ls=0x22/900=99+10>0";
static const char HM_PROG_JOIN[] =
    "ls=0x31+60>A,8;ls!=0x31/900=99+90>0;f+480>A,8;"                   /* 1-3: Meldung weg, Search Match (8 s spaeter:
                                                                          der neue Host bietet bis dahin an) */
    "rx:0x2/600=6+60>A,8;j=9;"                                         /* 4-5: Host-Info -> Eintrag */
    "f+5>A,8;f+60>A,8;j=4;"                                            /* 6-8: „No results“ OK, neu suchen */
    "f+300>A,8;f+200>R,8;f+90>A,8;tx:0x3/150=10+10>0;"                 /* 9-12: Details, Seite, beitreten (wie
                                                                          die Testfolge: ohne Anfrage Seite + A neu) */
    "ls=0x2E/900=99+10>0";                                             /* 13: verbunden (Lobby des neuen Hosts) */

/* Auto-Host beim abgebenden Host: SIGN OUT aus der eigenen Lobby (B, hoch, A, „Quitting session. Proceed?“ links, A;
 * LOC_BOOT W366 X3/A1) - die Mitspieler fallen dadurch in 0x31 und bauen beim neuen Host neu auf -, danach wie ein
 * Mitspieler suchen und beitreten (MatchMaking-Menue = Zustand 0x02). */
static const char HM_PROG_LEAVE[] =
    "f+90>B,8;f+40>U,8;f+40>A,8;f+60>L,8;f+40>A,8;ls=0x02/900=99+60>*;f+60>A,8;"      /* 1-7 */
    "rx:0x2/600=10+60>A,8;j=13;f+5>A,8;f+60>A,8;j=8;"                                 /* 8-12 */
    "f+300>A,8;f+200>R,8;f+90>A,8;tx:0x3/150=14+10>0;ls=0x2E/900=99+10>0";            /* 13-17 */

static int hm_btn(char c)
{
    switch (c) {
    case 'U': return 0x001;
    case 'D': return 0x002;
    case 'L': return 0x004;
    case 'R': return 0x008;
    case 'S': return 0x010;
    case 'A': return 0x100;
    case 'B': return 0x200;
    case '*': return HM_B_SHOT;
    default: return HM_B_NONE;
    }
}

static int hm_parse(const char *p, hm_step *out, int cap)
{
    int n = 0;
    while (p && *p && n < cap) {
        char tok[64];
        unsigned k = 0;
        const char *q, *gt;
        hm_step s;
        memset(&s, 0, sizeof s);
        while (*p == ' ' || *p == ';') p++;
        if (!*p) break;
        while (*p && *p != ';' && k < sizeof tok - 1) tok[k++] = *p++;
        tok[k] = 0;
        if (tok[0] == 'j' && tok[1] == '=') {
            s.kind = HM_K_J;
            s.arg = atoi(tok + 2);
            out[n++] = s;
            continue;
        }
        gt = strrchr(tok, '>');
        if (!gt) return -1;
        if (strncmp(tok, "ls!=", 4) == 0) { s.kind = HM_K_LSN; s.arg = (int)strtol(tok + 4, NULL, 0); }
        else if (strncmp(tok, "ls=", 3) == 0) { s.kind = HM_K_LS; s.arg = (int)strtol(tok + 3, NULL, 0); }
        else if (strncmp(tok, "mn0=", 4) == 0) { s.kind = HM_K_MN0; s.arg = (int)strtol(tok + 4, NULL, 0); }
        else if (strncmp(tok, "rx:", 3) == 0) { s.kind = HM_K_RX; s.arg = (int)strtol(tok + 3, NULL, 0); }
        else if (strncmp(tok, "tx:", 3) == 0) { s.kind = HM_K_TX; s.arg = (int)strtol(tok + 3, NULL, 0); }
        else if (tok[0] == 'f') { s.kind = HM_K_F; }
        else return -1;
        q = strchr(tok, '+');
        s.delay = (q && q < gt) ? atoi(q + 1) : 0;
        q = strchr(tok, '/');
        if (q && q < gt) {
            s.to = atoi(q + 1);
            q = strchr(q, '=');
            s.to_j = (q && q < gt) ? atoi(q + 1) : 0;
        }
        s.btn = hm_btn(gt[1]);
        q = strchr(gt, ',');
        s.len = q ? atoi(q + 1) : 8;
        if (s.len < 1 || s.len > 120) s.len = 8;
        out[n++] = s;
    }
    return n;
}

/* W523 HOSTMIG-SCOPE: was nach einem gemeldeten Host-Wechsel geschieht (rein, im loc_net_selftest geprueft).
 * rb = loc_hostmig_rebuild (TEST/0.7.0), ls = Lobby-Zustand G+0x15, reason 1 left / 2 lost / 3 auto, run = Ablauf laeuft.
 * *desc = Sprachschluessel der Toast-Beschreibung. 0.6.3 (rb = 0): nie ein Ablauf ueber das Menue-Pad. */
enum { HM_ACT_NONE = 0, HM_ACT_HINT_AFTER = 1, HM_ACT_PEND = 2, HM_ACT_LEAVE = 3, HM_ACT_HINT_31 = 4 };
/* W777 LOC-HOSTDROP-VTSEL: zwei Meldungen des Spiels beenden eine Session ohne Mission. 0x31 „expelled“ (Lobby, Host
 * still, FUN_0005AFB0, OK = Menue-Ergebnis 0x1D) und 0x51 „This session was canceled because the number of participants
 * dropped below ...“ (FUN_00052BA0 je Lobby-Bild in VT-Auswahl/Bewaffnung/Briefing 0x49-0x4C, z. B. nachdem das Spiel
 * den Host per Stillegrenze entfernt hat; FUN_0005CBE0, OK = 0x3D). Beide fuehren ueber FUN_0005CCD0 nach Zustand 1
 * (Netz neu, MatchMaking). Fuer den Host-Wechsel gelten beide gleich: Meldung, keine Mission. */
#define HM_LS_EXPELLED 0x31
#define HM_LS_CANCELED 0x51
static int hm_ls_lost_msg(int ls) { return ls == HM_LS_EXPELLED || ls == HM_LS_CANCELED; }
/* im Match bzw. Ergebnis/Debriefing (0x4E-0x50); die Meldung 0x51 zaehlt nicht dazu */
static int hm_ls_ingame(int ls) { return ls >= 0x4E && ls != HM_LS_CANCELED; }
/* Start, VT-Auswahl, Match, Ergebnis (das Spiel macht selbst weiter, Speicher-Wechsel danach); ohne die Meldung 0x51 */
static int hm_ls_post(int ls)
{
    return (ls >= 0x49 && ls != HM_LS_CANCELED) || (ls >= 0x32 && ls <= 0x35) || ls == 0x2F || ls == 0x30;
}
/* HM_ACT_HINT_AFTER: Hinweis erneut, sobald das Spiel die Mission verlaesst; HM_ACT_HINT_31: erneut, sobald das Spiel
 * seine Meldung „expelled“ (0x31) zeigt (kommt ~10 s nach dem Weggang, der erste Hinweis ist dann fast abgelaufen) */
static int hm_decide(int rb, int ls, int me_new, int me_old, int reason, int run, const char **desc)
{
    int ingame = hm_ls_ingame(ls); /* im Match bzw. Ergebnis/Debriefing (0x4F/0x50) */
    if (reason == 3) *desc = "loc.hostmig_rebuild_d";
    else if (rb) *desc = ls == 0x4E ? "loc.hostmig_inmatch_d" : "loc.hostmig_rebuild_d";
    else *desc = ingame ? "loc.hostmig_inmatch_hand_d" : me_new ? "loc.hostmig_hand_new_d" : "loc.hostmig_hand_d";
    if (!rb) return me_old ? HM_ACT_NONE : ingame ? HM_ACT_HINT_AFTER : !hm_ls_lost_msg(ls) ? HM_ACT_HINT_31 : HM_ACT_NONE;
    if (run) return HM_ACT_NONE;
    if (me_old && reason == 3 && (ls == 0x22 || ls == 0x23)) return HM_ACT_LEAVE;
    return me_old ? HM_ACT_NONE : HM_ACT_PEND;
}

/* ====================================================================== W540 HOSTMIG-MEM
 * Host-Wechsel direkt im Spielspeicher, ohne Menue-Pad (BERICHT_M2 „W540“, LOC_BOOT §101). Die Lobby-Schleife des
 * Spiels (FUN_00057DA0) ruft je Bild den Zustandsverteiler FUN_00057710(Menue-Ergebnis) auf; ein Hook an diesem Aufruf
 * setzt waehrend eines Wechsels das Menue-Ergebnis, das der Spieler sonst per Taste erzeugen wuerde. Die Zustaende
 * laufen damit ueber die eigenen Handler des Spiels (Netz neu, Session anlegen, Beitritt) - dieselben Zweige, die auch
 * die Entwickler-Automatik des Originals (G+0x17, FUN_0004FA10) ohne Eingabe nimmt.
 *   neuer Host: alten Host fallen lassen (FUN_000511E0(7,0) = Stillegrenze), 0x31 -> Param 0x1D (Zustand 1: Netz neu)
 *               -> 2: Param 2 (Create) -> 3: Param 7 -> 4: Regeln des ersten Hosts nach S (G+0x5624) + Spielzeit,
 *               Param 4 -> FUN_00052CA0 + 0x22 (Match angeboten).
 *   Mitspieler: alten Host fallen lassen, 0x31 -> 1 -> 2: Param 3 (Suche, Typ 1) -> 5: Antwort des neuen Hosts in der
 *               Suchliste -> Fenster sofort beenden (sonst Typ 1 erneut) -> 6: Eintrag des neuen Hosts (XNADDR.ina =
 *               dessen vip), Seite wie zuvor, Param 5 -> FUN_00058120 (Typ 3) -> 0x24 -> 0x2D -> 0x2E.
 * Reine Entscheidung (kein Spielzugriff, im loc_net_selftest geprueft); loc_hostmig.c fuehrt die Aktionen aus. */
enum { HMM_NONE = 0, HMM_NEW = 1, HMM_JOIN = 2, HMM_ACCEPT = 3 };
enum {
    HMM_A_DROP = 0x001,         /* alten Host (Platz 0) entfernen: FUN_000511E0(7, 0) */
    HMM_A_RULES = 0x002,        /* Regeln des ersten Hosts nach S und Spielzeit schreiben */
    HMM_A_SEARCH_END = 0x004,   /* Antwortfenster der Suche beenden (G+0x51B4 = 0x5B) */
    HMM_A_SEARCH_AGAIN = 0x008, /* Suche erneut senden (FUN_00053DD0) und Fenster neu beginnen */
    HMM_A_PICK = 0x010,         /* Eintrag des neuen Hosts waehlen (G+0x55E5) und Seite setzen */
    HMM_A_RESTART = 0x020,      /* kein passender Eintrag: Lobby-Netz neu, neue Suche (FUN_0005CCD0) */
    HMM_A_DONE = 0x040,         /* fertig (neuer Host bietet an / beim neuen Host in der Lobby) */
    HMM_A_FAIL = 0x080,         /* gescheitert -> Hinweis „von Hand weiter“ */
    HMM_A_WAIT = 0x100,         /* Match/Start/Ergebnis: warten, Zeitgrenze ruht */
    HMM_A_FLIP = 0x200          /* Seite voll: andere Seite versuchen */
};
/* Zeiten in Lobby-Bildern: die Lobby-Schleife des Spiels laeuft mit ~30 Bildern/s (Labor W540 M1). */
#define HMM_T_LOBBY 900    /* ~30 s aktiver Ablauf bis „gescheitert“ */
#define HMM_T_POST 2700    /* nach dem Match (Spieler kommen nacheinander ins MatchMaking): ~90 s */
#define HMM_JOIN_WAIT 10   /* Mitspieler sucht ~0,3 s nach dem Wechsel (der neue Host braucht ~7 Bilder bis 0x22) */
#define HMM_RULES_WAIT 30  /* neuer Host wartet hoechstens ~1 s auf die Regeln aus dem Lobby-Zustand */
#define HMM_RESEND 15      /* Suche alle ~0,5 s erneut, solange der neue Host nicht antwortet */
#define HMM_SEARCH_MAX 300 /* hoechstens ~10 s im Suchfenster, danach Fenster normal auslaufen lassen */
#define HMM_RETRY_MAX 12   /* Neustarts der Suche (0x26 / kein passender Eintrag) */
#define HMM_ACCEPT_T 1800  /* neuer Host: Beitritte ~60 s lang annehmen, auch wenn die Regel „Bestaetigung“ an ist */

typedef struct {
    int role;      /* HMM_* */
    int ls;        /* Lobby-Zustand G+0x15 */
    int host_flag; /* G+0x18 */
    int slot0;     /* Platz 0 (Host der Session) verbunden */
    int dropped;   /* alter Host schon entfernt */
    int in_state;  /* Bilder im aktuellen Zustand (0 = erstes Bild) */
    int active;    /* Bilder aktiver Ablauf (ohne Wartezeit im Match) */
    int post;      /* Wechsel kam im bzw. nach dem Match */
    int rules_ok;  /* Regeln bereit (frisch nach dem Wechsel oder Wartezeit vorbei) */
    int pick;      /* Index des neuen Hosts in der Suchliste, -1 = keiner */
    int joined;    /* Beitrittsanfrage gesendet (0x24 gesehen) */
    int retries;   /* Neustarts der Suche */
    int flips;     /* Seitenwechsel nach „voll“ */
    int confirm;   /* Regel Bestaetigung (S[6]) an */
} hmm_in;
typedef struct {
    int param;    /* Menue-Ergebnis fuer FUN_00057710, -1 = unveraendert */
    unsigned act; /* HMM_A_* */
    const char *why;
} hmm_out;

static void hmm_step(const hmm_in *in, hmm_out *o)
{
    int ls = in->ls;
    o->param = -1;
    o->act = 0;
    o->why = "";
    if (in->role == HMM_ACCEPT) { /* neuer Host nach dem Anlegen: Beitritte der uebrigen annehmen */
        if (ls == 0x23 && in->confirm) {
            o->param = 0x0F;
            o->why = "Beitritt annehmen";
        }
        return;
    }
    if (in->role != HMM_NEW && in->role != HMM_JOIN) return;
    /* Match, Start (Mesh, VT-Wahl), Ergebnis/Debriefing, Live/Chat: das Spiel macht selbst weiter; danach ab 0x31 bzw.
     * MatchMaking (0x01/0x02). W777: die Meldung 0x51 (Session vor der Mission abgebrochen) ist kein Warten, sondern wie
     * 0x31 zu bestaetigen. */
    if (hm_ls_post(ls) || ls == 0x36 || ls < 0 || (ls >= 0x07 && ls <= 0x21)) {
        o->act = HMM_A_WAIT;
        o->why = "warten";
        return;
    }
    if (in->active > (in->post ? HMM_T_POST : HMM_T_LOBBY)) {
        o->act = HMM_A_FAIL;
        o->why = "Zeitgrenze";
        return;
    }
    switch (ls) {
    case 0x2D:
    case 0x2E:
        if (in->role == HMM_JOIN && in->joined && ls == 0x2E && !in->host_flag && in->slot0) {
            o->act = HMM_A_DONE;
            o->why = "beim neuen Host in der Lobby";
        } else if (!in->host_flag && in->slot0 && !in->dropped && !in->joined) {
            o->act = HMM_A_DROP;
            o->why = "alten Host entfernen";
        }
        return;
    case HM_LS_EXPELLED:
        o->param = 0x1D;
        o->why = "Meldung bestaetigen";
        return;
    case HM_LS_CANCELED: /* W777: Host in VT-Auswahl/Briefing weg, das Spiel brach die Session ab */
        o->param = 0x3D;
        o->why = "Meldung bestaetigen (Session abgebrochen)";
        return;
    case 0x01:
        return; /* Netz neu, das Spiel geht selbst nach 2 */
    case 0x02:
        if (in->role == HMM_NEW) {
            if (in->rules_ok) {
                o->param = 2;
                o->why = "Match erstellen";
            }
        } else if (in->in_state >= HMM_JOIN_WAIT) {
            o->param = 3;
            o->why = "Match suchen";
        }
        return;
    case 0x03:
        o->param = in->role == HMM_NEW ? 7 : 1;
        o->why = in->role == HMM_NEW ? "Mission bestaetigen" : "zurueck";
        return;
    case 0x04:
        if (in->role == HMM_NEW) {
            o->act = HMM_A_RULES;
            o->param = 4;
            o->why = "Regeln uebernehmen, anlegen";
        } else {
            o->act = HMM_A_FAIL;
            o->why = "Regel-Menue als Mitspieler";
        }
        return;
    case 0x22:
    case 0x23:
        if (in->role == HMM_NEW) {
            o->act = HMM_A_DONE;
            o->why = "Match angeboten";
        } else {
            o->act = HMM_A_FAIL;
            o->why = "eigenes Match als Mitspieler";
        }
        return;
    case 0x05:
        if (in->role != HMM_JOIN) return;
        if (in->pick >= 0) {
            o->act = HMM_A_SEARCH_END;
            o->why = "neuer Host gefunden";
        } else if (in->in_state > 0 && in->in_state < HMM_SEARCH_MAX && in->in_state % HMM_RESEND == 0) {
            o->act = HMM_A_SEARCH_AGAIN;
            o->why = "Suche erneut";
        }
        return;
    case 0x06:
        if (in->role != HMM_JOIN) return;
        if (in->pick >= 0) {
            o->act = HMM_A_PICK;
            o->param = 5;
            o->why = "beitreten";
        } else if (in->retries >= HMM_RETRY_MAX) {
            o->act = HMM_A_FAIL;
            o->why = "neuer Host nicht in der Liste";
        } else {
            o->act = HMM_A_RESTART;
            o->why = "neuer Host nicht in der Liste - neu suchen";
        }
        return;
    case 0x26:
        if (in->role != HMM_JOIN) return;
        if (in->retries >= HMM_RETRY_MAX) {
            o->act = HMM_A_FAIL;
            o->why = "keine Treffer";
        } else {
            o->param = 0x12;
            o->why = "keine Treffer - neu suchen";
        }
        return;
    case 0x24:
        return; /* wartet auf die Antwort des neuen Hosts */
    case 0x29:
        if (in->flips >= 1) {
            o->act = HMM_A_FAIL;
            o->why = "beide Seiten voll";
        } else {
            o->act = HMM_A_FLIP;
            o->param = 0x17;
            o->why = "Seite voll - andere Seite";
        }
        return;
    default: /* 0x00, 0x25, 0x27, 0x28, 0x2A-0x2C, 0x44-0x48 u. a.: abgelehnt, abgebrochen oder unerwartet */
        o->act = HMM_A_FAIL;
        o->why = "unerwarteter Lobby-Zustand";
        return;
    }
}

/* Index des neuen Hosts in der Suchliste: XNADDR.ina (Eintrag +0x18) = dessen vip; ohne bekannte vip nur bei genau
 * einem Eintrag. */
static int hmm_pick(const unsigned *ina, int n, unsigned vip)
{
    int i;
    if (n <= 0) return -1;
    if (vip) {
        for (i = 0; i < n; i++)
            if (ina[i] == vip) return i;
        return -1;
    }
    return n == 1 ? 0 : -1;
}

#include "loc_hostmig_rules.h" /* W540: hmm_rules_ok, hmm_pt_ok (auch im Transport) */

/* Seite beim Wiederbeitritt (0 = A, 1 = B): der neue Host behaelt seine Seite; ein Mitspieler bleibt auf seiner bisherigen
 * Seite, ausser die andere Seite ist beim neuen Host leer (Spielerzahlen je Seite aus dessen Host-Info, Suchlisten-Eintrag
 * +0x54/+0x55) - sonst stuende z. B. nach dem Weggang eines allein spielenden Hosts jeder auf derselben Seite und BEGIN
 * ginge nicht (Labor W540 M2). Ohne bekannte Seite: die Seite mit weniger Spielern (gleich: A). */
static int hmm_side(int prev, int ca, int cb)
{
    if (prev != 0 && prev != 1) return ca <= cb ? 0 : 1;
    if ((prev ? ca : cb) == 0 && (prev ? cb : ca) > 0) return !prev;
    return prev;
}

/* W540: Entscheidung mit Wechsel im Spielspeicher (loc_hostmig_mem=1, ohne loc_hostmig_rebuild). Lobby, Meldung 0x31,
 * MatchMaking, Start, Match und Ergebnis -> HM_ACT_MEM (neuer Host bzw. Mitspieler); Auto-Host-Abgabe und der
 * abgebende Host wie W523. *desc = Toast-Beschreibung. */
enum { HM_ACT_MEM = 5 };
static int hm_decide_mem(int rb, int mem, int ls, int me_new, int me_old, int reason, int run, const char **desc)
{
    if (rb || !mem || reason == 3 || me_old) return hm_decide(rb, ls, me_new, me_old, reason, run, desc);
    if (hm_ls_post(ls))
        *desc = "loc.hostmig_mem_inmatch_d"; /* Start/Match/Ergebnis: danach automatisch */
    else
        *desc = me_new ? "loc.hostmig_mem_new_d" : "loc.hostmig_mem_d";
    return HM_ACT_MEM;
}

/* W655 HOSTMIG-CAMP (#183): Wechsel in einer Xbox-Live-Lobby (Free Mission, Kampagne). Die Live-Session (XNKID) gehoert
 * ihrem Ersteller; steelnet bewegt den Host deshalb nur im laufenden Match (bzw. danach, bis zur naechsten Session).
 * Die Mission laeuft weiter (der Host hat im Match keine Spielrolle, W520 Stufe 2); danach erstellt der neue Host das
 * naechste Match ueber Xbox Live, die anderen suchen es. Nie ein Neuaufbau ueber Menue-Pad (W520) oder Spielspeicher
 * (W540): beide fahren System-Link-Wege (Suche Typ 1 bindet UDP 1201 = Spiel verlaesst Xbox Live, W501). Gilt
 * unabhaengig von loc_hostmig_rebuild/_mem. HM_ACT_HINT_AFTER: zweiter Hinweis, sobald das Spiel die Mission verlaesst. */
static int hm_decide_live(int ls, int me_new, int me_old, const char **desc)
{
    int ingame = hm_ls_ingame(ls); /* im Match bzw. Ergebnis/Debriefing (0x4F/0x50) */
    *desc = ingame ? "loc.hostmig_live_inmatch_d" : me_new ? "loc.hostmig_live_new_d" : "loc.hostmig_live_d";
    return me_old || !ingame ? HM_ACT_NONE : HM_ACT_HINT_AFTER;
}
