"""Bake the Funlimited passenger hardware. Only regeneration needs NumPy.

The game loads the occupied front kart from the owner's disc. The garage
inspection shell and the paint tiles are made from primitives.
"""
import colorsys
import math
from pathlib import Path

import numpy as np

ART = Path(__file__).resolve().parents[1]/'game/twin-turbo/TwinKits.inc'


def material(index):
    # Brushed metal, vinyl, paint and exhaust tips.
    colours = [
        (213,227,237), (73,52,49), (241,128,42), (40,48,65), (116,133,144), (44,51,72),
        (199,224,250), (255,183,52), (153,196,224), (124,145,167),
        (42,135,238), (30,101,209), (140,154,174), (87,100,110), (27,30,37),
        (17,18,26), (121,135,157), (83,101,112), (252,169,21), (75,169,255),
        (255,165,27), (28,113,205), (255,225,172),
    ]
    rgb=np.array(colours[index])
    def pixel(x,y):
        if index in (14,15):
            row=y if index==14 else 7-y
            radius=abs(x-3.5)*2 + 7-row
            return [(20,18,24),(65,48,39),(255,173,67),(228,234,249)][
                0 if radius<4 else 1 if radius<5 else 2 if radius<7 else 3]
        if index in (0,4,12,13,16,17):
            factor=[.71,1.15,1.28,1.06,.86,.69,.84,.55][y]
        elif index in (1,3,5):
            factor=.72 if y in (0,7) or x in (0,7) else .94+((x+y)%2)*.09
        elif index in (10,11,19,21):
            factor=[1.28,1.12,1.04,1,.95,.87,.78,.60][y]
        else:
            factor=.68 if min(x,y,7-x,7-y)==0 else 1
        return tuple(np.clip(np.rint(rgb*factor),0,255))
    return {"image":np.array([[(*pixel(x,y),255) for x in range(8)] for y in range(8)])}


MATS = [material(i) for i in range(23)]
NAMES = ['Factory', 'High pipes', 'Race wing', 'Raised deck']
# Geometry stays in race metres. All four treatments carry the same seated rider.
LAYOUTS = ['Seated swivel']
AXLE_HALF = [586,605,598,562.5]
def anchors(b,s):
    """Chassis origin, seat pivot, seat lift, axle, in millimetres."""
    assert s==0
    if b==3: return -935,-1065,188,-375
    return -1125,-1125,0,-1125

# Pipe mouths and tail lamps relative to the rear module.
SOCKETS = [(278,514,-516),(492,845,-505),(274,328,-606),(462,353,-653)]
LAMPS = [(267,-499),(350,-556),(413,-519),(327,-389)]
QUAD = [(0.,0.),(1.,0.),(1.,1.),(0.,1.)]
NEUTRAL = 128
class Mesh:
    def __init__(self, name):
        self.name=name
        self.faces=[]

    def poly(self, mat, points, light=1, uv=None):
        """One flat or Gouraud shaded triangle or quad. Source UVs in 0..1."""
        if uv is None: uv=QUAD[:len(points)]
        assert 3<=len(points)<=4 and len(uv)==len(points)
        col=np.asarray(light)
        if col.ndim==0: col=np.full((len(points),3),float(col))
        if col.ndim==1: col=np.repeat(col[:,None],3,axis=1)
        for j in range(1,len(points)-1):
            ids=[0,j,j+1]
            v=np.asarray([points[k] for k in ids],dtype=float)
            assert np.linalg.norm(np.cross(v[1]-v[0],v[2]-v[0]))>.000002,(self.name,v)
            self.faces.append((mat,v,np.asarray([uv[k] for k in ids]),np.clip(col[ids],0,1.99)))

    def ribbon(self,mat,top,bottom,light=1):
        self.poly(mat,[*top,*bottom[::-1]],light)

    def sleeve(self,mat,a,b,r1,r2=None,n=4,light=1):
        # Open metal brace. Its ends meet existing parts of the chassis.
        a=np.array(a);b=np.array(b);d=b-a;d=d/np.linalg.norm(d)
        normal=np.eye(3)[np.argmin(np.abs(d))]
        h=np.cross(d,normal);h=h/np.linalg.norm(h)
        v=np.cross(d,h)
        rings=[math.cos(2*math.pi*i/n)*h+math.sin(2*math.pi*i/n)*v for i in range(n)]
        for j,t in enumerate(rings):
            u=rings[(j+1)%n]
            self.poly(mat,[a+t*r1,b+t*(r2 or r1),b+u*(r2 or r1),a+u*r1],light*(.85+.23*(t[1]+u[1])))

    def slab(self,mat,top,bottom,shading=.8,side=None,sole=True,open_tail=False):
        self.poly(mat,top,1)
        for k in range(4):
            if open_tail and k==2: continue
            j=(k+1)%4
            self.ribbon(side if side is not None else mat,[top[k],top[j]],[bottom[k],bottom[j]],shading)
        if sole:self.poly(4,bottom,.6)

    def deck(self,z,w,top,bottom,tail,side=10):
        for k in range(len(z)-1):
            j=k+1
            # Deck and undertray use the brushed metal tile.
            self.poly(4,[(-w[k],top[k],z[k]),(w[k],top[k],z[k]),
                         (w[j],top[j],z[j]),(-w[j],top[j],z[j])],.79)
            self.poly(5,[(-w[k]*.82,bottom[k],z[k]),(w[k]*.82,bottom[k],z[k]),
                         (w[j]*.82,bottom[j],z[j]),(-w[j]*.82,bottom[j],z[j])],.54)
            for s in (-1,1):
                a=s*w[k];b=s*w[j]
                self.poly(side,[(a,top[k],z[k]),(b,top[j],z[j]),
                                (b*.82,bottom[j],z[j]),(a*.82,bottom[k],z[k])],[1.14,.97,.72,.54])
        a=w[-1]
        self.poly(tail,[(-a,top[-1],z[-1]),(a,top[-1],z[-1]),
                        (a*.82,bottom[-1],z[-1]),(-a*.82,bottom[-1],z[-1])],[1.26,1.26,.70,.70])

