"""Build alternate racing lines within the connected, supported road."""
import math
from build_corner_guide import (Floor, _distance, _limits, _fit_apexes, _supported,
                                resample, LINE_SPACING, NO_EDGE)

LINES = ('standard', 'flow', 'arc')
FIRE_PLANS = ('standard', 'lift', 'hop', 'launch', 'sustain')


def _solve(rows, bounds, pins):
    """Pull successive spans straight while accounting for steering changes.

    The optimisation variables are signed displacements across the road.
    Work from long chords down to the local apex. Penalise a kink more
    strongly on the flow line, where exit speed can be worth the extra travel.
    """
    n = len(rows)
    x = [p[0] for p,_,_ in rows]
    z = [p[2] for p,_,_ in rows]
    curvature = 4.2
    active = []
    for i,(nx,nz,lo,hi) in enumerate(bounds):
        if hi<=lo or i in pins:
            continue
        horizon = 1
        for k in range(2,13):
            if not rows[(i-k)%n][2] or not rows[(i+k-1)%n][2]:
                break
            horizon=k
        active.append((i,nx,nz,lo,hi,horizon))
    for span,steps in ((11,6), (6,8), (3,10), (1,65)):
        for j in range(steps):
            change = 0
            for i,nx,nz,lo,hi,horizon in active:
                k = min(horizon,span)
                a,b = i-k,(i+k)%n
                if span==1:
                    w = curvature
                    c = (i+2)%n
                    tx = ((1+4*w)*(x[a]+x[b])-w*(x[i-2]+x[c]))/(2+6*w)
                    tz = ((1+4*w)*(z[a]+z[b])-w*(z[i-2]+z[c]))/(2+6*w)
                else:
                    tx,tz = (x[a]+x[b])/2, (z[a]+z[b])/2
                base = rows[i][0]
                d = nx*(tx-base[0])+nz*(tz-base[2])
                shift = min(hi,max(lo,d))
                new_x = base[0]+nx*shift
                new_z = base[2]+nz*shift
                change = max(change,abs(new_x-x[i])+abs(new_z-z[i]))
                x[i],z[i] = new_x,new_z
            if change < .4:
                break
    return x,z


def build_line(graph, speeds, obstacles, style):
    original = graph.get('corner_guide')
    if not original or len(original['points'])<32 or style == 'standard':
        return None
    if style not in LINES:
        raise ValueError('Unknown line')
    floor = Floor(graph, speeds, obstacles)
    rows = []
    for sample in original['points']:
        p = sample['pos']
        hit = floor.hit(*p,180)
        rows.append((p,hit[0] if hit else 0, bool(hit and sample['valid'])))
    # Keep both ends of a required gap and reviewed hairpin geometry intact.
    pins=set()
    for i,(_,_,connected) in enumerate(rows):
        if not connected or original['points'][i].get('stay_down'):
            pins.update((i+j)%len(rows) for j in range(-5,6))
    buffer = 14 if style == 'arc' else 12
    for i, _ in original.get('hairpins', ()):
        pins.update((i+j) % len(rows) for j in range(-buffer, buffer+1))
    bounds = _limits(rows, floor)
    if style == 'arc':
        return _arc_line(graph, floor, rows, bounds, pins)
    # Slightly favour a wider exit, and leave space for countersteering.
    bounds = [(nx, nz, min(0, lo+100), max(0, hi-100)) for nx,nz,lo,hi in bounds]
    xs,zs = _solve(rows, bounds, pins)
    updated = []
    for i,(p,node,connected) in enumerate(rows):
        q = [xs[i],p[1],zs[i]]
        hit = floor.hit(*q,315)
        if not hit or not floor.nearby(node,hit[0]):
            updated.append((p,node,connected))
        else:
            updated.append(([xs[i],hit[1],zs[i]],hit[0],connected))
    # Recheck both seams, steep grades, walls and every new lateral step.
    return finish_line(graph,floor,updated)


def finish_line(graph,floor,updated):
    line = _supported(_fit_apexes(resample(updated, LINE_SPACING),floor),floor)
    if not line:
        return None
    by_cp = {}
    for i,s in enumerate(line):
        if s['valid']:
            by_cp.setdefault(s['cp'],[]).append((i,s['pos']))
    anchors=[]
    for area in graph['nodes']:
        pos=area['center']
        candidates=((math.dist(p,pos),i) for i,p in by_cp.get(area['cp'],()) if abs(p[1]-pos[1])<260)
        anchors.append(min(candidates,default=(0,NO_EDGE))[1])
    return dict(points=line,anchors=anchors)


def _arc_line(g, floor, rows, limits, pinned):
    """Allow more space around the apex to carry speed through a linked bend."""
    n = len(rows)
    # A broad turn should take a short path. Penalise curvature in tight
    # turns earlier than a kart at full fire would need to start braking.
    x=[p[0]for p,_,_ in rows]
    z=[p[2]for p,_,_ in rows]
    weight=[]
    for i in range(n):
        a,b,c=[rows[k%n][0]for k in (i-4,i,i+4)]
        ab,bc,ac=map(lambda pair:_distance(*pair),((a,b),(b,c),(a,c)))
        curvature=abs((b[0]-a[0])*(c[2]-b[2])-(b[2]-a[2])*(c[0]-b[0]))*2/max(1,ab*bc*ac)
        weight.append(6+min(124,curvature*180000))
    active=[(i,nx,nz,min(0,lo+95),max(0,hi-95))for i,(nx,nz,lo,hi) in enumerate(limits) if i not in pinned and hi>lo]
    for _ in range(170):
        for i,nx,nz,lo,hi in active:
            prev,a,b,after=i-2,i-1,(i+1)%n,(i+2)%n
            left,mid,right=weight[a],weight[i],weight[b]
            den=2+left+4*mid+right
            u=1+2*(left+mid)
            v=1+2*(right+mid)
            tx=(u*x[a]+v*x[b]-left*x[prev]-right*x[after])/den
            tz=(u*z[a]+v*z[b]-left*z[prev]-right*z[after])/den
            base=rows[i][0]
            delta=(tx-x[i])*nx+(tz-z[i])*nz
            shift=((x[i]-base[0])*nx+(z[i]-base[2])*nz)
            shift=max(lo,min(hi,shift+1.41*delta))
            x[i]=base[0]+nx*shift
            z[i]=base[2]+nz*shift
    result=[]
    for i,(p,node,good) in enumerate(rows):
        q=[x[i],p[1],z[i]]
        hit=floor.hit(*q,210)
        if not hit or not floor.nearby(node,hit[0]):
            result.append((p,node,good))
        else:
            q[1]=hit[1]
            result.append((q,hit[0],good))
    return finish_line(g,floor,result)
