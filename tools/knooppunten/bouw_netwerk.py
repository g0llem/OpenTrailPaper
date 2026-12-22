import pickle, math, heapq, json, csv, struct, collections
rels = pickle.load(open("stap1_relaties.pkl","rb"))
ways = pickle.load(open("stap2_ways.pkl","rb"))
loc  = pickle.load(open("stap3a_posities.pkl","rb"))
kp   = {k:v for k,v in pickle.load(open("stap3b_knooppunten.pkl","rb")).items() if v[3]=="node_network"}

# --- tweelingen: punten met hetzelfde nummer binnen 150 m worden één knooppunt
import collections as _c
_par={n:n for n in kp}
def _find(x):
    while _par[x]!=x: _par[x]=_par[_par[x]]; x=_par[x]
    return x
_by=_c.defaultdict(list)
for n,(r,la,lo,_) in kp.items(): _by[r].append(n)
def _d(a,b):
    la1,lo1=kp[a][1],kp[a][2]; la2,lo2=kp[b][1],kp[b][2]
    return 6371000*math.hypot(math.radians(lo2-lo1)*math.cos(math.radians(la1)), math.radians(la2-la1))
for r,L in _by.items():
    for i in range(len(L)):
        for j in range(i+1,len(L)):
            if _d(L[i],L[j])<150: _par[_find(L[i])]=_find(L[j])
rep={n:_find(n) for n in kp}
print("tweelingen samengevoegd:",len(kp)-len(set(rep.values())))

def dist(a,b):
    la1,lo1=loc[a]; la2,lo2=loc[b]
    x=math.radians(lo2-lo1)*math.cos(math.radians((la1+la2)/2)); y=math.radians(la2-la1)
    return 6371000*math.hypot(x,y)

def dp(pts, eps=5.0):
    # Douglas-Peucker op (x,y) in meters
    if len(pts)<3: return pts
    a,b=pts[0],pts[-1]; dx,dy=b[0]-a[0],b[1]-a[1]; L=math.hypot(dx,dy) or 1e-9
    i,dm=0,0
    for k in range(1,len(pts)-1):
        d=abs(dy*(pts[k][0]-a[0])-dx*(pts[k][1]-a[1]))/L
        if d>dm: i,dm=k,d
    if dm<=eps: return [a,b]
    return dp(pts[:i+1],eps)[:-1]+dp(pts[i:],eps)

edges={}; stats=collections.Counter()
for rid,r in rels.items():
    adj=collections.defaultdict(list)
    for w in r["ways"]:
        ns=ways.get(w)
        if not ns: continue
        for a,b in zip(ns,ns[1:]):
            if a in loc and b in loc:
                d=dist(a,b); adj[a].append((b,d)); adj[b].append((a,d))
    cl=_c.defaultdict(list)
    for n in adj:
        if n in kp: cl[rep[n]].append(n)
    stats[f"{min(len(cl),3)} knooppunten"]+=1
    if len(cl)<2: continue
    for sr,srcs in cl.items():
        D={x:0 for x in srcs}; P={x:None for x in srcs}; pq=[(0,x) for x in srcs]; heapq.heapify(pq)
        while pq:
            d,u=heapq.heappop(pq)
            if d>D[u]: continue
            if u in kp and rep[u]!=sr: continue          # ander knooppunt: niet doorheen
            for v,w in adj[u]:
                nd=d+w
                if nd<D.get(v,1e18): D[v]=nd; P[v]=u; heapq.heappush(pq,(nd,v))
        best={}
        for v,dv in D.items():
            if v in kp and rep[v]!=sr and (rep[v] not in best or dv<best[rep[v]][0]): best[rep[v]]=(dv,v)
        for tr,(dv,t) in best.items():
            key=tuple(sorted((sr,tr)))
            if key in edges and edges[key]["len"]<=dv: continue
            path=[t]
            while P[path[-1]] is not None: path.append(P[path[-1]])
            path.reverse()
            if path[0]!=key[0] and rep[path[0]]==key[1]: path.reverse()
            edges[key]={"len":dv,"path":path,"rel":rid}

# tussenpunten vereenvoudigen
lat0,lon0=52.0,5.0; cl=math.cos(math.radians(lat0))
def xy(n):
    la,lo=loc[n]; return (math.radians(lo-lon0)*cl*6371000, math.radians(la-lat0)*6371000)
npts=0
for e in edges.values():
    e["pts"]=dp([xy(n) for n in e["path"]]); npts+=len(e["pts"])

used={n for k in edges for n in k}
with open("knooppunten_nl.csv","w",newline="") as f:
    wr=csv.writer(f); wr.writerow(["osm_id","nummer","lat","lon"])
    for n in sorted(set(rep.values())): ref,la,lo,_=kp[n]; wr.writerow([n,ref,f"{la:.6f}",f"{lo:.6f}"])
with open("verbindingen_nl.csv","w",newline="") as f:
    wr=csv.writer(f); wr.writerow(["van_osm","naar_osm","van_nr","naar_nr","lengte_m","punten"])
    for (a,b),e in edges.items(): wr.writerow([a,b,kp[a][0],kp[b][0],round(e["len"]),len(e["pts"])])
pickle.dump({"kp":{n:kp[n] for n in set(rep.values())},"edges":{k:{"len":v["len"],"pts":v["pts"]} for k,v in edges.items()}}, open("netwerk_nl.pkl","wb"))

tot=sum(e["len"] for e in edges.values())/1000
deg=collections.Counter(n for k in edges for n in k)
print("relaties:",dict(stats))
nrep=len(set(rep.values()))
print("knooppunten:",nrep,"waarvan verbonden:",len(used),"los:",nrep-len(used))
print("verbindingen:",len(edges),f"totale lengte: {tot:,.0f} km")
print("gemiddelde verbinding:",f"{tot*1000/len(edges):.0f} m","punten na vereenvoudiging:",npts)
print("graad-verdeling:",sorted(collections.Counter(deg.values()).items())[:8])
# geschatte binaire grootte: knooppunt 12 B, verbinding 12 B + 4 B per punt (int16 delta)
print(f"geschatte compacte grootte: {(len(used)*12+len(edges)*12+npts*4)/1e6:.1f} MB")
