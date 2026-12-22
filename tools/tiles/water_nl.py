# Water per H3 cell for a Netherlands card (OTP_WATER_DIR in build_region.mjs):
# sea with islands left out, plus lakes mapped as relations. Run in a work
# directory with, in order: coast.osm.pbf (osmium tags-filter w/natural=coastline),
# wrel.osm.pbf (r/natural=water r/water r/waterway=riverbank), ids.txt (cell ids).
# The closing lines along Belgium and Germany below are for the Netherlands only.
# --- 1. coastline chains
import osmium
from shapely.geometry import LineString
from shapely.ops import linemerge
W=[]
class H(osmium.SimpleHandler):
    def way(s,w):
        if w.tags.get('natural')=='coastline':
            p=[(n.lon,n.lat) for n in w.nodes if n.location.valid()]
            if len(p)>1:W.append(LineString(p))
H().apply_file('coast.osm.pbf',locations=True)
m=linemerge(W,directed=True)
g=list(m.geoms)
print(len(W),len(g))
for l in g:
    if not l.is_closed: print('OPEN',l.coords[0],l.coords[-1],len(l.coords))
import pickle;pickle.dump(g,open('coast.pkl','wb'))
# --- 2. water areas
import osmium,pickle,shapely
from shapely.geometry import Polygon,LinearRing
from shapely import wkb
g=pickle.load(open('coast.pkl','rb'))
land=[];pocket=[]
for l in g:
    c=list(l.coords)
    if l.is_closed:
        if len(c)<4: continue
        p=Polygon(c).buffer(0); (land if LinearRing(c).is_ccw else pocket).append(p)
    elif c[0][1]<53.3:   # vasteland: Dollard -> Zeebrugge, dicht via Belgie en Duitsland
        land.append(Polygon(c+[(2.5,51.09),(2.5,50),(8,50),(8,53.2546)]).buffer(0))
    else:                # Emden e.o., ruwe Duitse kust
        land.append(Polygon(c+[(8,53.33),(8,53.65),(7.15,53.62),(7.02,53.5),(7.02,53.38)]).buffer(0))
print('land',len(land),'pocket',len(pocket),[round(p.area,4) for p in pocket][:5])
sea=shapely.box(3.0,50.5,7.6,54.0).difference(shapely.union_all(land))
if pocket: sea=sea.union(shapely.union_all(pocket))
areas=[('zee',sea)]
f=wkb
class H(osmium.SimpleHandler):
    def __init__(s): super().__init__(); s.w=osmium.geom.WKBFactory(); s.bad=0
    def area(s,a):
        if a.from_way(): return
        if a.tags.get('natural')!='water' and a.tags.get('waterway')!='riverbank': return
        try: areas.append((a.tags.get('name',''),wkb.loads(s.w.create_multipolygon(a),hex=True)))
        except Exception: s.bad+=1
h=H();h.apply_file('wrel.osm.pbf',locations=True)
print(len(areas),'bad',h.bad)
K=111320*.616*110540
for n,a in sorted(areas,key=lambda x:-x[1].area)[:25]: print(n,round(a.area*K/1e6,1),shapely.get_num_coordinates(a))
pickle.dump([a for _,a in areas],open('water.pkl','wb'))
# --- 3. cut per cell
import pickle,json,os,sys,subprocess,shapely
from shapely.geometry import Polygon,box
from shapely.strtree import STRtree
KX=111320*.6157;KY=110540;MIN=2500
G=pickle.load(open('water.pkl','rb'))
P=[]
for g in G:
    m=shapely.transform(g,lambda a:a*[KX,KY])
    for q in shapely.get_parts(shapely.make_valid(m)):
        if q.geom_type=='Polygon' and q.area>=MIN:P.append(q)
T=STRtree(P)
def holeless(p):
    if p.area<200:return
    hs=[h for h in p.interiors if Polygon(h).area>=1500]
    p=Polygon(p.exterior,hs)
    if not hs: yield p;return
    if not p.is_valid:
        for q in shapely.get_parts(p.buffer(0)): yield from holeless(q)
        return
    c=Polygon(max(hs,key=lambda h:Polygon(h).area)).centroid.x
    a,b,cx,d=p.bounds
    for bx in(box(a-1,b-1,c,d+1),box(c,b-1,cx+1,d+1)):
        for q in shapely.get_parts(p.intersection(bx)):
            if q.geom_type=='Polygon': yield from holeless(q)
ids=[l.strip() for l in open('ids.txt')]
o=subprocess.run(['/home/claude/opentrailpaper/tools/tiles/.bin/h3tool','bbox'],input='\n'.join(ids)+'\n',capture_output=True,text=True).stdout
os.makedirs('waterd',exist_ok=True);n=0;mx=0
for l in o.split('\n'):
    if not l.strip():continue
    i,s,w,nn,e=l.split()[:5];s,w,nn,e=map(float,(s,w,nn,e))
    b=box(w*KX,s*KY,e*KX,nn*KY)
    c=[P[k].intersection(b) for k in T.query(b,'intersects')]
    if not c:continue
    u=shapely.union_all(c).simplify(6)
    R=[]
    for q in shapely.get_parts(u):
        if q.geom_type=='Polygon':
            for h in holeless(q):R.append((h.area,[[round(y/KY,6),round(x/KX,6)] for x,y in list(h.exterior.coords)[:-1]]))
    R.sort(key=lambda r:-r[0])
    if R:
        json.dump([r for _,r in R],open(f'waterd/{i}.json','w'));n+=1;mx=max(mx,sum(len(r) for _,r in R))
print(n,'max punten',mx)
