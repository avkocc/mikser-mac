# Scrub & Scrub Pro by Fatboard (v0.1, Testbuild)

## Namen (seit Dez. 2026)

In der DAW heißen die Plugins nach dem, was sie tun. Ordner, Build-Targets und Kennungen tragen weiter die alten Namen.

| alt | neu |
|---|---|
| Scrub | Mikser Clean |
| Scrub Pro | Mikser Clean Pro |
| Harun | Mikser Stack |
| Smash | Mikser Drum Bus |
| Sog | Mikser Swell |
| Samt | Mikser Smooth Comp |
| Funke | Mikser Ideas |
| Dig | Mikser Sampler |
| Tap | Mikser Finger Drums |
| Platz | Mikser Duck |
| Biss | Mikser Fast Comp |
| Echo | Mikser Delay |
| Zwilling | Mikser Double |
| Glut | Mikser Drive |
| Ton | Mikser Tune |
| DeEss (neu) | Mikser De-Ess |
| Verb (neu) | Mikser Reverb |
| Limit (neu) | Mikser Limit |
| Shot (neu, Instrument) | Mikser One-Shot |
| Pinsel (neu, v0.15) | Mikser Paint |
| Eq (neu, v0.18) | Mikser EQ |
| Comp (neu, v0.18) | Mikser Comp |
| Multi (neu, v0.18) | Mikser Multiband |
| Loud (neu, v0.18) | Mikser Loudness |


Zwei Plugins, ein Projekt, ein Look.

| Plugin | Was | Preis | Bedienung |
|---|---|---|---|
| **Scrub** | Nimmt Dröhnen/Resonanzen automatisch raus, gleicht dumpfe oder harsche Höhen aus, 22-Hz-Rumble-Filter | free | ein Knopf: **Amount** |
| **Harun** | Für die **aufgenommene** Double-/Harmony-Spur, ohne Sidechain: vier **Vorlagen** (Double, Wide, Harmony, Far). Jede macht aus dem Take den fertigen L/R-Layer (Haas-Versatz, Dekorrelation, mono-sicher), mit einem EQ aus der Scrub-Familie (gleiche Kurve, aber unten höher und oben tiefer beschnitten, breite Präsenz-Senke bei 3 kHz) und passendem **Hall/Echo** (gefiltert, de-esst, geduckt). | – | Vorlagen-Pills, **Width**, **Level**, **Space**, Space-Art Hall/Echo/Both, Kurvenanzeige |
| **Smash** | Drum-Bus (ohne 808!): HPF 35 Hz → pegelbewusster Transient-Shaper → dynamischer Low-Mid-Cut (200–500) → Glue-Kompressor mit Auto-Schwelle → Hi-Tamer (6–9 k, dynamisch) → Tape-Sättigung → **Fit** (3-Band dyn. EQ, der die Drums dort zurücknimmt, wo das Sample auf dem Sidechain laut ist) → **Auto-Gain, pegelneutral**. Style Tight/Punch/Dirty, Knöpfe **Smash**, **Fit**. Null Latenz. | tbd | 1 Pill, 2 Knöpfe |
| **Sog** (Arbeitstitel) | Reverse Reverb: Sound einfangen, Swell im Songtempo rendern, als WAV in die Playlist ziehen | offen | Capture, Preview, Länge 1/4–2 Takte, **Size, Tone, Width, Tremolo, Level**, Tremolo-Rate, Low Cut |
| **Ton** (privat) | Tonhöhenkorrektur in Echtzeit, statt Waves Tune Real-Time. Erkennung nach McLeod (auf rund einen Cent genau), nächste erlaubte Note aus Tonart + Skala, Verschiebung durch schnelleres/langsameres Lesen mit Sprüngen um genau eine Periode. Atem und S-Laute bleiben unberührt. 5 ms Latenz. | – | Key, Scale, großer Knopf **Speed** (0 = harter Effekt), Amount, Notenanzeige |
| **Biss** (privat) | Schneller FET-Kompressor der „76"-Art, statt CLA-76. Detektor hört auf den Ausgang (Feedback, pro Sample gelöst), Attack 0,02–0,8 ms, Release 50–1100 ms mit Gedächtnis, Ratio 4/8/12/20/All. Null Latenz. | – | **Input**, Output, Attack, Release, Mix, Ratio |
| **Echo** (privat) | Vocal-Delay von sauber bis Tape, statt H-Delay. Tempo-Sync oder ms, Feedback bis 110 % (bleibt begrenzt), Low/High Cut in der Schleife, Tape (Sättigung, Höhenverlust, Wow/Flutter), Ping Pong, **Duck** (Echos treten zurück, solange die Stimme da ist). | – | **Time**/Noten, Feedback, Mix, Tape, Duck, Low Cut, High Cut, Sync, Ping Pong |
| **Zwilling** (privat) | Macht aus einem Take ein Double, statt Waves Doubler. 2 oder 4 Zwillinge, verstimmt (links tiefer, rechts höher) und verzögert; Sprünge an passenden Stellen der Welle, deshalb kein Flanging. Harun dagegen bearbeitet ein *aufgenommenes* Double. | – | **Amount**, Detune, Delay, Drift, Width, Twins 2/4, Direct |
| **Glut** (privat) | Sättigung mit Fokus, statt Abbey Road Saturator. Tube (2. Harmonische), Transistor (ungerade), Tape. Focus bestimmt, ob Tiefen oder Höhen zuerst zerren (Kippfilter davor, exakt umgekehrt danach). Pegel bleibt beim Drehen gleich. 4x Oversampling. | – | **Drive**, Type, Focus, Mix, Output |
| **Platz** (privat, Arbeitstitel) | Kommt auf den **Beat-Bus**, die Vocal auf den **Sidechain**. 24 Bänder (150 Hz – 12 kHz): Wo die Stimme gerade ist **und** der Beat sie verdeckt, tritt der Beat zurück, nur so weit wie nötig. Kick und 808 bewegen sich nie. Cuts über Nachbarbänder und Zeit geglättet (kein Pumpen zwischen Silben), Gains pro Sample gerampt (kein Zipper), ohne Stimme exakt flach. Null Latenz. | – | großer Knopf **Space**, **Focus** (nur die Mitte, Seiten bleiben breit), Speed Smooth/Natural/Tight, **Listen** (hört nur, was rausgenommen wird), Kurvenanzeige |
| **Scrub Pro** | Scrub + Kurvenanzeige + Feintuning der Stimmkurve (**Low Cut, Mud, Harsh, Top**) + **Air** (öffnet die Stimme, mit Zischlaut-Wächter) | 20 $ | großer **Scrub**-Knopf, **Air**, vier kleine Feintuning-Regler |

