# Line of Contact – Hangar

Der Hangar verwaltet die **Waffensätze** und **VT-Farben** deiner Piloten. Du öffnest ihn im Launcher unter
**Line of Contact › Tools › Hangar › Hangar öffnen…**. Er ist ein eigenes Fenster und lässt sich frei vergrößern.

In deinen Spielstand wird erst geschrieben, wenn du in einer Vorschau **Anwenden** drückst. Jedes Anwenden legt vorher
eine Sicherung an und lässt sich Schritt für Schritt mit **Letzten Schritt rückgängig** (unten rechts) zurücknehmen.
Solange Line of Contact läuft, liest der Hangar nur – deine Pilotdateien werden während eines Spiels nie geändert.

## So hängt es zusammen

1. **Dein Spiel** – die Piloten in deinem Spielstand (aktueller Gamertag). Jeder VT hat die Waffensätze TYPE A/B/C und
   vier Farbmuster (Patterns): STANDARD, URBAN CAMO, WOODLAND CAMO, DESERT CAMO.
2. **Sammlung** – vom Launcher verwaltet, beliebig viele Einträge: Waffensätze, Farbschemata (ein Pattern) und
   Liveries (alle vier Patterns). Jeder Eintrag zeigt seine Herkunft: *Aus dem Spiel gespeichert*, *Im Hangar erstellt*,
   *Importiert*, *Mod* (GameBanana) oder *Mitgeliefert*.
3. **Teilen** – Einträge der Sammlung zu einem Paket bündeln, exportieren und selbst auf GameBanana hochladen.

## Piloten

Wähle einen Piloten, dann einen VT. Die Tabelle zeigt Waffensätze und die vier Patterns jedes VT. Gestrichelte Felder
sind Werksfarben, ein Punkt zeigt die Herkunft. Ein Klick auf eine Zelle zeigt rechts die Details: in die Sammlung
speichern, etwas aus der Sammlung anwenden, in der Lackiererei öffnen oder auf Werk zurücksetzen.

**Neue Piloten** (letzte Zeile der Pilotenliste) legt fest, was ein neu angelegter Pilot bekommt – auch nach KIA in der
Kampagne:

- *Waffensätze* – ein Waffensatz-Eintrag aus deiner Sammlung oder Werk.
- *VT-Farben* – *Livery wählen…* oder *Ein Schema wählen…* oder *Werk*. Vorhandene Piloten behalten ihre Farben;
  dafür Anwenden nutzen.

## Sammlung

Suchen, nach Art und Herkunft filtern und einen Eintrag wählen: Vorschau, Beschreibung und wo er verwendet wird.
*Auf Piloten anwenden…* öffnet den Anwenden-Dialog: Piloten (und *Neue Piloten*), VTs (dieser, alle oder eine Auswahl),
bei Farbschemata das Ziel-Pattern – und vor dem Anwenden die Vorschau prüfen. Selbst geänderte Patterns werden nur mit
Haken überschrieben.

*Umbenennen / Details bearbeiten…* geht bei eigenen und importierten Einträgen. Mods und mitgelieferte Einträge
behalten ihren Namen – dafür *Kopie in der Lackiererei bearbeiten…*. Mitgelieferte Einträge lassen sich nur ausblenden.

## Lackiererei

Eine Livery oder ein Farbschema Teil für Teil bauen:

- *Ausgangspunkt*: die Werksfarben eines VT, die aktuellen Farben eines deiner Piloten oder ein Eintrag der Sammlung.
- Vier Pattern-Reiter, *Alle Teile wie gewähltes*, *Pattern auf Werk zurücksetzen*, *<Pattern> kopieren nach …*.
- Elf Teile mit den Namen aus dem Spiel. Ein Klick auf ein Farbfeld öffnet die Farbwahl: Palette benannter
  Militärfarben, zuletzt benutzte Farben, beliebige Farbe oder Hex-Wert. Der Launcher rechnet mit der Formel des Spiels
  um und zeigt **Menü** (genau das kleine Farbfeld in EDIT VT COLOR) und **Am Modell (ca.)**. *Nächstmögliche* heißt:
  Diese Farbe kann das Spiel nicht zeigen – seine Farben bleiben in einem dunkleren Bereich.
- Regler für Farbton, Helligkeit und Sättigung (0–100 wie EDIT VT COLOR) und Kopieren / Einfügen / Zurück je Teil.
- Die Vorschau rechts ist eine einfache Zeichnung, nicht das Spielmodell: Teile, die der gewählte VT nicht hat, sind
  grau und gestrichelt. Genau siehst du es im Spiel (EDIT VT COLOR › PREVIEW).