def nose():
    """Unoccupied inspection shell. The front in a race is the loaded kart."""
    m=Mesh('Front')
    m.deck([.825,.64,.26,-.23,-.45],[.194,.327,.252,.344,.26],
           [.29,.306,.222,.201,.25],[.153,.088,.078,.118,.146],11)
    m.ribbon(19,[(-.194,.29,.825),(.194,.29,.825)],
             [(-.159,.153,.825),(.159,.153,.825)],.95)
    for side in (-1,1):
        sill(m,side,.44,.337,.48,-.316)
        m.sleeve(0,(side*.14,.14,.518),(side*.514,.176,.518),.042,n=5)
        m.sleeve(17,(side*.20,.16,-.33),(side*.518,.19,-.33),.051,n=5)
    m.sleeve(17,(0,.223,.378),(0,.497,.265),.038,n=5)
    ring=[(.183*math.cos(a),.497+.173*math.sin(a),.265+.055*math.sin(a))
          for a in (2*math.pi*i/8 for i in range(8))]
    for i,point in enumerate(ring):
        m.sleeve(3,point,ring[(i+1)%8],.021,n=4)
    for i in (0,4,6):
        m.sleeve(12,(0,.497,.265),ring[i],.017,n=4)
    return m


def cockpit(m,zbase):
    # Small seat pan and column used by both the empty and occupied kart.
    # They sit inside the silhouette of the original floor and body panels.
    def strip(mat,points,shade):
        m.poly(mat,[(x,y,z-zbase) for x,y,z in points],shade)
    strip(1,[(-.157,.564,-.308),(.164,.564,-.308),(.185,.227,-.175),(-.174,.227,-.175)],1.14)
    strip(1,[(-.174,.227,-.175),(.185,.227,-.175),(.153,.173,.119),(-.144,.173,.119)],1.05)
    strip(4,[(-.144,.173,.119),(.153,.173,.119),(.231,.18,.697),(-.214,.18,.697)],.76)
    m.sleeve(17,(.006,.31,.61-zbase),(.006,.635,.412-zbase),.036,.025,n=3)

def sill(m,s,outer,y,fore,aft):
    """Painted kick-up over each axle. The back face is a single vent."""
    p=[(s*.325,.235,fore),(s*outer,y,fore-.16),(s*(outer-.035),y+.018,aft),
       (s*.29,.225,aft-.05),(s*.32,.17,fore-.16),(s*.327,.166,aft+.06)]
    m.poly(11,[p[0],p[1],p[2],p[3]],[.89,1.14,1.03,.82])
    m.poly(10,[p[1],p[2],p[5],p[4]],[1,.96,.51,.69])
    m.poly(19,[p[2],p[3],p[5]],.85)
    m.poly(13,[p[0],p[1],p[4]],.85)

