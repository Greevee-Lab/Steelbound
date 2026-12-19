/* bot_core.c - W661 BOT-AI: Einstieg (Missionsstart, Bot anlegen, Tick), eingebaute Profile, Platzhalter fuer
 * bot_vehicle_model, VT-Wahl. Ablauf je Tick: Wahrnehmung -> (Startsequenz) -> Taktik -> Waffenwahl -> Bewegung ->
 * Ausweichen -> Feuer -> Haengenbleiben -> Fahrer (Satz). */
#include "bot_internal.h"

#include <stddef.h>

/* Schwierigkeit als Daten (Konzept §3.1): Rekrut reagiert spaet, zielt breit, flankiert nie, verschiesst viel;
 * Ass nutzt alles. Feinabstimmung im Labor (bot_selftest Liga) und spaeter im Spiel (W662/BOT-SMART). */
static const bot_profile PROFILES[BOT_PROFILE_COUNT] = {
    /* name       react  spread turn  fire  ammo  ev_re ev_p  ev_t  energ retr  flank cover targ  aggr  lead gear model eject feat arm_track w_team dodge_margin jitter w_pos evade_view aware_hits aware_delay_s chaff_react chaff_p w_sit w_hold w_range w_wsel */
    /* W723: w_pos = Stellungsguete (Bausteine Sichtlinien-Stellung, Kreisen, Rueckzug Ueberzahl/Munition, Fokus halten; LOC_BOT_AI §21) - fuer alle
     * Stufen 0: kein belegter Gewinn. Spiel-Turnier Godlike-Ass Mission 2 (6 Laeufe) Basis 4:2, Abschuesse:Tode 27:17 -> mit Godlike 1 / Ass 0,5
     * 2:4, 16:23 -> mit beiden 0,5 2:4, 23:25; Ass-Veteran 8:4 -> 7:5, erhaltene Treffer des Ass +23 %; Ersatzwelt alle Spiegel im Rauschen */
    /* W809: w_hold = Stellungstreue (BOT_F_POSKEEP Stellung halten, BOT_F_POSHYST Hysterese Anfahrt/Abfangen; LOC_BOT_AI §40) - fuer alle Stufen 0: im
     * Spiel kein belegter Gewinn. Godlike-A/B im selben Gefecht, 40 Laeufe: 20:20 Siege, Schadensanteil 51,0 % (t 0,5), Abschuesse gleich, obwohl die
     * Stellungswechsel um 25-30 % sanken. Gemessene Dosierung fuer einen spaeteren Versuch: Godlike 1, Ass 0,85, Veteran grob 0,25 (Ersatzwelt S54 Ass-Veteran
     * mit 0,5 30:30 auf den 60 Standard-Gefechten, mit 180 110:70, mit 0,25 107:73), Rekrut 0 (Gefechtsmodell 0, eine Stellung). */
    /* W699: arm_track = Stufenmerkmal Armfuehrung (Anteil der Ablage je Tick ueber die Hebel-Vorsteuerung): Ass schnell und ruhig,
     * Veteran halb so schnell, Rekrut stellt den Hebel direkt aufs Soll (der Arm kriecht im Spiel die letzten Hundertstel heran) */
    /* W663: Fertigkeiten aus den Spielmessungen als Stufenmerkmal (im Spiel zielt der Lock fuer alle gleich - K1M2: Rekrut ~ Veteran):
     * Rekrut ohne Arm-Freigabe/Regelkreis; LEADFREE fuer alle aus (L5M2: Ass mit 90 % Vorhalt verzichtete fast immer auf den
     * Lock und traf frei kaum - 29 Schuss, 480 Schaden, 0 Abschuesse) */
    /* W738 Chaff je Stufe (Nutzer 8.12.: "veteran und godlike sollen schon sehr gut chaffen!", Ass stark dazwischen, Rekrut spaet/unsicher/
     * verschwendet): chaff_reaction_s / chaff_prob 0,90/0,35 - 0,25/0,95 - 0,20/0,97 - 0,05/1,00 (Referenz 0,35/0,75 wie ihr Ausweichen). Vorher
     * hing der Wurf am Seitenschritt (Rekrut 0,90/0,30, Veteran 0,45/0,80, Ass/Godlike 0,20/0,95): Spiel, Aufstellung B, getaeuscht Rekrut 30 %,
     * Veteran 74 %, Ass 92 %, Godlike 87 % der Lenkraketen; nachher 53/82/91/91 % (LOC_BOT_AI §30.8) */
    /* W810: w_range = Kampfentfernung nach Waffe (bot_range.c, LOC_BOT_AI §41) - fuer alle Stufen 0: kein belegter Gewinn. A/B Godlike im selben Gefecht:
     * Variante 2 ("nicht naeher als noetig", ~200 m) 2:4, Schadensanteil 42 %; Variante 3 (nur Lenkwaffe gegen gesehenen Chaff, weite gegen kuerzere
     * Waffe) 20 Laeufe neutral (Treffer/min +19 %, erhaltene -14 %, Schaden/Abschuesse/Siege gleich) */
    /* W815: w_wsel = Waffenwahl nach gemessener Trefferchance je Entfernung (bot_wsel.c, LOC_BOT_AI §43): Godlike voll, Ass fast voll, Veteran grob (Feuer
     * halten erst ab 0,25, Schwelle x w_wsel), Rekrut kaum (nur die Wahl, kein Halten); Referenz 0 (Labor). A/B Godlike im selben Gefecht 20 Laeufe: 15:5,
     * Schadensanteil 56,5 %, Abschuesse 58:38 gegen 42:56; Turnier je Stufenpaar ohne Rueckschritt (Godlike-Ass 2:6 -> 4:4, Ass-Veteran 1:7 -> 4:4) */
    /* W918 (LOC_BOT_AI §52, Spiel-A/B Ass gegen Ass im selben Gefecht, gespiegelt, Conquest 5v5/3v3, Sitz-Basis main gegen main): alle drei Gefechtsbausteine
     * fuer alle Stufen 0 - keiner erfuellt die Behalten-Regel. w_strafe (Querversatz, 1 = 0,6 rad): 24+24 Partien Siege 15:9 (Sitz-Basis 16) / 11:13 (Basis 8),
     * Schaden genommen je Gefechtsminute -22 %, Verhaeltnis aus/ein 1,12 (Basis 1,21) / 0,97 (Basis 0,75); mit 0,6 x (0,36 rad) neutral. w_lowret (Rueckzug bei
     * LP < 35 %): 8/12 (Basis 9), 3/12 (Basis 3), aus/ein gepoolt 0,94. w_escfight (Conquest-Begleiter kaempft): 9/12 (9), 3/12 (3), 0,96, greift selten.
     * Block 2: w_strafe_base (Querversatz nur auf der Basisfahrt) 14:10 (13) / 11:13 (11), 1,08x / 1,06x; w_strafe_cov (Seite nach Deckung) 6:6 (8) / 7:5 (4),
     * 0,91x / 1,14x - beide 0 (LOC_BOT_AI §52.6). w_strafe, w_lowret, w_escfight, w_strafe_cov blieben bis zuletzt 0 - verworfen, in W938 Block 2
     * entfernt (§54).
     * Block 3 (Nutzer-Regel fuer Bewegungsbausteine: genommener Schaden je Gefechtsminute >= 8 % weniger als main in beiden Richtungen, Siege >= Sitz-Basis
     * - 1, Einnahmen >= main - 1, Einnehmer-Ankunft <= +15 s): w_strafe_base erfuellt sie (-9 % / -15 %, Siege 14 (13) / 11 (11), Einnahmen 20 (21) / 12 (12),
     * Ankunft +11 s, fest gleich) -> an, gestaffelt Rekrut 0 (Gefechtsmodell 0), Veteran 0,5 (0,3 rad), Ass/Godlike 1. w_strafe im Gefecht allein (Richtung 1
     * +44 % Schaden) und mit Deckungsseite (Richtung 0 -3 %, Siege 6 (8)) nicht (LOC_BOT_AI §52.7).
     * w_escort (Begleiter schirmt den Einnehmer ab, Sieg-Regel): A/B --seat M00/M01/M10, 12+12 Partien: 8:4 (Sitz-Basis 4) / 9:3 (Basis 8), aus/ein 1,20 gegen
     * 0,76 / 1,15 gegen 0,83, Einnahmen 9 (9) / 9 (10), Einnehmer-Ankunft gleich -> an, Veteran 0,5 (Ausloeser 350 m), Ass/Godlike 1 (700 m); Rekrut hat
     * keine Begleiter (cq_assign ab Veteran).
     * Block 4 (gemeinsames A/B gegen main, 24+24 Partien, Seeds 4660-4663): w_strafe_base + w_escort zusammen fallen durch - Richtung 1 Einnahmen 10
     * (Sitz-Basis 17), erste Einnahme +49 s; w_escort allein besteht (LOC_BOT_AI §52.8). Daher w_strafe_base wieder fuer alle Stufen 0 (verworfen, in W938 entfernt; vorher blieb er fuers
     * Labor), w_escort Veteran 0,5 / Ass, Godlike 1.
     * Block 7: w_esc_eng (Begleiter kaempft ab eigener Feindsicht) A/B 24+24 (Seeds 4660-4663): Siege 10:14 (Sitz-Basis 9) / 16:8 (15), Einnahmen 14 (16) /
     * 13 (15) - beide Richtungen 2 unter der Basis, Regel verletzt -> verworfen, in W938 entfernt (Leiter M10 8:0 bleibt Notiz, LOC_BOT_AI §52.10/§52.11)
     * Block 11 (PO 17.12., Behalten-Regel 17.12.): w_armface (Rumpf zum Ziel) Rekrut 0, Veteran 0,5, Ass/Godlike 1 - Paket mit W921 GMCH+EVNG
     * (BOT_W921_DEFAULT) gegen main, 120 Halbpartien gepaart: Schaden 1,086x [1,039-1,136], Abschuesse 1,157x [1,084-1,232], Siege 72:47, Einnahmen +17,
     * fest gleich, Leiter Ass-Vet 16:8, Vet-Rek 19:5 (LOC_BOT_AI §52.14/§52.15); w_af_notake, w_esc_eng, w_esc_near, w_path_thr verworfen, in W938 entfernt (§54) */
    /* W685: max_gear gilt im Gefecht und in Bebauung; auf freier Marschstrecke nutzen Veteran/Ass den 5. Gang (bot_pilot_drive) */
    /* W814: Zugpruefung BOT_F_GEARPULL ab Veteran (Dosierung ueber das Gefechtsmodell, bot_pull_level: Veteran nur 5. Gang, Ass/Godlike ab dem 3.;
     * A/B Godlike 40 Laeufe 24:16, Schadensanteil 54,7 %, LOC_BOT_AI §45); Rekrut und Referenz ohne. Bogen BOT_F_MARCHARC: noch in keiner Stufe */
    { "Recruit",  0.90,  0.050, 0.60, 0.08, 0.10, 0.90, 0.30, 0.10, 0.00, 0.10, 0.00, 0.20, 0.40, 1.00, 0.0, 3, 0, 0.00,
      BOT_F_ALL & ~(BOT_F_AIMGATE | BOT_F_AIMLOOP | BOT_F_LEADFREE | BOT_F_FSS | BOT_F_HUMANDODGE | BOT_F_PATHCUT | BOT_F_EVWARN | BOT_F_GEARPULL | BOT_F_MARCHARC), 0.0, 0.0, 2.5, 1.0, 0.0, BOT_VIEW_RECRUIT, 3, 1.5, 0.90, 0.35, 0.0, 0.0, 0.0, 0.1 }, /* W685: Rekrut ohne FSS, W732 ohne Wegschneiden (Stufenmerkmale) */
    { "Veteran",  0.45,  0.022, 0.85, 0.15, 0.55, 0.45, 0.80, 0.60, 0.20, 0.22, 0.70, 0.60, 0.80, 0.95, 0.5, 4, 1, 0.25, BOT_F_ALL & ~(BOT_F_LEADFREE | BOT_F_HUMANDODGE | BOT_F_MARCHARC), 0.45, 0.5, 2.5, 1.0, 0.0, BOT_VIEW_VETERAN, 1, 0.8, 0.25, 0.95, 0.5, 0.0, 0.0, 0.4, 0.5, 0.5 },
    /* W663: Ass = Veteran-Taktik (Rueckzug, Ausstieg, Flanke, Deckung, Munition) mit besseren Fertigkeiten (Reaktion, Streuung,
     * Drehrate, Ausweichen, Vorhalt, Feuerschwelle) - das W661-Laborprofil (Flanke 1, Rueckzug 0,25, Ausstieg 0,20, Munition
     * 0,78) verlor im Spiel gegen Veteranen (L1M2/L2M2: 0-1 Abschuesse / 5-6 Tode gegen 6 / 1-2) */
    /* W738: Ass unveraendert (staerkste Stufe von main, schlug den Veteran im Spiel 10:2, Abschussanteil 57 %). Gemessen und verworfen: Ass in den
     * Fertigkeiten in der Mitte zwischen Veteran und Godlike (Reaktion 0,25, Arm 0,65, Ausweichen 0,33/0,88/0,67, Drehrate 0,93, jitter 0,5) - im
     * Turnier dann 3:7 gegen den Veteran (39:39 Abschuesse), Godlike-Ass nur 52 %. LOC_BOT_AI §30 */
    { "Ace",      0.20,  0.008, 1.00, 0.12, 0.55, 0.20, 0.95, 0.73, 0.30, 0.22, 0.70, 0.60, 0.90, 0.95, 0.9, 5, 2, 0.30, BOT_F_ALL & ~(BOT_F_LEADFREE | BOT_F_HUMANDODGE | BOT_F_MARCHARC), 0.85, 0.8, 2.5, 1.0, 0.0, BOT_VIEW_ACE, 1, 0.3, 0.20, 0.97, 0.85, 0.0, 0.0, 0.85, 1.0, 1.0 },
    /* W691 Godlike (bis W738, Werte jetzt unten; Nutzer 2.12.: "instant Reaktionen, nur halb dodgen, Taktik besser"): Reaktion und Ausweich-Reaktion 1 Tick ohne Streuung
     * (Spiellimit, framegenau), kleinste Streuung, Armfuehrung voll, Vorhalt voll, Seitenschritt nur gegen echte Treffer und nur so weit,
     * dass das Geschoss knapp vorbeigeht (1,5 m Reserve statt 2,5 m), volle Team- und Ass-Taktik. Fair:
     * dieselbe Wahrnehmung wie alle Stufen (Team-Sicht, beobachtete Waffen, grobe LP). */
    /* Turnier t2 (Spiel): mit Raketen-Timing 1,0 (Schritt erst ~0,45 s vor dem Einschlag) wirkten nur 73 von 91 noetigen Schritten (Ass mit 0,73:
     * 98 von 105) - die Querbewegung kommt zu spaet. 0,9 = Fenster 0,45-0,8 s vor dem Einschlag (Ass 0,45-1,4 s; Ersatzwelt S45 mit 0,75 4:8,
     * mit 0,9 9:3 gegen das Ass), Reserve 1,5 m */
    /* W738 Godlike = altes Ass (staerkste gemessene Basis) + die im Spiel belegt positiven Godlike-Bausteine (A/B im selben Gefecht, Ass gegen Ass,
     * eine Seite mit Godlike-Feldern, je 8 Laeufe gespiegelt, LOC_BOT_AI §30): Reaktion 0,05 s framegenau (jitter 0) 5:3, Abschussanteil 56 %;
     * Team/Ziel/Aggression/Deckung 1,0/1,0/1,0/0,7 6:2, 56 %. Zurueck auf Ass-Werte, weil im Spiel schaedlich bzw. ohne Gewinn: Feuerschwelle
     * 0,10/Munition 0,45 und Flanke 0,85 (Gruppe mit Vorhalt/Arm/Streuung 2:6, Schaden/min -21 %; Flanke allein 3:5), Ausweichgruppe mit 1,5 m
     * Reserve, Timing 0,9, p 1,0, Energie 0,45 (4:4, +32 % erhaltene Treffer). Wahrnehmung W735 (Rundumsicht, Aufmerksamkeit nach 1 Treffer, 0,05 s)
     * bleibt. Fair wie alle Stufen. */
    /* W918 Block 12: Ausweich-Timing 0,90 statt 0,73 (Seitenschritt/Chaff knapper vor dem Einschlag, Fenster 0,45-0,8 s statt 0,45-1,4 s). Godlike lag
     * im Spiel nicht vor dem Ass (Leiter Paket an, --seat mirror 2, 24 Partien M00/M01/M10 x 5v5/3v3: 11:13, Schaden 0,98x; ohne Paket ebenso 11:13,
     * 0,94x), die Zaehler waren fast gleich (Treffer 0,99x, genommen 1,04x). Timing allein (Labor loc_bots_ab_evtime=90, gleiche Partien): 16:8,
     * Schaden 1,11x (gepaart 1,14x [1,00-1,30]), Abschuesse 74:70, Schaden des Asses auf Godlike -10 %, von hinten getroffen -48 %; Ersatzwelt
     * 300 Duelle 158:142 -> 177:123. Die W738-Ausweichgruppe (+32 % Treffer) hatte zusaetzlich 1,5 m Reserve, p 1,0 und Energie 0,45 */
    { "Godlike",  0.05,  0.008, 1.00, 0.12, 0.55, 0.20, 0.95, 0.90, 0.30, 0.22, 0.70, 0.70, 1.00, 1.00, 0.9, 5, 2, 0.30,
      BOT_F_ALL & ~(BOT_F_LEADFREE | BOT_F_HUMANDODGE | BOT_F_MARCHARC), 0.85, 1.0, 2.5, 0.0, 0.0, BOT_PI, 1, 0.05, 0.05, 1.00, 1.0, 0.0, 0.0, 1.0, 1.0, 1.0 },
    /* W690 Referenz-Gegner (nur Labor): geuebter Mensch - Reaktion ~0,3 s, Lock+FSS, wenig Munitionsdisziplin, weicht Raketen meist
     * aus (Timing mittel) und tritt nach Treffern zur Seite, kaum Rueckzug, Gang 5, volles Modell ohne Ass-Merkmale */
    { "Reference", 0.30, 0.018, 1.00, 0.06, 0.20, 0.35, 0.75, 0.45, 0.10, 0.12, 0.40, 0.50, 0.80, 1.00, 0.6, 5, 1, 0.20,
      BOT_F_ALL & ~(BOT_F_LEADFREE | BOT_F_TEAM | BOT_F_GEARPULL | BOT_F_MARCHARC), 0.6, 0.0, 2.5, 1.0, 0.0, BOT_VIEW_ACE, 1, 0.3, 0.35, 0.75, 0.5, 0.0, 0.0, 0.0 },
};

