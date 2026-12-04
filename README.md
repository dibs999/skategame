# Halvern Bay Sessions

Ein Skateboard-Spiel, dessen Spielgefuehl von Skate 3 inspiriert ist. C++17, SDL2, OpenGL 3.3 Core.
Alle Namen, Orte, Assets und Texte sind eigene Schoepfungen und stehen in keiner Verbindung zu EA.
Alle Texturen, Modelle und die Karte werden zur Laufzeit prozedural erzeugt. Es gibt keine externen Assets.

## Steuerung

Tricks laufen ueber **Stick-Flick**: Der rechte Stick (oder die Pfeiltasten, oder die Maus mit gehaltener rechter Maustaste) wird zurueckgezogen und dann in eine Richtung geschnippt. Das Zurueckziehen laedt den Pop (der Skater geht in die Hocke), die Bewegung danach bestimmt den Trick. Je laenger der Stick hinten gehalten wird und je schneller der Flick ist, desto hoeher der Ollie.

**Gamepad** (erster angeschlossener Controller, Hot-Plug wird unterstuetzt):

| Eingabe | Aktion |
|---|---|
| Linker Stick | Lenken; in der Luft seitlich: Body-Spin, vor/zurueck: Grab-Variante (vorne Nosegrab, hinten Tailgrab) |
| Rechter Stick | Stick-Flick (siehe Tabelle unten) |
| A oder X | Anschieben |
| B | Bremsen; B + linker Stick hart zur Seite (ab 4 m/s): Powerslide |
| LT / RT | Grab mit der vorderen / hinteren Hand (Melon / Indy) |
| Y | Zum Marker teleportieren |
| Steuerkreuz unten | Marker setzen |
| Steuerkreuz rechts | Zum naechsten Session-Spot springen |
| Back | Session-Menue mit den Spot Challenges |
| Steuerkreuz links | Spot Builder oeffnen / schliessen (siehe unten) |
| LB | Replay Editor oeffnen (siehe unten) |
| Start | Pause |
| In Menues | Steuerkreuz hoch / runter waehlen, A bestaetigen, B zurueck (im Session-Menue: laufende Challenge abbrechen) |

**Maus:** rechte Maustaste halten und die Maus bewegen. Die Bewegung ergibt einen virtuellen rechten Stick, der von selbst in die Mitte zurueckfedert. Maus zu dir ziehen ist "Stick zurueck", Maus wegschieben ist "Stick vor".

**Tastatur:**

| Taste | Aktion |
|---|---|
| W | Anschieben (in der Luft: Grab-Variante vorne) |
| S | Bremsen (in der Luft: Grab-Variante hinten) |
| A / D | Lenken, in der Luft Body-Spin (links / rechts) |
| Umschalt + Pfeil runter / hoch (halten) | Manual / Nose Manual (halber Stick-Ausschlag) |
| S + A / D | Powerslide (ab 4 m/s) |
| Pfeiltasten | Virtueller rechter Stick fuer Stick-Flick: runter = zurueck, hoch = vor, links/rechts = seitlich. Die zuletzt gedrueckte Taste zaehlt, zwei gleichzeitig (innerhalb 80 ms) gedrueckte Tasten ergeben eine Diagonale. Runter, dann hoch = Ollie; runter, dann links = Kickflip |
| Leertaste | Schneller Ollie, aus dem Grind springen |
| Strg / C (halten) | Ollie aufladen, Loslassen springt ab |
| Q / E (in der Luft) | Grab vordere / hintere Hand (Melon / Indy, mit W Nosegrab, mit S Tailgrab) |
| F / G (in der Luft) | Nosegrab / Tailgrab direkt |
| F1 | Schatten: Aus / Mittel (2048, PCF) / Hoch (4096, Poisson) |
| F2 | Bloom an/aus |
| F3 | FXAA an/aus |
| F4 | Bewegungsunschaerfe an/aus |
| H | Overlay mit Grafikeinstellungen und Stick-Flick-Uebersicht |
| N | Zum naechsten Session-Spot springen |
| M | Marker setzen |
| T | Zum Marker teleportieren |
| Tab | Session-Menue mit den Spot Challenges oeffnen / schliessen |
| B | Spot Builder oeffnen / schliessen (siehe unten) |
| R | Replay Editor oeffnen (siehe unten) |
| Esc / P | Pause (Weiter, Replay Editor, Challenge abbrechen, Hilfe, Beenden). Esc beendet das Spiel nicht mehr direkt, Beenden geht ueber "QUIT" im Pausemenue |
| Pfeil hoch / runter, Enter | In Menues waehlen und bestaetigen |
| K | Sound an/aus |

**Stick-Flick-Tricks** (Regular-Stance; "zurueck" heisst Stick zu dir ziehen, "rollen" heisst den Stick am Rand entlang drehen):