def factory():
    m=Mesh('Factory')
    m.deck([.765,.135,-.48],[.23,.36,.242],[.239,.255,.302],[.112,.116,.126],20)
    for side in (-1,1):
        bell(m,side,(side*.23,.215,.225),(side*.278,.514,-.516),.119,False)
    for s in (-1,1):sill(m,s,.43,.318,.68,-.21)
    return m

def bell(m,s,start,end,radius,tall):
    """Diamond section with a split exhaust mouth."""
    p=np.array(start);q=np.array(end)
    tilt=.685 if tall else .24
    dx=np.array([radius,0,0]);dy=np.array([0,radius*.99,radius*tilt])
    base=[p+v*.64 for v in (dy,dx,-dy,-dx)]
    lip=[q+v for v in (dy,dx,-dy,-dx)]
    for k in range(4):
        j=(k+1)%4
        m.poly(0 if k==0 or k==3 else 12,[base[k],lip[k],lip[j],base[j]],[.65,1.13,1,.79])
    m.poly(14,[lip[3],lip[0],lip[1]],1.09,[(0,1),(.53,0),(1,1)])
    m.poly(15,[lip[3],lip[2],lip[1]],.9,[(0,0),(.53,1),(1,0)])

def stacks():
    m=Mesh('Stacks')
    m.deck([.77,.114,-.466],[.214,.35,.27],[.23,.254,.31],[.12,.13,.14],4,19)
    # A short exposed engine with one ribbed cover between the high pipes.
    m.poly(21,[(-.192,.527,-.39),(.192,.527,-.39),(.236,.435,-.535),(-.236,.435,-.535)],1.16)
    m.poly(4,[(-.236,.435,-.535),(.236,.435,-.535),(.215,.207,-.54),(-.215,.207,-.54)],[1.23,1.23,.77,.77])
    m.poly(1,[(-.192,.527,-.39),(.192,.527,-.39),(.21,.281,-.21),(-.21,.281,-.21)],.95)
    for s in (-1,1):
        m.poly(11,[(s*.192,.527,-.39),(s*.236,.435,-.535),(s*.215,.207,-.54),(s*.29,.25,-.19)],1)
        m.poly(17,[(s*.213,.444,-.54),(s*.272,.443,-.47),(s*.276,.2,-.47),(s*.212,.2,-.54)],1)
        m.sleeve(13,(s*.225,.213,.15),(s*.427,.41,-.248),.105,.092,n=4,light=.91)
        bell(m,s,(s*.344,.292,-.158),(s*.492,.845,-.505),.143,True)
        sill(m,s,.417,.37,.675,-.118)
    return m

def wing():
    m=Mesh('Wing')
    m.deck([.762,.22,-.475],[.252,.378,.379],[.225,.242,.302],[.113,.118,.11],7)
    m.poly(19,[(-.325,.451,-.479),(.325,.451,-.479),(.362,.225,-.502),(-.362,.225,-.502)],1.1)
    m.poly(21,[(-.325,.451,-.479),(.325,.451,-.479),(.338,.255,-.21),(-.338,.255,-.21)],1)
    for s in (-1,1):
        sill(m,s,.43,.319,.723,-.249)
        bell(m,s,(s*.255,.265,-.23),(s*.274,.328,-.606),.119,False)
        m.poly(17,[(s*.32,.704,-.67),(s*.30,.704,-.534),(s*.235,.31,-.309),(s*.275,.31,-.469)],1)
        m.poly(17,[(s*.32,.704,-.67),(s*.25,.705,-.67),(s*.21,.32,-.473),(s*.275,.31,-.469)],.78)
    # Full-width foil with two swept endplates and a thin contrasting lip.
    top=[(-.603,.709,-.478),(.603,.709,-.478),(.664,.785,-.755),(-.664,.785,-.755)]
    base=[(-.603,.682,-.478),(.603,.682,-.478),(.664,.682,-.755),(-.664,.682,-.755)]
    m.slab(7,top,base,1.16,10)
    for s in (-1,1):
        m.poly(2,[(s*.613,.82,-.409),(s*.683,.899,-.784),(s*.66,.641,-.789),(s*.59,.644,-.512)],1.14)
    return m


