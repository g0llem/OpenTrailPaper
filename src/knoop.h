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

namespace knoop {

// Elke seconde vanuit loop() aanroepen. Doet niets zolang er geen SD-kaart,
// geen route.txt of geen positie is; bouwt de route één keer per gewijzigd
// route.txt.
void tick();

// Status voor diagnose/scherm.
enum class State : uint8_t { Idle, NoNetwork, WaitingForFix, Built, Failed };
State state();
const char* lastMessage();   // korte omschrijving van de laatste uitkomst

}  // namespace knoop