| Geste | Trick |
|---|---|
| zurueck, dann vor | Ollie |
| vor, dann zurueck | Nollie |
| zurueck, dann links | Kickflip |
| zurueck, dann rechts | Heelflip |
| zurueck, dann schraeg hinten links | Pop Shove-It |
| zurueck, dann schraeg hinten rechts | FS Shove-It |
| zurueck, dann schraeg vorne (links oder rechts) | Hardflip |
| zurueck, nach links rollen und zurueck nach schraeg hinten links | Varial Kickflip |
| zurueck, nach rechts rollen und zurueck nach schraeg hinten rechts | Varial Heelflip |
| zurueck, Halbkreis ueber links nach vorne | 360 Flip |
| zurueck, Halbkreis ueber rechts nach vorne | Laser Flip |
| zurueck, ganze Umdrehung | Impossible |
| vor, dann links / rechts | Nollie Kickflip / Nollie Heelflip |
| vor, dann schraeg vorne links / rechts | Nollie Shove-It / Nollie FS Shove-It |
| vor, Halbkreis ueber links / rechts nach hinten | Nollie 360 Flip / Nollie Laser Flip |
| in der Luft: direkt zur Seite oder schraeg schnippen (ohne Zurueckziehen) und innerhalb von 0,45 s loslassen | Spaeter Flip (Late Flick), z. B. links = Kickflip. Ein laenger gehaltener Stick ist eine Pose (z. B. fuer die Grind-Wahl) und loest nichts aus. Eine Stick-Bewegung, die beim Aufsetzen auf eine Kante noch laeuft, zaehlt als Grind-Pose und loest auch beim Loslassen keinen Flip aus; erst nach dem Zuruecknehmen in die Mitte geht wieder ein Late Flick |
| im Grind: zurueckziehen (oder vor) und schnippen, oder Leertaste | Aus dem Grind herausspringen bzw. mit der Flip-Geste herausflippen. Ein gehaltener Stick (Grind-Pose) beendet den Grind nicht |

Die Gesten-Tabelle steht datengetrieben in `src/flick.cpp` und ist oben in `src/flick.h` dokumentiert.

Start mit `--fullscreen` fuer Vollbild.

## Tricks

Alle Tricks laufen in `src/game_sim.cpp` (ohne GL) und sind in `tests/test_game.cpp` getestet. Jeder Trick verlaengert die laufende Line: Punkte mal Multiplikator, die Line wird bei der Landung oder nach 3 s ohne neuen Trick gutgeschrieben. Die letzten fuenf Tricks der Line stehen ueber dem Trick-Popup. Trick-Namen setzen sich aus ihren Teilen zusammen, z. B. `NOLLIE 360 KICKFLIP INDY` oder `SWITCH FS 180 HEELFLIP`.

