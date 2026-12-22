# Fietsknooppunten van Nederland

Het knooppuntennetwerk voor de knooppuntmodus van deze fork (`src/knoop.cpp`).

- `knooppunten_nl.knp`: het bestand voor de T5, op de SD-kaart in `/knooppunten/`. Formaat: zie `maak_knp.py`.
- `knooppunten_nl.csv`, `verbindingen_nl.csv`: dezelfde gegevens, leesbaar.
- `knoop_route.py`: prototype van de routeberekening op de computer.

## Opnieuw maken

Met `netherlands-latest.osm.pbf` van Geofabrik, in deze volgorde (`pip install osmium`):

    python knooppunten_extract.py 1 netherlands.osm.pbf
    python knooppunten_extract.py 2 netherlands.osm.pbf
    python stap3.py a netherlands.osm.pbf
    python stap3.py b netherlands.osm.pbf
    python bouw_netwerk.py
    python maak_knp.py

## Kaart van heel Nederland

Gemaakt met `tools/tiles/build_region.mjs` en `tools/tiles/water_nl.py`:

    OTP_WATER_DIR=<map> OTP_WATER_MIN_AREA=2500 OTP_TILE_NAMES=1 OTP_PARK_TOL=8 OTP_PARK_MIN_AREA=2500 \
      node build_region.mjs --region nl --bbox 50.70,3.25,53.65,7.35 --pbf netherlands.osm.pbf \
      --out out --no-elevation --workers 2

Op de SD-kaart staan de tegels als `/maps/tiles/<eerste 6 tekens>/<rest>.ebm` en `.poi`.
De kant-en-klare kaart staat bij de Releases.

## Bron

Gegevens © OpenStreetMap-bijdragers, beschikbaar onder de Open Database License (ODbL):
https://www.openstreetmap.org/copyright. Stand: 19 december 2026, extract van Geofabrik.