const bot_profile *bot_profile_builtin(int level)
{
    if (level < 0 || level >= BOT_PROFILE_COUNT) return 0;
    return &PROFILES[level];
}

/* W738 Staerkeregler: jedes Profilfeld ausser dem Namen steht hier (Selbsttest S64 prueft die Abdeckung des Blocks - ein neues
 * Feld ohne Eintrag faellt dort auf). */
#define PF(k, f) { #f, BOT_PF_##k, (int)offsetof(bot_profile, f) }
static const bot_profile_field PFIELDS[] = {
    PF(DOUBLE, reaction_s), PF(DOUBLE, aim_spread), PF(DOUBLE, turn_frac), PF(DOUBLE, fire_threshold), PF(DOUBLE, ammo_discipline),
    PF(DOUBLE, evade_reaction_s), PF(DOUBLE, evade_prob), PF(DOUBLE, evade_timing), PF(DOUBLE, energy_discipline),
    PF(DOUBLE, retreat_hp), PF(DOUBLE, w_flank), PF(DOUBLE, w_cover), PF(DOUBLE, w_target), PF(DOUBLE, w_aggression), PF(DOUBLE, lead),
    PF(INT, max_gear), PF(INT, model), PF(DOUBLE, eject_hp), PF(FEAT, feat), PF(DOUBLE, arm_track), PF(DOUBLE, w_team),
    PF(DOUBLE, dodge_margin), PF(DOUBLE, jitter), PF(DOUBLE, w_pos),
    PF(DOUBLE, evade_view), PF(INT, aware_hits), PF(DOUBLE, aware_delay_s), /* W735 */
    PF(DOUBLE, chaff_reaction_s), PF(DOUBLE, chaff_prob), /* W738 Chaff je Stufe */
    PF(DOUBLE, w_sit), /* W804 Lagebewusstsein (linear wie die uebrigen Gewichte) */
    PF(DOUBLE, w_hold), /* W809 Stellungstreue (linear) */
    PF(DOUBLE, w_range), /* W810 Kampfentfernung nach Waffe (linear) */
    PF(DOUBLE, w_wsel), /* W815 Waffenwahl nach Messtabelle (linear) */
    PF(DOUBLE, w_escort), /* W918 Block 3: Begleiter schirmt den Einnehmer ab (linear) */
    PF(DOUBLE, w_armface), /* W918 Block 7: Kurs zum Ziel ablenken, damit es im Armbereich bleibt */
};
#undef PF
#define N_PFIELDS ((int)(sizeof PFIELDS / sizeof PFIELDS[0]))