| Trick | Steuerung | Details |
|---|---|---|
| Rollen und Anschieben | Anschieben (A/X, Tastatur W), Bremsen (B, Tastatur S) | Ein kleiner, fester Rollwiderstand plus Luftwiderstand (quadratisch mit der Geschwindigkeit) statt einer linearen Bremse: das Board rollt nach dem Anschieben weit aus (aus 5 m/s gut 35 m, aus 9 m/s rund 100 m), auf einem langen Gefaelle wie dem der Huegelstrasse (1 zu 6) pendelt sich die Geschwindigkeit bei etwa 19 m/s ein. Anschieben erreicht nach rund 5 s etwa 9 m/s, weiter schiebt das Bein nicht. Bremsen stoppt aus 8 m/s nach etwa 2,5 m. |
| Manual / Nose Manual | Rechter Stick leicht zurueck / leicht vor halten (etwa halber Ausschlag), Tastatur Umschalt + Pfeil runter / hoch | Balance wie beim Grind: zu tief gehalten kippt das Board (Bail "CASED THE MANUAL"), Stick loslassen beendet den Manual. Punkte pro Meter, aber erst ab 0,5 s und 1 m: kurzes Antippen zaehlt nicht. Ein Manual direkt nach einem Manual derselben Line (ohne Trick dazwischen) bringt keinen hoeheren Multiplikator, keinen weiteren Trick und keine 60 Grundpunkte, und seine Meterpunkte halbieren sich mit jeder Wiederholung (x0,5, x0,25, ...). Viele kurze Manuals hintereinander bringen so nie mehr als ein langer. Aus dem Manual geht jeder Stick-Flick (Ollie, Flips). Wer mit dem Stick im Manual-Bereich landet, faehrt direkt in den Manual und die Line laeuft weiter. Manual-Pads der Karte funktionieren damit wie erwartet. |
| Powerslide | Bremsen + hart lenken ab 4 m/s (Gamepad B + linker Stick, Tastatur S + A/D) | Das Board dreht quer, starke Reibung, Staub und Funken. Endet unter 1,5 m/s oder beim Loslassen. |
| Body-Spin | In der Luft linker Stick seitlich (Tastatur A/D) | Bis 2,5 Umdrehungen pro Sekunde, Schwung vom Carven vor dem Absprung wird mitgenommen. Bei der Landung wird auf das naechste Vielfache von 180 Grad eingerastet: innerhalb von 35 Grad zaehlt der Spin (`FS 180`, `BS 180`, `360`, `540`), sonst Bail "OVER-ROTATED". Nach einer halben Drehung faehrt der Skater Switch, folgende Tricks bekommen das Praefix `SWITCH`. |
| Revert | Nach einem 180 bei der Landung bremsen oder lenken | Der Skater dreht auf dem Boden weiter in die alte Stance zurueck. Die Line wird nicht gutgeschrieben, sondern laeuft weiter. |
| Grinds | Board laengs zur Kante landen, rechter Stick beim Aufsetzen: Mitte 50-50, vor Nosegrind, zurueck 5-0, schraeg vorne Crooked, schraeg hinten links Smith, schraeg hinten rechts Feeble | Jede Variante hat eigene Board-Haltung und Punkte (Grundpunkte plus Punkte pro Meter). Balance mit dem linken Stick. Die Pose darf schon in der Luft gehalten werden. Ein Flip, der beim Aufsetzen noch nicht gefangen ist, endet im Bail "FLIPPED INTO THE RAIL". Schliesst am Kantenende ein Segment an, das hoechstens etwa 35 Grad abknickt (Kink-Rail, Coping von Bowl und Pool), laeuft derselbe Grind darauf weiter und zaehlt als ein Trick; Skater, Board und Kamera drehen sich dabei weich in die neue Richtung statt am Gelenk zu springen. An einer Ledge-Ecke (90 Grad) endet der Grind: der Skater rollt geradeaus ab und wird bis zur Landung weder auf dieselbe Kante noch auf eine Kante an dieser Ecke gezogen, und auch nicht auf eine Kante, die er unter mehr als etwa 35 Grad kreuzt (z. B. Hip-Kanten oder Lips darunter). Wird ein Grind langsamer als 0,5 m/s, faellt der Skater von der Kante und landet. |
| Slides | Board quer zur Kante landen (z. B. mit einem 90-Grad-Spin): Boardslide; Stick vor Noseslide, zurueck Tailslide; auf Ledge oder Coping mit Schwung ueber die Kante Lipslide | Slides bremsen staerker als Grinds. |
| Wallride | In der Luft schraeg (unter 40 Grad) und schneller als 5 m/s an eine Wand, die hoeher als 1,2 m ist | Bis 0,9 s an der Wand mit verringerter Schwerkraft. Leertaste oder ein Stick-Flick mit Zurueckziehen springt ab (Wallie-Bonus, auch mit Flip). Frontal gegen die Wand bleibt ein Bail. Wer in der Luft nur langsam (unter 3,5 m/s) seitlich an eine Wand driftet, z. B. aus einem schraegen Vert-Air, streift sie nur und faellt daneben herunter. |
| Slow-Motion | automatisch | Am Scheitelpunkt, wenn die Line (Punkte schon mit Multiplikator) ueber 5000 liegt oder ein Trick aus Spin, Flip und Grab besteht: die Zeit laeuft fuer etwa 0,8 s mit 45 Prozent, das Bild wird leicht entsaettigt. Kamera und Gesten laufen in Echtzeit weiter. |
| Rampen und Vert | automatisch | Kicker, Bank-Kanten und Copings schiessen den Skater auch ohne Ollie entlang der Rampe in die Luft; auf fast senkrechten Quarterpipes geht es gerade nach oben ueber das Coping und zurueck auf die Transition (ohne Deck dahinter, z. B. am Spine, fliegt der Skater hinueber), vom Deck aus rollt er in die Rampe ein, und Landungen auf Schraegen behalten die Geschwindigkeit entlang der Flaeche. |
| Slam-Wertung | automatisch beim Bail | Banner "SLAM SCORE": Punkte aus Aufprallgeschwindigkeit, Fallhoehe und Ueberschlagen, dazu die getroffenen Koerperteile (z. B. `LEFT WRIST`, `TAILBONE`, `RIBS`). Beim Aufstehen erscheint `SLAM SCORE` mit dem Ergebnis, der beste Wert steht oben links unter dem Gesamtscore. |

Board und Skater: Das Board liegt jetzt laengs zur Fahrtrichtung und der Skater steht seitlich darauf (Regular: linker Fuss vorne, Brust zur Zehenseite). Manual, Nose Manual, Powerslide, Wallride, Spins und jede Grind- und Slide-Variante haben eigene Posen in `src/game.cpp`.

## Challenges

Jeder der 17 Spots hat zwei bis drei **Spot Challenges** mit eigenen Namen (Tabelle in `src/challenge.cpp`). Eine Challenge wird im Session-Menue gestartet: der Skater wird zum Spot teleportiert und die Uhr laeuft. Nur die laufende Challenge zaehlt, sie endet mit Erfolg (Banner "CHALLENGE COMPLETE", Jingle) oder mit "CHALLENGE FAILED", wenn die Zeit ablaeuft (`TIME UP`) oder der Skater sich mehr als 65 m vom Spot entfernt (`LEFT THE SPOT`, auch per Session Marker oder `N`). Ab 50 m warnt das Panel mit "BACK TO THE SPOT". Geschaffte Challenges bleiben geschafft und koennen fuer einen besseren Wert wiederholt werden.

