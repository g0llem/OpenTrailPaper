// Knooppuntmodus, stap A: route uit /knooppunten/route.txt. Zie knoop.h.
#include "knoop.h"
#include "link.h"

#include <Arduino.h>
#include <SD.h>
#include <esp_heap_caps.h>
#include <ctype.h>
#include <stdlib.h>
#include <math.h>
#include <stdarg.h>
#include <string.h>

#include "diag.h"
#include "ride_recorder.h"
#include "ride_state.h"
#include "routes.h"
#include "sd_bus.h"
#include "usb_storage.h"

#define KNOOP_DIR "/knooppunten"
#define KNOOP_NET KNOOP_DIR "/knooppunten_nl.knp"
#define KNOOP_ROUTE KNOOP_DIR "/route.txt"
#define KNOOP_GPX_NAME "knooppunten.gpx"

namespace knoop {
namespace {

struct Node { int32_t latE6, lonE6; uint16_t num, rsv; uint32_t adjStart; };
struct Adj  { uint32_t nb, edge; };
struct Edge { uint32_t a, b, lenM, ptStart, ptCount; };
static_assert(sizeof(Node) == 16, "Node layout");
static_assert(sizeof(Adj) == 8, "Adj layout");
static_assert(sizeof(Edge) == 20, "Edge layout");

constexpr int MAX_STOPS = 64;          // knooppunten in route.txt
constexpr int MAX_LEGS = 1024;         // verbindingen in de hele route
constexpr float MAX_HOP_M = 60000.0f;  // zoek niet verder dan 60 km per stap
constexpr float REF_M = 75.0f;         // richting meten over 75 m voor/na

Node* nodes = nullptr;
Adj* adj = nullptr;
Edge* edges = nullptr;
uint32_t nN = 0, nE = 0, nP = 0, nA = 0;
uint32_t pointsOffset = 0;             // bestandsoffset van points[]
bool netLoaded = false;
bool netMissing = false;

State st = State::Idle;
char msg[96] = "";
uint32_t builtSig = 0;     // handtekening van het gebouwde route.txt
float builtTotalKm = 0;
uint16_t builtFirst = 0;   // eerste knooppunt van de route, getoond zolang er geen positie is
// Knooppunten langs de route, voor de rondjes met nummers op de kaart (PSRAM).
constexpr int MAX_MARKS = 256;
struct Mark { float lat, lon; uint16_t num; };
Mark* marks = nullptr;
int nMarks = 0;
double firstLat = 0, firstLon = 0;  // het eerste knooppunt, doel van de aanloop
float lastHopM = 0;                 // lengte van het laatste stuk (vorige -> laatste)
bool isLoop = false;
char startText[routes::MANEUVER_TEXT] = "";   // melding bij het beginpunt, met richting zodra bekend
// Wat er over het knooppunt in de balk al naar de telefoon is.
char cueSeen[routes::MANEUVER_TEXT] = "";
char cuePrev[routes::MANEUVER_TEXT] = "";     // de vorige: niet nog eens als de GPS even terugspringt
bool prevNear = false, prevAt = false;           // ... met wat daarover al gemeld is
bool saidNear = false, saidAt = false, startNear = false, startAt = false;
// De knooppunten van route.txt zoals gebouwd, met hun plek in het netwerk:
// om bij een rondje in te stappen bij het knooppunt dat het dichtst bij is.
uint16_t builtStops[MAX_STOPS];
int32_t  builtStopNode[MAX_STOPS];
int      builtN = 0;
bool     rotateDone = false;
uint32_t nextCheckMs = 30000;          // pas 30 s na het opstarten beginnen

// Werkgeheugen voor Dijkstra (PSRAM), lengte nN.
float* dist = nullptr;
int32_t* prevNode = nullptr;
int32_t* prevEdge = nullptr;
uint32_t* heap = nullptr;              // binaire min-heap van node-indices
uint32_t heapN = 0;

void setMsg(State s, const char* fmt, ...) {
    st = s;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    diag::log("knoop: %s", msg);
}

double havM(double la1, double lo1, double la2, double lo2) {
    double x = (lo2 - lo1) * M_PI / 180.0 * cos((la1 + la2) * M_PI / 360.0);
    double y = (la2 - la1) * M_PI / 180.0;
    return 6371000.0 * sqrt(x * x + y * y);
}
double bearingDeg(double la1, double lo1, double la2, double lo2) {
    double b = atan2((lo2 - lo1) * cos(la1 * M_PI / 180.0), la2 - la1) * 180.0 / M_PI;
    return b < 0 ? b + 360.0 : b;
}

void* psram(size_t n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }

// --- netwerk laden ----------------------------------------------------------
bool readExact(File& f, void* dst, size_t n) {
    uint8_t* p = (uint8_t*)dst;
    while (n) {
        size_t chunk = n > 16384 ? 16384 : n;
        if (f.read(p, chunk) != (int)chunk) return false;
        p += chunk; n -= chunk;
        vTaskDelay(1);                 // geef de andere taken lucht
    }
    return true;
}

bool loadNetwork() {
    if (netLoaded) return true;
    sdLock();
    File f = SD.open(KNOOP_NET, FILE_READ);
    if (!f) { sdUnlock(); netMissing = true; return false; }
    uint8_t hdr[20];
    bool ok = f.read(hdr, 20) == 20 && memcmp(hdr, "KNP1", 4) == 0;
    if (ok) {
        memcpy(&nN, hdr + 4, 4); memcpy(&nE, hdr + 8, 4);
        memcpy(&nP, hdr + 12, 4); memcpy(&nA, hdr + 16, 4);
        ok = nN > 0 && nN < 200000 && nE < 400000 && nA < 800000;
    }
    if (ok) {
        nodes = (Node*)psram(nN * sizeof(Node));
        adj = (Adj*)psram(nA * sizeof(Adj));
        edges = (Edge*)psram(nE * sizeof(Edge));
        dist = (float*)psram(nN * sizeof(float));
        prevNode = (int32_t*)psram(nN * sizeof(int32_t));
        prevEdge = (int32_t*)psram(nN * sizeof(int32_t));
        heap = (uint32_t*)psram((nA + nN + 8) * sizeof(uint32_t));
        ok = nodes && adj && edges && dist && prevNode && prevEdge && heap &&
             readExact(f, nodes, nN * sizeof(Node)) &&
             readExact(f, adj, nA * sizeof(Adj)) &&
             readExact(f, edges, nE * sizeof(Edge));
        pointsOffset = 20 + nN * sizeof(Node) + nA * sizeof(Adj) + nE * sizeof(Edge);
    }
    f.close();
    sdUnlock();
    if (!ok) {
        heap_caps_free(nodes); heap_caps_free(adj); heap_caps_free(edges);
        heap_caps_free(dist); heap_caps_free(prevNode); heap_caps_free(prevEdge);
        heap_caps_free(heap);
        nodes = nullptr; adj = nullptr; edges = nullptr; dist = nullptr;
        prevNode = prevEdge = nullptr; heap = nullptr;
        return false;
    }
    netLoaded = true;
    diag::log("knoop: netwerk geladen: %u knooppunten, %u verbindingen", nN, nE);
    return true;
}

uint32_t adjEnd(uint32_t n) { return n + 1 < nN ? nodes[n + 1].adjStart : nA; }

// --- Dijkstra ----------------------------------------------------------------
void heapPush(uint32_t n) {
    uint32_t i = heapN++;
    heap[i] = n;
    while (i) {
        uint32_t p = (i - 1) / 2;
        if (dist[heap[p]] <= dist[heap[i]]) break;
        uint32_t t = heap[p]; heap[p] = heap[i]; heap[i] = t; i = p;
    }
}
uint32_t heapPop() {
    uint32_t top = heap[0];
    heap[0] = heap[--heapN];
    uint32_t i = 0;
    for (;;) {
        uint32_t l = 2 * i + 1, r = l + 1, m = i;
        if (l < heapN && dist[heap[l]] < dist[heap[m]]) m = l;
        if (r < heapN && dist[heap[r]] < dist[heap[m]]) m = r;
        if (m == i) break;
        uint32_t t = heap[m]; heap[m] = heap[i]; heap[i] = t; i = m;
    }
    return top;
}

// Kortste weg van src naar het dichtstbijzijnde knooppunt met nummer `num`.
// Geeft de doel-index terug, of -1. Vult prevNode/prevEdge.
int32_t shortestTo(uint32_t src, uint16_t num) {
    for (uint32_t i = 0; i < nN; ++i) { dist[i] = INFINITY; prevNode[i] = -1; prevEdge[i] = -1; }
    heapN = 0;
    dist[src] = 0;
    heapPush(src);
    uint32_t pops = 0;
    while (heapN) {
        uint32_t u = heapPop();
        if (nodes[u].num == num && u != src) return (int32_t)u;
        if (dist[u] > MAX_HOP_M) break;
        if ((++pops & 1023) == 0) vTaskDelay(1);
        for (uint32_t k = nodes[u].adjStart; k < adjEnd(u); ++k) {
            uint32_t v = adj[k].nb;
            float nd = dist[u] + (float)edges[adj[k].edge].lenM;
            if (nd < dist[v]) {
                // Verouderde heap-items worden bij het poppen niet overgeslagen
                // maar kosten alleen een extra (lege) ronde; ruimte genoeg.
                dist[v] = nd; prevNode[v] = (int32_t)u; prevEdge[v] = (int32_t)adj[k].edge;
                if (heapN < nA + nN + 8) heapPush(v);
            }
        }
    }
    return -1;
}

// --- geometrie ----------------------------------------------------------------
struct LegRef { uint32_t from, edge, to; };
LegRef* legs = nullptr;
int nLegs = 0;

// Punten van een edge, in rijrichting (vanaf `from`). Leest van SD.
int edgePoints(File& f, uint32_t e, uint32_t from, float* la, float* lo, int maxPts) {
    const Edge& E = edges[e];
    int c = (int)E.ptCount;
    if (c > maxPts) c = maxPts;
    // In PSRAM: het interne geheugen is te krap (scherm + USB hebben het nodig).
    static int32_t* buf = nullptr;
    if (!buf) buf = (int32_t*)psram(2 * 512 * sizeof(int32_t));
    if (!buf) return 0;
    if (c > 512) c = 512;
    if (!f.seek(pointsOffset + E.ptStart * 8)) return 0;
    if (f.read((uint8_t*)buf, c * 8) != c * 8) return 0;
    bool fwd = (from == E.a);
    for (int i = 0; i < c; ++i) {
        int j = fwd ? i : c - 1 - i;
        la[i] = buf[2 * j] / 1e6f;
        lo[i] = buf[2 * j + 1] / 1e6f;
    }
    return c;
}

// Richting op `i` meter langs een puntenrij, vanaf het begin.
void refPoint(const float* la, const float* lo, int n, float& rla, float& rlo) {
    double acc = 0;
    for (int i = 1; i < n; ++i) {
        acc += havM(la[i - 1], lo[i - 1], la[i], lo[i]);
        if (acc >= REF_M) { rla = la[i]; rlo = lo[i]; return; }
    }
    rla = la[n - 1]; rlo = lo[n - 1];
}

const char* turnWord(double t) {
    double a = fabs(t);
    if (a < 25) return "rechtdoor";
    if (a < 60) return t > 0 ? "flauw rechtsaf" : "flauw linksaf";
    if (a < 135) return t > 0 ? "rechtsaf" : "linksaf";
    return t > 0 ? "scherp rechtsaf" : "scherp linksaf";
}

// --- route.txt -------------------------------------------------------------------
double startLat = 0, startLon = 0;
bool haveStart = false;
char routeTitle[48] = "";   // laatste "# ..."-regel van route.txt (de naam van de route)
bool wantLoad = false;
// Onderweg: /knooppunten/actief.txt houdt de route vast die gereden wordt
// (route.txt-handtekening + de knooppunten zoals gebouwd, dus met het
// instappunt). Na uitgaan en weer aanzetten gaat hij daarmee verder.
const char* KNOOP_ACTIVE = "/knooppunten/actief.txt";
bool savedActive = false;   // actief.txt geschreven in deze sessie
bool savedHeld = false;     // ... toen nog op weg naar het begin
bool sawOurs = false;      // alleen laden als de rijder het vraagt of de telefoon hem net stuurde
uint32_t availSig = 0;      // route.txt die klaarstaat (0 = geen)
int availStops = 0;

int readStops(uint16_t* stops, uint32_t& sig) {
    haveStart = false;
    routeTitle[0] = 0;
    sdLock();
    File f = SD.open(KNOOP_ROUTE, FILE_READ);
    if (!f) { sdUnlock(); return -1; }
    char buf[512];
    int n = f.read((uint8_t*)buf, sizeof(buf) - 1);
    f.close();
    sdUnlock();
    if (n < 0) n = 0;
    buf[n] = 0;
    sig = 2166136261u;
    int cnt = 0;
    bool comment = false;
    for (int i = 0; i < n; ++i) {
        sig = (sig ^ (uint8_t)buf[i]) * 16777619u;
        if (buf[i] == '#') {
            comment = true;
            // de naam: de laatste commentaarregel die niet de vaste kop is
            int j = i + 1;
            while (j < n && buf[j] == ' ') ++j;
            int k = 0;
            char t[48];
            while (j < n && buf[j] != '\n' && buf[j] != '\r' && k < (int)sizeof(t) - 1) t[k++] = buf[j++];
            t[k] = 0;
            if (k && strncmp(t, "km ", 3) != 0 && strcmp(t, "Route van de telefoon") != 0) strcpy(routeTitle, t);
        }
        if (buf[i] == '\n') comment = false;
        if (comment) continue;
        // "@52.92490,6.70828": waar de route begint (van de telefoon). Dan
        // hoeft er niet op GPS gewacht te worden en kiest hij het goede
        // knooppunt met het eerste nummer, ook als je nog thuis bent.
        if (buf[i] == '@') {
            char* e1 = nullptr; char* e2 = nullptr;
            double la = strtod(buf + i + 1, &e1);
            if (e1 && *e1 == ',') {
                double lo = strtod(e1 + 1, &e2);
                if (e2 && la > 30 && la < 70 && lo > -20 && lo < 40) {
                    startLat = la; startLon = lo; haveStart = true;
                    for (char* q = buf + i; q < e2; ++q) sig = (sig ^ (uint8_t)*q) * 16777619u;
                    i = (int)(e2 - buf) - 1;
                    continue;
                }
            }
            continue;
        }
        if (!isdigit((unsigned char)buf[i])) continue;
        long v = strtol(buf + i, nullptr, 10);
        while (i + 1 < n && isdigit((unsigned char)buf[i + 1])) ++i;
        if (v > 0 && v < 65536 && cnt < MAX_STOPS) stops[cnt++] = (uint16_t)v;
    }
    return cnt;
}

// --- route bouwen ------------------------------------------------------------------
bool build(const uint16_t* stops, int nStops, double lat, double lon) {
    // 1. eerste knooppunt: met dat nummer, het dichtst bij de rijder
    int32_t cur = -1;
    double best = 1e18;
    for (uint32_t i = 0; i < nN; ++i) {
        if (nodes[i].num != stops[0]) continue;
        double d = havM(lat, lon, nodes[i].latE6 / 1e6, nodes[i].lonE6 / 1e6);
        if (d < best) { best = d; cur = (int32_t)i; }
    }
    if (cur < 0) { setMsg(State::Failed, "knooppunt %u bestaat niet", stops[0]); return false; }
    builtN = 0;
    builtStopNode[0] = cur;
    if (best > 50000) { setMsg(State::Failed, "knooppunt %u ligt %.0f km weg", stops[0], best / 1000); return false; }

    if (!legs) legs = (LegRef*)psram(MAX_LEGS * sizeof(LegRef));
    if (!legs) { setMsg(State::Failed, "geen geheugen"); return false; }
    nLegs = 0;
    float totalM = 0;

    // 2. per volgend nummer de kortste weg over het netwerk
    for (int s = 1; s < nStops; ++s) {
        int32_t tgt = shortestTo((uint32_t)cur, stops[s]);
        if (tgt < 0) { setMsg(State::Failed, "geen weg van %u naar %u", stops[s - 1], stops[s]); return false; }
        totalM += dist[tgt];
        lastHopM = dist[tgt];
        int start = nLegs, k = 0;
        for (int32_t x = tgt; x != cur; x = prevNode[x]) ++k;
        if (nLegs + k > MAX_LEGS) { setMsg(State::Failed, "route te lang"); return false; }
        nLegs += k;
        int i = nLegs - 1;
        for (int32_t x = tgt; x != cur; x = prevNode[x], --i)
            legs[i] = { (uint32_t)prevNode[x], (uint32_t)prevEdge[x], (uint32_t)x };
        (void)start;
        cur = tgt;
        builtStopNode[s] = cur;
    }
    for (int s = 0; s < nStops; ++s) builtStops[s] = stops[s];
    builtN = nStops;
    if (nLegs == 0) { setMsg(State::Failed, "route heeft maar één knooppunt"); return false; }

    // 3. GPX in het geheugen + meldingen per knooppunt
    size_t cap = 64 * 1024;
    char* gpx = (char*)psram(cap);
    if (!gpx) { setMsg(State::Failed, "geen geheugen voor GPX"); return false; }
    size_t len = snprintf(gpx, cap, "<?xml version=\"1.0\"?><gpx version=\"1.1\" creator=\"fietsdisplay\"><trk><trkseg>\n");

    struct Cue { double lat, lon; char text[routes::MANEUVER_TEXT]; };
    // Alles in PSRAM, eenmalig gereserveerd: in het interne geheugen
    // (BSS) hield dit de schermtaak bij het opstarten tegen.
    static float *la = nullptr, *lo = nullptr, *nla = nullptr, *nlo = nullptr;
    static float *rla = nullptr, *rlo = nullptr;
    static Cue* cues = nullptr;
    if (!la) {
        la = (float*)psram(512 * sizeof(float));  lo = (float*)psram(512 * sizeof(float));
        nla = (float*)psram(512 * sizeof(float)); nlo = (float*)psram(512 * sizeof(float));
        rla = (float*)psram(512 * sizeof(float)); rlo = (float*)psram(512 * sizeof(float));
        cues = (Cue*)psram(routes::MAX_MANEUVERS * sizeof(Cue));
    }
    if (!la || !lo || !nla || !nlo || !rla || !rlo || !cues) {
        heap_caps_free(gpx); setMsg(State::Failed, "geen geheugen"); return false;
    }
    int nCues = 0;

    if (!marks) marks = (Mark*)psram(MAX_MARKS * sizeof(Mark));
    nMarks = 0;
    {
        const Node& a = nodes[legs[0].from];
        firstLat = a.latE6 / 1e6; firstLon = a.lonE6 / 1e6;
        if (marks) marks[nMarks++] = { (float)firstLat, (float)firstLon, a.num };
        // Melding bij het eerste knooppunt: welke kant op hangt af van waar je
        // vandaan komt, dus alleen het nummer waar je heen moet.
        Cue& c = cues[nCues++];
        c.lat = firstLat; c.lon = firstLon;
        snprintf(c.text, sizeof(c.text), "Knooppunt %u: start, daarna pijlen naar %u",
                 a.num, nodes[legs[0].to].num);
        snprintf(startText, sizeof(startText), "%s", c.text);
    }

    sdLock();
    File f = SD.open(KNOOP_NET, FILE_READ);
    bool ok = (bool)f;
    int n = ok ? edgePoints(f, legs[0].edge, legs[0].from, la, lo, 512) : 0;
    for (int i = 0; ok && i < nLegs; ++i) {
        // punten van deze verbinding (de eerste alleen bij de eerste verbinding)
        for (int p = (i == 0 ? 0 : 1); p < n; ++p) {
            if (len + 64 >= cap) {
                size_t ncap = cap * 2;
                char* g2 = (char*)psram(ncap);
                if (!g2) { ok = false; break; }
                memcpy(g2, gpx, len); heap_caps_free(gpx); gpx = g2; cap = ncap;
            }
            len += snprintf(gpx + len, cap - len, "<trkpt lat=\"%.6f\" lon=\"%.6f\"/>\n", la[p], lo[p]);
        }
        const Node& v = nodes[legs[i].to];
        if (marks && nMarks < MAX_MARKS) marks[nMarks++] = { v.latE6 / 1e6f, v.lonE6 / 1e6f, v.num };
        int m = 0;
        if (i + 1 < nLegs) m = edgePoints(f, legs[i + 1].edge, legs[i + 1].from, nla, nlo, 512);
        if (nCues < routes::MAX_MANEUVERS && n >= 2) {
            Cue& c = cues[nCues++];
            c.lat = v.latE6 / 1e6; c.lon = v.lonE6 / 1e6;
            if (i + 1 < nLegs && m >= 2) {
                // binnenkomst: van REF_M voor het knooppunt naar het knooppunt
                for (int q = 0; q < n; ++q) { rla[q] = la[n - 1 - q]; rlo[q] = lo[n - 1 - q]; }
                float ila, ilo, ola, olo;
                refPoint(rla, rlo, n, ila, ilo);
                refPoint(nla, nlo, m, ola, olo);
                double inb = bearingDeg(ila, ilo, la[n - 1], lo[n - 1]);
                double out = bearingDeg(nla[0], nlo[0], ola, olo);
                double t = fmod(out - inb + 540.0, 360.0) - 180.0;
                snprintf(c.text, sizeof(c.text), "Knooppunt %u: %s naar %u",
                         v.num, turnWord(t), nodes[legs[i + 1].to].num);
            } else {
                snprintf(c.text, sizeof(c.text), "Knooppunt %u: einde route", v.num);
            }
        }
        if (i + 1 < nLegs) {
            memcpy(la, nla, m * sizeof(float)); memcpy(lo, nlo, m * sizeof(float)); n = m;
        }
        if ((i & 15) == 15) vTaskDelay(1);
    }
    if (f) f.close();
    sdUnlock();
    if (!ok) { heap_caps_free(gpx); setMsg(State::Failed, "netwerkbestand niet leesbaar"); return false; }
    len += snprintf(gpx + len, cap - len, "</trkseg></trk></gpx>\n");

    // 4. aan de bestaande routenavigatie geven
    bool loaded = routes::loadFromMemory(KNOOP_GPX_NAME, gpx, len);
    heap_caps_free(gpx);
    if (!loaded) { setMsg(State::Failed, "route laden mislukt"); return false; }
    routes::clearManeuvers();
    for (int i = 0; i < nCues; ++i) routes::addManeuver(cues[i].lat, cues[i].lon, cues[i].text);
    routes::finishManeuvers();           // toont "Start navigation?"
    isLoop = builtN >= 3 && builtStopNode[0] == builtStopNode[builtN - 1];
    routes::setStartHold(isLoop ? lastHopM : 0);
    cueSeen[0] = cuePrev[0] = 0;
    saidNear = saidAt = prevNear = prevAt = startNear = startAt = false;

    builtTotalKm = totalM / 1000.0f;
    builtFirst = stops[0];
    setMsg(State::Built, "%d knooppunten, %.1f km", nStops, totalM / 1000.0f);
    return true;
}

}  // namespace

// Was de rijder deze route aan het rijden toen hij uitging? Dan verder.
static bool resumeActive(uint32_t sig) {
    sdLock();
    File f = SD.open(KNOOP_ACTIVE, FILE_READ);
    char buf[400];
    int n = f ? f.read((uint8_t*)buf, sizeof(buf) - 1) : 0;
    if (f) f.close();
    sdUnlock();
    if (n <= 0) return false;
    buf[n] = 0;
    char* p = buf;
    uint32_t s = strtoul(p, &p, 16);
    if (s != sig) return false;               // andere route.txt: niet hervatten
    while (*p == ' ') ++p;
    const bool started = *p != 'a';           // "a" = nog in de aanloop
    double la = 0, lo = 0;
    char* at = strchr(p, '@');
    if (!at) return false;
    la = strtod(at + 1, &p);
    if (*p != ',') return false;
    lo = strtod(p + 1, &p);
    uint16_t st2[MAX_STOPS];
    int k = 0;
    while (*p && k < MAX_STOPS) {
        if (isdigit((unsigned char)*p)) st2[k++] = (uint16_t)strtoul(p, &p, 10);
        else ++p;
    }
    if (k < 2) return false;
    if (!loadNetwork()) return false;
    rotateDone = true;                        // instappunt ligt al vast
    if (!build(st2, k, la, lo)) return false;
    builtSig = sig;
    if (started) { routes::releaseStart(); startAt = true; }   // begin is al geweest
    routes::startNav();                       // geen vraag: gewoon verder
    savedActive = true;
    savedHeld = !started;
    diag::log("knoop: route hervat (%d knooppunten)", k);
    return true;
}

static void saveActive() {
    if (builtN < 2) return;
    const Node& a = nodes[builtStopNode[0]];
    char buf[400];
    savedHeld = routes::startHeld();
    int len = snprintf(buf, sizeof(buf), "%08lx %c\n@%.6f,%.6f\n", (unsigned long)builtSig, savedHeld ? 'a' : 'r',
                       a.latE6 / 1e6, a.lonE6 / 1e6);
    for (int i = 0; i < builtN && len < (int)sizeof(buf) - 8; ++i)
        len += snprintf(buf + len, sizeof(buf) - len, "%u ", builtStops[i]);
    sdLock();
    SD.remove(KNOOP_ACTIVE);
    File f = SD.open(KNOOP_ACTIVE, FILE_WRITE);
    if (f) { f.write((const uint8_t*)buf, len); f.close(); }
    sdUnlock();
}

static void clearActive() {
    sdLock();
    SD.remove(KNOOP_ACTIVE);
    sdUnlock();
}

// Een rondje (eerste nummer = laatste) mag overal beginnen: zodra de positie
// van de rijder bekend is en de navigatie nog niet loopt, begint de route bij
// het knooppunt van het rondje dat het dichtst bij is.
static void maybeStartNearest() {
    if (rotateDone || st != State::Built || builtN < 3) return;
    if (builtStops[0] != builtStops[builtN - 1] ||
        builtStopNode[0] != builtStopNode[builtN - 1]) { rotateDone = true; return; }   // geen rondje
    const bool nav = routes::navActive();
    if (nav && !routes::startHeld()) { rotateDone = true; return; }   // al onderweg: niet meer schuiven
    RideState rs = g_state.snapshot();
    double lat, lon;
    if (rs.gpsFix) { lat = rs.latitude; lon = rs.longitude; }
    else if (rs.phoneFixValid) { lat = rs.phoneLat; lon = rs.phoneLon; }
    else return;                          // nog geen positie: later opnieuw
    rotateDone = true;
    int best = 0;
    double bestD = 1e18;
    for (int k = 0; k < builtN - 1; ++k) {
        const Node& v = nodes[builtStopNode[k]];
        double d = havM(lat, lon, v.latE6 / 1e6, v.lonE6 / 1e6);
        if (d < bestD) { bestD = d; best = k; }
    }
    if (best == 0) return;
    uint16_t rot[MAX_STOPS];
    int n = 0;
    for (int k = best; k < builtN - 1; ++k) rot[n++] = builtStops[k];
    for (int k = 0; k <= best; ++k) rot[n++] = builtStops[k];
    const Node& s0 = nodes[builtStopNode[best]];
    diag::log("knoop: rondje begint nu bij %u (%.1f km van je)", rot[0], bestD / 1000.0);
    if (build(rot, n, s0.latE6 / 1e6, s0.lonE6 / 1e6) && nav) {
        routes::startNav();                  // was al op Start getikt, vóór er een positie was
        savedActive = false;                 // actief.txt opnieuw, met dit begin
    }
}

static bool kmTodo = true;             // er kan een route zonder afstand staan
static void fillOneKm();

void tick() {
    uint32_t now = millis();
    if ((int32_t)(now - nextCheckMs) < 0) return;
    nextCheckMs = now + 5000;            // elke 5 s kijken is ruim genoeg

    if (!ride_recorder::sdMounted() || usb_storage::hostActive()) return;
    if (kmTodo && !wantLoad && !routes::navActive() && !ride_recorder::isRecording()) {
        fillOneKm();                     // één per keer
        nextCheckMs = millis() + 1500;
    }

    uint16_t stops[MAX_STOPS];
    uint32_t sig = 0;
    int nStops = readStops(stops, sig);
    if (nStops < 0) { if (st != State::Built) st = State::Idle; return; }  // geen route.txt
    if (sig == builtSig) {               // al gebouwd
        maybeStartNearest();
        return;
    }
    // Niet vanzelf laden (bijv. na een herstart): alleen klaarzetten voor het
    // menu. Wel meteen als de telefoon hem net stuurde of de rijder hem koos.
    availSig = sig;
    availStops = nStops;
    if (!wantLoad && resumeActive(sig)) return;
    if (!wantLoad) return;
    wantLoad = false;
    rotateDone = false;
    if (nStops < 2) { setMsg(State::Failed, "route.txt: minstens 2 nummers nodig"); builtSig = sig; return; }

    if (!loadNetwork()) {
        if (st != State::NoNetwork) setMsg(State::NoNetwork, "geen " KNOOP_NET);
        return;
    }

    RideState rs = g_state.snapshot();
    double lat, lon;
    if (haveStart) { lat = startLat; lon = startLon; }
    else if (rs.gpsFix || rs.everHadFix) { lat = rs.latitude; lon = rs.longitude; }
    else if (rs.phoneFixValid) { lat = rs.phoneLat; lon = rs.phoneLon; }
    else {
        if (st != State::WaitingForFix) setMsg(State::WaitingForFix, "wacht op GPS-positie");
        return;
    }

    build(stops, nStops, lat, lon);
    builtSig = sig;                      // ook bij een fout: niet elke 5 s opnieuw
    maybeStartNearest();                 // meteen, vóór de rijder op Start tikt
}

State state() { return st; }

static bool ours() {
    if (!routes::active()) return false;
    const char* n = routes::activeName();
    return n && strncmp(n, "knooppunten", 11) == 0;
}

bool live(uint16_t& next, float& nextM, float& totalKm) {
    next = 0; nextM = -1; totalKm = builtTotalKm;
    if (st != State::Built || !ours()) return false;
    char instr[routes::MANEUVER_TEXT];
    float d = 0;
    if (routes::nextTurn(instr, sizeof(instr), d)) {
        const char* p = strstr(instr, "Knooppunt ");
        if (p) next = (uint16_t)atoi(p + 10);
        nextM = d;
    }
    // No position yet (or navigation not started): the route starts here.
    if (!next) next = builtFirst;
    return true;
}

int markCount() { return (st == State::Built && ours() && marks) ? nMarks : 0; }

bool mark(int i, double& lat, double& lon, uint16_t& num) {
    if (i < 0 || i >= markCount()) return false;
    lat = marks[i].lat; lon = marks[i].lon; num = marks[i].num;
    return true;
}

bool approach(double lat, double lon, int progressIdx,
              double& tLat, double& tLon, float& distM) {
    (void)progressIdx;
    // Aangekomen bij het eerste knooppunt, of al een stuk de route op.
    if (st != State::Built || !ours() || !routes::startHeld()) return false;
    distM = (float)havM(lat, lon, firstLat, firstLon);
    tLat = firstLat; tLon = firstLon;
    return true;
}

constexpr float NEAR_M = 150, AT_M = 25;

// De volgende afslag, met bij het beginpunt de tekst mét richting.
bool nextCue(char* instr, int cap, float& d) {
    if (!routes::nextTurn(instr, cap, d)) return false;
    if (st == State::Built && ours() && strstr(instr, ": start,")) snprintf(instr, cap, "%s", startText);
    return true;
}

// Bij het beginpunt aankomen: welke kant op? De route begint daar, dus de
// afslag hangt af van waar de rijder vandaan komt. Rijdt hij over het laatste
// stuk van het rondje, dan telt de richting van die weg; anders de lijn van
// zijn positie naar het knooppunt.
static void startDirection(double lat, double lon, float distM) {
    const int n = routes::pointCount();
    if (n < 2 || builtN < 2 || distM < 40) return;     // te dichtbij: laten staan
    double la, lo, pla, plo;
    double inb = bearingDeg(lat, lon, firstLat, firstLon);
    if (isLoop) {
        double ref_la = 0, ref_lo = 0; bool haveRef = false, onTail = false;
        double acc = 0, bestD = 1e9;
        const double cosL = cos(lat * M_PI / 180), K = 111320;
        routes::point(n - 1, pla, plo);
        for (int i = n - 2; i >= 0 && acc < 400; --i) {
            routes::point(i, la, lo);
            acc += havM(la, lo, pla, plo);
            if (!haveRef && acc >= REF_M) { ref_la = la; ref_lo = lo; haveRef = true; }
            double ax = (la - lat) * K, ay = (lo - lon) * K * cosL;
            double bx = (pla - lat) * K, by = (plo - lon) * K * cosL;
            double dx = bx - ax, dy = by - ay, L2 = dx * dx + dy * dy;
            double t = L2 > 0 ? -(ax * dx + ay * dy) / L2 : 0;
            t = t < 0 ? 0 : t > 1 ? 1 : t;
            double dd = hypot(ax + t * dx, ay + t * dy);
            if (dd < bestD) bestD = dd;
            pla = la; plo = lo;
        }
        onTail = haveRef && bestD < 25;
        if (onTail) inb = bearingDeg(ref_la, ref_lo, firstLat, firstLon);
    }
    double acc = 0;
    routes::point(0, pla, plo);
    la = pla; lo = plo;
    for (int i = 1; i < n && acc < REF_M; ++i) {
        routes::point(i, la, lo);
        acc += havM(la, lo, pla, plo);
        pla = la; plo = lo;
    }
    double t = fmod(bearingDeg(firstLat, firstLon, la, lo) - inb + 540.0, 360.0) - 180.0;
    const char* w = fabs(t) > 160 ? "omkeren" : turnWord(t);
    snprintf(startText, sizeof(startText), "Knooppunt %u: %s naar %u", builtStops[0], w, builtStops[1]);
}

void announce() {
    // Onderweg vasthouden / na afloop loslaten (zie actief.txt).
    if (st == State::Built && ours()) {
        sawOurs = true;
        if (routes::navActive() && (!savedActive || savedHeld != routes::startHeld()) &&
            !usb_storage::hostActive()) {
            saveActive();
            savedActive = true;
        } else if (savedActive && !routes::navActive() && !routes::navPending() &&
                   !usb_storage::hostActive()) {
            clearActive();                   // route uitgereden of gestopt
            savedActive = false;
        }
    } else if (savedActive && sawOurs && !usb_storage::hostActive()) {
        clearActive();                       // "Clear route" of een andere route
        savedActive = false;
    }
    if (st != State::Built || !ours() || !routes::navActive()) return;
    char instr[routes::MANEUVER_TEXT];
    float d = 0;
    // Op weg naar het beginpunt: bij het naderen en bij aankomst de richting.
    // (Aankomst laat de start los, dus die melding komt vlak daarna.)
    RideState rs = g_state.snapshot();
    const bool pos = rs.gpsFix || rs.phoneFixValid;
    const double plat = rs.gpsFix ? rs.latitude : rs.phoneLat;
    const double plon = rs.gpsFix ? rs.longitude : rs.phoneLon;
    if (routes::startHeld()) {
        if (!pos) return;
        d = (float)havM(plat, plon, firstLat, firstLon);
        if (d > NEAR_M * 1.5f) { startNear = false; return; }
        if (d <= NEAR_M) {
            startDirection(plat, plon, d);
            if (!startNear) { startNear = true; phone_link::pushKnoopCue(startText, (uint32_t)d, 0); }
        }
        return;
    }
    if (!routes::nextTurn(instr, sizeof(instr), d)) return;
    if (strstr(instr, ": start,")) {              // aangekomen bij het beginpunt
        if (!startAt) { startAt = true; phone_link::pushKnoopCue(startText, 10, 0); }
        return;
    }
    if (strcmp(instr, cueSeen) != 0) {            // volgende knooppunt
        const bool back = strcmp(instr, cuePrev) == 0;
        // Voorbij zonder ooit binnen 25 m te zijn (heen- en terugweg vlak
        // naast elkaar): de gong alsnog.
        if (!back && saidNear && !saidAt) {
            saidAt = true;
            phone_link::pushKnoopCue(cueSeen, 0, 1);
        }
        const bool n = saidNear, a = saidAt;
        saidNear = back && prevNear;
        saidAt = back && prevAt;
        prevNear = n; prevAt = a;
        snprintf(cuePrev, sizeof(cuePrev), "%s", cueSeen);
        snprintf(cueSeen, sizeof(cueSeen), "%s", instr);
        // Al dichtbij bij het wisselen (knooppunten vlak na elkaar): niet
        // eerst "nadert" en meteen "bij" — alleen wat nog klopt.
    }
    if (!saidAt && d <= AT_M) {
        saidAt = saidNear = true;
        phone_link::pushKnoopCue(instr, (uint32_t)d, 1);
    } else if (!saidNear && d <= NEAR_M) {
        saidNear = true;
        phone_link::pushKnoopCue(instr, (uint32_t)d, 0);
    }
}

bool testCue() {
    if (st != State::Built || !ours()) return false;
    char instr[routes::MANEUVER_TEXT];
    float d = 0;
    if (!nextCue(instr, sizeof(instr), d)) return false;
    if (routes::startHeld()) {
        RideState rs = g_state.snapshot();
        if (rs.gpsFix) d = (float)havM(rs.latitude, rs.longitude, firstLat, firstLon);
        else if (rs.phoneFixValid) d = (float)havM(rs.phoneLat, rs.phoneLon, firstLat, firstLon);
    }
    phone_link::pushKnoopCue(instr, (uint32_t)(d > 0 ? d : 0), 2);
    return true;
}

bool available(char* title, size_t cap, int& nStops) {
    if (!availSig) return false;
    if (st == State::Built && ours() && builtSig == availSig) return false;   // rijdt al
    snprintf(title, cap, "%s", routeTitle[0] ? routeTitle : "Knooppuntroute");
    nStops = availStops;
    return true;
}

void requestLoad() {
    wantLoad = true;
    builtSig = 0;                       // opnieuw bouwen, ook dezelfde route
    nextCheckMs = millis();
}

// ---- Routebibliotheek: /knooppunten/routes/<naam>.txt --------------------
#define KNOOP_LIB KNOOP_DIR "/routes"
struct LibEntry { char file[64]; char name[48]; uint8_t n; bool loop; float km; };
constexpr int MAX_LIB = 40;
static LibEntry* lib = nullptr;
static int nLib = 0;
static bool libDirty = true;

static void slugFor(const char* title, char* out, size_t cap) {
    size_t k = 0;
    for (const char* p = title; *p && k + 5 < cap && k < 40; ++p) {
        char c = *p;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (ok) out[k++] = c;
        else if (k && out[k - 1] != '_') out[k++] = '_';
    }
    while (k && out[k - 1] == '_') --k;
    if (!k) { strcpy(out, "route"); k = 5; }
    out[k] = 0;
}

// Naam, aantal knooppunten en rondje-of-niet uit de tekst van een route.
static void describe(const char* t, int n, char* name, size_t cap, int& cnt, bool& loop,
                     float* km = nullptr) {
    name[0] = 0; cnt = 0; loop = false;
    if (km) *km = 0;
    int first = -1, last = -1;
    bool comment = false;
    for (int i = 0; i < n; ++i) {
        if (t[i] == '#') {
            comment = true;
            int j = i + 1; while (j < n && t[j] == ' ') ++j;
            char tmp[48]; size_t k = 0;
            while (j < n && t[j] != '\n' && t[j] != '\r' && k < sizeof(tmp) - 1) tmp[k++] = t[j++];
            tmp[k] = 0;
            if (strncmp(tmp, "km ", 3) == 0) { if (km) *km = strtof(tmp + 3, nullptr); }
            else if (k && strcmp(tmp, "Route van de telefoon") != 0) snprintf(name, cap, "%s", tmp);
        }
        if (t[i] == '\n') comment = false;
        if (comment) continue;
        if (t[i] == '@') { while (i < n && t[i] != ' ' && t[i] != '\n') ++i; continue; }
        if (t[i] >= '0' && t[i] <= '9') {
            int v = 0;
            while (i < n && t[i] >= '0' && t[i] <= '9') v = v * 10 + (t[i++] - '0');
            if (first < 0) first = v;
            last = v; ++cnt;
        }
    }
    loop = cnt >= 3 && first == last;
    if (!name[0]) snprintf(name, cap, "Knooppuntroute");
}

static int readFile(const char* path, char* buf, int cap) {
    File f = SD.open(path, FILE_READ);
    if (!f) return -1;
    int n = f.read((uint8_t*)buf, cap - 1);
    f.close();
    if (n < 0) n = 0;
    buf[n] = 0;
    return n;
}

static bool writeFile(const char* path, const char* t, int n) {
    SD.remove(path);
    File f = SD.open(path, FILE_WRITE);
    if (!f) return false;
    bool ok = f.write((const uint8_t*)t, n) == (size_t)n;
    f.close();
    return ok;
}

// In de bibliotheek zetten (of bijwerken) onder de naam van de route.
static void addToLibrary(const char* t, int n) {
    char name[48]; int cnt; bool loop;
    describe(t, n, name, sizeof(name), cnt, loop);
    if (cnt < 2) return;
    char slug[48], path[96];
    slugFor(name, slug, sizeof(slug));
    snprintf(path, sizeof(path), "%s/%s.txt", KNOOP_LIB, slug);
    SD.mkdir(KNOOP_DIR);
    SD.mkdir(KNOOP_LIB);
    writeFile(path, t, n);
    libDirty = true;
    kmTodo = true;
}

static void scanLibrary() {
    if (!libDirty) return;
    if (!ride_recorder::sdMounted() || usb_storage::hostActive()) return;
    if (!lib) lib = (LibEntry*)psram(MAX_LIB * sizeof(LibEntry));
    if (!lib) return;
    libDirty = false;
    nLib = 0;
    char buf[520];
    sdLock();
    // Eenmalig: de route.txt van vóór de bibliotheek erin zetten.
    if (!SD.exists(KNOOP_LIB)) {
        int n = readFile(KNOOP_ROUTE, buf, sizeof(buf));
        if (n > 0) addToLibrary(buf, n);
        libDirty = false;
    }
    File dir = SD.open(KNOOP_LIB);
    if (dir) {
        for (File e = dir.openNextFile(); e && nLib < MAX_LIB; e = dir.openNextFile()) {
            const char* fn = e.name();
            const char* base = strrchr(fn, '/'); base = base ? base + 1 : fn;
            size_t L = strlen(base);
            if (!e.isDirectory() && L > 4 && strcasecmp(base + L - 4, ".txt") == 0) {
                int n = e.read((uint8_t*)buf, sizeof(buf) - 1);
                if (n > 0) {
                    buf[n] = 0;
                    LibEntry& le = lib[nLib];
                    snprintf(le.file, sizeof(le.file), "%s", base);
                    int cnt; bool loop;
                    describe(buf, n, le.name, sizeof(le.name), cnt, loop, &le.km);
                    le.n = (uint8_t)(cnt > 255 ? 255 : cnt);
                    le.loop = loop;
                    if (cnt >= 2) ++nLib;
                }
            }
            e.close();
        }
        dir.close();
    }
    sdUnlock();
    // op naam
    for (int i = 1; i < nLib; ++i)
        for (int j = i; j > 0 && strcasecmp(lib[j - 1].name, lib[j].name) > 0; --j) {
            LibEntry t = lib[j]; lib[j] = lib[j - 1]; lib[j - 1] = t;
        }
}

// Eén route zonder "# km"-regel: afstand over het netwerk uitrekenen en erbij
// zetten. Vanuit tick(), niet tijdens het rijden (kost enkele seconden).
static void fillOneKm() {
    static char skip[64] = "";              // lukte niet: niet blijven proberen
    char buf[540], file[64] = "", name[48];
    int n = 0, cnt; bool loop; float km;
    sdLock();
    File dir = SD.open(KNOOP_LIB);
    if (dir) {
        for (File e = dir.openNextFile(); e && !file[0]; e = dir.openNextFile()) {
            const char* fn = e.name();
            const char* base = strrchr(fn, '/'); base = base ? base + 1 : fn;
            size_t L = strlen(base);
            if (!e.isDirectory() && L > 4 && strcasecmp(base + L - 4, ".txt") == 0 &&
                strcmp(base, skip) != 0) {
                n = e.read((uint8_t*)buf, 500);
                if (n > 0 && n < 500) {
                    buf[n] = 0;
                    describe(buf, n, name, sizeof(name), cnt, loop, &km);
                    if (cnt >= 2 && km <= 0) snprintf(file, sizeof(file), "%s", base);
                }
            }
            e.close();
        }
        dir.close();
    }
    sdUnlock();
    if (!file[0]) { kmTodo = false; return; }
    snprintf(skip, sizeof(skip), "%s", file);
    if (!loadNetwork()) return;
    // startpunt en nummers
    const char* at = strchr(buf, '@');
    double la = 0, lo = 0;
    if (at) { char* q; la = strtod(at + 1, &q); if (*q == ',') lo = strtod(q + 1, nullptr); }
    else {
        RideState rs = g_state.snapshot();
        if (rs.everHadFix) { la = rs.latitude; lo = rs.longitude; }
        else if (rs.phoneFixValid) { la = rs.phoneLat; lo = rs.phoneLon; }
        else { skip[0] = 0; return; }       // later opnieuw
    }
    int32_t cur = -1; double best = 1e18; float total = 0; int k = 0;
    for (const char* p = buf; *p;) {
        if (*p == '#') { while (*p && *p != '\n') ++p; continue; }
        if (*p == '@') { while (*p && *p != ' ' && *p != '\n') ++p; continue; }
        if (!isdigit((unsigned char)*p)) { ++p; continue; }
        char* q; uint16_t num = (uint16_t)strtoul(p, &q, 10); p = q;
        if (k++ == 0) {
            for (uint32_t i = 0; i < nN; ++i) {
                if (nodes[i].num != num) continue;
                double d = havM(la, lo, nodes[i].latE6 / 1e6, nodes[i].lonE6 / 1e6);
                if (d < best) { best = d; cur = (int32_t)i; }
            }
        } else {
            int32_t t = shortestTo((uint32_t)cur, num);
            if (t < 0) { cur = -1; } else { total += dist[t]; cur = t; }
            vTaskDelay(1);
        }
        if (cur < 0) { diag::log("knoop: geen afstand voor %s", name);
            static int fails = 0;
            if (++fails >= 5) kmTodo = false;   // niet eeuwig dezelfde proberen
            return;
        }
    }
    if (usb_storage::hostActive()) { skip[0] = 0; return; }
    if (n && buf[n - 1] != '\n') buf[n++] = '\n';
    n += snprintf(buf + n, sizeof(buf) - n, "# km %.1f\n", total / 1000.0f);
    char path[96];
    snprintf(path, sizeof(path), "%s/%s", KNOOP_LIB, file);
    sdLock();
    writeFile(path, buf, n);
    sdUnlock();
    libDirty = true;
    diag::log("knoop: %s is %.1f km", name, total / 1000.0f);
}

int libraryCount() { scanLibrary(); return nLib; }

bool libraryEntry(int i, char* name, size_t cap, int& nStops, bool& loop,
                  float& km) {
    if (i < 0 || i >= nLib || !lib) return false;
    km = lib[i].km;
    snprintf(name, cap, "%s", lib[i].name);
    nStops = lib[i].n; loop = lib[i].loop;
    return true;
}

bool loadLibrary(int i, bool reversed) {
    if (i < 0 || i >= nLib || !lib) return false;
    if (!ride_recorder::sdMounted() || usb_storage::hostActive()) return false;
    char path[96], buf[520], out[560];
    snprintf(path, sizeof(path), "%s/%s", KNOOP_LIB, lib[i].file);
    sdLock();
    int n = readFile(path, buf, sizeof(buf));
    if (n <= 0) { sdUnlock(); return false; }
    int len = 0;
    if (!reversed) {
        memcpy(out, buf, n); len = n;
    } else {
        // Commentaar houden; bij een rondje ook het startpunt (zelfde knooppunt);
        // de nummers achterstevoren.
        uint16_t nums[MAX_STOPS]; int k = 0;
        for (int p = 0; p < n; ++p) {
            if (buf[p] == '#') {             // naam komt hieronder opnieuw
                int q = p; while (q < n && buf[q] != '\n') ++q;
                p = q; continue;
            }
            if (buf[p] == '@') {
                int q = p; while (q < n && buf[q] != '\n' && buf[q] != ' ') ++q;
                if (lib[i].loop) len += snprintf(out + len, sizeof(out) - len, "%.*s\n", q - p, buf + p);
                p = q; continue;
            }
            if (buf[p] >= '0' && buf[p] <= '9' && k < MAX_STOPS) {
                int v = 0;
                while (p < n && buf[p] >= '0' && buf[p] <= '9') v = v * 10 + (buf[p++] - '0');
                nums[k++] = (uint16_t)v; --p;
            }
        }
        len += snprintf(out + len, sizeof(out) - len, "# %s (andersom)\n", lib[i].name);
        for (int q = k - 1; q >= 0 && len < (int)sizeof(out) - 6; --q)
            len += snprintf(out + len, sizeof(out) - len, "%u ", nums[q]);
        len += snprintf(out + len, sizeof(out) - len, "\n");
    }
    bool ok = writeFile(KNOOP_ROUTE, out, len);
    sdUnlock();
    if (!ok) return false;
    diag::log("knoop: route uit bibliotheek: %s%s", lib[i].name, reversed ? " (andersom)" : "");
    requestLoad();
    return true;
}

bool deleteLibrary(int i) {
    if (i < 0 || i >= nLib || !lib) return false;
    if (!ride_recorder::sdMounted() || usb_storage::hostActive()) return false;
    char path[96];
    snprintf(path, sizeof(path), "%s/%s", KNOOP_LIB, lib[i].file);
    sdLock();
    bool ok = SD.remove(path);
    sdUnlock();
    libDirty = true;
    return ok;
}

bool holdAwake() {
    return st == State::Built && ours() && (routes::navPending() || routes::navActive());
}

bool looksLikeList(const char* t, uint32_t n) {
    // Geen '<' (dus geen GPX/XML) en minstens twee getallen.
    int nums = 0;
    bool inNum = false;
    for (uint32_t i = 0; i < n; ++i) {
        char c = t[i];
        if (c == '<') return false;
        bool d = c >= '0' && c <= '9';
        if (d && !inNum) ++nums;
        inNum = d;
    }
    return nums >= 2;
}

bool saveRouteText(const char* t, uint32_t n) {
    if (!ride_recorder::sdMounted() || usb_storage::hostActive()) return false;
    sdLock();
    SD.mkdir("/knooppunten");
    SD.remove(KNOOP_ROUTE);
    File f = SD.open(KNOOP_ROUTE, FILE_WRITE);
    bool ok = false;
    if (f) {
        f.print("# Route van de telefoon\n");
        ok = f.write((const uint8_t*)t, n) == n;
        f.print("\n");
        f.close();
    }
    if (ok) addToLibrary(t, (int)n);
    sdUnlock();
    if (ok) { wantLoad = true; nextCheckMs = millis(); diag::log("knoop: nieuwe route van de telefoon"); }
    return ok;
}
const char* lastMessage() { return msg; }

}  // namespace knoop
