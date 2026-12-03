# Port Carverton Sessions

Ein Skateboard-Spiel im Stil von Skate 3 (EA). C++17, SDL2, OpenGL 3.3 Core.
Alle Texturen, Modelle und die Karte werden zur Laufzeit prozedural erzeugt. Es gibt keine externen Assets.

## Steuerung

| Taste | Aktion |
|---|---|
| W / Pfeil hoch | Anschieben |
| S / Pfeil runter | Bremsen (am Boden) |
| A / D, Pfeil links/rechts | Lenken (am Boden) |
| Strg / C (halten) | Ollie aufladen |
| Leertaste | Ollie abspringen, aus Grind springen |
| Pfeiltasten (in der Luft) | Flip-Tricks: links Kickflip, rechts Heelflip, runter Pop Shove-it, hoch 360 Flip |
| Q / E / F / G (in der Luft) | Grabs: Indy, Melon, Nose, Tail |
| F1 | Schatten: Aus / Mittel (2048, PCF) / Hoch (4096, Poisson) |
| F2 | Bloom an/aus |
| F3 | FXAA an/aus |
| F4 | Bewegungsunschaerfe an/aus |
| H | Grafik-Overlay mit den aktuellen Einstellungen |
| M | Marker setzen |
| T | Zum Marker teleportieren |
| Esc | Beenden |

Start mit `--fullscreen` fuer Vollbild.

## Grafik

Die Szene ist auf eine Golden-Hour-Stimmung im Skate-3-Stil abgestimmt. Alles wird prozedural erzeugt.

- **Licht:** tiefstehende warme Sonne, Hemisphaeren-Ambient (kuehler Himmel, warmer Bodenreflex), Fresnel-Rim, normalisierter Blinn-Phong-Glanz, gebackenes Vertex-AO (Kontaktabdunklung an Kanten, Treppen, Bowl und Rampen).
- **Schatten:** Sonnen-Shadow-Map mit Texel-Snapping (kein Flimmern), Normal-Offset, 3x3-PCF oder rotierender Poisson-Filter. Groesse 2048 oder 4096 (F1).
- **Materialien:** Dreck- und Nasspfuetzen in Weltkoordinaten auf Beton und Asphalt, Himmelsreflexion auf Metall und nassen Flaechen.
- **Nebel:** Distanznebel plus Hoehennebel, zur Sonne hin warm gestreut. Der Himmel nutzt dieselbe Horizontfarbe.
- **Himmel:** Farbverlauf, Sonnenscheibe mit Korona, zwei Wolkenschichten (Cumulus mit Sonnenschattierung, Cirrus), Horizontdunst.
- **Post-Processing:** ACES-Tonemapping, Farbgrading (leicht entsaettigt, tuerkise Schatten, warme Lichter), Vignette, Filmkorn, chromatische Aberration und radiale Bewegungsunschaerfe skaliert mit der Geschwindigkeit, zweistufiger Bloom (1/4 und 1/16 Aufloesung), optional FXAA.
- **Texturen:** Beton mit Fugen, Rissen, Flecken, Reifenspuren und Reliefschattierung, Asphalt, Holz mit Astloechern, abgenutztes Metall, Ziegel, Graffiti, Sticker-Atlas, Gras und lackierte Rails mit Rost. Mipmaps und anisotrope Filterung (GL_EXT_texture_filter_anisotropic, falls vorhanden).
- **Skater und Board:** verjuengte Gliedmassen mit Gelenken, Sneaker mit Sohle, Kappe, Haare, Gesicht; Board mit Schrauben, Kingpin, Buchsen und Radkernen. Beim Bail kippt der Koerper um und die Glieder schlackern.
- **Kamera:** nachlaufende Blickrichtung, Vorausblick entlang der Geschwindigkeit, geschwindigkeitsabhaengiges FOV, Kollisions-Pull-in, Absenken und FOV-Stoss bei der Landung, Shake.
- **Effekte:** Staub, Funken, Landungsringe, Radspuren und Speedlines.
- **HUD:** Trick-Popup mit Pop-in und Ausblenden, Combo-Timer-Balken unter dem Score.