| Typ | Ziel | Beispiel |
|---|---|---|
| Punkte auf Zeit | Gutgeschriebene Lines muessen zusammen die Zielpunktzahl erreichen | `GAP TAX`: 2500 Punkte in 45 s |
| Trick am Spot | Einen bestimmten Trick im Umkreis von 28 m um den Spot landen (der Trickname muss den Teil enthalten, z. B. `KICKFLIP` zaehlt auch `NOLLIE KICKFLIP`) | `KICKFLIP THE PLAZA GAP`, `SPINE TINGLER` (zwei 180er) |
| Grind-Distanz | Ein einzelner Grind oder Slide mit Mindestlaenge | `SALT RAIL`: 8 m |
| Manual-Distanz | Ein einzelner Manual mit Mindestlaenge | `PAD PATIENCE`: 8 m |
| Slam-Wertung | Ein Bail mit mindestens dieser Slam-Wertung (zaehlt beim Aufstehen) | `GRAVITY BILL`: 1500 |
| Combo-Laenge | Eine gutgeschriebene Line mit mindestens so vielen Tricks | `POOL PARTY LINE`: 4 Tricks |

Das Panel oben links zeigt Name, Ziel, Fortschritt, Balken und Restzeit (unter 10 s rot). Die Minimap zaehlt die geschafften Challenges, Spots mit allen geschafften Challenges sind gruen, teilweise geschaffte gelb.

## Spot Builder

Mit dem **Spot Builder** (Taste `B`, Gamepad Steuerkreuz links) stellt man eigene Obstacles auf ebenen Boden auf Strassenniveau, ueberall auf der Karte. Der Skater bleibt stehen, solange der Builder offen ist (die Simulation ruht wie im Menue), und der Builder laesst sich nur am Boden und ohne laufende Challenge oeffnen. Vor dem Skater (2,5 bis 8 m, auf 0,5 m eingerastet) zeigt ein Umriss das naechste Objekt: gruen, wenn es dort hinpasst, rot mit Grund im Panel, wenn nicht. Das Objekt zeigt in Blickrichtung des Skaters (auf 90 Grad gerundet), so faehrt man nach dem Schliessen direkt darauf zu.

| Tastatur | Gamepad | Aktion |
|---|---|---|
| Pfeil links / rechts | LB / RB | Objekt wechseln |
| R | Y | Um 90 Grad drehen |
| A / D, W / S | Linker Stick | Skater auf der Stelle drehen, Abstand der Vorschau aendern |
| Enter | A | Platzieren |
| Rueckschritt | X | Letztes Objekt entfernen |
| Entf / X (zweimal) | Back (zweimal) | Alle Objekte entfernen: der erste Druck fragt nur nach (`CLEAR ALL? PRESS AGAIN`), erst der zweite direkt danach leert, jede andere Builder-Aktion bricht ab |
| B / Esc | B / Steuerkreuz links | Builder schliessen |

| Objekt | Masse | Fahrverhalten |
|---|---|---|
| `KICKER` | 2 x 2 m, 0,7 m hoch, Stahlkante | Schiesst den Skater ohne Ollie in die Luft |
| `QUARTER PIPE` | 3 m breit, Radius 1,8 m, Deck und Metall-Coping | Transition mit Vert-Air, Coping grindbar |
| `FLAT RAIL` | 5 m, 0,5 m hoch | Grinds und Slides |
| `LOW LEDGE` | 4 x 0,8 m, 0,4 m hoch, Winkeleisen | Ledge-Grinds an allen vier Kanten |
| `BOX RAIL` | 4 m Holzbox mit Flatbar in 0,5 m | Rail-Grinds ueber der Box |
| `BANK` | 2,5 m Schraege auf 0,9 m, 1 m Deck | Hochfahren, vom Deck droppen, Deck-Kanten grindbar |

Platzierte Objekte sind echte Kollision (Hoehenfelder, Boxen und Grind-Kanten in `World::applyDrops`, `src/builder.cpp`) und funktionieren in allen vier Ausrichtungen. Abgelehnt wird ein Platz ausserhalb der Karte (`OUT OF BOUNDS`), auf Gebaeuden, Bordsteinen, Moebeln und Kanten (`BLOCKED`), auf Schraegen, Rampen, im Bowl oder im Kanal (`NOT FLAT`), zu nah an einem anderen Objekt (`OVERLAPS OBJECT`), direkt am Skater (`TOO CLOSE`), an einem Taubenplatz (`PIGEON SPOT`, die Tauben kommen immer dorthin zurueck), ueber einem Fussgaenger (`SOMEONE IN THE WAY`, er steht still, solange der Builder offen ist) und ab 12 Objekten (`LIMIT REACHED`). Fussgaenger, die spaeter auf ein Objekt zulaufen, drehen davor um. Entfernen und Leeren stellen die Kollision der festen Karte exakt wieder her.

## Replay Editor

