# Coil

DAW im Workflow von FL Studio (Channel Rack, Step-Sequencer, Piano Roll, Playlist, Mixer, Browser),
eigenes Design, **abgestimmt auf Frenchcore, Gabber und Tribe/Hardtechno**. Windows 10/11, C++17 + JUCE 8.

---

## 1. Coil.exe bekommen (ohne Programmierkenntnisse)

Es gibt noch keine fertige `.exe` zum Herunterladen – du lässt sie dir **kostenlos von GitHub bauen** (ca. 10–15 Minuten, einmalig):

1. Konto auf <https://github.com> anlegen (kostenlos) und oben rechts **+ → New repository** wählen.
   Name z. B. `coil`, **Public** auswählen (öffentliche Repos haben unbegrenzte Build-Minuten), *Create repository*.
2. Auf der leeren Repo-Seite **„uploading an existing file“** klicken. Den **gesamten Inhalt** des entpackten Coil-Ordners
   ins Browserfenster ziehen (Ordner `Source`, `.github`, `CMakeLists.txt`, `README.md`, …).
   Wichtig: der versteckte Ordner `.github` muss dabei sein, sonst startet der Build nicht.
   Unten **Commit changes** klicken.
3. Oben auf **Actions** klicken. Der Lauf „Coil Windows Build“ startet von selbst. Warten, bis er einen grünen Haken hat.
4. Zurück zur Startseite des Repos → rechts **Releases → „Coil (neuester Build)“** → **Coil-Windows.zip** herunterladen.
   (Alternativ: in Actions den Lauf öffnen → unten „Artifacts“ → `Coil-Windows`.)
5. ZIP entpacken, **`Coil.exe`** starten. Windows meldet evtl. „Der Computer wurde durch Windows geschützt“
   (die Datei ist nicht signiert): **Weitere Informationen → Trotzdem ausführen**.

Schlägt der Build fehl (roter Haken): auf den Lauf klicken, die rot markierte Fehlermeldung kopieren und weitergeben.

**Lokal selbst bauen:** Visual Studio 2022 (Workload „Desktopentwicklung mit C++“) und CMake installieren,
dann `build.bat` doppelklicken → `build\Coil_artefacts\Release\Coil.exe`.

---

## 2. Einen Frenchcore-Track in 10 Minuten

1. **VORLAGEN → Frenchcore (190 BPM)** laden. Du hörst sofort: Kick auf jedem Beat, Reverse-Bass in den Lücken,
   Hoover-Stabs auf dem Offbeat, Rumble am Kick, Pump (Sidechain) auf Bass und Stabs.
2. `Leertaste` spielt. Oben **SONG** = Playlist (Intro → Groove mit Roll-Fill alle 4 Takte), **PAT** = nur das gewählte Pattern.
3. **Sound ändern:** Rechtsklick auf einen Kanal im Channel Rack → **Preset**:
   - Kicks: *Frenchcore Hard*, *Frenchcore Rolling (kurz)*, *Gabber Rotterdam*, *Gabber Early 90s*, *Uptempo / Terror*, *Industrial Punch*, Tribe-Toms …
   - Synths: *Hoover / Mentasm*, *Reverse Bass (Frenchcore)*, *Gabber Stab*, *Screech Lead*, *Sub-Sinus*, *Acid-Bass*
4. **Rhythmus per Klick:** Rechtsklick auf einen Kanal → **Pattern-Generator** (für das gewählte Pattern):
   Four-on-the-floor, Achtel-Kicks, 16tel-Roll, Offbeat, **Reverse-Bass (zwischen den Kicks)**, **Roll-Fill**, Euklid 5/7/9 (Tribe).
   Rückgängig mit `Strg+Z`.
5. **Tuning:** Doppelklick auf den Kick-Kanal → `Tune` auf die Tonart des Tracks, `Drive` 24–40 dB, `Decay` 300–520 ms.
   Der Kick pumpt über *Drive nach der Hüllkurve* den Ausklang auf – das ist der Reverse-Bass.
6. **Melodie:** Kanal wählen, `F7` Piano Roll; oder MIDI-Keyboard anschließen (spielt den gewählten Kanal).
7. **Lauter/härter:** Mixer (`F9`) → Master: *Drive* und *CLIP* (Hard-Clipper).
8. **Fertig:** `Strg+E` oder *Datei → WAV exportieren…* (24 Bit, Ausklang 3 s). Projekt speichern: `Strg+S` (`.coil`).