int bot_profile_fields(const bot_profile_field **out)
{
    if (out) *out = PFIELDS;
    return N_PFIELDS;
}

int bot_profile_copy_field(bot_profile *dst, const bot_profile *src, int i)
{
    size_t n;
    if (!dst || !src || i < 0 || i >= N_PFIELDS) return -1;
    n = PFIELDS[i].kind == BOT_PF_DOUBLE ? sizeof(double) : PFIELDS[i].kind == BOT_PF_INT ? sizeof(int) : sizeof(uint32_t);
    memcpy((char *)dst + PFIELDS[i].offset, (const char *)src + PFIELDS[i].offset, n);
    return 0;
}

int bot_profile_power(int power, bot_profile *out)
{
    const bot_profile *a, *b;
    int lo, f, i;
    if (!out) return -1;
    power = power < 0 ? 0 : power > BOT_POWER_MAX ? BOT_POWER_MAX : power;
    lo = power / BOT_POWER_STEP;
    f = power - lo * BOT_POWER_STEP;
    if (!f) { /* Stufenpunkt: genau das eingebaute Profil (auch Fuellbytes - bot_version haengt am Block) */
        *out = PROFILES[lo];
        return 0;
    }
    a = &PROFILES[lo];
    b = &PROFILES[lo + 1];
    *out = *a;
    for (i = 0; i < N_PFIELDS; i++) {
        char *d = (char *)out + PFIELDS[i].offset;
        const char *pa = (const char *)a + PFIELDS[i].offset, *pb = (const char *)b + PFIELDS[i].offset;
        if (PFIELDS[i].kind == BOT_PF_DOUBLE) {
            double va, vb, v;
            memcpy(&va, pa, sizeof va);
            memcpy(&vb, pb, sizeof vb);
            v = va + (vb - va) * ((double)f / (double)BOT_POWER_STEP); /* monoton in f; f = 0 ist oben abgefangen */
            memcpy(d, &v, sizeof v);
        } else if (2 * f >= BOT_POWER_STEP) { /* Stufenmerkmal ab der Intervallmitte von der oberen Stufe */
            memcpy(d, pb, PFIELDS[i].kind == BOT_PF_INT ? sizeof(int) : sizeof(uint32_t));
        }
    }
    memset(out->name, 0, sizeof out->name); /* "<untere Stufe>+<f>", z. B. "Veteran+50" (Name hoechstens 9 Zeichen + "+NN") */
    for (i = 0; a->name[i] && i < (int)sizeof out->name - 4; i++) out->name[i] = a->name[i];
    out->name[i++] = '+';
    if (f >= 10) out->name[i++] = (char)('0' + f / 10);
    out->name[i] = (char)('0' + f % 10);
    return 0;
}