Das Spiel zeichnet laufend die letzten 30 Sekunden auf: Skater, Board und beim Bail das wegfliegende Board, 60 Bilder pro Sekunde in Echtzeit. Slow-Motion-Stellen bekommen dadurch mehr Bilder pro simulierter Sekunde und laufen im Replay ebenfalls langsam. Der **Replay Editor** (Taste `R`, Gamepad LB oder `REPLAY EDITOR` im Pausemenue) haelt die Simulation an und spielt den Clip ab dem Anfang ab. Beim Verlassen geht das Spiel genau dort weiter, wo es angehalten wurde. Mit dem Spot Builder platzierte Objekte bleiben im Replay so stehen, wie sie gerade sind.

| Tastatur | Gamepad | Aktion |
|---|---|---|
| Leertaste / Enter | A | Abspielen / Pause (am Ende: von vorne) |
| Pfeil links / rechts, A / D | Linker Stick | Vor- und zurueckspulen (haelt die Wiedergabe an) |
| Pfeil hoch / runter | Steuerkreuz hoch / runter | Geschwindigkeit 0,25x, 0,5x, 1x, 2x |
| C | Y | Kamera wechseln |
| Pos1 | X | Zum Anfang des Clips |
| R / Esc | B | Zurueck ins Spiel |
| P | Start | Zum Pausemenue |

| Kamera | Bild |
|---|---|
| `FOLLOW CAM` | Filmer etwa 3 m hinter dem Skater |
| `TRIPOD` | Stativ 6 m rechts neben dem Skater an der Abspielposition in 1,5 m Hoehe (beim Oeffnen, beim Wechsel auf `TRIPOD` und nach Pos1 / X), schwenkt mit dem Skater. Ist er mehr als 20 m weg oder steht etwas zwischen Stativ und Skater, wird das Stativ neben ihm neu aufgestellt (harter Schnitt, auch beim Spulen). Verdeckt eine Wand die rechte Seite, steht es links oder naeher dran |
| `FISHEYE LENS` | Tief und nah am Board, Weitwinkel mit starkem Fischauge (`uDistort` im Composite-Pass) |
| `ORBIT` | Kreist langsam um den Skater |

Alle Kameras werden wie die Spielkamera gegen Waende und Boden geprueft (`replayCamera` und `replayTripod` in `src/camera.cpp`, getestet). Das HUD zeigt statt der normalen Anzeigen eine Zeitleiste mit Abspielposition, markierten Slow-Motion-Stellen und orangen Schnittmarken, Zeit, Geschwindigkeit, Kamera und den Trick-Namen des Moments. Rollen-, Grind- und Slide-Klang folgen dem abgespielten Skater, solange der Clip laeuft. Die Aufzeichnung (`src/replay.cpp`) speichert pro Bild genau die Felder, die das Zeichnen von Skater und Board braucht, dazu Grind-Richtung und Bodennormale; Positionen werden linear, Winkel auf dem kuerzeren Weg interpoliert, Zustaende kommen vom naeheren Bild. Eine Spot-Builder-Sitzung (der Skater bleibt stehen und dreht sich auf der Stelle) ist im Clip ein Schnitt: ueber diese Stelle wird nicht interpoliert, genau wie bei einem Teleport.

## Leben in der Stadt

Halvern Bay ist nicht mehr leer: rund 24 **Fussgaenger** laufen die Gehwege an der Main Street, zwei Spuren auf dem Boardwalk und zwei Runden auf der Plaza ab, jeder mit eigener Jacke, Hose, Hautfarbe, Frisur, Groesse und Schritttempo (1,1 bis 1,6 m/s). Die Wege liegen auf ebenem Boden und halten Abstand zu Laternen, Baenken, Kerbs und Rails (getestet).

- **Ausweichen:** Kommt der Skater auf weniger als 4 m auf jemanden zu, bleibt die Person stehen und macht bis zu 1,3 m Platz, zur Seite, auf der sie schon steht (frontal: zu einer festen Seite). Ist dort eine Laterne oder Wand, weicht sie zur anderen Seite aus. Danach geht sie auf ihren Weg zurueck.
- **Jubel:** Wer im Umkreis von 15 m steht, wenn eine Line mit mindestens 500 Punkten landet, bleibt 1,5 s stehen, reisst die Arme hoch und huepft. Dazu kommt ein kurzer Jubel aus dem Synthesizer.
- **Zusammenstoss:** Wer schneller als 3,5 m/s in jemanden hineinrollt (oder in der Luft unter Kopfhoehe gegen jemanden fliegt), stuerzt mit `WATCH OUT`. Die Slam-Wertung bekommt 150 Punkte und den Teil `BYSTANDER` dazu, die Person faellt um und steht nach 2,6 s wieder auf. Langsamer prallt der Skater nur ab und verliert den groessten Teil seines Tempos.
- **Tauben:** Vier Schwaerme mit je 6 bis 10 Tauben sitzen auf der Plaza, noerdlich der Main Street und auf dem Boardwalk und picken herum. Rollt der Skater schneller als 2 m/s auf weniger als 3 m vorbei oder landet er auf weniger als 6 m, fliegen sie mit Fluegelschlag auf und davon und kommen nach 8 bis 12 s zurueck an ihren Platz.
- Mit dem Spot Builder auf einen Weg gestellte Objekte versperren ihn: Fussgaenger drehen davor um und laufen in die andere Richtung weiter.
- Im Replay Editor stehen Fussgaenger und Tauben still (wie die ganze Simulation), sie werden nicht mit aufgezeichnet.

