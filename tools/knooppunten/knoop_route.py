"""Prototype van de knooppuntmodus: leest knooppunten_nl.knp, zoekt een route
langs opgegeven nummers vanaf een startpositie, en schrijft een GPX met
afslagmeldingen per knooppunt. Dezelfde logica komt straks in de firmware."""
import struct, math, heapq, sys
B=open("knooppunten_nl.knp","rb").read()
nN,nE,nP,nA=struct.unpack_from("<4I",B,4); o=20
N=[struct.unpack_from("<iiHHI",B,o+16*i) for i in range(nN)]; o+=16*nN
A=[struct.unpack_from("<II",B,o+8*i) for i in range(nA)]; o+=8*nA
E=[struct.unpack_from("<5I",B,o+20*i) for i in range(nE)]; o+=20*nE
P0=o
def pt(i): la,lo=struct.unpack_from("<ii",B,P0+8*i); return la/1e6,lo/1e6
def ll(n): return N[n][0]/1e6,N[n][1]/1e6
def nbrs(n):
    end=N[n+1][4] if n+1<nN else nA
    return A[N[n][4]:end]
def hav(a,b):
    (la1,lo1),(la2,lo2)=a,b
    x=math.radians(lo2-lo1)*math.cos(math.radians((la1+la2)/2)); y=math.radians(la2-la1)
    return 6371000*math.hypot(x,y)
def bearing(a,b):
    (la1,lo1),(la2,lo2)=a,b
    return math.degrees(math.atan2(math.radians(lo2-lo1)*math.cos(math.radians(la1)), math.radians(la2-la1)))%360
def dijkstra(src, targets):
    D={src:0}; P={}; pq=[(0,src)]; best=None
    while pq:
        d,u=heapq.heappop(pq)
        if d>D[u]: continue
        if u in targets: return u,d,P
        if d>60000: break
        for v,e in nbrs(u):
            nd=d+E[e][2]
            if nd<D.get(v,1e18): D[v]=nd; P[v]=(u,e); heapq.heappush(pq,(nd,v))
    return None,None,None
def ref_pt(seq, dmin=75.0):
    # eerste punt langs seq (vanaf seq[0]) dat minstens dmin meter verderop ligt
    acc=0.0
    for a,b in zip(seq,seq[1:]):
        acc+=hav(a,b)
        if acc>=dmin: return b
    return seq[-1]
def edge_pts(e,frm):
    a,b,L,s,c=E[e]; p=[pt(s+i) for i in range(c)]
    return p if frm==a else p[::-1]

def plan(start_latlon, nums):
    bynum={}
    for i,n in enumerate(N): bynum.setdefault(n[2],[]).append(i)
    cur=min(bynum[nums[0]], key=lambda i: hav(start_latlon,ll(i)))
    route=[cur]; legs=[]
    for num in nums[1:]:
        tgt,d,P=dijkstra(cur,set(bynum.get(num,[])))
        if tgt is None: raise SystemExit(f"knooppunt {num} niet bereikbaar vanaf {N[cur][2]}")
        seq=[]; x=tgt
        while x!=cur: u,e=P[x]; seq.append((u,e,x)); x=u
        legs+=seq[::-1]; cur=tgt; route.append(tgt)
    # geometrie + meldingen
    geom=[ll(legs[0][0])]; marks=[]
    for i,(u,e,v) in enumerate(legs):
        p=edge_pts(e,u); geom+=p[1:]
        if i+1<len(legs):
            q=edge_pts(legs[i+1][1],v)
            inb=bearing(ref_pt(p[::-1]),p[-1]); out=bearing(q[0],ref_pt(q))
            t=(out-inb+540)%360-180
            if abs(t)<25: r="rechtdoor"
            elif abs(t)<60: r="flauw "+("rechtsaf" if t>0 else "linksaf")
            elif abs(t)<135: r="rechtsaf" if t>0 else "linksaf"
            else: r="scherp "+("rechtsaf" if t>0 else "linksaf")
            marks.append((ll(v),f"Knooppunt {N[v][2]}: {r} naar {N[legs[i+1][2]][2]}"))
    marks.append((ll(legs[-1][2]),f"Knooppunt {N[legs[-1][2]][2]}: einde route"))
    km=sum(E[e][2] for _,e,_ in legs)/1000
    return route,legs,geom,marks,km

if __name__=="__main__":
    lat,lon=float(sys.argv[1]),float(sys.argv[2]); nums=[int(x) for x in sys.argv[3:]]
    route,legs,geom,marks,km=plan((lat,lon),nums)
    print("route:"," → ".join(str(N[n][2]) for n in [legs[0][0]]+[v for _,_,v in legs]),f"({km:.1f} km, {len(geom)} punten)")
    for (la,lo),t in marks: print("  ",t)
    name="knooppunten_"+"-".join(map(str,nums))
    g=['<?xml version="1.0"?>','<gpx version="1.1" creator="fietsdisplay"><trk><name>'+name+'</name><trkseg>']
    g+=[f'<trkpt lat="{la:.6f}" lon="{lo:.6f}"/>' for la,lo in geom]
    g+=['</trkseg></trk>']+[f'<wpt lat="{la:.6f}" lon="{lo:.6f}"><name>{t}</name></wpt>' for (la,lo),t in marks]+['</gpx>']
    open(name+".gpx","w").write("\n".join(g)); print("geschreven:",name+".gpx")