Formate: VST3 (Win/Mac), AU (Mac), Standalone zum schnellen Testen.
Farben: Scrub/Scrub Pro Gelb, Harun Orange ("Ember"), Spit Lime, Smash Magenta – eine Familie, auf einen Blick unterscheidbar.
Kein Analyzer, keine Frequenzanzeige, kein Netz, kein Account – alles läuft lokal.

---

## Testbuilds: GitHub Actions

- **Push auf `main`** → baut nur **Windows** (mit Cache, ab dem zweiten Lauf deutlich schneller). Artifact `Fatboard-Windows` mit Setup-.exe und Zip.
- **Mac** dazu: Actions → „Build Fatboard plugins" → **Run workflow** (Häkchen „Also build macOS" ist gesetzt). Der Mac-Build ist der langsame (~20 min, Universal-Binary).
- **Release**: Tag `v0.1.0` pushen → Windows + Mac + GitHub-Release.
- Reine Doku-Änderungen (`*.md`) lösen keinen Build aus; ein neuer Push bricht einen laufenden Build ab.

Der Ordner `JUCE/` ist absichtlich nicht dabei (`.gitignore`) – CMake lädt JUCE 8.0.4 selbst nach.

## Lokal bauen

### Windows (FL Studio, Ableton, …)
Voraussetzungen: **Visual Studio 2022 oder 2026 Community** (Workload „Desktopentwicklung mit C++") und **CMake** (für VS 2026: CMake 4.2 oder neuer). Am einfachsten: `scripts\build-windows.ps1`, baut und installiert alles.

```bat
cd fatboard-plugins
cmake -B build -A x64
cmake --build build --config Release --target Scrub_All ScrubPro_All Harun_All Spit_All Smash_All
```

Ergebnis:
- `build\Scrub_artefacts\Release\VST3\Scrub.vst3`
- `build\ScrubPro_artefacts\Release\VST3\Scrub Pro.vst3`
- `...\Release\Standalone\Scrub.exe` / `Scrub Pro.exe`

Die `.vst3`-Ordner nach `C:\Program Files\Common Files\VST3\` kopieren, DAW neu scannen.
FL Studio: Options → Manage Plugins → „Find plugins".

### macOS (Logic, Ableton, …)
Voraussetzungen: **Xcode** (App Store) + Command Line Tools, **CMake** (`brew install cmake`).

```sh
cd fatboard-plugins
cmake -B build -G Xcode
cmake --build build --config Release --target Scrub_All ScrubPro_All Harun_All Spit_All Smash_All
```

Ergebnis in `build/*_artefacts/Release/{VST3,AU,Standalone}/`.
VST3 → `~/Library/Audio/Plug-Ins/VST3/`, AU → `~/Library/Audio/Plug-Ins/Components/`.
Unsignierte Builds: einmal `xattr -cr "~/Library/Audio/Plug-Ins/VST3/Scrub Pro.vst3"` (und Cleanup), sonst blockt Gatekeeper. Für AU in Logic ggf. `killall -9 AudioComponentRegistrar` und Logic neu starten.

### Linux (nur zum Entwickeln)
```sh
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target Scrub_VST3 ScrubPro_VST3 Harun_VST3 Spit_VST3 Smash_VST3
```

---

## Wo du beim Testen drehst (alles nach Gehör)

Alle Klangentscheidungen sind als `// TUNE` markiert und liegen an zwei Stellen:

- **`Source/Common/CleanupEngine.h` → `struct Settings`**
  Schwellen (`thresholdDb`, `thresholdLowDb`), wie viel vom Überstand weg kommt (`ratio`), Deckel (`maxCutDb`), Breite der Cuts (`bandQ`), Attack/Release, Höhen-Balance (`shelfTargetDb`, `shelfMaxDb`, `shelfStrength`).
  Faustregel: *Klingt es dünn → `ratio` runter oder `thresholdDb` hoch. Dröhnt es noch → `thresholdLowDb` runter, `maxCutLowDb` hoch.*

- **`Source/Harun/HarunEngine.h` → `struct Settings`**
  Haas-Zeiten (8,5 / 13 ms), Tone des Layers (HPF, Low-Shelf, Presence, Air), All-Pass-Frequenzen für die Dekorrelation, Sättigung, Ziel-Pegel unter dem Lead (Double -6 dB, Harmony -8 dB), Auto-Level-Zeiten. Offline-Test: Target `HarunTest`.
  **In der DAW:** Harun auf die Double-Spur, Lead-Spur als Sidechain-Eingang routen (FL: Mixer-Send mit Sidechain, Ableton: Sidechain-Sektion im Plugin). Ohne Sidechain pegelt Harun gegen die eigene Lautheit.


- **`Source/Spit/SpitEngine.h` → `Settings`, `resetPrototypes()`, `classify()`**
  Onset: Flux-Faktor und Energiesprung-Schwelle hängen an Sens; Totzeit 70 ms; Flux-only-Onsets < 150 ms nach einem Hit werden verworfen (Kick-Sweeps). Prototypen (low/mid/high-Anteil, Zentroid) sind Startwerte – „learn" überschreibt sie pro Nutzer und wird im Preset gespeichert. Offline-Test: `SpitTest` (synthetisches Beatbox-Pattern: 40/40 erkannt, 40/40 richtig).
  **In FL Studio:** Spit auf den Mikro-Mixer-Track; für Live-MIDI den Drum-Sampler auf Spits MIDI-Port hören lassen (Plugin-Wrapper → Output port setzen, Sampler → Input port gleich). Einfacher: Take aufnehmen und den Chip in den Piano-Roll ziehen.

- **`Source/Smash/SmashEngine.h` → `Settings`, `style()`**
  Pro Style: Transient-Betonung (dB), Ziel-GR, Attack/Release, Sättigung, Hi-Tamer- und Mud-Deckel. Fit-Bänder 250/1200/4000 Hz, max. 5 dB. Auto-Gain hält die Lautheit (±0,5 dB), damit nichts durch „lauter" gewinnt. Offline-Test: `SmashTest`.
  **In FL Studio:** Smash auf den Drum-Bus (Kick, Snare, Hats, Percs – **nicht** die 808). Sample-Track → Send auf den Drum-Bus mit „Sidechain to this track" → im Plugin „sample linked".

- **`Source/Common/VoiceCurve.h` → `FatboardCurve`** (Scrub + Scrub Pro: die feste Stimm-EQ-Kurve, Frequenzen/Gains/Q, `fullAt`)
- **`Source/Common/AirEngine.h` → `FatboardAir`** (Scrub Pro: Air-Shelves und Wächter)
  Bänder 300–6500 Hz mit Gewichtung (Sprache 1–4 kHz am stärksten), `maxDb` 4 pro Band (~5–6 dB im Sprachbereich bei 100 %), Attack 12 ms, Release 160 ms.
  **In FL Studio:** zweite Scrub-Pro-Instanz auf den Beat-/Sample-Bus, Modus Room; Vocal-Track → Send auf diesen Bus → „Sidechain to this track". Mode-Knopf = wie viel Platz.


Ein Offline-Test ohne DAW: `cmake -B build -DFATBOARD_BUILD_TESTS=ON`, dann Target `FatboardEngineTest` bauen und starten. Er druckt pro Band, was das Plugin an einem synthetischen Signal (Resonanz bei 180 Hz, dumpfe Höhen) macht.

## Design

- Palette, Fonts, Knopf, Pills, Balken-Logo: `Source/Common/FatboardLookAndFeel.*`
- Header, großer Knopf, Aktivitäts-Logo, Footer: `Source/Common/FatboardWidgets.h`
- Fenster/Layout: `Source/Scrub/CleanupEditor.cpp` (420×540), `Source/ScrubPro/ProEditor.cpp` (640×540)
- Schriften (Unbounded Black/Bold, Inter Medium/SemiBold) sind eingebettet, Lizenz SIL OFL in `Assets/`.

Die drei Balken unter dem Knopf leuchten mit der Arbeit des Plugins auf: dünner Balken = wenig, fetter Balken = viel. Das ist die einzige „Anzeige" – absichtlich.

## Struktur
```
CMakeLists.txt            beide Targets + optionaler Test
Assets/                   Fonts (eingebettet)
Source/Common/            Engine, Vocal-Modi, Look & Feel, Widgets
Source/Scrub/             Scrub (free)
Source/ScrubPro/          Scrub Pro
Source/Harun/             Harun (Engine, UI)
Source/Spit/              Spit (Engine, UI)
Source/Smash/             Smash (Engine, UI)

Tests/EngineTest.cpp      Offline-Sanity-Test
.github/workflows/        Win/Mac-Builds auf GitHub
```

## Changelog
- **v0.19** – **Swell und Paint sind ein Plugin: Mikser Swell.** (Kevin, 29. Dez.: als WAV in die Playlist ziehen ist die bessere Lösung; alles klang zu hart und riss aus dem Vibe; gewünscht: weiche Wiederholung eines Satzteils, Reverse Reverb, Reverse Delay, ein deutlich weicherer Stutter, Tape Stop, evtl. DJ Spin, Demon weicher.) **Bedienung:** Song läuft, das große Pad halten, solange das Wort oder der Satzteil läuft (ein später Finger greift bis 120 ms zurück zum Wortanfang; Stille drumherum wird abgeschnitten; bis 6 s). Dann eins von **acht Pads**: Repeat, Reverse Reverb, Reverse Delay, Stutter, Tape Stop, DJ Spin, Demon, Freeze. Jedes Pad setzt abgestimmte Werte; sichtbar sind nur noch Length, Soft, Level, Listen, Auto. **Auto** (jetzt Standard) spielt den Clip an der Stelle im Song selbst; Tape Stop ersetzt dabei das Wort auf der Spur (2-ms-Überblendung). Wer es fest haben will, zieht den Clip als WAV in die Playlist (liegt jetzt in `Dokumente/Mikser/Swell` statt im Temp-Ordner; Auto geht dabei aus). **Neu im Renderer (v0.5):** *Repeat* – der Satzteil antwortet sich selbst im Beat-Raster (Abstand = nächste 1/2/4/8 Beats über seiner Länge, redet also nie in sich selbst hinein), jede Antwort leiser, dunkler, dünner und mehr aus dem Raum, Konsonanten vorher abgerundet, Pegel relativ zum Wort (erste Antwort rund 7 dB darunter); *Tape Stop* – Höhen fallen mit der Geschwindigkeit, gleiche Lautstärke wie das Wort; *Demon* – Schattenstimme eine Oktave tiefer aus zwei überlappenden Lesefenstern, zwei Stimmen ±7 Cent links/rechts, liegt unter dem Wort statt es zu ersetzen; *Stutter* – Scheiben mit runden Flanken aus entschärfter Quelle plus etwas Raum als Kleber. **Mikser Paint ist damit raus** aus Build und Paketen, die Installer entfernen es (Quelltext bleibt unter `Source/Pinsel`). Tests: `SogTest` (neuer Block mit Messwerten), Halte-Aufnahme/Auto/Ersetzen im Harness.
- **v0.19.1** – **Mikser EQ legt auf dem Mac nicht mehr den Mixer lahm.** (Kevin, 29. Dez.: „wenn ich was bewege dort crashed der ganze mixer“.) Ursache: In der Filterberechnung (`EqEngine::matched`) steht eine Wurzel aus `S*S + B2`, wobei B2 oft genau auf seiner Grenze `-S*S` liegt. Intel rechnet das zu exakt 0. Apple Silicon multipliziert und addiert in einem Schritt (FMA) und landet einen Hauch unter 0 – die Wurzel daraus ist „keine Zahl“ (NaN), der Filter gibt NaN aus, und ein einziges NaN legt in FL den ganzen Mixer still. Betroffen war etwa jede dritte Stellung des High Pass (Band 1) und einige Prozent der Bells und Shelves; nachgestellt unter Linux mit Clang und `-mfma`. Fix: `std::max (0.0, …)` unter der Wurzel. Dazu drei Sicherungen: eine Filterberechnung, die keine Zahl ist, erreicht den Ton nie (das Band behält den letzten guten Filter); ein NaN/Inf von einem Plugin davor bleibt nicht im Filter hängen; kaputte Werte von außen werden ignoriert. `EqTest` prüft jetzt jede Stellung jedes Bandes, und der Mac-Build lässt die Engine-Tests auf dem Mac selbst laufen (Apple-Silicon-Rechnung), bevor er baut. Die anderen 13 Engines mit eigenem Test laufen mit derselben Rechnung fehlerfrei.
- **v0.20** – **Mikser EQ: dynamische Bänder.** (Kevin, 29. Dez.: Der EQ soll feiner sein als Fruity Parametric EQ 2 und Vorteile bieten – „guck mal, dass du den EQ machst“.) Die Bänder 2–7 (Shelves und Bells) haben zwei neue Regler: **Dynamic** (±18 dB: so weit bewegt sich das Band, solange sein Bereich heraussticht; 0 = normales Band) und **Threshold** (ab welchem Pegel des Bandes), dazu **AUTO** (Standard): Das Band vergleicht seinen Anteil am Gesamtklang mit seinem üblichen Anteil der letzten Sekunden – nichts einzustellen, unabhängig von der Lautstärke der Spur, ein gleichbleibender Klang bleibt unberührt. Der Detektor hört auf den Eingang des EQ (Bandpass bei Bells, Tief-/Hochpass bei Shelves), Stereo gemeinsam, keine Latenz. Feste Zeiten: rein ca. 8 ms, raus ca. 140 ms, weiches Knie 4 dB. Im Bild: Stiel vom Punkt bis zur Reichweite, eine Perle zeigt, wo das Band gerade steht, und die Kurve bewegt sich mit; Cmd-Ziehen am Punkt zieht die Reichweite auf. Drei neue Presets (Tame Harsh, De-Mud, Soft & Round). Technik: Filter gleiten jetzt Sample für Sample von einem Entwurf zum nächsten (keine Treppenstufen alle 32 Samples, auch beim Ziehen der Punkte nicht mehr); ein atmendes Band sucht nicht jedes Mal neu nach dem besten Entwurf, sondern behält die Bauart der letzten Suche (sechs dynamische Bänder kosten im Test rund 0,5 % Echtzeit auf einem Kern); die Kurven im Fenster werden einmal pro Band statt einmal pro Pixel entworfen. Neue Parameter stehen am Ende der Liste, alte Projekte und Automationen bleiben gültig, Dynamic 0 ist bitgenau der alte EQ. Auto ist an synthetischen Stimmen kalibriert (harte Silben um 3 kHz etwa −3,9 dB von −6, normale etwa −1,1 dB) – noch nicht mit echten Vocals gehört.
- **v0.21** – **Neues Design für alle Plugins: dunkel und flach.** (Kevin, 30. Dez.: „mach mir das Design ähnlich wie Fruity FL Design, nur bissle moderner – dann release ich heute 4free“.) Look 4 löst den hellen Aluminium-Look ab: Schiefer-Panel (`#2F353D` → `#282D34`), dunklere flache Displays mit feiner Kontur, flache Regler (dunkle Scheibe, heller Zeiger, Farbring bis zum Wert), flache Schalter mit weichen Ecken (Radius 7 statt Kapsel), keine Metalltextur, kein Glanz, kein Rändel. Eigener Look, der in einer DAW zu Hause ist – keine Kopie eines fremden Designs. Die Akzentfarbe pro Plugin bleibt; Schrift auf gefüllten Schaltern wählt sich selbst hell oder dunkel (`textOn`). Alles sitzt in `FatboardLookAndFeel` und `FatboardWidgets`, die Plugin-Fenster selbst blieben unverändert. Neu: `Tools/Snapshot.cpp` und `-DFATBOARD_SNAPSHOTS=ON` (Ziel `Snapshots`) – ein kleines Programm pro Plugin, das sein Fenster ohne Host in ein PNG zeichnet; damit wurden alle 23 Fenster nach dem Umbau gerendert und durchgesehen. Am Klang ändert 0.21 nichts.
- **v0.18** – **Logic-Niveau: vier neue Plugins, neue Kopfleiste, Reverb neu.** (Kevin: „Logic Pro und deren Plugins anschauen … bei Mikser sowas nachbauen und alles aufbessern".) Neu: **Mikser EQ** (Channel-EQ-Art: 8 Bänder HP/LS/4×Bell/HS/LP, Flanken 6–48 dB/Okt., Kurve direkt ziehen, Rad = Q, Doppelklick = Band an/aus oder neues Band, FFT-Analyzer Pre/Post mit +3 dB/Okt.-Neigung; Filter nach Vicanek „matched", deshalb kein Zusammenquetschen der Höhen wie beim üblichen bilinearen EQ: übliche Moves weichen ≤0,44 dB vom analogen Vorbild ab, RBJ bis 5,8 dB). **Mikser Comp** (vier Charaktere wie der Logic-Kompressor: Clean/VCA, Punch/FET mit Feedback-Detektor, Opto mit programmabhängigem Release, Glue/Bus mit Doppel-Release; Soft Knee, Auto Release, Auto Gain, Sidechain-HPF, Mix, Color; VU-Nadel + Kennlinie mit Live-Punkt). **Mikser Multiband** (4 Bänder, Linkwitz-Riley 24 dB mit Allpass-Ausgleich: Summe ohne Kompression exakt flach; Trennfrequenzen im Bild ziehen, Band halten = Solo). **Mikser Loudness** (EBU R128 / ITU BS.1770-4: Momentary, Short-Term, Integrated mit Gating, LRA, True Peak 4×; Ziele Spotify/YouTube −14, Apple −16, Loud −9, Broadcast −23; misst nur, solange der Song läuft). **Mikser Reverb 2** (8-Linien-FDN mit Householder-Matrix, modulierte Delays, Nachhall pro Frequenzband, Early Reflections; Typen Plate, Room, Hall, Vocal Plate, Chamber, Ambience, Dark Hall; neu Bass, Movement, Density, Freeze; Anzeige Nachhallzeit über Frequenz; alte Projekte laden mit gleichem Typ). **Kopfleiste für alle**: Undo/Redo (100 Schritte, pro Regler-Geste), Einstellungen kopieren/einfügen, Fenstergröße 50–200 % (Menü oder Ecke ziehen, wird pro Plugin gemerkt) und ein kleines IN/OUT-Meter, auch in den Plugins mit eigenem Fenster (Clean, Stack, Drum Bus, Swell, Smooth Comp, Ideas, Sampler, Finger Drums, Duck). Tests: `EqTest`, `CompTest`, `MultiTest`, `LoudTest` (EBU 3341/3342-Fälle), `SpaceTest` (RT60 je Typ), `SoundCheck` (Klang-Check aller Effekte mit rosa Rauschen).
- **v0.17** – **Mikser Paint: Effekt halten statt malen.** (Kevin nach dem Test von 0.16: immer noch zu komplex, zwei Timelines und das Malen mit der Maus stören; gewählt: „Live antippen".) Das Fenster besteht jetzt aus dem Streifen und **sieben großen Pads** (auch Tasten 1 bis 7). Der Song läuft in der DAW, man hält ein Pad auf dem Wort: der Effekt klingt sofort, und die gehaltene Stelle wird eine **Marke** (aufs 1/16 gerastet), die ab dem nächsten Durchlauf von selbst spielt. Nochmal über eine Marke halten ersetzt sie. Tape Stop und DJ Spin sind ein Tipp = ein Beat (sie müssen ihre Länge vorher kennen). Songstopp oder Loop-Sprung beenden eine gehaltene Marke sauber. Im Streifen (reiner Spiegel der DAW-Timeline, zeichnet sich beim Abspielen selbst) lassen sich Marken nur noch korrigieren: ziehen, Kante ziehen, Rechtsklick löscht; auf leerer Fläche entsteht nichts. Weg aus der Oberfläche: Load vocal, Play, Audition, Snap, Follow, Zoom-Knöpfe, Delete, Datei-Drop. Der Datei-/Sync-Code aus 0.16 bleibt im Prozessor (alte Projekte laden weiter), ist aber nicht mehr erreichbar.
- **v0.16** – **Mikser Paint: Vocal-Datei reinziehen statt erst abspielen.** (Kevins Urteil nach dem ersten Mac-Test: das Aufnehmen der Wellenform dauert zu lang und ist eine Umstellung; Plugin und FL-Player sollen zusammenhängen.) Neu: (1) **Datei laden** per Drag & Drop ins Fenster oder „Load vocal" (WAV, AIFF, FLAC, auf dem Mac auch MP3/M4A; bis 8 Dateien): die Wellenform ist sofort da, man malt sofort. (2) **Auto-Sync**: Die Datei wartet zuerst an Takt 1. Sobald der Song ein paar Beats läuft, vergleicht `PinselAlign.h` ihren Umriss mit dem, was durch die Spur läuft, und setzt sie auf 1/128 Beat genau an ihren Platz; schon gemalte Bereiche wandern mit. Nicht eindeutig (kopierte Hook) = keine Entscheidung, dann am Namensschild von Hand ziehen (Rechtsklick: neu suchen / entfernen). (3) **FL → Plugin**: die Linie und die Ansicht folgen der FL-Position jetzt auch im Stopp. (4) **Plugin → hören**: Ein VST3/AU kann den Player der DAW nicht versetzen (JUCE `canControlTransport()` = false, das gibt die Schnittstelle nicht her). Ersatz: Klick auf die Taktzahlen oder eine leere Stelle, „Play" oder Leertaste spielen die Vocal ab dort **im Plugin selbst** mit allen Effekten, solange die DAW steht. **Audition**: nach dem Malen/Verschieben hört man den Bereich sofort. Startet die DAW, übernimmt sie. Das Mitzeichnen beim Abspielen bleibt als Rückfall ohne Datei. Tests: `PinselAlignTest` (reines C++), Maus/Drop/Sync/Vorhören im Harness.
- **v0.15** – Neu: **Mikser Paint** (Ordner `Pinsel`, 20. Plugin). Effekte auf einzelne Wörter malen: Das Plugin sitzt auf der Vocal-Spur, zeichnet beim Abspielen die Wellenform entlang der Song-Position (32 Spalten pro Viertel) und spielt in jedem gemalten Bereich live einen von sieben Effekten: **Throw** (1/4-Echo, klingt nach), **Delay** (1/8 Ping Pong), **Reverb** (Hall nur auf dem Wort), **Stutter** (erstes 1/16 wiederholt), **Tape Stop**, **Demon** (−7 Halbtöne plus Oktave darunter, angezerrt), **DJ Spin** (Spinback: das zuletzt Gesagte läuft schnell rückwärts und stirbt ab). Keine Regler: jeder Effekt hat eine feste Einstellung (die Mix-Parameter gibt es intern weiter, für Automation). Keine Latenz, kein Rendern, kein Ziehen in die Playlist: die Bereiche liegen in Viertelnoten im Projekt und laufen mit dem Song. Bedienung: Effekt wählen, über das Wort ziehen; Bereich ziehen = verschieben, Kanten = Länge, Rechtsklick/Doppelklick = löschen, Alt = ohne Raster, Mausrad = Zoom, Shift + Rad = scrollen, Undo. Engine in reinem C++ (`Source/Pinsel/PinselEngine.h`, nutzt `EchoEngine` und `VerbEngine`), Test: `PinselTest`.
- **v0.12** – **Spit und Korrent entfernt** (Kevin, 14.11.; Code in der Git-Historie bis Commit cde5311). Line-up: Scrub, Scrub Pro, Harun, Smash, Sog. Neu: **Lizenz-Kopplung Plugin ↔ Konto** (`Source/Common/License/`): „Log in" im Plugin startet den Geräte-Login gegen fat-board.com, der Browser bestätigt, das Plugin bekommt ein Ed25519-signiertes Token (30 Tage, wird online still erneuert) und prüft es offline gegen den einkompilierten Public Key (Produkt, Rechner, Ablauf). Ohne Lizenz läuft ein Bezahl-Plugin im Demo-Modus (alle 40 s 2,5 s Stille), Sog gibt keine WAV heraus. Schalter: `-DFATBOARD_LICENSING=ON -DFATBOARD_LICENSE_PUBKEY=<hex>`; Standard ist AUS, alle Builds bleiben bis zum Shop-Start offen. Signaturprüfung: orlp/ed25519 (zlib-Lizenz, `ThirdParty/ed25519`). Test: `LicenseTest` (Offline-Prüfungen + echter Login gegen einen lokalen Server).
- **v0.11** – **Thump entfernt** (Kevins Urteil nach dem Test, 14.11.; der Code liegt in der Git-Historie bis Commit 3b7353b).
- **v0.10** – Neu: **Sog** (Arbeitstitel), Reverse Reverb (`Source/Sog/SogRenderer.h`). Capture drücken, Wort oder Hit abspielen: das Plugin wartet auf den Einsatz (Schwelle −34 dB, 8 ms Vorlauf), nimmt ihn auf und rendert den Swell: Anfang des Sounds rückwärts → Hall → wieder rückwärts, behalten wird genau der Teil VOR dem Sound. Länge exakt 1/4, 1/2, 1 oder 2 Takte im Host-Tempo; das Ende des Swells gehört auf das Wort. Eigene Anstiegskurve (Size), Tone, Width, Low Cut, Level (Peak normalisiert), Tremolo 1/8–1/32 vom Ende her gezählt und mit jeder Länge kombinierbar. Preview spielt Swell + Wort; die Wellenform zieht man als 24-Bit-WAV in die Playlist. Jede Regleränderung rendert neu. Die Spur läuft unverändert durch. Farbe Mint. Test: `SogTest` (Renderer); der Capture-Ablauf im Plugin ist noch nicht in einer DAW geprüft.
- **v0.9** – Neu: **Thump** (Arbeitstitel), Kick + 808 als Instrument (`Source/Thump/ThumpEngine.h`). Eine Note spielt die 808 in dieser Tonhöhe und die Kick dazu; die 808 duckt für ~50 ms unter der Kick weg, beides läuft durch einen gemeinsamen Soft-Clipper (**Clip**). Monophon, neue Note schneidet die alte (5 ms Crossfade). Vier eingebaute, **selbst erzeugte** 808-Sounds (Round, Punch, Grit, Long – nichts gesampelt) plus **eigenes Sample**: reinziehen oder laden, Grundton wird per Autokorrelation erkannt, jede Taste spielt gestimmt. Regler: 808, Kick, Decay, Clip. Note-Off wird bewusst ignoriert. Farbe Violet. Test: `ThumpTest`. Der Master heißt jetzt **Korrent** (vorher Arbeitstitel Brett).
- **v0.8** – Neu: **Korrent**, der Master (`Source/Korrent/KorrentEngine.h`). Ein Knopf **Loud**: misst die K-gewichtete Lautheit, merkt sich die lauteste Stelle des Songs und setzt daraus EINE Verstärkung für den ganzen Song (Ziel −20 … −7 LUFS, Standard 70 % ≈ −11), Verse und Hook behalten ihren Abstand. Unter 110 Hz rundet ein Soft-Clipper die 808 ab, darüber Soft-Clip je Style (Clean/Warm/Hard) und ein Look-ahead-Limiter (3 ms Latenz, Ceiling −1 dB). **Check**: Abhör-Simulation Phone/Car/Buds, nur zum Hören: beim Rendern automatisch aus, nicht automatisierbar, wird nie als „an" gespeichert. Anzeige: Lautheits-Balken mit Zielzone. „Listen again" vergisst die gemerkte lauteste Stelle. Farbe Ice. Test: `KorrentTest`.
- **v0.7** – **Harun v2:** Sidechain und Auto-Level raus. Dafür vier Vorlagen (`HarunTemplates` in `Source/Harun/HarunEngine.h`): Double, Wide, Harmony, Far. Eine Vorlage legt den Klang fest (Scrub-Stimmkurve mit eigenem Low Cut/Top, Präsenz-Senke, Sättigung, Hall-Größe, Echo-Teilung) und schreibt passende Startwerte in Width, Level, Space und Space-Art; alles bleibt nachregelbar, Doppelklick = Wert der Vorlage. Der Raum ist die frühere Dafocus-Engine (`HarunSpace.h`: 8-Linien-FDN-Hall + Tempo-Echo, Send gefiltert und de-esst, vom Layer selbst geduckt). Kurvenanzeige wie in Scrub. **Scrub Pro:** Room und Sidechain-Eingang entfernt. Tests: `HarunTest` (alle Vorlagen + Stresstest), `CurveTest`. Startwerte: Scrub-Knopf 60 % (= exakt die EQ-Kurve), Air 0 % (aus, bis man es will). **Mac:** Der Build-Zip enthält jetzt `install.sh` (lokaler Modus: entpacken, im Terminal `sh install.sh`); das Skript installiert VST3 + AU ins Benutzer-Library, entfernt die Download-Quarantäne und signiert ad hoc. Die Bundles werden schon im CI ad hoc signiert. macOS-Build über „Run workflow" (Haken bei mac) oder Release-Tag.
- **v0.6** – Umbau nach Kevins Vorgabe. **Scrub** bekommt als feste Basis seine Standard-Vocal-EQ-Kurve (aus dem FL-Preset „Parametric EQ 2" ausgelesen): High Pass 131 Hz, −1,8 dB @ 192 Hz, −1,7 @ 313, −1,6 @ 634, −2,0 @ 1,35 kHz (schmal), −3,4 @ 3,13 kHz (sehr schmal), Low Pass 10 kHz. Der Knopf dreht Kurve und automatisches Cleanup zusammen rein, die volle Kurve steht ab 60 %, bei 0 % bit-identisch (`VoiceCurve.h`). **Scrub Pro** = dasselbe + **Air**-Regler (Mid-/High-Air-Shelf, ein Wächter nimmt die Anhebung bei S/T-Lauten für Millisekunden weg, `AirEngine.h`) + **Room** als Schalter (großer Knopf wird dann zur Room-Stärke, Stimmkurve/Cleanup/Air sind auf dem Beat aus). Raus: Modi Crisp/Clear/Soft, Auto Balance, Leveler. Scrub Pro komprimiert nicht mehr. Fenster 640×600, großer Scrub-Knopf. Tests: `CurveTest`, `RoomTest`. Nachtrag 12.11.: **Kurvenanzeige** in Scrub und Scrub Pro (`CurveView` in `FatboardWidgets.h`): eine Linie über 30 Hz–20 kHz zeigt live, was das Plugin gerade absenkt und anhebt (Stimmkurve, Automatik, Air, im Room-Modus die Room-Bänder). Kein Analyzer, sie zeigt das Plugin, nicht das Audio. Scrub Pro bekommt vier **Feintuning-Regler**, die die Stimmkurve aufteilen: Low Cut (20–250 Hz), Mud (0–200 % der Absenkungen bei 192/313/634 Hz), Harsh (0–200 % bei 1,35/3,13 kHz), Top (Low Pass 5–20 kHz). Standardwerte = das Preset, Doppelklick setzt zurück. Fenster Scrub 420×650, Scrub Pro 640×760. **Dafocus entfernt** (Kevins Entscheidung, 12.11.; der Code liegt in der Git-Historie bis Commit f53624f). **Room entfernt** (Scrub Pro hat keinen Sidechain-Eingang mehr; `RoomCarver.h` und `RoomTest` gelöscht, Code in der Historie bis c6d97b3).
- **v0.5** – (in v0.6 wieder entfernt) Scrub Pro: **Auto Balance + Leveler** in Crisp/Clear/Soft (`Source/Common/AutoBalance.h`). Auto Balance misst die Langzeit-Klangkurve der Stimme in vier breiten Bändern und zieht sie an die Zielkurve des Modus: zu viel 150–450 Hz runter, fehlende Präsenz und Air rauf, so viel wie die Aufnahme braucht (Grenzen: Low-Mid −6…+1,5 dB, Präsenz/Air −3…+6 dB). Der Leveler gleicht laute und leise Wörter an (Schwelle folgt dem eigenen Durchschnittspegel der Stimme, automatisches Makeup), dahinter ein Peak-Catcher. „Clean"-Regeln: nur Feed-Forward, nur breite Filter, Klang bewegt sich über Sekunden, Messung friert in Pausen ein, 1 dB Totzone, Amount 0 = bit-identisch. Der Mode-Knopf steuert alles mit, volle Korrektur ab ~60 %. Kein neuer Regler. Test: `BalanceTest`.
- **v0.4** – Scrub Pro: neuer Modus **Room** (Plugin auf den BEAT, Vocal auf den Sidechain: der Beat weicht in 6 Bändern nur dort und nur dann aus, wo die Stimme gerade ist; ohne Sidechain bit-transparent). Clear/Crisp heben Konsonanten dynamisch an (Verständlichkeit, `articDb`). Scrub-Knopf neu skaliert (`knobScale` 0,65): 100 % klingt jetzt wie früher ~65 %, „volle Pulle" bleibt natürlich. Test: `RoomTest`.
- **v0.3.2** – Neu: **Smash** (Drum-Bus mit Sample-Fit).
- **v0.3.1** – Neu: **Spit** (Beatbox → Drum-MIDI).
- **v0.3** – Scrub/Scrub Pro: Tiefen deutlich sanfter (Schwelle 2,5→3,5 dB, Deckel 14→9 dB, 90–180 Hz extra geschützt), Release 90→220 ms, Pro-Ketten weniger Low-Cut: das Lebendige der Stimme bleibt. Harun komplett neu als L/R-Layer für aufgenommene Doubles (kein Pitching). Dafocus: Hall-Netzwerk neu, mathematisch stabil, Limiter + NaN-Schutz, Stresstest (`DafocusStress`). Pro-Plugin-Farben.

## Bekannte Grenzen v0.1
- Keine Lizenzprüfung in Pro (kommt mit dem Shop: Paddle/Lemon Squeezy-Key).
- Kein Oversampling bei der Sättigung (bei hohem Mode-Amount leichte Aliasing-Spitzen möglich).
- Kein Resizing des Fensters.
- Kein AAX.

## Installer

**Windows** – `Mikser-Windows-Setup.exe` (NSIS). Erst `scripts\build-windows.ps1`, dann:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\make-installer-windows.ps1
```

Holt sich NSIS bei Bedarf über winget und legt `dist\Mikser-Windows-Setup.exe` an. Die Setup installiert alle Mikser-VST3 nach `Common Files\VST3`, löscht alte Fatboard-/FB-Namen und trägt sich unter „Apps" zum Deinstallieren ein. Skript: `installers/windows/mikser.nsi`. Unsigniert → SmartScreen einmal „Weitere Informationen → Trotzdem ausführen".

**macOS** – kein `.dmg`, sondern Terminal (kein Apple-Developer-Konto nötig). Auf einem Mac erst `sh scripts/build-mac.sh`, dann `sh scripts/package-mac.sh` → `dist/Mikser-Mac.zip`. Für Nutzer:

```sh
curl -fsSL https://mikser.app/mac | sh
```

Skript: `installers/mac/install.sh` (lädt `mikser.app/download/Mikser-Mac.zip`, kopiert VST3 + AU nach `~/Library/Audio/Plug-Ins/`, entfernt das Quarantäne-Flag, signiert lokal ad hoc, stößt den AU-Scan an). Entfernen: `curl -fsSL https://mikser.app/mac-uninstall | sh`. `MIKSER_SYSTEM=1` installiert für alle Nutzer.

**Veröffentlichen**: Beide Dateien nach `/var/lib/mikser/downloads/` auf den Server kopieren, die Download-Seite zeigt sie sofort an.

- **`Source/Platz/PlatzEngine.h` → `struct Settings`**
  Wie stark der Knopf wirkt (`offsetAt0/1`, `slope`, `maxCutDb`), welche Bänder zählen (`importance()`, `relevantBelowPeakDb`), Zeiten je Speed (`speedMs`). Offline-Test ohne JUCE: `g++ -O2 -std=c++17 -ISource/Platz Tests/PlatzTest.cpp && ./a.out`.
  **In FL Studio:** Platz auf den Mixer-Kanal, auf dem der ganze Beat liegt. Vocal-Kanal anwählen, unten am Beat-Kanal Rechtsklick auf den Send-Pfeil → „Sidechain to this track". Im Platz-Fenster oben links Zahnrad → Reiter „Processing" → Sidechain-Eingang auf den Vocal-Kanal stellen. Stimmt das Routing, steht im Plugin „Vocal linked".

- **Waves-Ersatz (Ton, Biss, Echo, Zwilling, Glut; für CLA-2A: Samt)**
  Alle Stellschrauben stehen als `TUNE`-Konstanten oben in `Source/<Name>/<Name>Engine.h`. Die Engines sind reines C++ ohne JUCE, jeder Test läuft einzeln: `g++ -O2 -std=c++17 -ISource/Ton Tests/TonTest.cpp && ./a.out`. Gemeinsamer Rahmen für Prozessor und Oberfläche: `Source/Common/FatboardKit.h`. Diese Plugins sind eigene Entwürfe nach bekannten Schaltungsprinzipien, keine Kopien, und klanglich noch nicht gegen die Originale verglichen.

- **Sog 0.3** (`Source/Sog/SogRenderer.h`, `SogProcessor.cpp`)
  Eigener Hall (16 Leitungen, leicht moduliert) statt des Standard-Halls; neue Regler **Sweep** (Filter öffnet zum Wort hin) und **Rise** (Tonhöhe steigt ins Wort, bis eine Oktave); fünfter Move **Freeze** (der Vokal als Fläche); Längen 1/8 bis 4 Takte. Der Wortanfang wird rückwärts gesucht (weiche Anfänge wie S, H, M), und **Auto** spielt den Clip selbst an der Stelle im Song, an der das Wort aufgenommen wurde (Capture bei laufendem Song). **Nudge** schiebt den Auto-Clip ±60 ms. Das aufgenommene Wort wird mit dem Projekt gespeichert (16 Bit, höchstens 2,5 s, einige hundert kB). Projekte von vor 0.3: Length wird beim Laden um eine Stufe verschoben, weil 1/8 neu davor steht.