Die Simulation (`src/ambient.cpp`) ist ohne GL und mit festem Seed deterministisch, die Figuren werden wie der Skater aus Kapseln, Kugeln und Quadern gebaut, im Umkreis von 70 m um die Kamera gezeichnet und werfen Schatten.

## Menue und Pause

- **Session-Menue** (Tab / Back): alle Challenges, nach Entfernung zum Spot sortiert (naechster zuerst), mit Spot, Entfernung und Status (`OPEN`, `RUNNING`, `BEATEN`). Pfeil hoch / runter oder Steuerkreuz waehlt (die Liste scrollt), Enter / A startet. Esc / B bricht eine laufende Challenge ab, ohne laufende Challenge schliesst es das Menue. Tab / Back schliesst immer.
- **Pause** (Esc, P oder Start): `RESUME`, `REPLAY EDITOR` (sobald etwas aufgezeichnet ist), `ABORT CHALLENGE` (nur waehrend einer Challenge), `HELP` (Steuerung fuer Tastatur, Maus und Gamepad) und `QUIT`. Esc, P, Start oder B setzt das Spiel fort.
- Waehrend Menue, Pause, Hilfe, Spot Builder und Replay Editor steht die Simulation still.

## Sound

Der gesamte Sound wird zur Laufzeit synthetisiert (`src/audio.cpp`, ohne Samples und ohne Musik): Rauschen, Sinus-Teiltoene, einpolige Filter und Huellkurven. Ausgabe ueber SDL-Audio mit 48 kHz, Mono, Float, 512 Frames. Gibt es kein Audiogeraet, erscheint eine Warnung und das Spiel laeuft stumm weiter. `K` schaltet den Sound stumm.

| Klang | Herkunft |
|---|---|
| Rollen | gefiltertes Rauschen plus tiefes Rumpeln, Helligkeit und Lautstaerke steigen mit der Geschwindigkeit. Beton hat Fugen-Klicks alle 2 m, Holz (Boardwalk) dunkler mit Planken-Klacken, Asphalt (Strassen, Parkplatz) rauer ohne Fugen |
| Pop | kurzer Tail-Klick und fallender Holzton |
| Landung | dumpfer Schlag, Lautstaerke nach Aufprallgeschwindigkeit |
| Grind | Rails: metallischer Klang aus drei unharmonischen Teiltoenen; Ledges und Coping: bandpassgefiltertes Kratzen |
| Powerslide | Zischen (hochpassgefiltertes Rauschen) |
| Bail | tiefer, langer Aufprall |
| Menue | kurze Blips, Jingle aufwaerts bei geschaffter, abwaerts bei verpasster Challenge |
| Jubel | bandpassgefiltertes Rauschen mit drei schwankenden Stimmen, wenn Fussgaenger eine grosse Line bejubeln |
| Tauben | Fluegelflattern (Rauschstoesse im Takt des Fluegelschlags), wenn ein Schwarm auffliegt |

`Game::events` (POP, LAND, GRIND_START/END, BAIL, TRICK, CHALLENGE_DONE/FAIL, CHEER, PIGEONS) verbindet Simulation und Sound: `main.cpp` liest die Liste einmal pro Frame, loest die Klaenge aus und leert sie. Parameter und Trigger werden nur zwischen `SDL_LockAudioDevice` und `SDL_UnlockAudioDevice` gesetzt, der Audio-Callback sieht also nie einen halb geschriebenen Zustand.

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
- **Kamera:** nachlaufende Blickrichtung, Vorausblick entlang der Geschwindigkeit, geschwindigkeitsabhaengiges FOV, Kollisions-Pull-in mit Mindestabstand, der selbst gegen Waende geprueft wird (Ausweichpunkte ueber und neben dem Skater, sonst bleibt die Kamera stehen; `src/camera.cpp`, getestet), Absenken und FOV-Stoss bei der Landung, Shake.
- **Effekte:** Staub, Funken, Landungsringe, Radspuren und Speedlines.
- **HUD:** Trick-Feed unten links (aktueller Trick mit Pop-in, die vorigen Tricks der Line stapeln sich darueber und blenden nach oben aus), Line-Score mal Multiplikator mit Combo-Timer unten in der Mitte, waagrechter Balance-Balken beim Grind, senkrechter beim Manual, Challenge-Panel oben links, Slow-Motion-Anzeige, SLAM-SCORE-Panel mit Koerperteilen nach einem Bail, Minimap mit Challenge-Zaehler.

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

