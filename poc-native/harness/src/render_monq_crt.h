/* render_monq_crt.h - W646 MONQ-CLEAR / W664 MONQ-CLEAR2: Regeln der Stufen monitor_quality fuer die Monitore beider
 * Spiele, ohne Globals, damit render_selftest sie pruefen kann (render_monq.c wendet sie an, render_psgen.c zeichnet).
 *
 * Klare Bildroehre (Stufe 4) beim Zeichnen eines Monitor-RTs in den Backbuffer (Combiner-Draw des Shading-Pfads,
 * Stufe 0 = Monitor-RT des Spiels; SB Hauptmonitor/FRONT VIEW, LoC Hauptmonitor/Lock-On-Kamera): Verkleinerung mit
 * 4 Abtastungen im Pixel-Fussabdruck (PS rq_crt4), dann ggf. das Schaerfen des Welt-RTs (LoC: der Hauptmonitor ist
 * zugleich Welt-RT, world_sharpen wirkt dort beim Zeichnen), zuletzt ein sehr feines Roehrenmuster in Bildschirmpixeln
 * (PS rq_crtm: jede 2. Zeile MONQ_CRT_SCAN dunkler, Lochmaske MONQ_CRT_MASK je 3 Spalten), Helligkeit im Mittel
 * unveraendert.
 * LoC-Monitor-Komposition (W664; Spiel-PS T0*T1.a + T1*(1-T1.a) + T2 + C0*T3, W459): Stufe 0 = das Monitor-RT selbst
 * (Welt), Stufe 1 = Weichbild mit Tiefen-/Fokusmaske im Alpha, Stufe 2 = Bloom, Stufe 3 = Korn. world_focus wirkt
 * dort wie in der SB-Komposition auf die Maske (Richtung 1 = scharf), das Korn der Stufen 2/4 (wie monitor_grain bei
 * SB, der Regler ist in LoC gesperrt) daempft die Schwankung von Stufe 3 um ihren Mittelwert (MONQ_GRAIN_BIT, Faktor
 * in sfx2.x, PS rq_grain; das LoC-Korn ist additiv, der Mittelwert = Helligkeitsanteil bleibt). ASCII only. */
#ifndef RENDER_MONQ_CRT_H
#define RENDER_MONQ_CRT_H

#define MONQ_CRT_SCAN 0.14f        /* jede zweite Bildschirmzeile 14 % dunkler (vor dem Helligkeitsausgleich) */
#define MONQ_CRT_MASK 0.05f        /* Lochmaske: je Spalte ein Farbkanal +5 %, die anderen -2,5 % */
#define MONQ_CRT_BIT 0x10000000u   /* sfx0.x: Stufe 0 = Monitor-RT, klare Bildroehre (PS rq_crt4/rq_crtm) */
#define MONQ_GRAIN_BIT 0x20000000u /* sfx0.x: W664 LoC-Komposition, Korn (Stufe 3) um den Mittelwert * sfx2.x */
#define MONQ_CRT_BUSY 0x30200u     /* sfx0.x-Bits, die sfx2.x/y selbst belegen (0x200 Welt mit Nebel, 0x10000/0x20000 Bloom-Ziel) */

/* Korn-Obergrenze der Stufe in Prozent (100 = Original): 2 halb, 4 klare Bildroehre 30 %, sonst unveraendert.
 * SB deckelt damit monitor_grain, LoC das Korn der Monitor-Komposition. */
static int monq_grain_cap(int q, int q_clear)
{
    return q == 2 ? 50 : q == q_clear ? 30 : 100;
}

/* 1 = Draw bekommt die klare Bildroehre. tgt = Ziel-RT (< 0 = Backbuffer), active = wirksame Stufe monitor_quality
 * (Startwert), q_clear = Wert der Stufe, vr = VR an, srv0 = Stufe 0 hat eine Textur, kind = Monitor-RT-Art (0 Haupt,
 * 1 FRONT VIEW bzw. LoC Lock-On-Kamera, 2 Radar, -1 keins), flags = bisherige sfx0.x-Bits des Draws.
 * W664: beide Spiele (vorher nur SB). */
static int monq_crt_want(int tgt, int active, int q_clear, int vr, int srv0, int kind, unsigned flags)
{
    if (tgt >= 0 || active != q_clear || vr || !srv0 || (flags & MONQ_CRT_BUSY)) { return 0; }
    return kind == 0 || kind == 1;
}

/* W664: 1 = LoC-Monitor-Komposition (Ziel = Monitor-RT, Stufe 0 liest dasselbe RT, Stufen 1 und 3 belegt).
 * st0_slot = RT-Slot der Stufe-0-Textur (< 0 = kein RT), kind wie oben. */
static int monq_loc_comp(int loc, int tgt, int st0_slot, int kind, int srv1, int srv3)
{
    return loc && tgt >= 0 && st0_slot == tgt && (kind == 0 || kind == 1) && srv1 && srv3;
}

/* Erwarteter Faktor des Musters fuer Bildschirmpixel (x, y) und Kanal ch (0 R, 1 G, 2 B) - wie rq_crtm (Selbsttest) */
static float monq_crt_gain(int x, int y, int ch, float scan, float mask)
{
    float sl = ((y & 1) ? 1.0f - scan : 1.0f) / (1.0f - 0.5f * scan);
    float m = (1.0f - 0.5f * mask) + ((x % 3) == ch ? 1.5f * mask : 0.0f);
    return sl * m;
}

#endif
