"""Compute a smooth alternative racing line from the ordinary collision portals.

The optimizer runs when building the catalogue. It knows only the road geometry,
its hazards and the local layout of static pads. It has no access to times,
replays or driver inputs. A disconnected edge stays a break in the output.
"""
import collections
import math
import struct

# Same graph IDs as VehAIRoad. Flow 0 is the ordinary route with closed gates.
NO_EDGE = 65535
WALK = 0
CELL = 512
SIDE_STEP = 55
MAX_SHIFT = 1375
LINE_SPACING = 210
SOLVE_SPACING = 355
WALL_MARGIN = 174
APEX_MARGIN = 115
CURVATURE = 6.5
PAD_BIAS = .12
PASSES = 2
# One discretisation step allows for interpolation between tested sections.
FOOTPRINT = [((WALL_MARGIN + SIDE_STEP)*math.cos(i*math.pi/4),
              (WALL_MARGIN + SIDE_STEP)*math.sin(i*math.pi/4)) for i in range(8)]


def _distance(a, b):
    return math.hypot(a[0] - b[0], a[2] - b[2])


def _lerp(a, b, t):
    return [x + (y - x) * t for x, y in zip(a, b)]


def ordinary_loop(graph):
    """Follow the same advancing goals as the driver and discard the initial tail."""
    nodes = graph['nodes']
    ordinary = [i for i, node in enumerate(nodes) if not node['optional']]
    if not ordinary:
        return []
    node = min(ordinary, key=lambda i: (nodes[i]['cp'], abs(nodes[i]['center'][1])))
    settings = graph.get('settings', {})
    ends = iter(settings.get('stage_ends', []))
    last = next(ends, graph.get('checkpoints', 0) - 1)
    seen, path = {}, []
    while node not in seen:
        seen[node] = len(path)
        goal = graph['goals'][nodes[node]['cp']]
        index = graph['flows'][0][goal][node]
        if index == NO_EDGE:
            if settings.get('open_course') and nodes[node]['cp'] == last:
                if last == graph['checkpoints'] - 1:
                    return path
                starts = [i for i in ordinary if nodes[i]['cp'] == last + 1]
                if not starts:
                    return []
                node = min(starts, key=lambda i: abs(nodes[i]['center'][1]))
                last = next(ends, graph['checkpoints'] - 1)
                continue
            return []
        edge = graph['edges'][index]
        if edge['source'] != node or edge['kind'] == 1:
            raise ValueError('Ordinary flow uses an invalid portal or optional jump')
        path.append(edge)
        node = edge['to']
    return [] if graph.get('settings', {}).get('open_course') else path[seen[node]:]


def _portal_centres(edges):
    # Each row contains an XYZ point, its surface index, and whether its
    # outgoing segment can support driving. A ramp or drop ends the curve.
    result = []
    for e in edges:
        a, b = e['a'], e['b']
        if e['kind'] != WALK:
            result.append((a, e['source'], False))
            result.append((b, e['to'], True))
            continue
        length = max(1, _distance(a, b))
        t = .5 + .5 * (min(.4, e['margin_a'] / length) - min(.4, e['margin_b'] / length))
        result.append((_lerp(a, b, t), e['source'], True))
    return result


def resample(points, spacing, closed=True):
    """Sample at regular arc distances, propagating breaks and retaining open endpoints."""
    if not points:
        return []
    lengths = [_distance(p[0], points[(i+1) % len(points)][0]) for i, p in enumerate(points)]
    if not closed:
        lengths[-1] = 0
    total = sum(lengths)
    count = round(total / spacing)
    if count < 3:
        return []
    if count + int(not closed) >= NO_EDGE:
        raise ValueError('Corner line exceeds the unsigned sample index')
    result = []
    seg, start = 0, 0
    for i in range(count):
        dist = i * total / count
        while seg + 1 < len(points) and dist >= start + lengths[seg]:
            if not points[seg][2] and result:
                pos, node, _ = result[-1]
                result[-1] = (pos, node, False)
            start += lengths[seg]
            seg += 1
        a, node, connected = points[seg]
        b, following, _ = points[(seg+1) % len(points)]
        t = (dist-start) / max(1, lengths[seg])
        result.append((_lerp(a, b, t), node if t < .5 else following, connected))
    if not closed:
        result.append((list(points[-1][0]), points[-1][1], False))
    if any(not p[2] for p in points[seg:]):
        pos, node, _ = result[-1]
        result[-1] = (pos, node, False)
    return result