Die Kollisionslogik der Welt (`src/world_query.cpp`) und die Kameraplatzierung (`src/camera.cpp`) werden von `tests/test_world.cpp` getestet, die Skater-Simulation (`src/game_sim.cpp`), die Stick-Flick-Erkennung (`src/flick.cpp`), der Spot Builder (`src/builder.cpp`), die Replay-Aufzeichnung (`src/replay.cpp`) und Fussgaenger und Tauben (`src/ambient.cpp`) von `tests/test_game.cpp`, die Spot Challenges (`src/challenge.cpp`), die Event-Liste und der Synthesizer (`src/audio.cpp`) von `tests/test_systems.cpp`. Nichts davon braucht OpenGL oder ein Audiogeraet:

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
| `src/world.h`, `src/world.cpp` | Meshes der Karte, nach Zonen und Material gebatcht (Bounding-Spheres fuer Culling) |
| `src/world_layout.cpp` | `World::buildCollision`: Boxen, Hoehenfelder, Grind-Kanten, Props und Spots (ohne GL, getestet) |
| `src/world_query.cpp`, `src/world_fields.h` | Kollisionsabfragen (Gelaende, Boxen, Hoehenfelder, Grind-Kanten) |
| `src/camera.h`, `src/camera.cpp` | Kameraplatzierung mit Wandpruefung und Ausweichpunkten, Replay-Kameras (ohne GL, getestet) |
| `src/game.h`, `src/game_sim.cpp` | Skater-Zustandsmaschine, Flip- und Grind-Tabelle, Manuals, Powerslides, Spins, Wallrides, Slow-Motion, Bail mit Slam-Wertung, Punkte, Partikel (ohne GL, getestet) |
| `src/game.cpp` | Meshes und Zeichnen von Skater und Board |
| `src/flick.h`, `src/flick.cpp` | Stick-Flick-Gestenerkennung fuer den rechten Stick (ohne GL, getestet) |
| `src/challenge.h`, `src/challenge.cpp` | Spot Challenges: Tabelle pro Spot, Uhr, Hooks fuer Tricks, Lines, Grinds, Manuals und Slams (ohne GL, getestet) |
| `src/builder.h`, `src/builder.cpp` | Spot Builder: Objekttabelle, Platzierungspruefung, Vorschau-Umriss und `World::applyDrops` (ohne GL, getestet) |
| `src/replay.h`, `src/replay.cpp` | Replay Editor: Ringpuffer der letzten 30 s, Interpolation, Wiedergabe, Spulen und Tempo (ohne GL, getestet) |
| `src/ambient.h`, `src/ambient.cpp` | Fussgaenger (Wege, Ausweichen, Jubel, Sturz) und Taubenschwaerme (ohne GL, getestet) |
| `src/audio.h`, `src/audio.cpp` | Prozeduraler Synthesizer fuer Rollen, Pop, Landung, Grind, Slide, Bail und UI-Klaenge, Untergrund-Zuordnung (ohne SDL und GL, getestet) |
| `src/hud.h`, `src/vfont.h` | HUD, Session-Menue, Pause- und Hilfe-Overlay, Replay-Zeitleiste, Vektorschrift |
| `src/gfx_settings.h` | Laufzeit-Grafikeinstellungen (F1 bis F4) |
| `src/math3d.h` | Vektor- und Matrixmathematik |

## Die Karte: Halvern Bay

Die Karte ist 212 x 146 m gross (x von -100 bis 112, z von -70 bis 76; Norden ist -z). Der Skater wird an diesen Grenzen festgehalten (`World::WX0..WZ1`, getestet). Im Norden und Westen schliessen Haeuserreihen die Karte ab, im Osten eine Graffiti-Mauer, im Sueden die Seemauer am Wasser. In der Ferne stehen Skyline und Meer.

**Spots** (mit `N` der Reihe nach anspringen, auf der Minimap oben rechts als Raute markiert, im Spiel mit orangem Fahnenmast; Challenges der neuen Spots: `STORM DRAIN STROLL`, `CHANNEL SURFER`, `BUILT NOT BOUGHT`, `KINK CRUSADE`, `PAINT SCRAPER`, `KICK THE BRICKS`):