/* W690: Querweg-Tabelle fuer einen Seitenschritt mit konstantem Quertempo, der beim Loslassen endet (Ersatzwelt): nach der
 * Vorbereitung je gehaltenem Tick dodge_speed x Tick, hoechstens dodge_ticks Ticks; kein Nachlauf */
void bot_dodge_table_linear(bot_vehicle_model *vm)
{
    int h;
    for (h = 0; h <= BOT_DODGE_HMAX; h++) {
        int mv = h - vm->dodge_prep_ticks;
        mv = mv < 0 ? 0 : (mv > vm->dodge_ticks ? vm->dodge_ticks : mv);
        vm->dodge_lat[h] = vm->dodge_speed * BOT_TICK_S * mv;
    }
    vm->dodge_coast = 1.0;
    vm->dodge_end_max = vm->dodge_prep_ticks + vm->dodge_ticks;
}

void bot_vehicle_model_defaults(bot_vehicle_model *vm)
{
    memset(vm, 0, sizeof(*vm));
    vm->pedal_max = 255;
    vm->pedal_dead = 12;
    vm->gear_speed[0] = -0.25; /* R */
    vm->gear_speed[1] = 0.0;   /* N */
    vm->gear_speed[2] = 0.20;
    vm->gear_speed[3] = 0.40;
    vm->gear_speed[4] = 0.60;
    vm->gear_speed[5] = 0.80;
    vm->gear_speed[6] = 1.00;
    vm->lever_max = 127;
    vm->lever_dead = 25.6;               /* FUN_0001B0A0 */
    vm->turn_full = 1.0;
    vm->aim_x_per_unit = 0.01636246219277382; /* loc_aim_law: Betrag belegt, Vorzeichen misst W660 */
    vm->aim_y_per_unit = 0.006135923322290182;
    vm->aim_gain_x = 0.23873241245746613;
    vm->aim_gain_y = 0.6366197466850281;
    vm->arm_pitch_rate = 0.05235987901687622;
    vm->dodge_prep_ticks = 6;
    vm->dodge_ticks = 12;
    vm->dodge_speed = 22.0;
    vm->dodge_reserve_min = 0.40;        /* KENTEUSH29 §5 */
    vm->dodge_cost_tick = 0.5;
    bot_dodge_table_linear(vm);          /* W690: Ersatzwelt - Querweg waechst nur, solange das Pedal gehalten wird */
    vm->weapon_switch_ticks = 30;
    vm->reload_ticks = 60;
    vm->lock_range = 1500.0;
    vm->lock_cone = 0.35;
    vm->lock_lead = 0.0;
    vm->weapon_height = 14.0;
    vm->target_height = 9.0;
    vm->view_range = 3000.0;
    vm->hatch_ticks = 3;
    vm->turn_sign = 1.0;                 /* Ersatzwelt; LoC: -1 (LOC_BOT §5.1) */
    vm->water_gear_max = 5;              /* Ersatzwelt ohne Gangwirkung; LoC: 3 (W663) */
    vm->steep_slope = 0.35;
    vm->steep_gear_max = 5;
    vm->deep_depth = 999.0;
    vm->deep_gear_max = 5;
    vm->bal_v0 = vm->bal_v1 = 0.0;       /* W702: Ersatzwelt ohne Kippen (S42 schaltet das Kippmodell und die Regel zu); LoC: 12/20/0,22 */
    vm->bal_lever_hi = 1.0;
    vm->g5_up = 0.55;                    /* W662-Regel (Ersatzwelt ohne Gangwirkung); LoC: BOT_LOC_G5_UP/DOWN (W732 Gangprobe) */
    vm->g5_down = 0.45;
    vm->gear_stage = 0;                  /* W734: Ersatzwelt ohne Gangwirkung (S61 schaltet Gangmodell und Regel zu); LoC: 1 */
    vm->stage_up = 0.80;
    vm->stage_down = 0.60;
}

