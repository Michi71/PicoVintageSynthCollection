# PicoVintageSynthCollection — Arbeitsregeln

Vierzehn RP2350-Synthesizer-Firmwares auf einem gemeinsamen Kern (`core/`), je
Instrument ein Ordner unter `instruments/` und ein eigenes `.uf2`. Alles
Weitere zur Struktur steht in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md),
offene Punkte in dessen §8.

**Stand:** Release **v1.26.1** (07.12.2026, Tag auf `106c17f`): zwei
PicoFaceJV-Fixes aus einer YouTube-Meldung — Pitch Bend erreicht gehaltene
Noten (#195), Hall- und Delay-Pegel gegen Nuked-SC55 neu kalibriert (#196,
Werkzeuge in `tools/jv_extract`, die alte „Hall nicht messbar“-These im README
zurückgenommen); beides auf der Hardware getestet. Die neun Release-Binaries sind
unverändert. Davor v1.26.0 mit **PicoFaceMT** als vierzehntem Instrument und
neuntem Release-Binary (Mellotron-artiges Tape-Keyboard, Aufnahmen von Taijiguy,
CC BY 4.0, 7,89 MB, braucht den 16-MB-Flash; #189–#192).

Ungereleast auf `main`: die Bauvariante `fruit_jam` für das Adafruit Fruit Jam
(#198, Beitrag von lerstifug,
[docs/BOARD_FRUIT_JAM.md](docs/BOARD_FRUIT_JAM.md)). Die neun Release-Binaries
sind dadurch byte-identisch geblieben, ein Release braucht es dafür nicht.
Michael hat das Board nicht; Panel und DIN-MIDI sind dort ungetestet.
Ebenfalls ungereleast: PicoFaceD5 behält über SysEx empfangene Patches im Flash
(Seite „Memory“, #204, auf der Hardware getestet). D5 ist kein Release-Binary.

## Sprache

Michael schreibt Deutsch, und die Antworten an ihn sind Deutsch. Code,
Kommentare, Commit-Nachrichten, PR-Texte, Release-Notes und alle Doku im Repo
sind Englisch — bis auf das D5-Protokoll, das deutsch gewachsen ist.

## Arbeitsweise

- **Branch → PR → Hardware-Test durch Michael → Merge auf getrennten Zuruf.**
  Nie direkt auf `main`. Pushen und PR öffnen, wenn die Arbeit steht; mergen
  erst, wenn er es sagt — auch bei grüner CI. Gemergte Branches darf ich lokal
  und auf `origin` löschen, ungemergte nie.
- Den Hardware-Test macht **er**. Im PR steht deshalb, was zu testen ist und
  was ungetestet bleibt. Sein Prüfstand ist ein Mac; was nur unter Windows/
  Linux auftritt (z. B. ein Host, der USB-MIDI nicht liest, #161), sieht er
  nicht — im Zweifel gedanklich prüfen und dazuschreiben.
- **Antworten auf GitHub-Issues postet er selbst.** Ich schreibe Entwürfe.
- Diagnose vor Fix: erst die Ursache belegen, dann den Umfang mit ihm
  entscheiden. Messungen gehen vor Annahmen; eine Messung, die der Firmware
  oder einem Referenzgerät widerspricht, ist zuerst selbst verdächtig.
- Vor jedem PR: `tools/host_tests/run_all.sh` (die CI führt dasselbe aus und
  ein Release braucht es grün). GUI-Änderungen mit `tools/host_tests/ui`
  rendern statt flashen; die Frames hängen als CI-Artefakt am PR.

## Releases

Nur auf Zuruf. Ablauf: Tag `vX.Y.Z` auf `main` pushen → die CI baut die neun
Instrumente ohne ROMs und legt das Release an → Release-Text von Hand setzen
(`gh release edit`, Stil wie die vorigen). Danach lokal `cmake -S . -B build`
und alle vierzehn bauen, damit D5/JV/RD/M1/CM-Abbilder die Version im Splash tragen
(`PICOFACE_VERSION` kommt aus `git describe` beim Konfigurieren). Zum Schluss
den Stand oben nachziehen und `decomphub.progress.json` prüfen (statische
Zahlen mit `measuredAt`, von DecompHub gelesen; ändert sich eine, Datum mit).

## Was nie ins Repo darf

Roland- und Korg-ROMs, die CP-Quellaufnahmen und alles, was aus Hersteller-
Plugins/VSTs gelesen wurde (nur als Orakel bei der Analyse) — auch nicht in
einen privaten Fork. `roms/` ist ignoriert; D5, JV, RD, M1 und CM bauen nur
lokal. Die Kette für die CP-Sample-Sätze ist
[tools/cp_sampleprep](tools/cp_sampleprep/README.md), die
Aufnahmen liegen nur bei Michael (Herkunft nicht rekonstruierbar, nicht neu
diskutieren).

## Entscheidungen, die stehen

- **Encoder-Pins** in `core/include/project_config.h` sind so belegt, wie die
  Platine unter `hardware/` sie verdrahtet (A/B gegenüber älteren Aufbauten
  getauscht). Diese Platine ist die Referenz; **keine Bauvariante, kein
  `REVERSED_DIR`**, ältere Aufbauten drehen ihre Drähte (#161).
- **Ein Sample-Satz für 16 und 4 MB** beim CP; keine Variante.
- **D5: Firmware > Plugin/VST > Ohr.** Das Protokoll dazu ist
  [instruments/PicoFaceD5/doc/PROJEKTSTAND.md](instruments/PicoFaceD5/doc/PROJEKTSTAND.md)
  — vor jeder Änderung am D5-Klang §1, §5 und §6 lesen; dort stehen auch die
  bewusst liegen gelassenen Reste.
- **M1: Firmware > Aufnahmen eines echten M1 > Plugin.** Was gemessen, an
  Aufnahmen gefittet (VDF-Rate) oder angenommen ist (vier Effektwerte), steht in
  [instruments/PicoFaceM1/doc/ENGINE.md](instruments/PicoFaceM1/doc/ENGINE.md).
  Die Effekt-Annahmen bleiben, Plugin-Werte kommen nicht hinein.
- **VS: Firmware > Handbuch.** Im Repository liegen nur die Harmonischen-
  Tabelle der Wellen und die Bildungsregeln der Firmware-Tabellen, kein ROM-
  Inhalt. Aus der Behringer-Firmware (Pro VS Mini) kommt nichts ins Repo —
  keine Wellen, keine Tabellen, nichts zum Entschlüsseln; ihre Teile entstehen
  nur lokal aus Dateien in `roms/`. Das Release-Binary hat deshalb weder die
  Wellen 0–31 noch Programme.
- **MT: eigene Konstanten.** Die Engine folgt nur dem Signalfluss eines
  Rust-Prototyps, der ein Hersteller-Plugin nachbaut; aus Prototyp und Plugin
  kommt kein Wert ins Repo. Die Aufnahmen sind von Taijiguy (CC BY 4.0), die
  generierten PCM-Dateien tragen Nennung, Lizenz und Änderungen; die Quell-SF2
  liegen nur bei Michael. Kette: [tools/mt_sampleprep](tools/mt_sampleprep/README.md).
- Der Boot-Benchmark `B` ist über Builds hinweg nicht vergleichbar
  (XIP-Cache-Zeilen wandern mit dem Code-Layout); nur direkt hintereinander.
- Toter Code kostet kein Flash (`gc-sections`); Aufräumen nie damit begründen.

## Wo was steht

- Kern und Instrumentschnittstelle: `docs/ARCHITECTURE.md`; neues Instrument:
  `docs/ADDING_AN_INSTRUMENT.md`; Modul-Bus: `docs/MODULE_BUS.md`.
- Je Instrument `instruments/<name>/README.md` und `doc/` (MIDI-Charts,
  Persistenz, Presets, Engineering-Logs).
- Host-Tests und Renderer: `tools/host_tests/README.md`.
- Platine: `hardware/README.md`, inklusive der Befunde der ersten Inbetriebnahme.
