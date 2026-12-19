/* launcher_questions.h - W896 QUESTIONS: Fragenregister und Ablauf des Abfragesystems (Launcher-Fenster).
 * Anleitung fuer neue Fragen: poc-native/docs/QUESTIONS.md. Kern ohne Fenster: launcher_qstore.h. */
#ifndef LAUNCHER_QUESTIONS_H
#define LAUNCHER_QUESTIONS_H

#include <stddef.h>
#include "launcher_qstore.h"

#define LQ_MAX_CHOICES 3 /* Antworten je Frage (dazu immer "Ask me later") */
#define SBDLG_MAXB_Q (LQ_MAX_CHOICES + 1)
enum { LQ_GAME_BOTH = 0, LQ_GAME_SB, LQ_GAME_LOC };

typedef struct {
    const char *val;       /* gespeicherter Wert (lq_val_ok, nie "later...") */
    const char *label_key; /* Knopftext (Lang-Key) */
} lq_choice_t;

typedef struct {
    const char *id;        /* stabil, nie wiederverwenden (lq_id_ok), z. B. "loadouts.community.v2" */
    const char *since;     /* Launcher-Version (poc-native/VERSION), ab der gefragt wird; "" = immer */
    int game;              /* LQ_GAME_* (Kopfzeile nennt das Spiel) */
    const char *title_key; /* Titel (Lang-Key) */
    const char *text_key;  /* kurzer Text: was bedeutet die Wahl (Lang-Key) */
    const char *hint_key;  /* Pflicht: wo man die Einstellung spaeter aendert (Lang-Key) */
    int nchoice;
    lq_choice_t choice[LQ_MAX_CHOICES];
    const char *dflt;      /* Wert nach LQ_LATER_MAX x "Ask me later": aendert nichts (apply bekommt ihn trotzdem) */
    /* Wird die Frage jetzt gebraucht? LQC_ASK, LQC_NOT_NOW (spaeter erneut pruefen) oder LQC_SETTLED (ohne Frage
     * erledigt: val = zu speichernder Wert, z. B. vorhandene Antwort uebernommen / "in_use"). */
    int (*cond)(char *val, size_t cap);
    int (*avail)(int choice); /* Antwort waehlbar? NULL = alle */
    /* Wahl ausfuehren (auch dflt); nie im Shot-Betrieb ohne Testordner. Rueckgabe LQA_DONE (Antwort wird gespeichert)
     * oder LQA_LATER (R1: jetzt nicht moeglich, z. B. Hangar offen / Spiel / Download - nichts geaendert, nichts
     * gespeichert, die Frage kommt beim naechsten Start wieder; zaehlt nicht als "Ask me later"). Fuer dflt nie LATER. */
    int (*apply)(const char *val);
} lq_def_t;
enum { LQA_DONE = 0, LQA_LATER = 1 };

int lq_reg_count(void);
const lq_def_t *lq_reg_get(int i);

/* Ablauf: beim Launcher-Start nach dem Zeigen des Fensters (Takt, wartet auf Startanimation, laufendes Spiel und
 * Download). lq_run: offene Fragen der Reihe nach, eine pro Dialog. Rueckgabe Zahl der gestellten Fragen. */
void lq_kick(void);
void lq_on_timer(void);
int lq_run(void);
int lq_flow_active(void); /* 1 = Fragen laufen (andere Erstabfragen warten) */
#define LQ_TIMER 896
/* Duerfen die Fragen jetzt starten? (lq_on_timer) R1: der Hangar ist ein eigenes Fenster - solange er offen ist, nie
 * (eine Frage koennte seine ungespeicherte Auswahl ersetzen). */
enum { LQG_GO = 0, LQG_HANGAR, LQG_BUSY, LQG_WAIT };
int lq_gate(void);
int lq_busy(void); /* 1 = Spiel laeuft oder ein Mod wird installiert */

/* Selbsttest/Shots (Testhaken g_lq_test_*: launcher_testhooks.h) */
#define LQ_PICK_LATER 99
/* Dialog einer Frage aufbauen (k-te von n): Kopf, Text (Text + Hinweis auf den Einstellort), Knopftexte (Antworten
 * + "Ask me later"), Index der Antwort je Knopf (-1 = Ask me later). Rueckgabe Zahl der Knoepfe. */
int lq_dialog_parts(const lq_def_t *q, int k, int n, char *head, size_t hcap, char *text, size_t tcap,
                    const char *lbl[SBDLG_MAXB_Q], int map[SBDLG_MAXB_Q]);
/* Standardknopf (Index) = Antwort dflt (aendert nichts) */
int lq_dialog_default(const lq_def_t *q, const int map[SBDLG_MAXB_Q], int nb);

#endif