int bot_mission_init(bot_map *map, uint32_t seed)
{
    if (!map) return -1;
    map->ready = 0;
    map->seed = seed;
    if (map->n_weapons < 0 || map->n_weapons > BOT_MAX_WEAPONS) return -2;
    if (map->n_vts < 0 || map->n_vts > BOT_MAX_VT_TYPES) return -3;
    if (map->n_buildings < 0 || map->n_buildings > BOT_MAX_BUILDINGS) return -4;
    if (map->n_goals < 0 || map->n_goals > BOT_MAX_GOALS) return -5;
    if ((map->valid & BOT_M_HEIGHT) && (map->hw < 2 || map->hh < 2 || map->hw > BOT_HMAX || map->hh > BOT_HMAX || map->h_cell <= 0.0))
        return -6;
    if (!(map->valid & BOT_M_VMODEL)) bot_vehicle_model_defaults(&map->vm);
    bot_caps_compute(map);
    bot_fine_build(map); /* W696: vor dem Grobraster (Freiraum entscheidet, ob ein bebautes Feld gesperrt ist) */
    bot_nav_build(map);
    map->ready = 1;
    return 0;
}

int bot_init(bot_state *s, const bot_map *map, int platz, int side, const bot_profile *prof, int vt_type,
             uint32_t seed)
{
    int i;
    if (!s || !map || !map->ready || !prof || platz < 0 || platz >= BOT_MAX_VT || vt_type < 0 || vt_type >= map->n_vts)
        return -1;
    memset(s, 0, sizeof(*s));
    s->magic = BOT_MAGIC;
    s->version = BOT_STATE_VERSION;
    s->platz = platz;
    s->yield_since = -1;
    s->turn_since = -1;
    s->park_since = -1;
    s->park_block = -1;
    s->pk_t0 = s->pk_t1 = -1; /* W734 */
    s->aw_hp = -1.0; /* W735: LP noch unbekannt */
    s->sit_int = BOT_INT_IDLE; /* W804 */
    s->sit_ret_t0 = s->sit_eng2 = -1000000;
    s->side = side;
    s->vt_type = vt_type;
    s->seed = seed;
    s->prof = *prof;
    s->last_tick = -1000000;
    bot_cmd_clear(&s->last_cmd);
    s->target = -1;
    s->team_focus = -1; /* W691 */
    s->wsel_tick[0] = s->wsel_tick[1] = -1000;
    s->nolock_since = s->nolock_tgt = -1; /* W717 */
    s->ws_hold_t0 = s->ws_hold_tgt = -1; /* W815 */
    s->ws_hold_last = s->ws_rel_t = -1000000;
    s->wreck_since = -1;
    s->life_t0 = s->life_base = s->rsp_sb_t0 = s->rsp_hold_until = -1; /* W727 */
    s->ord_leader = s->ord_tgt = s->ord_tick = s->ord_seen = s->ord_far_since = -1; /* W731 */
    for (i = 0; i < BOT_MAX_VT; i++) s->dodge_seen[i] = -100000;
    s->leash = 1.0;
    s->intent = BOT_INT_IDLE;
    s->goal_face = 99.0;
    s->want_main = -1;
    s->want_sub = -1;
    s->next_sense = platz % 5;
    s->next_tactic = platz % 10;
    s->path_tick = -1000;
    s->ap_run = -1; /* W814 Kennzahl */
    s->ap_t1 = -1;
    for (i = 0; i < BOT_MAX_VT; i++) {
        s->last_seen_tick[i] = -1000000;
        s->obs_weapon[i] = BOT_NONE;
    }
    for (i = 0; i < BOT_WSLOTS; i++) s->prev_rounds[i] = 0.0;
    return 0;
}

/* W732 Kennzahl (nur Zaehler): Marsch = Cockpit laeuft, noch kein Kontakt in diesem Leben. Gang, Grund unter dem 5. Gang, Grund der
 * Navigation fuer gedrosseltes Tempo, Absicht, Tempo, Fahrweg. Weg/Luftlinie schliesst bot_fire_decide beim ersten Kontakt ab. */