*Pattern als Schema speichern*, *Livery speichern* oder *Speichern & anwenden…* – gespeicherte Einträge erscheinen in
deiner Sammlung als *Im Hangar erstellt*.

### Farben auf dem Bildschirm

Oben rechts: **Wie am Modell** (Standard) zeigt Farbfelder ungefähr so, wie die Farbe am VT-Modell im Spiel wirkt.
**Menüfarben** zeigt genau das kleine Farbfeld von EDIT VT COLOR, das deutlich dunkler ist. Es ändert sich nur die
Anzeige – alle Werte und die Farbsuche rechnen immer mit den Werten des Spielmenüs.

## Waffenwerkstatt

Waffensätze TYPE A/B/C Platz für Platz bauen – Haupt 1–3, Neben 1–3 und der Zusatztank:

- Links einen VT wählen. Jeder Platz bietet nur, was das Spiel auf diesem VT erlaubt – dieselbe Regel, die der
  Spiel-Client prüft. Plätze, die das Spiel auf einem VT festlegt, zeigen **Auf diesem VT fest** und lassen sich nicht
  ändern; Haupt 1 und Neben 1 sind **Pflicht** und nie leer. Unter der Tabelle steht, welche Waffen auf dem VT gar
  **nicht erlaubt** sind.
- *Ausgangspunkt*: die Werks-Ausrüstung, die aktuellen Sätze eines deiner Piloten oder jeder Waffensatz-Eintrag deiner
  Sammlung (auch Mods und die mitgelieferten Community-Sätze). Sätze einer Quelle, die nicht den Regeln folgen, werden
  markiert und nicht übernommen.
- *Vergleichen mit* zeigt eine andere Quelle neben deiner; *TYPE A/B/C übernehmen* übernimmt einen einzelnen Typ.
- Nur geänderte Sätze kommen in dein Paket; Werkssätze bleiben draußen. *Waffensätze speichern…* legt sie als
  *Im Hangar erstellt* in die Sammlung, *Speichern & anwenden…* öffnet den Anwenden-Dialog mit Vorschau. Ein ungültiger
  Satz lässt sich weder speichern noch anwenden.
- Das Spiel zählt in WEAPON SETTING ein Gesamtgewicht zusammen. Schwere Sätze sind erlaubt; das Spiel markiert sie
  dort mit STD OVER oder MAX OVER.

## Pakete teilen

1. Einträge aus der Sammlung wählen.
2. Dem Paket einen Namen, deinen Namen als Autor und eine kurze Beschreibung geben. Die GameBanana-Kategorie wird
   automatisch gewählt: Waffensätze kommen nach **Loadouts**, Farben nach **Color Pattern**. Waffensätze und Farben
   liegen in verschiedenen Kategorien und kommen deshalb in zwei Pakete. Enthält das Paket Einträge anderer Autoren
   (Mods, mitgelieferte Einträge), werden sie automatisch genannt – teile sie nur mit deren Erlaubnis.
3. *Paketdatei exportieren…* speichert ein `.zip` mit Paketdatei und README für GameBanana (oder nur die Paketdatei).
4. *Auf GameBanana hochladen…* öffnet die passende Kategorie im Browser. Dort einreichen und die exportierte Datei
   anhängen. Der Launcher lädt nie etwas hoch.

**Importieren** – *Datei importieren…* nimmt ein `.zip`, eine `.sbcolors.json` oder `.sbloadout.json` von Freunden oder
aus einem Forum. Es landet als *Importiert* in deiner Sammlung; angewendet wird nichts.

## Mods

**Mods › Durchsuchen** zeigt GameBanana-Pakete für Line of Contact, auch die Arten **VT-Konfig.** und **Farben**.
Installieren legt sie in **Mods › Bibliothek** ab – angewendet wird nichts. *Im Hangar verwenden…* öffnet den Eintrag in
deiner Sammlung, wo du ihn wie jeden anderen mit Vorschau anwendest.

## Dateien

- Sammlung: in deinem Pack-Ordner unter `mods/` (ein Ordner je Eintrag mit `entry.json` und der Inhaltsdatei).
- Sicherungen für Rückgängig: in deinem Line-of-Contact-Datenordner unter `_backup/`.
- Farben für neue Piloten: `newpilots_colors.txt` neben den Vorgaben für Waffensätze; der Spiel-Client liest sie beim
  Anlegen eines Piloten.

Formate: `.sbcolors.json` (Farben) und `.sbloadout.json` (Waffensätze) sind einfache JSON-Dateien mit Namen von VTs,
Teilen, Waffen und Farbwerten – keine Spieldaten, nichts Ausführbares.