def _index_quad(cells, corners, i):
    # Precompute barycentric coefficients for the two floor triangles.
    a, b, c, d = corners
    for u, v in ((b,c), (c,d)):
        ax, ay, az = a
        bx, by, bz = [p-q for p,q in zip(u,a)]
        cx, cy, cz = [p-q for p,q in zip(v,a)]
        cross = bx*cz - bz*cx
        if abs(cross) < 1:
            continue
        tri = (ax, az, ay, cz/cross, -cx/cross, -bz/cross, bx/cross, by, cy, i)
        for x in range(min(ax,u[0],v[0])//CELL, max(ax,u[0],v[0])//CELL+1):
            for z in range(min(az,u[2],v[2])//CELL, max(az,u[2],v[2])//CELL+1):
                cells[x,z].append(tri)


def _hit(cells, x, y, z, max_dy=180):
    best = None
    for ax,az,ay,lx,lz,mx,mz,by,cy,i in cells.get((x//CELL, z//CELL), ()):
        dx, dz = x-ax, z-az
        u = lx*dx + lz*dz
        if u < -.001:
            continue
        v = mx*dx + mz*dz
        if v < -.001 or u+v > 1.001:
            continue
        h = ay + by*u + cy*v
        if abs(h-y) <= max_dy:
            best, max_dy = (i,h), abs(h-y)
    return best


class Floor:
    """Local triangle and wall queries with height separation for stacked roads."""

    def __init__(self, graph, speeds, obstacles):
        self.triangles = collections.defaultdict(list)
        self.obstacles = collections.defaultdict(list)
        self.distance = graph['course_distance']
        self.checkpoints = [node['cp'] for node in graph['nodes']]
        self.suitable = []
        exposure = graph['settings'].get('exposure_cost', {})
        for i, node in enumerate(graph['nodes']):
            safe = speeds.get(node['terrain'], 256) >= 256 and exposure.get(str(node['quad']), 0) < 1500
            self.suitable.append(safe)
            if node['optional']:
                continue
            _index_quad(self.triangles, node['points'], i)
        for x,z,r,low,high in obstacles:
            distance = WALL_MARGIN + r
            reach = distance + APEX_MARGIN
            for i in range(math.floor((x-reach)/CELL), math.floor((x+reach)/CELL)+1):
                for j in range(math.floor((z-reach)/CELL), math.floor((z+reach)/CELL)+1):
                    self.obstacles[i,j].append((x,z,distance*distance,low,high))

    def hit(self, x, y, z, max_dy=180):
        return _hit(self.triangles, x, y, z, max_dy)

    def blocked(self, x, y, z, extra=0):
        for ax,az,radius_sq,low,high in self.obstacles.get((x//CELL,z//CELL), ()):
            if extra:
                radius_sq = (math.sqrt(radius_sq) + extra)**2
            if low-160 < y < high+40 and (x-ax)**2+(z-az)**2 < radius_sq:
                return True
        return False

    def nearby(self, i, j):
        a, b = self.checkpoints[i], self.checkpoints[j]
        return min(self.distance[a][b], self.distance[b][a]) <= 3


def _limits(rows, floor):
    """Expand each cross-section to contiguous usable ground on either side."""
    result = []
    n = len(rows)
    for i,(p, node, connected) in enumerate(rows):
        a, b = rows[i-2][0], rows[(i+2) % n][0]
        length = max(1, _distance(a,b))
        nx, nz = (b[2]-a[2])/length, (a[0]-b[0])/length
        support = floor.hit(*p, 240)
        if not connected or not rows[i-1][2] or not support:
            result.append((nx,nz,0,0))
            continue
        source, h = support
        bounds = []
        for sign in (-1,1):
            y, far = h, 0
            for step in range(0, MAX_SHIFT+1, SIDE_STEP):
                x, z = p[0]+nx*sign*step, p[2]+nz*sign*step
                hit = floor.hit(x,y,z,90)
                if (not hit or not floor.nearby(node, hit[0]) or
                        (floor.suitable[source] and not floor.suitable[hit[0]])):
                    far = max(0, far-WALL_MARGIN)
                    break
                y = hit[1]
                if floor.blocked(x,y,z):
                    break
                far = step
            bounds.append(far)
        # The nearest edge to a turn can be a corner between the lateral
        # rays. Test a circular footprint at each end of the free interval.
        low,high = -bounds[0], bounds[1]

        def clear(shift):
            x,z = p[0]+nx*shift, p[2]+nz*shift
            base = floor.hit(x,h,z,380)
            if not base or floor.blocked(x,base[1],z):
                return False
            for dx,dz in FOOTPRINT:
                test = floor.hit(x+dx,base[1],z+dz,170)
                if not test or not floor.nearby(node,test[0]):
                    return False
            return True

        while low < high and not clear(low):
            low += SIDE_STEP
        while high > low and not clear(high):
            high -= SIDE_STEP
        result.append((nx, nz, low, high))
    return result


def quad_indices(data, quad):
    """Decode both the inline LEV array and a native QIX1 index record."""
    if data[quad+23] & 0x40 and data[quad+4:quad+8] == b'QIX1':
        offset, = struct.unpack_from('<I', data, quad)
        if offset % 4 or offset + 36 > len(data):
            raise ValueError('Invalid QIX1 vertex index table')
        return struct.unpack_from('<9I', data, offset)
    return struct.unpack_from('<9H', data, quad)


def corner_features(data, mesh, vertices=()):
    # Read the same triggers and kill planes as the vehicle collision code.
    count, = struct.unpack_from('<I', data, mesh)
    base, = struct.unpack_from('<I', data, mesh+12)
    pads, super_pads, drops = [], [], collections.defaultdict(list)
    for i in range(count):
        quad = base + 92*i
        flags, = struct.unpack_from('<H', data, quad+18)
        if flags & 0x40 and data[quad+56] & 3:
            bounds = struct.unpack_from('<6h', data, quad+44)
            pads.append(tuple(_lerp(bounds[:3],bounds[3:],.5)))
            if data[quad+56] & 2:
                super_pads.append(bounds)
        if vertices and flags & 0x200:
            a,b,c,d = quad_indices(data, quad)[:4]
            _index_quad(drops, [vertices[k] for k in (a,b,d,c)], i)
    return pads, super_pads, drops


def pad_centres(data, mesh):
    return iter(corner_features(data, mesh)[0])


def _pad_targets(pads, rows, limits):
    result = {}
    for x,y,z in pads:
        nearby = []
        for i, ((p,_,ok),(nx,nz,lo,hi)) in enumerate(zip(rows,limits)):
            if not ok or abs(y-p[1]) > 185:
                continue
            dx, dz = x-p[0], z-p[2]
            lateral = dx*nx + dz*nz
            along = abs(dx*nz - dz*nx)
            if along > 330 or not lo-52 <= lateral <= hi+52 or abs(lateral) > 900:
                continue
            nearby.append((along + abs(lateral)*.18, i, max(lo,min(lateral,hi))))
        if nearby:
            _, i, shift = min(nearby)
            # Overlapping cells can belong to one long pad.
            if i not in result or abs(shift) < abs(result[i]):
                result[i] = shift
    return result


def _relax(rows, limits, targets):
    """Minimise length and changes of heading within the allowed width.

    With uniform spacing we can penalise the squared first and second
    differences of the points. One coordinate descent step moves a single
    point laterally while its four neighbours stay fixed. Refit the normal
    directions between passes to avoid kinks at the boundaries of a bend.
    """
    bend = CURVATURE
    pairs, denom = 1 + 4*bend, 2 + 6*bend
    n = len(rows)
    points = [p[:] for p,_,_ in rows]
    for _ in range(65):
        change = 0
        for i,(nx,nz,lo,hi) in enumerate(limits):
            if hi <= lo:
                continue
            base = rows[i][0]
            prev, a, b, after = points[i-2], points[i-1], points[(i+1)%n], points[(i+2)%n]
            x = ((a[0]+b[0])*pairs - (prev[0]+after[0])*bend) / denom - base[0]
            z = ((a[2]+b[2])*pairs - (prev[2]+after[2])*bend) / denom - base[2]
            # A small centre bias resolves ties on long straight sections.
            wanted = (x*nx + z*nz + .001*.5*(hi+lo)) / 1.001
            if i in targets:
                wanted = (wanted + PAD_BIAS * targets[i]) / (1+PAD_BIAS)
            shift = max(lo, min(hi, wanted))
            p = [base[0] + nx*shift, base[1], base[2] + nz*shift]
            change = max(change, _distance(points[i], p))
            points[i] = p
        if change < .2:
            break
    return points


def _fit_apexes(rows, floor, refine=False):
    """Restore clearance lost to linear interpolation between solver samples.

    Shift only within the local road. Ease the offset into the neighbouring
    samples so a correction at one wall does not introduce a steering kink.
    Explicit gap ends and areas on a different storey stay disconnected.
    """
    rows = [(list(p), node, ok) for p, node, ok in rows]
    count = len(rows)
    radius = 6

    def sideways(i, delta):
        a, b = rows[i-2][0], rows[(i+2) % count][0]
        length = max(1, _distance(a, b))
        x, y, z = rows[i][0]
        return x + (b[2]-a[2])/length*delta, y, z + (a[0]-b[0])/length*delta

    def support(i, p, margin=0):
        if not rows[i][2] or not rows[i-1][2]:
            return None
        source = rows[i][1]
        hit = floor.hit(*p, 175)
        if not hit or not floor.nearby(source, hit[0]):
            return None
        if floor.suitable[source] and not floor.suitable[hit[0]]:
            return None
        x, y, z = p[0], hit[1], p[2]
        if floor.blocked(x, y, z, margin):
            return None
        for dx, dz in FOOTPRINT:
            tyre = floor.hit(x+dx, y, z+dz, 190)
            if not tyre or not floor.nearby(source, tyre[0]):
                return None
        return [x, y, z], hit[0], True

    for _ in range(3):
        moved = False
        for i, (p, node, ok) in enumerate(rows):
            if not ok or not rows[i-1][2] or support(i, p, APEX_MARGIN):
                continue
            if not floor.hit(*p, 175):
                continue
            for shift in range(22, 450, 22):
                choices = []
                for sign in (-1, 1):
                    point = sideways(i, sign * shift)
                    option = support(i, point, APEX_MARGIN)
                    if not option:
                        continue
                    # The lateral movement must not jump a gap or cross a wall.
                    samples = [_lerp(p, point, t) for t in (.25, .5, .75)]
                    if any(not floor.hit(*s, 135) or floor.blocked(*s, -WALL_MARGIN) for s in samples):
                        continue
                    length = _distance(option[0], rows[i-1][0]) + _distance(option[0], rows[(i+1) % count][0])
                    choices.append((length, option))
                if not choices:
                    continue
                row = min(choices, key=lambda v: v[0])[1]
                delta = [a-b for a,b in zip(row[0], p)]
                rows[i] = row
                moved = True
                for sign in (-1, 1):
                    for j in range(1, radius+1):
                        k = (i + sign*j) % count
                        weight = .5 + .5*math.cos(math.pi*j/(radius+1))
                        target = [a+b*weight for a,b in zip(rows[k][0], delta)]
                        option = support(k, target)
                        if not option:
                            break
                        rows[k] = option
                break
        if not moved:
            break
    if refine:
        # After wall clearance corrections, equalise neighbouring heading
        # changes. Unlike averaging positions this leaves constant-curvature
        # arcs in place. Reject movement across gaps or onto other roads.
        for _ in range(12):
            updated = rows[:]
            for i,(p,node,ok) in enumerate(rows):
                if not ok or not all(rows[j % count][2] for j in range(i-2,i+3)):
                    continue
                a,b,c,d = (rows[j % count][0] for j in (i-2,i-1,i+1,i+2))
                delta = [(4*(b[k]+c[k])-a[k]-d[k]-6*p[k])/16 for k in (0,2)]
                if math.hypot(*delta) > 35:
                    continue
                trial = (p[0]+delta[0],p[1],p[2]+delta[1])
                option = support(i, trial, APEX_MARGIN)
                if option:
                    updated[i] = option
            rows = updated
    return rows


def _supported(rows, floor):
    result = []
    for i,(point, node, valid) in enumerate(rows):
        p = list(point)
        nxt = rows[(i+1)%len(rows)][0]
        hit = floor.hit(*p, 190)
        if hit:
            node, p[1] = hit
            valid = valid and not floor.blocked(*p)
            for t in (.3,.65,.96):
                if not valid:
                    break
                sample = _lerp(p,nxt,t)
                valid = not floor.blocked(*sample) and floor.hit(*sample,116) is not None
        else:
            valid = False
        pos = [round(x) for x in p]
        if not all(-32768 <= v <= 32767 for v in pos):
            raise ValueError('Corner line exceeds the signed level coordinate range')
        result.append(dict(pos=pos, cp=floor.checkpoints[node], valid=valid))
    return result


def _flat_hairpins(points):
    """Return signed bends on level, unbroken road, in the game's yaw units.

    A steep spiral needs sustained steering on the climb. A level hairpin
    instead rewards a short pivot with a deliberate braking point.
    """
    n = len(points)
    if n < 17:
        return []
    def pos(j):
        return points[j % n]['pos']

    def yaw(j):
        a,b = pos(j-1),pos(j+1)
        return math.atan2(b[0]-a[0], b[2]-a[2])

    candidates = []
    for i in range(n):
        entry = math.remainder(yaw(i) - yaw(i-6), math.tau)
        exit_turn = math.remainder(yaw(i+6) - yaw(i), math.tau)
        if entry*exit_turn <= 0 or min(abs(entry),abs(exit_turn)) <= .55:
            continue  # Chicane, or almost all of the bend is behind us.
        angle = round((entry+exit_turn) * 4096 / math.tau)
        if abs(angle) < 1550 or not all(points[j % n]['valid'] for j in range(i-7,i+8)):
            continue
        candidates.append((i,angle))
    # Neighbouring samples see the same bend. Keep just its strongest apex.
    turns = []
    for index, angle in sorted(candidates, key=lambda v: -abs(v[1])):
        if all(min(abs(index-j), n-abs(index-j)) > 6 for j,_ in turns):
            turns.append((index,angle))
    # Select the true apex first. A weaker neighbour on the flat part of
    # a banked spiral must not turn the whole climb into a pivot.
    accepted = []
    for i, angle in turns:
        heights = [pos(j)[1] for j in range(i-8, i+9)]
        if max(heights)-min(heights) > 180:
            continue
        # An isolated wide turn can be carried. A switchback has to set
        # the kart up for the reversal that follows it.
        linked = any(0 < min(abs(i-j), n-abs(i-j)) <= 18 and a*angle < 0 for j,a in turns)
        if abs(angle) >= 1780 or linked:
            accepted.append((i, angle))
    return sorted(accepted)


def _avoid_overspeed(points, floor, turns, super_pads):
    """Ease around an optional super pad inside the next hairpin's braking zone.

    Keep the original road if there's no connected lane past the pad. Normal
    pads are still preferred, as are super pads with enough room to use them.
    """
    if not turns:
        return
    n = len(points)
    original = [q['pos'] for q in points]
    for bounds in super_pads:
        mid = _lerp(bounds[:3], bounds[3:], .5)
        dist, i = min((math.dist(p, mid),j) for j,p in enumerate(original) if points[j]['valid'])
        if dist > 1100 or abs(original[i][1]-mid[1]) > 175:
            continue
        gap = min((j-i) % n for j,_ in turns)
        if gap >= 18 or not all(points[(i+j)%n]['valid'] for j in range(gap+1)):
            continue
        a,b = original[i-2], original[(i+2)%n]
        length = _distance(a,b)
        if length < 2*LINE_SPACING:
            continue
        nx,nz = (b[2]-a[2])/length, (a[0]-b[0])/length
        def along(k):
            p = original[k%n]
            return abs((p[0]-mid[0])*nz - (p[2]-mid[2])*nx)

        centre = min(range(i-3,i+4),key=along)
        p = original[centre%n]
        side = (mid[0]-p[0])*nx + (mid[2]-p[2])*nz
        half = .5 * (abs(nx)*(bounds[3]-bounds[0]) + abs(nz)*(bounds[5]-bounds[2]))
        shift = (1 if side <= 0 else -1) * (half + 165 - abs(side))
        if abs(side) >= half + 165 or abs(shift) > 520:
            continue
        adjusted = {}
        for j in range(centre-9, centre+10):
            k = j % n
            if not points[k]['valid'] or not points[k-1]['valid']:
                break
            x,y,z = original[k]
            weight = math.exp(-.5*((j-centre)*LINE_SPACING/820)**2)
            target = [round(x+nx*shift*weight),y,round(z+nz*shift*weight)]
            support = floor.hit(*target,150)
            if not support or not floor.suitable[support[0]]:
                break
            target[1] = round(support[1])
            adjusted[k] = dict(pos=target, cp=floor.checkpoints[support[0]], valid=True)
        else:
            def clear(a,b):
                for t in (.25,.5,.75,1):
                    sample = _lerp(a,b,t)
                    if not floor.hit(*sample,116) or floor.blocked(*sample):
                        return False
                return True

            # Check the lateral move and the new path including both seams.
            if all(clear(points[k]['pos'],q['pos']) and
                   clear(adjusted.get((k-1)%n,points[k-1])['pos'],q['pos']) and
                   clear(q['pos'],adjusted.get((k+1)%n,points[(k+1)%n])['pos'])
                   for k,q in adjusted.items()):
                for k,q in adjusted.items():
                    points[k] = q


def _staggered_edges(points, floor, drops):
    """Mark narrow sections where a takeoff on one side lands in the next gap."""
    n = len(points)
    if not drops or n < 19:
        return
    sides = [0] * n
    for i,p in enumerate(points):
        x,y,z = p['pos']
        a,b = points[i-2]['pos'],points[(i+2)%n]['pos']
        length = _distance(a,b)
        if not p['valid'] or length <= 370 or abs(a[1]-b[1]) >= 145:
            continue
        for sign in (-1,1):
            u = x + sign*395*(b[2]-a[2])/length
            v = z - sign*395*(b[0]-a[0])/length
            if floor.hit(u,y,v,170):
                continue
            # A missing edge at a wall, a bridge well above the ground or a
            # switchback on a different floor should not suppress a jump.
            if _hit(drops,u,y-110,v,200):
                sides[i] |= 1 if sign < 0 else 2
    for i,side in enumerate(sides):
        if side not in (1,2):
            continue
        for j in range(i+2,i+11):
            if sides[j%n] != 3-side:
                continue
            section = [points[k%n] for k in range(i-4,j+5)]
            heights = [p['pos'][1] for p in section]
            if not all(p['valid'] for p in section) or max(heights)-min(heights) > 120:
                continue
            for k in range(i-8,j+4):
                if points[k%n]['valid']:
                    points[k%n]['stay_down'] = True


def compile_corner_guide(graph, speeds, obstacles, pads, super_pads=(), drops=None):
    """Make a shared geometry candidate for a circuit or a continuous sprint."""
    loop = ordinary_loop(graph)
    if len(loop) < 6:
        return None
    floor = Floor(graph, speeds, obstacles)
    cuts = [i for i in range(1,len(loop)) if loop[i-1]['to'] != loop[i]['source']]
    if cuts:
        # Fit and validate every physical stage independently. Disconnected
        # samples at the ends also stop the live look-ahead at the gate.
        points, turns = [], []
        for a,b in zip([0]+cuts, cuts+[len(loop)]):
            part = _fit_road(graph, loop[a:b], floor, pads, super_pads, drops)
            if not part:
                return None
            turns.extend((i+len(points),angle) for i,angle in part['hairpins'])
            points.extend(part['points'])
            points[-1]['valid'] = False
        if len(points) >= NO_EDGE:
            raise ValueError('Combined stages exceed the guide sample index')
        return _anchors(graph, points, turns)
    return _fit_road(graph, loop, floor, pads, super_pads, drops)


def _fit_road(graph, loop, floor, pads, super_pads, drops):
    rows = _portal_centres(loop)
    closed = not graph.get('settings', {}).get('open_course')
    if not closed:
        end = loop[-1]['to']
        rows.append((graph['nodes'][end]['center'], end, False))

    def bounded(samples):
        # The fitter uses circular neighbour stencils. Extend each end with
        # fixed, disconnected points for fitting only, never for navigation.
        if closed:
            return samples
        def padding(row):
            return [(row[0], row[1], False)] * 12
        return padding(samples[0]) + samples + padding(samples[-1])

    trim = slice(None) if closed else slice(12,-12)
    for _ in range(PASSES):
        rows = resample(rows, SOLVE_SPACING, closed)
        if len(rows) < 6:
            return None
        rows = bounded(rows)
        limits = _limits(rows, floor)
        targets = _pad_targets(pads, rows, limits)
        points = _relax(rows, limits, targets)
        next_rows = []
        for p,(base,node,connected) in zip(points, rows):
            hit = floor.hit(*p,325)
            if not hit:
                p = list(base)
                hit = floor.hit(*base,275)
            if hit:
                node, p[1] = hit
            next_rows.append((p,node,connected and hit is not None))
        rows = next_rows[trim]

    refine = graph.get('settings', {}).get('refine_corners', False)
    samples = _fit_apexes(bounded(resample(rows, LINE_SPACING, closed)), floor, refine)[trim]
    points = _supported(resample(samples, LINE_SPACING, closed) if refine else samples, floor)
    turns = _flat_hairpins(points)
    _avoid_overspeed(points, floor, turns, super_pads)
    _staggered_edges(points, floor, drops)
    return _anchors(graph, points, turns)


def _anchors(graph, points, turns):
    by_cp = collections.defaultdict(list)
    for i, p in enumerate(points):
        if p['valid']:
            by_cp[p['cp']].append((i, p['pos']))
    if not by_cp:
        return None
    anchors = []
    for node in graph['nodes']:
        pos = node['center']
        candidates = ((math.dist(p,pos),i) for i,p in by_cp[node['cp']] if abs(p[1]-pos[1]) < 260)
        anchors.append(min(candidates, default=(0, NO_EDGE))[1])
    return dict(points=points, anchors=anchors, hairpins=turns)
