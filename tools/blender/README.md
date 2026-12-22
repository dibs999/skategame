# Modelle

Fahrer, Board, Passanten und Requisiten entstehen mit Blender als Python-Modul (`pip install bpy`, Python 3.13).
Die Skripte erzeugen alles neu; ins Spiel kommen nur die fertigen Dateien in `assets/models`.

| Schritt | Skript |
| --- | --- |
| Körper in die Spielpose bringen, Gelenkgewichte | `rider_body.py <bundle.blend> <arbeitsordner>` |
| Hoodie, Jeans und Kapuze als Stoff simulieren | `rider_cloth.py body.blend <ziel>.blend hoodie\|jeans\|hood` |
| Schuhe aus der Fußform | `rider_shoes.py body.blend shoes.blend` |
| Kappe und Mütze | `rider_hat.py body.blend hat.blend` |
| Leichte Netze, Backen, Bemalen | `rider_build.py <arbeitsordner> skin\|hoodie\|jeans\|shoe\|cap\|beanie 2048` |
| Board | `board.py <arbeitsordner> deck\|truck\|wheel 2048` |
| Passanten | `people.py <bundle.blend> <arbeitsordner> bodies 0`, dann `m1 m2 m3 f1 f2` mit 1024 |
| Straßenmöbel in den Maßen der Kollision | `street.py <arbeitsordner> bench\|bin\|dumpster\|pallet\|cone\|bollard\|bollard_y 1024` |
| Bäume, Palmen, Büsche, Gras, ferne Bäume als Bild | `trees.py <arbeitsordner>` |
| Berge am Horizont mit Flusserosion | `hills.py <arbeitsordner> a\|b\|c` |
| Autos (Kombi, Bus, Pickup) | `cars.py <arbeitsordner> a\|b\|c` |
| Requisiten von Poly Haven holen und ausdünnen | `props.py <arbeitsordner> [name ...]` |
| Hafen und Strand | `harbor.py <arbeitsordner> <name> <größe>`: `ship` mit 2048, `house yacht cruiser tug container container_b kiosk forklift` mit 1024, `poller lounger surfboard buoy` mit 512; `preview:<name>` macht ein Bild |
| Packen | `pack.py <arbeitsordner>/out rider <teile> <textur>=<größe> ...` |

`.kmd`: Positionen in Metern, +X vorn, +Y oben, +Z rechts, Ursprung im Becken, vier Gelenke je Punkt.
Texturen: `_c` Farbe, `_n` Relief, `_o` Verdeckung / Rauheit / Metall.

Oberflächen liegen in `tools/assets`: `fetch_surfaces.py` holt die Fotomaterialien (`ph_*`), `make_surfaces.py`
malt Fenster, Glasfassade, Lacke, Metalle, Rampenbelag, Putz, Holzverschalung, Dachziegel, Schindeln und
Fahrbahnmarkierung (`gen_*`). `gen_wear` ist keine Oberfläche, sondern eine Verschleißkarte (Rot Teer und Flicken, Grün Risse,
Blau Flecken), die der Shader über Asphalt und Platten legt. Teilnamen in `.kmd` haben höchstens 24 Zeichen.