Die Belichtungs- und Grading-Werte (`uExposure`, `uGrade` und die Tints in `COMPOSITE_FS`) sind ohne Testlauf mit Grafik gesetzt und muessen am Bildschirm nachjustiert werden.

## Bauen

Voraussetzungen: CMake >= 3.16, C++17-Compiler, SDL2, GLEW, OpenGL.

Linux (Debian/Ubuntu):

    sudo apt install build-essential cmake libsdl2-dev libglew-dev
    cmake -S . -B build
    cmake --build build -j
    ./build/skategame

macOS (Homebrew):

    brew install cmake sdl2 glew
    cmake -S . -B build && cmake --build build -j
    ./build/skategame

Windows (vcpkg, Visual Studio):

    vcpkg install sdl2 glew
    cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
    cmake --build build --config Release

CMake-Optionen: `SKATE_BUILD_GAME` (Spiel, Standard ON), `SKATE_BUILD_TESTS` (Tests, Standard ON).

## Tests und Pruefung

Die Kollisionslogik der Welt (`src/world_query.cpp`) braucht kein OpenGL und wird von `tests/test_world.cpp` getestet:

    ctest --test-dir build

Ohne SDL2/GLEW (z. B. in einer Sandbox) gibt es zwei Skripte, die Stub-Header in einem Temp-Ordner erzeugen:

    scripts/syntax_check.sh   # g++ -fsyntax-only fuer alle src/*.cpp
    scripts/run_tests.sh      # baut und startet die CPU-Tests

Das ersetzt keinen echten Build und keinen Lauf mit Grafik.

## Quellcode

| Datei | Inhalt |
|---|---|
| `src/main.cpp` | Fenster, Eingabe, Kamera, Render-Passes (Schatten, Himmel, Szene, Bloom, HUD) |
| `src/shaders.h` | GLSL-Quelltexte |
| `src/glcore.h` | Shader, Mesh, FBO, Linien- und Sprite-Batches |
| `src/geom.h` | `MeshBuilder` (Box, Zylinder, Kugel, Rampen, Bowl) |
| `src/texgen.*` | Prozedurale Texturen |
| `src/world.h`, `src/world.cpp` | Aufbau der Karte und der statischen Szene |
| `src/world_query.cpp`, `src/world_fields.h` | Kollisionsabfragen (Gelaende, Boxen, Hoehenfelder, Grind-Kanten) |
| `src/game.*` | Skater-Zustandsmaschine, Tricks, Grinds, Bail, Punkte, Partikel, Skater-Modell |
| `src/hud.h`, `src/vfont.h` | HUD und Vektorschrift |
| `src/gfx_settings.h` | Laufzeit-Grafikeinstellungen (F1 bis F4) |
| `src/math3d.h` | Vektor- und Matrixmathematik |

## Wie die Karte definiert ist

`World::build` in `src/world.cpp` setzt die Karte aus vier Teilen zusammen:

1. **Hoehenfelder** (`addHF`): analytische befahrbare Flaechen. Typ 0 und 2 sind Viertelrohre (Fuss `p0`, Radius `p1`), Typ 1 ist eine lineare Rampe von `p0` nach `p1`.
2. **Solide Boxen** (`solids`): Plattformen, Treppen, Ledges, Baenke. Sie liefern Oberflaechenhoehe und seitliche Kollision.
3. **Grind-Kanten** (`edges`): Liniensegmente fuer Rails, Ledges und Coping, mit Flag `rail`.
4. **Statische Geometrie** (`items`): Meshes mit Material, erzeugt ueber `MeshBuilder`.

Die Parameter der Bowl, der Plattform, der Treppe und der Mega-Rampe stehen als Konstanten in `src/world.h`.
