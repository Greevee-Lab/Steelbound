/* bot_scen806.h - W806 BOT-TEMPO: S71 rueckwaerts zur nahen Stellung (W719) auch, wenn der Kurs eine Wende im Stand verlangt (BOT_F_REVSTAND).
 * Mit Hindernisraster (im Spiel immer) verlangt corner_cap fuer einen Kurs ueber 90 Grad Drehen im Stand (Fahrwunsch 0, Ausrichten) - dort stieg
 * face_in_contact (W719) aus: der VT drehte dem Ziel den Ruecken zu (Spiel vorher: rueckwaerts 0-1 % der Gefechts-Ticks, Turnier W806 base).
 * Nachbau wie S53 (Scharfschuetze 700 m vor dem Ziel, Rumpf zum Ziel, die Stellung liegt dahinter), hier mit Hindernisraster ohne Gebaeude. */

typedef struct { int rev, off_arm, moving, shots; uint32_t hash; } s71_face;

/* snap_at > 0: Schnappschuss nach so vielen Ticks der Messphase, danach Rueckspielen (Satz-Hash gleich, sonst Hash verfaelscht) */
static s71_face s71_face_run(const bot_profile *prof, int snap_at)
{
    bot_map *m = new_map();
    sim_world *w, *snap = NULL;
    s71_face r;
    int t, t0;
    memset(&r, 0, sizeof r);
    sim_occ_from_buildings(m);
    bot_mission_init(m, 53);
    w = new_world(m, 5320u + 700u, 600.0);
    sim_add(w, 0, 0, ST_SNIPER, SIM_CTL_BOT, prof, 0.0, 0.0, 0.0);
    sim_add(w, 5, 1, ST_MEDIUM, SIM_CTL_IDLE, 0, 0.0, 700.0, BOT_PI);
    sim_loadout(w, 0, SW_SNIPER, -1, -1, -1);
    sim_loadout(w, 5, SW_CANNON, -1, -1, -1);
    w->vt[5].slot[0].mag = w->vt[5].slot[0].reserve = 0;
    w->vt[5].hp = w->vt[5].hp_max = 1e9;
    w->vt[0].hp = w->vt[0].hp_max = 1e9;
    for (t0 = 0; t0 < 20 * 90 && w->bot[0].start_phase != 8; t0++) sim_step(w);
    for (t = 0; t < 20 * 40; t++) {
        double tb = bot_atan2(w->vt[5].x - w->vt[0].x, w->vt[5].z - w->vt[0].z);
        int before = w->vt[0].shots;
        if (snap_at > 0 && t == snap_at) { snap = (sim_world *)malloc(sizeof *w); memcpy(snap, w, sizeof *w); }
        sim_step(w);
        if (fabs(w->vt[0].speed) > 1.0) {
            r.moving++;
            r.off_arm += fabs(bot_wrap(tb - w->vt[0].yaw)) > m->vcaps[ST_SNIPER].arm_range;
        }
        r.shots += w->vt[0].shots > before;
    }
    r.rev = (int)w->bot[0].ctr.face_rev;
    r.hash = w->hash;
    if (snap) {
        memcpy(w, snap, sizeof *w);
        for (t = snap_at; t < 20 * 40; t++) sim_step(w);
        if (w->hash != r.hash) r.hash ^= 0xDEADu;
        free(snap);
    }
    free(w);
    free(m);
    return r;
}

static void s71_revstand(void)
{
    static const char *nm[4] = { "Rekrut", "Veteran", "Ass", "Godlike" };
    int p;
    s71_face d1, d2, ref;
    memset(&ref, 0, sizeof ref);
    /* A. Ass/Godlike: rueckwaerts zur Stellung, das Ziel bleibt im Armbereich; ohne Merkmal wie bisher (0 Ticks rueckwaerts) */
    for (p = 0; p < 4; p++) {
        bot_profile q = *P(p);
        s71_face a, b;
        q.feat &= ~BOT_F_REVSTAND;
        a = s71_face_run(P(p), 0);
        b = s71_face_run(&q, 0);
        if (p == 2) ref = a;
        printf("  S71 %s rueckwaerts zur Stellung (Raster): %d Ticks, in Fahrt %d davon Ziel ausserhalb des Arms %d, %d Schuss - ohne Merkmal: %d Ticks, %d/%d, %d Schuss\n",
               nm[p], a.rev, a.moving, a.off_arm, a.shots, b.rev, b.moving, b.off_arm, b.shots);
        if (p >= 2)
            CHECK(a.rev > 20 && a.off_arm * 10 <= a.moving && a.shots >= b.shots && b.rev == 0, "S71A %s rueckwaerts %d Ticks (ohne %d), Ziel im Arm (%d/%d), Schuesse %d/%d",
                  nm[p], a.rev, b.rev, a.off_arm, a.moving, a.shots, b.shots);
        else /* B. Stufe: Rekrut (Gefechtsmodell 0) und Veteran wie bisher, bitgleich */
            CHECK(a.hash == b.hash && a.rev == b.rev, "S71B %s wie bisher (%d/%d Ticks, %08X/%08X)", nm[p], a.rev, b.rev, a.hash, b.hash);
    }
    /* C. Determinismus: zweiter Lauf gleich, Rueckspielen ab Schnappschuss (vor und waehrend der Rueckwaertsfahrt) gleich */
    d1 = s71_face_run(P(2), 20 * 5);
    d2 = s71_face_run(P(2), 20 * 15);
    CHECK(d1.hash == ref.hash && d2.hash == ref.hash, "S71C Determinismus/Schnappschuss %08X / %08X / %08X", ref.hash, d1.hash, d2.hash);
}