---

## 3. Eingebaute Genre-Werkzeuge

| Modul | Was es macht |
|---|---|
| **Coil Kick** | Sinus mit Pitch-Sweep, Decay, Drive *nach* der Hüllkurve, Soft/Hard-Clip, Click, folgt der MIDI-Note |
| **Coil Synth** | bis 7 Unison-Stimmen, Detune, **Dive** (Pitch-Absenkung = Hoover/Mentasm), Filter + Envelope, Drive |
| **Coil Sampler** | eigene Samples (One-Shot, Tonhöhe folgt der Note) |
| **Coil Distortion** | Soft / Hard / Fold |
| **Coil Filter / Reverb** | LP/HP/BP, Hall |
| **Coil Pump** | Sidechain-Ducking im Beat-Raster (1/4, 1/8, 1/16), braucht keinen Kick-Eingang |
| **Coil Rumble** | Kick → Hall → Verzerrung → Tiefpass → gepumpt; parallel addiert = Frenchcore-Rumble |
| **Master** | Drive + Hard-Clipper |
| **Vorlagen** | Frenchcore 190, Gabber 180, Tribe 160, Techno 140 |

## 4. Plugins

- **VST3** wird gehostet (Instrumente und Effekte, Editor-Fenster, Zustand im Projekt gespeichert).
  `OPTIONEN → Plugin-Verwaltung` öffnen und nach Plugins suchen (Standard: `C:\Program Files\Common Files\VST3`).
- Plugins erscheinen im Browser (links) und in den Menüs von Channel Rack (`+`) und Mixer-Slots.
- **Nicht möglich:** FL Studios proprietäres natives Plugin-Format. Image-Line-Plugins laufen nur, wenn sie als
  VST3 installiert sind. VST2 (.dll) fehlt, weil Steinbergs VST2-SDK nicht mehr lizenziert wird.

## 5. Bedienung

| Aktion | So geht’s |
|---|---|
| Play/Stop | `Leertaste` |
| Fenster | `F5` Playlist, `F6` Channel Rack, `F7` Piano Roll, `F8` Browser, `F9` Mixer |
| Step setzen | Klick/Ziehen im Channel Rack (16 Steps) |
| Instrument-Editor | Doppelklick auf Kanalnamen; Rechtsklick = Menü (Editor, Umbenennen, Sample, Preset, Generator, Instrument ändern, Löschen) |
| Mixer-Routing | Zahl im Channel Rack ziehen/Mausrad (`M` = Master, 1–16 = Insert) |
| Piano Roll | Klick = Note, Ziehen = verschieben, rechter Notenrand = Länge, Rechtsklick/Entf = löschen, unten Velocity |
| Playlist | Klick = aktuelles Pattern platzieren, Ziehen = verschieben, Rechtsklick = löschen |
| Rückgängig / Wiederholen | `Strg+Z` / `Strg+Y` (Noten, Patterns, Playlist) |
| FX | Mixer-Slot anklicken; Doppelklick im Browser fügt Effekt in den gewählten Insert ein |
| Speichern / Export | `Strg+S` (.coil) / `Strg+E` (WAV) |

## 6. Stand / bekannte Grenzen

- Audio-Kern (Sequencer, Mixer, Effekte, Pump/Rumble, Generatoren, Undo, WAV-Export, Speichern/Laden, alle Vorlagen)
  wurde unter Linux automatisiert getestet, die Oberfläche dort gerendert und geprüft.
  **Unter Windows wurde noch nicht gebaut oder gestartet** – falls der erste Build einen Fehler meldet, bitte die Meldung weitergeben.
- Noch nicht enthalten: Audio-Clips in der Playlist, Swing, Aufnahme, Automation, ASIO
  (JUCE braucht dafür das Steinberg-ASIO-SDK; WASAPI funktioniert, für niedrige Latenz z. B. FlexASIO nutzen).
- Undo gilt für Noten, Patterns und Playlist, nicht für Mixer-/Plugin-Regler.
- Distortion rechnet ohne Oversampling (bei sehr hohen Drive-Werten hörbares Aliasing).