def lenses(m,b):
    # Keep these first in each body. The native rig colours each of the
    # three pairs of faces as the team leans, takes damage or recovers.
    y,z=np.asarray(LAMPS[b])/1000.
    r=.033 if b==3 else .026
    lights=Mesh('Lenses')
    for col in (-1,0,1):
        x=col*.127
        lights.poly(22,[(x-.048,y-r,z),(x+.048,y-r,z),(x+.048,y+r,z),(x-.048,y+r,z)])
    m.faces=lights.faces+m.faces

def raised():
    """An overhung saddle with a pair of upswept pipes as the side rails."""
    m=Mesh('RaisedDeck')
    # One thin folded pan joins the original gearbox to the seat pivot.
    # Keep the edges inside the bucket so the exhausts define the silhouette.
    top=[(-.206,.347,.402),(.206,.347,.402),(.272,.377,-.369),(-.272,.377,-.369)]
    base=[(-.176,.212,.332),(.176,.212,.332),(.237,.272,-.382),(-.237,.272,-.382)]
    m.slab(1,top,base,1.06,10,open_tail=True)
    # The back is a bezel with three holes. A second quad under the lights
    # can occlude them when the game's ordering table puts both in one bin.
    y,z=np.asarray(LAMPS[3])/1000.
    high,low=y+.033,y-.033
    m.ribbon(10,[top[3],top[2]],[(-.258,high,z),(.258,high,z)],1.16)
    m.ribbon(3,[(-.247,low,z),(.247,low,z)],[base[3],base[2]],.84)
    for s in (-1,1):
        m.ribbon(19,[(s*.175,high,z),(s*.258,high,z)],[(s*.175,low,z),(s*.247,low,z)],1.21)
        m.ribbon(3,[(s*.048,high,z),(s*.079,high,z)],[(s*.048,low,z),(s*.079,low,z)],.65)
        m.poly(11,[top[2 if s>0 else 3],(s*.258,high,z),(s*.247,low,z),base[2 if s>0 else 3]],.84)
    # Use the same high-contrast split chrome and dark pipe mouths as the
    # supplied kart. Both nozzle centres also drive the race flame sockets.
    x,y,z=np.array(SOCKETS[3])/1000.
    for s in (-1,1):
        first=len(m.faces)
        joint=(s*.314,.243,-.226)
        m.sleeve(17,(s*.184,.247,.508),joint,.063,.089,n=4,light=1.04)
        bell(m,s,joint,(s*x,y,z),.144,False)
        # One swept, body-coloured clamp over each pipe root.
        m.poly(11,[(s*.203,.353,.381),(s*.272,.378,-.215),
                   (s*.391,.331,-.16),(s*.313,.326,.286)],[1.1,1.22,1.25,.98])
        m.poly(19,[(s*.313,.326,.286),(s*.391,.331,-.16),
                   (s*.293,.194,-.041),(s*.233,.194,.317)],[1.08,.97,.75,.9])
        if s==1: m.exhaust=m.faces[first:]
    return m


def verify_rotation(deck,chair):
    # Compare swept radial profiles. Rotation preserves radius and height.
    # Sample both surfaces at ~1 cm intervals including all edges and tips.
    z,centre,lift,_=np.array(anchors(3,0))/1000.
    def samples(tris,move):
        mesh=np.array([v for _,v,_,_ in tris])
        n=64
        samples=np.array([(i,j,n-i-j) for i in range(n+1) for j in range(n-i+1)])/n
        p=samples@mesh+move
        return np.rint(np.linalg.norm(p[:,:,[0,2]],axis=2)*300).astype(int),p[:,:,1]
    rr,yy=samples(deck.exhaust,(0,0,z-centre))
    radii,heights=samples(chair.faces,(0,lift,0))
    rim=np.full(max(rr.max(),radii.max())+2,-1.)
    np.maximum.at(rim,rr,yy)
    gap=(heights-np.maximum.reduce([rim[radii+i] for i in (-1,0,1)])).min()
    assert gap>.01, 'Stirrup and exhaust clearance too small'
    print('Swivel to exhaust clearance',round(gap*1000),'mm')