static void bot_march_count(bot_ctx *c)
{
    bot_state *s = c->s;
    bot_counters *k = &s->ctr;
    double vmax = c->me->v_max;
    k->mar_ticks++;
    k->mar_gear[c->gear_out < 0 ? 0 : c->gear_out == 0 ? 6 : c->gear_out]++;
    if (c->gear_why >= 0 && c->gear_why < BOT_GW_N) k->mar_gwhy[c->gear_why]++;
    if (c->want_speed < 0.9 * vmax && c->nav_why >= 0 && c->nav_why < BOT_NW_N) k->mar_nwhy[c->nav_why]++;
    if (c->speed < 3.0) k->mar_slow++;
    if (s->unstuck_phase) k->mar_unstuck++;
    if (s->intent >= 0 && s->intent < BOT_INT_COUNT) k->mar_int[s->intent]++;
    k->mar_v10 += (uint32_t)(c->speed * 10.0 + 0.5);
    s->mar_path += c->speed * BOT_TICK_S;
    if (bot_hypot2(c->own->pos.x - s->run_x, c->own->pos.z - s->run_z) < 200.0) { /* Ausruecken */
        k->mar_xticks++;
        if (c->speed < 1.0) k->mar_xstand++;
        if (c->nav_why >= 0 && c->nav_why < BOT_NW_N) k->mar_xnw[c->want_speed < 0.9 * vmax ? c->nav_why : BOT_NW_FREE]++;
    }
    if (c->gear_out == 4 && c->want_speed >= 0.9 * vmax && c->gear_why != BOT_GW_FINE && c->gear_why != BOT_GW_BUILD) k->mar_lowg++;
    { /* W814 Anfahrt: Phase U (noch kein Ziel) / K (Ziel bekannt) */
        int g = c->gear_out < 0 ? 0 : c->gear_out == 0 ? 6 : c->gear_out;
        uint32_t v10 = (uint32_t)(c->speed * 10.0 + 0.5);
        if (s->ap_run != s->run_since) { s->ap_run = s->run_since; s->ap_t1 = -1; }
        if (c->has_target && s->ap_t1 < 0) {
            s->ap_t1 = (int)c->tick;
            k->ap_k_n++;
            k->ap_k_dsum += (uint32_t)(c->tdist + 0.5);
            k->ap_k_tsum += (uint32_t)(c->tick - s->run_since);
        }
        if (s->ap_t1 < 0) {
            k->ap_u_ticks++;
            k->ap_u_gear[g]++;
            k->ap_u_v10 += v10;
            if (c->gear_why >= 0 && c->gear_why < BOT_GW_N) k->ap_u_gw[c->gear_why]++;
            if (c->want_speed < 0.9 * vmax && c->nav_why >= 0 && c->nav_why < BOT_NW_N) k->ap_u_nw[c->nav_why]++;
            if (s->intent == BOT_INT_SEARCH && s->leash < 0.999) k->ap_u_leash++;
            if (s->intent >= 0 && s->intent < BOT_INT_COUNT) k->ap_u_int[s->intent]++;
        } else {
            k->ap_k_ticks++;
            k->ap_k_gear[g]++;
            k->ap_k_v10 += v10;
            if (c->gear_why >= 0 && c->gear_why < BOT_GW_N) k->ap_k_gw[c->gear_why]++;
            if (c->want_speed < 0.9 * vmax && c->nav_why >= 0 && c->nav_why < BOT_NW_N) k->ap_k_nw[c->nav_why]++;
        }
    }
}

/* W806 Kennzahl (nur Zaehler): Tempo und Gang im Gefecht je Bewegungsart; Wende nach dem Loslaufen (erstes Leben / Neustart) */
static void bot_tempo_count(bot_ctx *c)
{
    bot_state *s = c->s;
    bot_counters *k = &s->ctr;
    int ph = k->rsp_lives > 1 ? 1 : 0;
    /* Kursfehler zum Fahrbefehl wie im Fahrer: im Stand mit Ausrichtung (want_face, z. B. Drehen im Stand vor einer Kurve) zu dieser, sonst zum Kurs */
    double e = fabs(bot_wrap((fabs(c->want_speed) < 0.3 && c->want_face < 9.0 ? c->want_face : c->want_heading) - c->own->hull_yaw));
    int drive = fabs(c->want_speed) >= 0.3 || c->want_face < 9.0;
    if (s->rs_run != s->run_since) { s->rs_run = s->run_since; s->rs_st = 0; s->rs_t1 = -1; }
    if (!(s->rs_st & 1) && drive) { /* erster Fahrbefehl (Fahrt oder Ausrichten) nach dem Loslaufen */
        s->rs_st |= 1;
        s->rs_t1 = (int)c->tick;
        k->rs_n[ph]++;
        k->rs_e100[ph] += (uint32_t)(e * 100.0 + 0.5);
    }
    if ((s->rs_st & 3) == 1 && drive && e < 0.6) { s->rs_st |= 2; k->rs_turn[ph] += (uint32_t)(c->tick - s->rs_t1); }
    if (!(s->rs_st & 4)) {
        if (bot_hypot2(c->own->pos.x - s->run_x, c->own->pos.z - s->run_z) >= 200.0) {
            s->rs_st |= 4;
            k->rs_x[ph] += (uint32_t)(c->tick - s->run_since);
            k->rs_xn[ph]++;
        } else if (drive && c->speed < 1.0 && e > 0.6)
            k->rs_spin[ph]++;
    }
    if (c->has_target && c->t_seen && c->tdist <= bot_direct_rmax(c)) {
        int g = c->gear_out < 0 ? 0 : c->gear_out == 0 ? 6 : c->gear_out, mv = c->mv_kind;
        uint32_t v10 = (uint32_t)(c->speed * 10.0 + 0.5);
        if (c->dodge || s->thr_speed_until > c->tick || s->steer_until > c->tick) mv = BOT_MV_EVADE;
        else if (fabs(c->want_speed) < 0.3) mv = BOT_MV_HOLD;
        k->cb_ticks++;
        k->cb_gear[g]++;
        k->cb_v10 += v10;
        if (c->speed < 3.0) k->cb_slow++;
        k->cb_mv[mv]++;
        k->cb_mv_v10[mv] += v10;
        if (g == 6 || g == 1 || g == 2) k->cb_mv_low[mv]++;
        if (mv == BOT_MV_MOVE || mv == BOT_MV_ORBIT) { /* Ursachen beim Fahren im Gefecht */
            k->cb_mo++;
            if (c->want_speed < 0.9 * c->me->v_max && c->nav_why >= 0 && c->nav_why < BOT_NW_N) k->cb_nw[c->nav_why]++;
            if (c->gear_why >= 0 && c->gear_why < BOT_GW_N) k->cb_gw[c->gear_why]++;
            if (c->want_speed > 0.3 && fabs(bot_wrap(c->want_heading - c->own->hull_yaw)) > 0.6) k->cb_turn++;
        }
    }
}

int bot_lab_duel_hold; /* W918 Block 9 DIAG (bot_api.h) */