| # | Spot | Lage (x, z) | Inhalt |
|---|---|---|---|
| 1 | Plaza Stairs | 20, -22 | Plateau, 5er-Treppe, zwei Handrails, Hubbas links und rechts |
| 2 | Plaza Gap | 18, -33 | zwei Ledge-Decks mit 8 m Gap, Auffahrts- und Abfahrtsbank |
| 3 | Manual Pad | 40, -3 | flache Manual-Platte mit Kanten, daneben Ledge und Flatbar |
| 4 | Bowl | -20, -26 | runde Bowl (R 10, 2,6 m tief) mit Coping |
| 5 | Pool | -50, -26 | kleinerer Pool (R 7, 2,2 m tief) mit Coping |
| 6 | Pyramid | -62, -50 | echte Pyramide: vier Banks (je zwei in x und z), Top mit Ledges, Hip-Ecken mit grindbaren Hip-Kanten, daneben die Quarter |
| 7 | Euro Gap | -37, -50 | Quarter-Pipe, Bank, zwei Decks mit 8 m Gap, Abfahrtsbank |
| 8 | Spine | -6, -52 | zwei Rueckseite an Rueckseite stehende Quarters mit Coping-Grat |
| 9 | Mega Ramp | 53, 40 | Tower, Roll-in, Kicker (2,6 m), Landung ab 2,2 m, Big Quarter (bestehend) |
| 10 | Rooftop | -80, 7 | 3 m hohes Podest mit Ledges und Roof-Rail, Zufahrt ueber eine Bank |
| 11 | Hilltop | 64, -43 | Plateau mit Rail, 36 m lange Downhill-Strasse mit 6 m Gefaelle, unten eine 2,2 m hohe Quarterpipe vor der Graffitiwand als Auslauf (wer ungebremst runterrollt, bekommt Vert-Air und rollt die Strasse wieder hoch). Nach Norden steht eine 8 m hohe Wand ueber jedem Vert-Air, das Suedende ist offen: an der Graffitiwand entlang kommt man von der Strasse an den Fuss der Huegelstrasse und hinauf zum Plateau, und ein schraeger Vert-Air nach Sueden landet auf der Strasse davor |
| 12 | Main Street | -60, 57 | Strasse mit Mittellinie, Zebrastreifen, Kerbs mit Kerb Cuts, parkende Autos |
| 13 | Parking Lot | -48, 36 | Asphaltplatz mit Lot Rail, Barrier-Ledges, Zaun, Dumpster |
| 14 | Boardwalk | -70, 68 | Holzpromenade mit Flat Rails, Stage, Ledge-Reihe, Baenken und Seemauer mit Handrail |
| 15 | Floodway Ditch | 58, 14 | 40 m langer, 2 m tiefer Betonkanal mit flachem Boden, runden Banks, Roll-ins an beiden Enden, grindbaren Lips und einer Ledge oben |
| 16 | Backlot DIY | -10, -14 | selbstgebaute Holz-Quarter mit Coping, Kinked Rail (flach, runter, flach), kleine Bank an eine bemalte Wand, Beton-Huckel |
| 17 | Kicker Wall | 56, -19 | Holz-Kicker schraeg auf eine 3,4 m hohe bemalte Wand: anschieben, am Kicker ollien, Wallride |

**Szenerie** (`World::props`, Meshes per `MeshBuilder`-Helfer in `src/geom.h`): Gebaeude in Backstein, Beton und Farbe mit Fensterraster (teils beleuchtet), Markisen, Schildern und Graffiti; Baeume, Laternen, Baenke, Muelleimer, Poller, Hydranten, Dumpster, parkende Autos, Zaeune, Pflanzkuebel mit Blumen, Billboards, Graffiti-Mauern und eine Rasenflaeche. Sticker aus dem 4x4-Atlas `TexSet::stickers` kleben 1 cm vor Laternenmasten, Billboard-Masten, Muelleimern, Dumpstern, Waenden, Ledge-Seiten und Rail-Pfosten (Motiv pro Prop fest aus dem Seed). Jedes befahrbare Objekt hat `SolidBox`- und `GrindEdge`-Eintraege.

**Performance:** statische Meshes werden pro Material und 53-m-Zelle zusammengefasst. `main.cpp` verwirft Zellen ausserhalb des Sichtkegels und Schattenwerfer ausserhalb der Schattenbox. Die Schattenbox (80 m) und der Nebel (Dichte 0,0035) sind auf die groessere Karte abgestimmt.

## Wie die Karte definiert ist

`World::buildCollision` in `src/world_layout.cpp` (ohne OpenGL, wird von den Tests aufgerufen) setzt die Kollisionsdaten und Props zusammen, `World::build` in `src/world.cpp` erzeugt daraus die Meshes. Es gibt vier Datenarten:

1. **Hoehenfelder** (`g_fields`): analytische befahrbare Flaechen. In x-Richtung: Typ 0 und 2 sind Viertelrohre (Fuss `p0`, Radius `p1`, steigend mit +x bzw. -x), Typ 1 ist eine lineare Rampe von `p0` bei `x0` nach `p1` bei `x1`. In z-Richtung spiegeln Typ 3 (Rampe von `p0` bei `z0` nach `p1` bei `z1`), Typ 4 (Viertelrohr steigend mit +z) und Typ 5 (steigend mit -z) diese Formen. Typ 6 ist eine Hip-Ecke der Pyramide (Hoehe `p0` mal Minimum der beiden Rampen, `p1` codiert die innere Ecke). Bowl, Pool und der Floodway Ditch sind Senken in `World::terrainHeight`.
2. **Solide Boxen** (`solids`): Plattformen, Treppen, Ledges, Gebaeude, Baenke. Sie liefern Oberflaechenhoehe und seitliche Kollision.
3. **Grind-Kanten** (`edges`): Liniensegmente fuer Rails, Ledges und Coping, mit Flag `rail`.
4. **Props und Spots** (`props`, `spots`): Szenerie und benannte Session-Punkte.

Die Parameter der Bowl, des Pools, der Plattform, der Treppe, der Mega-Rampe und der Kartengrenzen stehen als Konstanten in `src/world.h`.