def swivel():
    """Single centred bucket. Grip and boot support pivot as one part."""
    m=Mesh('Bucket')
    y=.274
    w=.304
    m.sleeve(17,(0,.18,0),(0,.237,0),.183,.211,n=6,light=1.09)
    m.slab(1,[(-w,y,.218),(w,y,.218),(w,y,-.185),(-w,y,-.185)],
           [(-.235,.226,.197),(.235,.226,.197),(.28,.219,-.214),(-.28,.219,-.214)],.92,10,False)
    head=.207
    rear=-.306
    back=.409
    m.poly(1,[(-head,y+back,rear+.041),(head,y+back,rear+.041),(w,y,-.184),(-w,y,-.184)],1.17)
    m.poly(21,[(-head,y+back,rear),(head,y+back,rear),(.28,.219,-.214),(-.28,.219,-.214)],
           [1.28,1.28,.77,.77])
    m.poly(0,[(-head,y+back,rear),(head,y+back,rear),(head,y+back,rear+.041),(-head,y+back,rear+.041)],1.14)
    for s in (-1,1):
        m.poly(11,[(s*head,y+back,rear),(s*head,y+back,rear+.041),
                  (s*w,y,-.184),(s*.28,.219,-.214)],1.1)
        m.poly(2,[(s*head,y+back,rear+.041),(s*.29,.483,-.148),
                  (s*.308,.325,.164),(s*w,y,-.185)],[1.14,1.08,.92,.74])
        m.poly(19,[(s*.308,.325,.164),(s*w,y,.218),(s*w,y,-.185)],.96)
        m.poly(17,[(s*.253,.26,.19),(s*.19,.245,.166),(s*.157,.255,.439),(s*.213,.272,.472)],1.13)
    m.poly(1,[(-.213,.25,.365),(.213,.25,.365),(.216,.281,.484),(-.216,.281,.484)],1.35)
    m.poly(10,[(-.216,.281,.484),(.216,.281,.484),(.207,.257,.462),(-.207,.257,.462)],1.08)
    h=.635
    for s in (-1,1):
        m.poly(13,[(s*.157,.26,.454),(s*.233,.276,.478),(s*.236,h,.547),(s*.173,h,.547)],1.18)
        m.poly(17,[(s*.233,.276,.478),(s*.233,.274,.435),(s*.236,h,.521),(s*.236,h,.547)],.97)
    m.sleeve(0,(-.231,h,.547),(.231,h,.547),.032,n=3,light=1.1)
    return m

def gun_mount():
    """A handrail clamp and cast housing. The short forward drum spins separately."""
    m=Mesh('GunMount')
    # The inner end cups the grab bar at (-.206,h,.547). Use a cast
    # triangular bracket so the support reads as a solid part at race scale.
    rail=[(.401,-.076,.570),(.401,-.076,.524),(.401,-.215,.514)]
    receiver=[(.078,-.047,.490),(.065,-.047,.231),(.068,-.132,.363)]
    for i,mat in enumerate((17,13,7)):
        j=(i+1)%3
        m.poly(mat,[rail[i],receiver[i],receiver[j],rail[j]],(1.22,.86,1.05)[i])
    def shell(z,x,y):
        return [(w*x,h*y,z) for w,h in ((-.68,1),(.68,1),(1,.06),(.74,-1),(-.74,-1),(-1,.06))]
    tail=shell(.120,.127,.108)
    mid=shell(.234,.192,.159)
    nose=shell(.531,.162,.135)
    for i in range(6):
        j=(i+1)%6
        light=(1.33,1.14,.85,.66,.85,1.14)[i]
        m.poly(17 if i in (0,1,5) else 13,[tail[i],mid[i],mid[j],tail[j]],light*.99)
        m.poly((21,7,11,1,11,7)[i],[mid[i],nose[i],nose[j],mid[j]],
               [light*.87,light*1.12,light,light*.92])
    # Original paired vent texture on the back, dark bearing at the front.
    for mat,r in ((20,tail),(1,nose)):
        m.poly(mat,[r[0],r[1],r[2],r[5]],1.30,[(0,0),(1,0),(1,.5),(0,.5)])
        m.poly(mat,[r[5],r[2],r[3],r[4]],1.12,[(0,.5),(1,.5),(1,1),(0,1)])
    return m