/* W918 Block 9 DIAG Gefechtslabor: Anfahrt ohne Gefecht - volle Fahrt auf den naechsten lebenden Gegner (kein Feuer, kein Zielen, kein Ausweichen) */
static void lab_duel_approach(bot_ctx *c, bot_cmd *out)
{
    const bot_world *w = c->w;
    bot_vec3 goal = c->own->pos;
    double best = 1e18;
    int i;
    for (i = 0; i < BOT_MAX_VT; i++) {
        const bot_vt *v = &w->vt[i];
        double d;
        if (!v->present || !v->alive || v->side == c->s->side || v->side < 0 || v->side > 1) continue;
        d = dist2d(c->own->pos, v->pos);
        if (d < best) { best = d; goal = v->pos; }
    }
    if (best < 1e17) bot_nav_steer(c, goal, c->me->v_max, 30.0);
    bot_pilot_drive(c, out);
}

int bot_think(bot_state *s, const bot_world *w, const bot_map *map, int64_t tick, bot_cmd *out)
{
    bot_ctx c;
    int run;
    if (!out) return -1;
    if (!s || s->magic != BOT_MAGIC || !w || !map || !map->ready) { bot_cmd_clear(out); return -1; }
    if (tick == s->last_tick) { *out = s->last_cmd; return 0; } /* Entnahme wiederholt (Stau) */
    memset(&c, 0, sizeof(c));
    c.s = s;
    c.w = w;
    c.m = map;
    c.tick = tick;
    c.own = &w->own;
    c.me = &map->vcaps[s->vt_type];
    c.speed = bot_hypot2(w->own.vel.x, w->own.vel.z);
    c.want_face = 99.0;
    c.convoy = -1;
    c.want_heading = w->own.hull_yaw;
    bot_cmd_clear(out);
    s->ctr.ticks++;
    if (s->mission_time0 <= 0.0 && (w->valid & BOT_W_TIME) && w->time_left > 0.0) s->mission_time0 = w->time_left;
    if (s->ctr.ticks == 1) { /* Bestand als Ausgang der Schusserkennung */
        int k;
        for (k = 0; k < BOT_WSLOTS; k++) s->prev_rounds[k] = (double)bot_slot_rounds(&w->own.slot[k], map);
    }
    bot_sense_update(&c);
    bot_respawn_track(&c); /* W727: Leben/frueher Tod (vor dem Ausstieg, s->last_tick ist noch der vorige Tick) */
    if ((w->valid & BOT_W_OWN_WRECK) && w->own.wreck) { /* W691: VT zerstoert - nur noch der Ausstieg */
        bot_eject_wreck(&c, out);
        s->last_tick = tick;
        s->last_cmd = *out;
        return 0;
    }
    s->wreck_since = -1;
    run = bot_pilot_startup(&c, out) && (!(w->valid & BOT_W_OWN_HP) || w->own.hp > 0.0);
    if (run && bot_lab_duel_hold) /* W918 Block 9 DIAG (nur Labor) */
        lab_duel_approach(&c, out);
    else if (run) {
        bot_tactic_update(&c);
        bot_fire_select(&c);
        bot_tactic_move(&c);
        bot_melee_update(&c); /* W805: Nahkampf - Anfahrt/Abstand und Waffenwahl nach der Absicht, vor dem Ausweichen */
        bot_evade_update(&c);
        bot_fire_decide(&c);
        bot_manip_update(&c); /* W890: Greif-Anfahrt (Holer am Container) */
        bot_wsel_tick(&c); /* W815: Chaff am Gegner wahrnehmen, Zaehler Waffenwahl */
        bot_comm_count(&c); /* W731 */
        bot_nav_stuck_check(&c, c.want_speed > 1.0 && !c.dodge);
        /* W696 Kennzahlen (nur Zaehler): Zeit nach dem ersten Kontakt, Drehen auf der Stelle, Pendeln zwischen Bewegungszielen */
        if (s->first_contact >= 0) s->ctr.post_contact++;
        if (c.want_speed > 2.0 && c.speed < 1.5 && !c.dodge && !s->unstuck_phase &&
            fabs(bot_wrap(c.want_heading - w->own.hull_yaw)) > 0.6)
            s->ctr.spin++;
        if (dist2d(s->goal, s->g_prev) > 120.0) {
            if (dist2d(s->goal, s->g_prev2) < 60.0 && tick - s->g_jump_tick < 100) s->ctr.goal_osc++;
            s->g_prev2 = s->g_prev;
            s->g_prev = s->goal;
            s->g_jump_tick = (int)tick;
        }
        bot_pilot_drive(&c, out);
        if (s->first_contact < 0) bot_march_count(&c); /* W732 Kennzahl: Marsch bis zum ersten Kontakt */
        bot_tempo_count(&c); /* W806 Kennzahl */
        bot_pilot_aim(&c, out);
        bot_pilot_weapons(&c, out);
        bot_ammo_reload(&c, out);
        bot_manip_cmd(&c, out); /* W890: Manipulator (nach den Waffen: sperrt die Hauptwaffe im Betrieb) */
        if ((w->valid & BOT_W_OWN_FIRE) && w->own.on_fire) bot_cmd_set_button(out, BOT_BTN_EXTINGUISH, (int)(tick & 1));
        bot_eject_alive(&c, out); /* W691: Ausstieg vor der Zerstoerung nur mit Nutzen */
    }
    s->last_tick = tick;
    s->last_cmd = *out;
    return 0;
}

int bot_pick_vt(int archetype, const bot_map *map, const bot_profile *prof, uint32_t seed, int platz)
{
    return bot_pick_vt_mask(archetype, map, prof, seed, platz, ~(uint64_t)0);
}

int bot_pick_vt_mask(int archetype, const bot_map *map, const bot_profile *prof, uint32_t seed, int platz,
                     uint64_t allow)
{
    int i, n = 0, pick;
    int cand[BOT_MAX_VT_TYPES];
    (void)prof;
    if (!map || !map->ready) return -1;
    for (i = 0; i < map->n_vts; i++) {
        if (map->vt[i].hp <= 0.0 || !((allow >> i) & 1u)) continue;
        if ((map->vt[i].valid & BOT_VD_ALLOWED) && !map->vt[i].allowed) continue; /* ohne Waffenliste nicht spielbar */
        if (archetype >= 0 && map->vcaps[i].archetype != archetype) continue;
        cand[n++] = i;
    }
    if (n == 0) {
        if (archetype >= 0) return bot_pick_vt_mask(-1, map, prof, seed, platz, allow);
        return -1;
    }
    pick = (int)(bot_rand(seed, 0, platz, BR_PICK) % (uint32_t)n);
    return cand[pick];
}

