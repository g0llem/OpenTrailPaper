#pragma once
// Knooppuntmodus (fietsdisplay, g0llem): route langs genummerde
// fietsknooppunten.
//
// Stap A: de route komt uit /knooppunten/route.txt op de SD-kaart, een rijtje
// knooppuntnummers ("56 50 51 55 21"). Zodra er een positie is, zoekt de
// module het knooppunt met het eerste nummer dat het dichtst bij de rijder
// ligt, rekent de kortste weg over het knooppuntennetwerk
// (/knooppunten/knooppunten_nl.knp) naar elk volgend nummer, en geeft de
// geometrie plus een melding per knooppunt aan routes:: — de bestaande
// routenavigatie (lijn op de kaart, resterende km, "Start navigation?",
// afslagbanner) doet de rest.
//
// Bestandsformaat .knp (little-endian), gemaakt door maak_knp.py:
//   'KNP1' u32 nNodes u32 nEdges u32 nPoints u32 nAdj
//   nodes[nNodes]  : i32 latE6, i32 lonE6, u16 nummer, u16 rsv, u32 adjStart
//   adj[nAdj]      : u32 buurNode, u32 edge
//   edges[nEdges]  : u32 a, u32 b, u32 lengteM, u32 ptStart, u32 ptCount
//   points[nPoints]: i32 latE6, i32 lonE6       (per edge van a naar b)

#include <stdint.h>
#include <stddef.h>

namespace knoop {

// Elke seconde vanuit loop() aanroepen. Doet niets zolang er geen SD-kaart,
// geen route.txt of geen positie is; bouwt de route één keer per gewijzigd
// route.txt.
void tick();

// Status voor diagnose/scherm.
enum class State : uint8_t { Idle, NoNetwork, WaitingForFix, Built, Failed };
State state();
const char* lastMessage();   // korte omschrijving van de laatste uitkomst

// Live gegevens voor het scherm. false als de geladen route niet van ons is.
//   next   = nummer van het volgende knooppunt (0 als nog onbekend)
//   nextM  = meters tot dat knooppunt langs de route (<0 als onbekend)
//   totalKm= lengte van de hele route
bool live(uint16_t& next, float& nextM, float& totalKm);

// Route als tekst ("56 50 51 ...") opslaan als /knooppunten/route.txt — voor
// een route die van de telefoon komt. tick() bouwt hem binnen 5 s.
bool saveRouteText(const char* text, uint32_t len);

// Is dit (de inhoud van een route-upload) een knooppuntenlijst i.p.v. GPX?
bool looksLikeList(const char* text, uint32_t len);

// Knooppunten langs de geladen route, voor de nummers op de kaart.
int markCount();
bool mark(int i, double& lat, double& lon, uint16_t& num);

// Aanloop: zolang de rijder nog niet bij het eerste knooppunt is, true met
// de positie van dat knooppunt en de afstand hemelsbreed ernaartoe.
bool approach(double lat, double lon, int progressIdx,
              double& tLat, double& tLon, float& distM);

// Als routes::nextTurn, maar bij het beginpunt met de richting erin.
bool nextCue(char* instr, int cap, float& distM);

// Elke lus: bij het naderen (≈150 m) en bereiken (≈25 m) van een knooppunt
// een melding naar de telefoon, voor de gong en de spraak.
void announce();
// De melding die nu in de balk staat meteen naar de telefoon (test).
bool testCue();

// Een route.txt die klaarstaat maar niet geladen is (na een herstart laadt
// hij niet vanzelf): de naam en het aantal knooppunten, voor het menu.
bool available(char* title, size_t cap, int& nStops);
// De rijder kiest hem in het menu: binnen een paar seconden bouwen.
void requestLoad();

// Routebibliotheek (/knooppunten/routes): elke route van de telefoon wordt
// bewaard; het menu Navigate toont ze.
int libraryCount();
bool libraryEntry(int i, char* name, size_t cap, int& nStops, bool& loop,
                  float& km);           // km 0 = nog niet berekend
bool loadLibrary(int i, bool reversed);   // naar route.txt en laden
bool deleteLibrary(int i);

// Apparaat wakker houden: er staat een knooppuntroute klaar.
bool holdAwake();

}  // namespace knoop