def gun_rotor():
    """Three flared diamond pipes. Split UVs use the same exhaust mouths as the kart."""
    m=Mesh('GunRotor')
    # A single rotating collar seats all three pipes.
    m.sleeve(12,(0,0,.523),(0,0,.628),.169,.157,n=6,light=1.1)
    for k in range(3):
        angle=k*2*math.pi/3
        x,y=.085*math.sin(angle),.085*math.cos(angle)
        ring=[(0,1),(1,0),(0,-1),(-1,0)]
        root=[(x+a*.044,y+b*.044,.522) for a,b in ring]
        end=[(x+a*.073,y+b*.073,.976) for a,b in ring]
        for i in range(4):
            j=(i+1)%4
            m.poly(17 if i in (0,3) else 13,[root[i],end[i],end[j],root[j]],
                   [.53,1.23,1.05,.48])
        m.poly(14,[end[3],end[0],end[1]],1.25,[(0,1),(.53,0),(1,1)])
        m.poly(15,[end[3],end[2],end[1]],.96,[(0,0),(.53,1),(1,0)])
    return m


def wrench():
    """One compact, articulated spanner. Silver jaws, coloured grip and socket."""
    m=Mesh('Wrench')
    # Extruded shaped strips give an open jaw on both faces for rear aim.
    # The socket stays on the bolt as the tool rocks around it.
    def section(rows,materials,cap=True):
        stack=[]
        for y,l,r,h in rows:
            stack.append([(l,y,-h),(r,y,-h),(r,y,h),(l,y,h)])
        for prev,row,mat in zip(stack,stack[1:],materials):
            for j in range(4):
                k=(j+1)%4
                light=[.9,1.09,1.49,1.18] if j%2==0 else [.48,.48,.82,.8]
                m.poly(mat if not j%2 else 13,[prev[j],prev[k],row[k],row[j]],light)
        if cap:m.poly(13,stack[0][::-1])
        m.poly(17,stack[-1],1.25)
    section([(-.085,-.072,.072,.055),(.037,-.1,.1,.055),(.128,-.051,.051,.039),
             (.41,-.055,.055,.04),(.56,-.05,.05,.036),(.68,-.194,.194,.06)],
            [17,17,11,17,17])
    for side in (-1,1):
        rows=[]
        for y,a,b,h in ((.68,.048,.194,.06),(.751,.098,.214,.057),(.879,.098,.129,.046)):
            l,r=sorted([a*side,b*side])
            rows.append((y,l,r,h))
        section(rows,[17,17],False)
    for side in (-1,1):
        z=side*.057
        m.poly(20,[(-.06,-.057,z),(.06,-.057,z),(.06,.046,z),(-.06,.046,z)],1.1)
    return m


def colour(c):
    return sum(max(0,min(255,round(float(x)))) << (i*8) for i,x in enumerate(c[:3]))

def texel(c):
    h,s,v=colorsys.rgb_to_hsv(*[float(x)/255 for x in c[:3]])
    return colour(c) | (0x80000000 if s>.12 and 170<=h*360<=270 else 0)

def tile(i):
    h,w=MATS[i]['image'].shape[:2]
    assert w<=36 and h<=20
    return 2+i%6*40,2+i//6*24,w,h

def atlas(code):
    indices=[]
    print('static const TwinTile s_twinTiles[] = {',file=code)
    for i,mat in enumerate(MATS):
        x,y,w,h=tile(i)
        palette={}
        start=len(indices)
        for p in mat['image'].reshape(-1,4):
            value=texel(p) if i in (10,11,19,21) else colour(p)
            indices.append(palette.setdefault(value,len(palette)))
        assert len(palette)<=16
        print('    {%d,%d,%d,%d,%d,{'%(x,y,w,h,start)+','.join('0x%08xu'%p for p in palette)+'}},',file=code)
    print('};\nstatic const u8 s_twinIndex[] = {',file=code)
    for j in range(0,len(indices),40):
        print('    '+','.join(map(str,indices[j:j+40]))+',',file=code)
    print('};',file=code)


