# Fietsdisplay

Fietsen op knooppunten met een e-paperscherm op je stuur. Je kiest een route op je telefoon, stuurt hem naar het scherm en volgt de pijlen van knooppunt naar knooppunt. Leesbaar in de volle zon, zonder abonnement en zonder internet onderweg.

Dit is een aangepaste versie van [OpenTrailPaper](https://github.com/RaemondBW/OpenTrailPaper) van RaemondBW, met een knooppuntmodus en een kaart van heel Nederland. Het is een hobbyproject in ontwikkeling.

**[Downloads: firmware, app en kaart](https://github.com/g0llem/OpenTrailPaper/releases)**

| Onderweg | Naar het begin | Je routes |
|:---:|:---:|:---:|
| <img src="afbeeldingen/navigeren.png" width="230" alt="Kaart met een dikke routelijn en pijlen naar knooppunt 50 en 51, en een voortgangsbalk links"> | <img src="afbeeldingen/naar-de-start.png" width="230" alt="Stippellijn van je positie naar het beginknooppunt 56"> | <img src="afbeeldingen/routes.png" width="230" alt="Lijst met bewaarde routes en hun afstand"> |
| De dikke lijn is je route. Onderaan staan de gereden en resterende kilometers, het volgende knooppunt en de afstand ernaartoe. | De stippellijn wijst naar het knooppunt waar de route begint. | Bewaarde routes, met aantal knooppunten en lengte. |

*Dit zijn voorbeeldschermen, gemaakt met de tekencode van het apparaat. De stad op de achtergrond is een voorbeeldkaart, geen Nederlandse plaats.*

## Waarom deze fork?

OpenTrailPaper is een mooie, open fietscomputer, maar hij volgt routes als een lijn op de kaart. In Nederland fietsen veel mensen op knooppunten, en daar was hij niet voor gemaakt. Ik wilde een scherm op mijn stuur dat gewoon zegt: bij knooppunt 54 linksaf, naar 77. Zonder abonnement en zonder gedoe met GPX-bestanden.

Deze fork voegt daarom toe:

- navigeren van knooppunt naar knooppunt, met de nummers op de kaart
- routes van Fietsnetwerk rechtstreeks vanaf de telefoon
- een gong en gesproken aanwijzingen in het Nederlands
- een kaart van heel Nederland, waarop ook de eilanden en grote meren kloppen

Het is een aparte versie omdat dit vooral voor Nederland bedoeld is. Al het andere komt van OpenTrailPaper.

**In English:** this fork adds turn-by-turn navigation along the Dutch numbered cycling junctions (*knooppunten*), Dutch voice cues through the phone, and an offline map of the whole of the Netherlands.

## Wat kan het?

- **Knooppunten van heel Nederland** staan op de SD-kaart. Het apparaat berekent de route zelf.
- **Routes van Fietsnetwerk:** deel een route op je telefoon met de app en stuur hem door. Losse knooppuntnummers kan ook.
- **Rondjes** beginnen bij het dichtstbijzijnde knooppunt, en je kunt ze ook andersom rijden.
- **Geluid via je telefoon:** een gong en een gesproken aanwijzing, zoals "Over 150 meter, bij knooppunt 54 linksaf, naar 77".
- **Voortgang:** onder de kaart staat in tekst hoeveel kilometer je hebt gereden en hoeveel je nog moet. Links loopt een smalle balk van onder naar boven vol.
- **Hervatten:** gaat het apparaat uit tijdens een rit, dan gaat hij daarna verder waar je was.
- **Zuinig:** na 10 minuten zonder beweging of bediening gaat hij vanzelf uit.

## De kaart van Nederland

De kaart staat in zijn geheel op de SD-kaart, met de Waddeneilanden. Je hoeft onderweg niets te downloaden.

| Emmen | Texel |
|:---:|:---:|
| <img src="afbeeldingen/kaart-emmen.png" width="270" alt="Kaart van Emmen met wegen, fietspaden en bos"> | <img src="afbeeldingen/kaart-texel.png" width="270" alt="Kaart van Texel met fietsroutes en de zee eromheen"> |

## Wat heb je nodig?

- LILYGO T5 4.7" E-Paper S3 Pro **met GPS** (H752-01)
- een microSD-kaart, FAT32
- een Android-telefoon (Android 8 of nieuwer) om routes te sturen en voor het geluid
- een houder voor op je stuur

## Installeren

**Op de T5**

1. Zet eerst de gewone OpenTrailPaper op het apparaat via de [webinstallatie](https://opentrailpaper.com/setup.html), in Chrome of Edge.
2. Download bij de [releases](https://github.com/g0llem/OpenTrailPaper/releases) `nederland-sdkaart-….zip` en `firmware.bin`.
3. Pak de zip uit in de hoofdmap van de SD-kaart en zet `firmware.bin` ernaast. Je ziet dan de mappen `maps` en `knooppunten`.
4. Stop de kaart in het apparaat en zet het aan. Het installeert de firmware zelf en start opnieuw op.

**Op je telefoon**

1. Download `fietsdisplay-app-….apk` en open het bestand. Android vraagt of je apps van deze bron wilt toestaan.
2. Open de app en koppel het apparaat.

De app staat los van de officiële OpenTrailPaper-app. Bied een app of website een kaartupdate aan, sla die dan over: daarmee vervang je delen van de Nederlandse kaart.

## Een route rijden

1. **Telefoon:** open een route op [Fietsnetwerk](https://www.fietsnetwerk.nl), kies delen en kies de app.
2. **Telefoon:** controleer de knooppunten en verstuur de route.
3. **T5:** kies de route en tik op Start.
4. Volg de stippellijn naar het begin, en daarna de dikke lijn.

**Knoppen op de T5**

| Knop | Wat doet hij? |
|---|---|
| BOOT, kort | rit starten of stoppen |
| BOOT, 2 seconden vasthouden | uitzetten |
| PWR, 2 seconden vasthouden | aanzetten; wacht daarna 10 seconden (de USB-kabel aansluiten werkt ook) |
| Home, onder het scherm | wisselen tussen dashboard en kaart |
| Zijknop | verlichting |

## Zelf bouwen

- **Firmware:** `pio run -e t5s3-painter`. De knooppuntcode staat in [`src/knoop.cpp`](src/knoop.cpp).
- **App:** `./gradlew assembleDebug` in [`companion-android`](companion-android/).
- **Knooppunten en kaart:** zie [`tools/knooppunten`](tools/knooppunten/).

Alle andere uitleg over de hardware en software staat in de [oorspronkelijke readme (Engels)](README.opentrailpaper.md).

## Met dank aan

- [OpenTrailPaper](https://github.com/RaemondBW/OpenTrailPaper) van RaemondBW, de basis van dit project. De code valt onder de [Apache-licentie 2.0](LICENSE).
- Kaart en knooppunten: © [OpenStreetMap-bijdragers](https://www.openstreetmap.org/copyright), Open Database License (ODbL).

Dit project hoort niet bij OpenTrailPaper, LILYGO of Fietsnetwerk.