/* W662: Wunsch-Gefechtsdistanz je Archetyp (Prior, m); das Verhalten entsteht danach aus dem Gefechtsmodell */
static double loadout_range(int at)
{
    switch (at) {
    case BOT_AT_SCOUT: case BOT_AT_LIGHT: return 320.0;
    case BOT_AT_MELEE: return 150.0;
    case BOT_AT_ASSAULT: return 450.0;
    case BOT_AT_SNIPER: return 1400.0;
    case BOT_AT_SUPPORT: case BOT_AT_FORTRESS: return 900.0;
    default: return 600.0;
    }
}

static double loadout_score(const bot_map *m, int at, int w, int is_sub, double want_r)
{
    const bot_weapon_caps *wc = &m->wcaps[w];
    double sc, dr;
    if (!bot_wcaps_firable(wc) || m->weapon[w].is_sub != is_sub) return -1.0; /* W803: nur Waffen, die die KI abfeuern kann */
    if (wc->cls == BOT_WC_MARKER || wc->cls == BOT_WC_CHAFF) return -1.0;
    if (at != BOT_AT_MELEE && (wc->melee || wc->cls == BOT_WC_FLAME || wc->cls == BOT_WC_MINE)) return -1.0;
    if (wc->needs_still && at != BOT_AT_FORTRESS && at != BOT_AT_ASSAULT) return -1.0;
    dr = (wc->r_eff - want_r) / bmax(want_r, 100.0);
    sc = bmax(wc->dps, 1.0) * (1.0 / (1.0 + dr * dr)) * (0.6 + 0.4 * bclamp(wc->ammo_total / 40.0, 0.0, 1.0));
    if (at == BOT_AT_SNIPER && wc->cls == BOT_WC_SNIPER) sc *= 4.0;
    if ((at == BOT_AT_SUPPORT || at == BOT_AT_FORTRESS) && (wc->indirect || wc->cls == BOT_WC_MLR)) sc *= 4.0;
    if ((at == BOT_AT_LIGHT || at == BOT_AT_SCOUT) && (wc->cls == BOT_WC_MG || wc->cls == BOT_WC_ASSAULT)) sc *= 1.6;
    if ((at == BOT_AT_LIGHT || at == BOT_AT_SCOUT || at == BOT_AT_ASSAULT) &&
        (wc->cls == BOT_WC_GUIDED || wc->cls == BOT_WC_ROCKET))
        sc *= 1.4;
    if (at == BOT_AT_MELEE && (wc->melee || wc->cls == BOT_WC_FLAME)) sc *= 3.0;
    if (at != BOT_AT_SNIPER && wc->cls == BOT_WC_SNIPER) sc *= 0.3; /* Fernrohr-Zwang passt nur zur Stellung */
    if (at != BOT_AT_SUPPORT && at != BOT_AT_FORTRESS && wc->indirect) sc *= 0.3;
    return sc;
}

int bot_wcaps_firable(const bot_weapon_caps *wc)
{
    return wc && wc->usable && wc->ammo_total > 0.0;
}

int bot_pick_loadout(const bot_map *map, int vt_type, const bot_profile *prof, uint32_t seed, int platz, int n_main,
                     int n_sub, uint16_t out[BOT_WSLOTS])
{
    int k, blk, n = 0, at, fx;
    const bot_vt_data *vd;
    (void)prof;
    for (k = 0; k < BOT_WSLOTS; k++) out[k] = BOT_NONE;
    if (!map || !map->ready || vt_type < 0 || vt_type >= map->n_vts) return 0;
    vd = &map->vt[vt_type];
    at = map->vcaps[vt_type].archetype;
    fx = (vd->valid & BOT_VD_FIXED) != 0;
    n_main = iclamp(n_main, 1, 3);
    n_sub = iclamp(n_sub, 0, 3);
    if (fx) /* W803: feste Waffen in ihrem Slot (Spielregel), zaehlen fuer n_main/n_sub mit */
        for (k = 0; k < BOT_WSLOTS; k++) out[k] = vd->fixed[k];
    for (blk = 0; blk < 2; blk++) {
        int lim = blk ? n_sub : n_main, used = 0, s;
        double want = loadout_range(at);
        for (s = blk * 3; s < blk * 3 + 3; s++) used += out[s] != BOT_NONE;
        for (k = blk * 3; k < blk * 3 + 3 && used < lim; k++) {
            int w, best = -1, prev_cls = -1, j;
            double bs = 0.0;
            if (out[k] != BOT_NONE) continue; /* fester Slot */
            for (j = k - 1; j >= blk * 3; j--)
                if (out[j] != BOT_NONE && !(fx && vd->fixed[j] != BOT_NONE)) { prev_cls = map->wcaps[out[j]].cls; break; }
            for (w = 0; w < map->n_weapons && w < 64; w++) {
                double sc;
                int dup = 0;
                if (fx ? !((vd->pick >> w) & 1u) : ((vd->valid & BOT_VD_ALLOWED) && !((vd->allowed >> w) & 1u))) continue;
                for (j = blk * 3; j < blk * 3 + 3; j++)
                    if (out[j] == (uint16_t)w) dup = 1;
                if (dup) continue;
                sc = loadout_score(map, at, w, blk, want);
                if (sc <= 0.0) continue;
                if (map->wcaps[w].cls == prev_cls) sc *= 0.35; /* Zweitwaffe ergaenzt die erste */
                sc *= 1.0 + 0.10 * bot_rand01(seed, w, platz, BR_LOADOUT + 16u * (uint32_t)(blk * 3 + used)); /* Vielfalt */
                if (sc > bs) { bs = sc; best = w; }
            }
            if (best < 0) break;
            out[k] = (uint16_t)best;
            used++;
            n++;
            /* Zweitwaffe fuer eine andere Distanz (Sniper -> Nahbereich, Nahbereich -> etwas weiter) */
            want = map->wcaps[best].r_eff > 900.0 ? 400.0 : bmax(want, map->wcaps[best].r_eff * 1.6);
        }
    }
    return n;
}

uint32_t bot_version(const bot_profile *prof)
{
    uint32_t h = 2166136261u;
    const uint8_t *b = (const uint8_t *)prof;
    size_t i;
    h ^= BOT_API_VERSION;
    h *= 16777619u;
    h ^= BOT_STATE_VERSION;
    h *= 16777619u;
    for (i = 0; prof && i < sizeof(*prof); i++) {
        h ^= b[i];
        h *= 16777619u;
    }
    return h;
}