def native(mesh,code):
    prefix='s_kit'+mesh.name
    points={}
    tris=[]
    for mat,xyz,uv,col in mesh.faces:
        x,y,w,h=tile(mat)
        face=[]
        for p,t,c in zip(xyz,uv,col):
            key=tuple(int(round(q*1000)) for q in p)
            vid=points.setdefault(key,len(points))
            u,v=np.rint(np.clip(t,0,1)*[w-1,h-1]).astype(int)
            face.append((vid,x+u,y+v,colour(NEUTRAL*c)))
        assert len(set(f[0] for f in face))==3
        tris.append(face)
    print('static const TwinPoint %sPoints[] = {'%prefix,file=code)
    for point in points: print('    {%d,%d,%d},'%point,file=code)
    print('};\nstatic const PreviewFace %sFaces[] = {'%prefix,file=code)
    for tri in tris: print('    {{'+','.join('{%d,%d,%d,0x%06x}'%corner for corner in tri)+'},0,false},',file=code)
    print('};',file=code)
    print(mesh.name,len(points),'vertices',len(tris),'triangles')
    return '{%sPoints,%sFaces,%d,%d}'%(prefix,prefix,len(points),len(tris)),len(points),len(tris)


def export_native(front,bodies,seats):
    from io import StringIO
    code=StringIO()
    print('// Generated by scripts/bake_twin_kits.py. All paint and parts are procedural.',file=code)
    # Match attachment points on a loaded kart. Never draw these as geometry.
    tips=[(-405,726,-783),(-296,606,-865),(-289,838,-700),(-153,726,-783),
          (166,726,-783),(302,838,-700),(309,606,-865),(418,726,-783)]
    print('static const TwinPoint s_originalNozzles[] = {%s};'%','.join('{%d,%d,%d}'%p for p in tips),file=code)
    print('static const TwinBase s_twinMounts[TWIN_BODIES] = {',file=code)
    for b in range(len(NAMES)):
        print('    {%d,%d,%d,%d},'%anchors(b,0),file=code)
    print('};',file=code)
    print('static const int s_twinAxleHalf[TWIN_BODIES] = {%s};'%','.join(str(round(v)) for v in AXLE_HALF),file=code)
    print('static const TwinSocket s_twinSockets[TWIN_BODIES] = {%s};'%','.join('{%d,%d,%d}'%p for p in SOCKETS),file=code)
    atlas(code)
    fore=native(front,code)
    rear=[native(m,code) for m in bodies]
    chairs=[native(m,code) for m in seats]
    print('static const TwinMesh s_twinNose = %s;'%fore[0],file=code)
    print('static const TwinMesh s_twinBodies[TWIN_BODIES] = {\n    %s\n};'%(',\n    '.join(m[0] for m in rear)),file=code)
    print('static const TwinMesh s_twinSeat = %s;'%chairs[0][0],file=code)
    hardware=[]
    for mesh in (gun_mount(),gun_rotor(),wrench()):
        data=native(mesh,code)
        hardware.append(data)
        print('static const TwinMesh s_twin%s = %s;'%(mesh.name,data[0]),file=code)
    assert hardware[0][2]+hardware[1][2]<=90
    assert hardware[2][2]<=96
    # Reserve space for every moving part even with crew visibility toggled.
    for i,name in [(1,'POINTS'),(2,'FACES')]:
        print('enum { TWIN_TOOLS_%s=%d };'%(name,sum(m[i] for m in hardware)),file=code)
    for i,name,limit in [(1,'POINTS',368),(2,'FACES',576)]:
        maxkit=max(m[i] for m in rear)+max(m[i] for m in chairs)+max(fore[i],(8 if i==1 else 12)*6)
        assert maxkit<=limit
        print('enum { TWIN_KIT_MAX_%s=%d };'%(name,maxkit),file=code)
    if not ART.is_file() or ART.read_text()!=code.getvalue():
        ART.write_text(code.getvalue(),encoding='ascii')



def main():
    front=nose()
    bodies=[factory(),stacks(),wing(),raised()]
    seats=[swivel()]
    verify_rotation(bodies[3],seats[0])
    for b,m in enumerate(bodies):
        cockpit(m,anchors(b,0)[0]/1000.)
        lenses(m,b)
    assert len(bodies)==len(NAMES)==len(AXLE_HALF)==len(SOCKETS)
    assert len(seats)==len(LAYOUTS)==1
    export_native(front,bodies,seats)


if __name__ == '__main__':
    main()
