"""Schrijft knooppunten_nl.knp: compact binair knooppuntennetwerk voor de T5.
Formaat (little-endian):
  'KNP1' u32 nNodes u32 nEdges u32 nPoints u32 nAdj
  nodes[nNodes]: i32 latE6, i32 lonE6, u16 nummer (0 = geen nummer), u16 rsv, u32 adjStart
  adj[nAdj]    : u32 buurNode, u32 edge         (adj van node i = adjStart[i]..adjStart[i+1])
  edges[nEdges]: u32 a, u32 b, u32 lengteM, u32 ptStart, u32 ptCount   (punten lopen van a naar b)
  points[nPoints]: i32 latE6, i32 lonE6
Nodes gesorteerd op nummer, zodat zoeken op nummer snel gaat."""
import pickle, struct, math
d=pickle.load(open("netwerk_nl.pkl","rb")); kp=d["kp"]; E=d["edges"]
lat0,lon0=52.0,5.0; cl=math.cos(math.radians(lat0))
def back(x,y): return (lat0+math.degrees(y/6371000), lon0+math.degrees(x/(6371000*cl)))
used=sorted({n for k in E for n in k}, key=lambda n:(int(kp[n][0]) if kp[n][0].isdigit() else 0, n))
idx={n:i for i,n in enumerate(used)}
adj=[[] for _ in used]; edges=[]; pts=[]
for ei,((a,b),e) in enumerate(E.items()):
    P=[back(x,y) for x,y in e["pts"]]
    # punten altijd van a naar b laten lopen
    la,lo=kp[a][1],kp[a][2]
    if (P[0][0]-la)**2+((P[0][1]-lo)*0.6)**2 > (P[-1][0]-la)**2+((P[-1][1]-lo)*0.6)**2: P=P[::-1]
    edges.append((idx[a],idx[b],round(e["len"]),len(pts),len(P))); pts+=P
    adj[idx[a]].append((idx[b],ei)); adj[idx[b]].append((idx[a],ei))
out=bytearray(b"KNP1")
nAdj=sum(len(x) for x in adj)
out+=struct.pack("<4I",len(used),len(edges),len(pts),nAdj)
s=0
for n in used:
    ref,la,lo,_=kp[n]; num=int(ref) if ref.isdigit() else 0
    out+=struct.pack("<iiHHI",round(la*1e6),round(lo*1e6),num,0,s); s+=len(adj[idx[n]])
for a in adj:
    for nb,ei in a: out+=struct.pack("<II",nb,ei)
for e in edges: out+=struct.pack("<5I",*e)
for la,lo in pts: out+=struct.pack("<ii",round(la*1e6),round(lo*1e6))
open("knooppunten_nl.knp","wb").write(out)
print(f"knooppunten_nl.knp: {len(out)/1e6:.2f} MB  nodes {len(used)}  edges {len(edges)}  punten {len(pts)}")
