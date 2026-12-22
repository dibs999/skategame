# KANTSTEIN

Ein Skateboard-Spiel in C++17 und OpenGL. Du steuerst das Board direkt mit der Maus: zurückziehen,
flicken, Trick. Schauplatz ist Varnhaven, eine erfundene Hafenstadt mit zehn Bezirken und über hundert Street-Spots.

KANTSTEIN steht in der Tradition der Flick-Skate-Spiele, ist aber ein eigenständiges Spiel: Name, Stadt,
Figuren, Grafik und Musik sind eigene Arbeit; gemeinfreie Grundlagen (CC0) stehen in `CREDITS.md`.

## Steuerung

```
MAUS (Hauptsteuerung, wird im Spiel eingefangen)
  zurueckziehen            ducken, Gewicht auf den Tail
  nach vorn flicken        Ollie
  schraeg links / rechts   Kickflip / Heelflip
  erst zur Seite ziehen    Shuvits, Varials, 360 Flip, Hardflip, Laser Flip ...
  halb zurueck und halten  Manual (halb nach vorn: Nose Manual)
  in der Luft seitwaerts   Late Flip, zweimal gleiche Richtung: Double Flip
  linke / rechte Taste     Grab mit linker / rechter Hand, Maus tweakt
  rechte Taste am Boden    umschauen
  Mausposition beim Grind  50-50, 5-0, Nosegrind, Crooked, Smith ...
  Alle Gesten animiert im Menue unter TRICK BOOK.

TASTATUR
  W / S        pushen / bremsen          A / D     carven, in der Luft drehen
  SHIFT        pumpen, tucken, sprinten, an Autos festhalten
  S + A / D    Powerslide                R         Revert / Body Varial
  SPACE        einfacher Ollie           PFEILE    Tricks ohne Maus
  F            auf- und absteigen        M / T     Marker setzen / dorthin zurueck
  J            Spot bauen                C         Zeitlupe
  ENTER        Replay der letzten Sekunden: A/D spulen, W/S Tempo, C Kamera, LEERTASTE Pause
  V L O K N    Kamera, Tageszeit, Outfit, Deck, Radio
  BACKSPACE    abwerfen                  1-9, 0    Bezirk wechseln
  ESC          Pause                     TAB       Trickbuch
  Gamepad wird unterstuetzt (rechter Stick = Board, Trigger = Haende).

SPOTS
  Ueber die Stadt verteilt stehen gut hundert Spots, auf Minimap und Karte als kleine Quadrate.
  Der Steg an der Promenade fuehrt auf die Pontons der Marina. Wer ins Wasser faellt, steht kurz darauf wieder an Land.
  Wer das Hindernis benutzt und dort eine Line ueber die Zielpunktzahl bringt, dem gehoert der Spot. Kegel, Kartons und Muellsaecke lassen sich umfahren.
```

## Bauen

Linux (`libsdl2-dev`, `libglew-dev`):

```
cmake -B build -G Ninja && cmake --build build && ./build/skategame
```

`-DSKATEGAME_LTO=OFF` baut für die Entwicklung deutlich schneller. Windows baut die GitHub Action
`build-windows.yml`; ein Cross-Build mit MinGW läuft über `cmake/mingw-w64-x86_64.cmake`.

## Testen

`-DSKATEGAME_TESTS=ON` baut `flick_test`: spielt handähnliche Mausbewegungen bei 30 bis 240 fps ab und
prüft, welcher Trick erkannt wird.

`skategame --script datei.txt` fährt einen festen Ablauf mit 60 Schritten pro Sekunde ab (Eingaben, Spawns,
Bildschirmfotos, Zustandsausgaben). Die Befehle stehen über `runScriptFrame` in `src/main.cpp`.

Mit `--wav ton.wav` schreibt ein solcher Ablauf seinen Ton in eine Datei; `mix 0 0` schaltet darin Musik und
Umgebung stumm.

## Aufbau

| Datei | Inhalt |
| --- | --- |
| `flick_input` | Maus-/Stick-Gesten zu Tricks |
| `game` | Fahrphysik, Airs, Grinds, Landungen |
| `ragdoll` | Stürze |
| `replay` | Aufzeichnung der letzten Sekunden, vier Kameras |
| `audio` | kompletter Ton, live berechnet |
| `vehicle_mesh` | Karosserien für Verkehr und Parkplätze |
| `crowd` | Passanten und andere Skater |
| `world_harbor_dress` | Ausstattung von Hafen, Marina, Promenade und Strand |
| `shore` | Uferkarte: Abstand zur Wasserlinie, fuer Flachwasser und Schaum |
| `boats` | Boote, die in der Bucht fahren |
| `world_spots` | verteilt die Street-Spots auf freie Flächen |
| `hud`, `menu`, `ui_kit` | Oberfläche |
| `renderer`, `shaders` | Licht, Filmlook |
