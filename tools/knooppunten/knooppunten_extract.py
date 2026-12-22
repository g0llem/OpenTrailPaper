#!/usr/bin/env python3
"""Haalt het fietsknooppuntennetwerk uit een Geofabrik .osm.pbf.
Stap 1: relaties  (route=bicycle, network=rcn, network:type=node_network)
Stap 2: ways van die relaties (node-volgorde)
Stap 3: nodes (posities) + knooppunten (rcn_ref)
Elke stap bewaart een tussenbestand, zodat elke stap los kan draaien."""
import sys, pickle, osmium, os
PBF = sys.argv[2]; stap = sys.argv[1]

if stap == "1":
    rels = {}
    for r in osmium.FileProcessor(PBF, osmium.osm.RELATION):
        t = r.tags
        if t.get("route") == "bicycle" and t.get("network") == "rcn" and t.get("network:type") == "node_network":
            ways = [m.ref for m in r.members if m.type == "w"]
            rels[r.id] = {"ways": ways, "note": t.get("note", ""), "name": t.get("name", "")}
    pickle.dump(rels, open("stap1_relaties.pkl", "wb"))
    print("relaties:", len(rels), "ways:", len({w for r in rels.values() for w in r["ways"]}))

elif stap == "2":
    rels = pickle.load(open("stap1_relaties.pkl", "rb"))
    want = {w for r in rels.values() for w in r["ways"]}
    ways = {}
    for w in osmium.FileProcessor(PBF, osmium.osm.WAY):
        if w.id in want:
            ways[w.id] = [n.ref for n in w.nodes]
    pickle.dump(ways, open("stap2_ways.pkl", "wb"))
    print("ways gevonden:", len(ways), "van", len(want))

elif stap == "3":
    ways = pickle.load(open("stap2_ways.pkl", "rb"))
    want = {n for ns in ways.values() for n in ns}
    loc = {}; kp = {}
    for n in osmium.FileProcessor(PBF, osmium.osm.NODE):
        t = n.tags
        isk = "rcn_ref" in t and t.get("network:type") == "node_network"
        if n.id in want or isk:
            if n.location.valid():
                loc[n.id] = (n.location.lat, n.location.lon)
        if isk:
            kp[n.id] = t.get("rcn_ref")
    pickle.dump((loc, kp), open("stap3_nodes.pkl", "wb"))
    print("posities:", len(loc), "knooppunten:", len(kp))
