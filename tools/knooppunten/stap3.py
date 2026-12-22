import sys, pickle, osmium
PBF = sys.argv[2]
if sys.argv[1] == "a":
    ways = pickle.load(open("stap2_ways.pkl", "rb"))
    want = {n for ns in ways.values() for n in ns}
    loc = {}
    fp = osmium.FileProcessor(PBF, osmium.osm.NODE).with_filter(osmium.filter.IdFilter(want))
    for n in fp:
        loc[n.id] = (n.location.lat, n.location.lon)
    pickle.dump(loc, open("stap3a_posities.pkl", "wb"))
    print("posities:", len(loc), "van", len(want))
else:
    kp = {}
    fp = osmium.FileProcessor(PBF, osmium.osm.NODE).with_filter(osmium.filter.KeyFilter("rcn_ref"))
    for n in fp:
        t = n.tags
        kp[n.id] = (t.get("rcn_ref"), n.location.lat, n.location.lon, t.get("network:type",""))
    pickle.dump(kp, open("stap3b_knooppunten.pkl", "wb"))
    print("knooppunten:", len(kp), "met node_network:", sum(1 for v in kp.values() if v[3]=="node_network"))
