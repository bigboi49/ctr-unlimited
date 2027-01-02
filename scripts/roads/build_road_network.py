"""Compile retail collision areas into a small shared AI navigation network.

The graph uses checkpoints for course order. Optional racing guides may use a
cleaned NAV route or authored points. Explicit
directed links describe discontinuous jumps/drops; adjacency comes from welded
floor edges. Generated C is immutable, so it needs no runtime file ownership.
"""
import argparse
import collections
import hashlib
import heapq
import json
import math
import re
from pathlib import Path
import struct
from build_racing_guide import compile_guide, floor_at
from build_corner_guide import compile_corner_guide, corner_features, WALL_MARGIN, quad_indices
from racing_ghost import decode_positions, select_lap
from road_arcs import compile_sectors, compile_arcs, drop_turn, emit_arcs, launch_tolerance, jump_cue
from road_route_choices import compile_route_splits, shares_junction


def terrain_speeds():
    # Portable setup includes just the multipliers exported by the source build.
    bundled = Path(__file__).with_name('terrain-speeds.json')
    if bundled.is_file():
        return {int(i): speed for i, speed in json.loads(bundled.read_text()).items()}
    root = Path(__file__).resolve().parents[2]
    declarations = (root / 'include/namespace_Level.h').read_text()
    names = re.findall(r'TERRAIN_\w+', declarations.split('enum TerrainType', 1)[1].split('};', 1)[0])
    values = dict(re.findall(r'\[(TERRAIN_\w+)\]\s*=\s*\{\s*0,\s*\d+,\s*(\d+)', (root / 'game/zGlobal_DATA.c').read_text()))
    if any(name not in values for name in names):
        raise ValueError('Cannot read authoritative terrain speed multipliers')
    return {i: int(values[name]) for i, name in enumerate(names)}


def solid_scenery(data, mesh):
    """Fixed, generic instance collision only; never moving/trigger objects."""
    u32 = lambda offset: struct.unpack_from('<I', data, offset)[0]
    root, count = u32(mesh + 24), u32(mesh + 28)
    seen, obstacles = set(), []
    for leaf in range(count):
        node = root + leaf * 32
        if not u32(node) & 1:
            continue
        box = u32(node + 20)
        while box and u32(box) & 0xffff:
            flags, definition = u32(box) & 0xffff, u32(box + 28)
            model = struct.unpack_from('<i', data, definition + 60)[0] if definition else -1
            if box not in seen and flags >> 8 != 4 and model < 0:
                x, y, z, radius = struct.unpack_from('<3hh', data, box + 16)
                bounds = struct.unpack_from('<6h', data, box + 4)
                if radius > 0:
                    obstacles.append((x, z, radius, bounds[1], bounds[4]))
            seen.add(box)
            box += 32
    return obstacles


def wall_footprints(data, mesh, vertices, clearance):
    """Conservatively cover vertical collision strips, including stacked tyre walls.

    The course can have uninterrupted ground underneath these. Cover the
    wall with short capsules approximated by overlapping disks. Sampling
    and clearance expansion are offline only. Preserve vertical separation
    so a bridge parapet cannot seal a road beneath it.
    """
    count, = struct.unpack_from('<I', data, mesh)
    base, = struct.unpack_from('<I', data, mesh + 12)
    seen = set()
    for q in range(count):
        offset = base + q * 92
        flags, = struct.unpack_from('<H', data, offset + 18)
        if not flags & 0x2000 or flags & 0x1000:
            continue
        columns = collections.defaultdict(list)
        for idx in quad_indices(data, offset)[:4]:
            x, y, z = vertices[idx]
            columns[x, z].append(y)
        if len(columns) != 2:
            continue
        a, b = sorted(columns)
        ya, yb = min(columns[a]), min(columns[b])
        ta, tb = max(columns[a]), max(columns[b])
        if max(ta-ya, tb-yb) < 48 or (a, b, ya, yb, ta, tb) in seen:
            continue
        seen.add((a, b, ya, yb, ta, tb))
        length = math.dist(a, b)
        steps = max(1, math.ceil(length / clearance))
        extra = math.hypot(clearance, length / (2*steps)) - clearance
        for step in range(steps + 1):
            u = step / steps
            yield (a[0]+u*(b[0]-a[0]), a[1]+u*(b[1]-a[1]), extra,
                   ya+u*(yb-ya), ta+u*(tb-ta))


def clear_portal(edge, obstacles, clearance, *, min_span=160, top_margin=-80):
    """Subtract solid footprints from a floor portal, retaining free intervals."""
    a, b = edge['a'], edge['b']
    dx, dz = b[0] - a[0], b[2] - a[2]
    length = math.hypot(dx, dz)
    if length < 1:
        return []
    intervals = [(0, length)]
    for x, z, radius, low_y, high_y in obstacles:
        along = ((x-a[0])*dx + (z-a[2])*dz)/length
        across = abs((x-a[0])*dz - (z-a[2])*dx)/length
        height = a[1] + (b[1]-a[1])*max(0, min(1, along/length))
        radius += clearance
        if across >= radius or height + 80 < low_y or height + top_margin > high_y:
            continue
        half = math.sqrt(radius*radius - across*across)
        low, high = along-half, along+half
        remainder = []
        for lo, hi in intervals:
            if high <= lo or low >= hi:
                remainder.append((lo, hi))
            else:
                if low > lo: remainder.append((lo, low))
                if high < hi: remainder.append((high, hi))
        intervals = remainder
    result = []
    for lo, hi in intervals:
        if hi-lo < min_span:
            continue
        clipped = dict(edge)
        clipped['a'], clipped['b'] = [tuple(round(a[k] + (b[k]-a[k])*t/length) for k in range(3)) for t in (lo, hi)]
        clipped['scenery_clipped'] = lo > 0 or hi < length
        result.append(clipped)
    return result


def apply_approach_windows(edges, by_quad, windows):
    # Optional intervals on existing directed floor portals. These set up
    # a corner or a launch without adding any new adjacency. The funnel
    # remains free to pick a point and the driver can still pass or avoid.
    for gate in windows:
        source, target = by_quad[gate['from_quad']], by_quad[gate['to_quad']]
        if gate['axis'] not in ('x', 'z'):
            raise ValueError('Approach windows need a horizontal x or z axis')
        axis = {'x': 0, 'z': 2}[gate['axis']]
        low, high = gate['limits']
        matches = [e for e in edges[source] if e['to'] == target and e['kind'] == 0]
        if not matches or high - low < 160:
            raise ValueError(f'Missing or too narrow approach window {gate}')
        for edge in matches:
            a, b = edge['a'], edge['b']
            if min(a[axis], b[axis]) > low or max(a[axis], b[axis]) < high:
                raise ValueError(f'Approach window must lie on an existing floor portal {gate}')
            ends = sorted((v-a[axis]) / (b[axis]-a[axis]) for v in (low, high))
            edge['a'], edge['b'] = [tuple(round(a[k]+(b[k]-a[k])*u) for k in range(3)) for u in ends]


def compile_recovery_exits(data, base, count, vertices, by_quad, exits):
    """A one-way return from a dead end, never an edge into it.

    All three samples along the shared edge must agree. An explicitly
    marked step may rise by up to 40 units with no horizontal gap. Keep these
    outside the racing graph so excluded floors cannot become shortcuts
    and an extra way out cannot invalidate previously practised lines.
    """
    result = []
    used = set()
    def surface(q):
        if type(q) is not int or not 0 <= q < count or q > 65535:
            raise ValueError('Invalid recovery floor')
        offset = base + q * 92
        flags, = struct.unpack_from('<H', data, offset + 18)
        if not flags & 0x1000 or flags & 0x250:
            raise ValueError('Recovery exits need two solid floors')
        return [vertices[i] for i in quad_indices(data, offset)]

    # Endpoints and centre in the native quad vertex ordering.
    borders = [(0, 4, 1), (0, 5, 2), (1, 7, 3), (2, 8, 3)]
    for entry in exits:
        start, end = entry['from_quad'], entry['to_quad']
        left, right = surface(start), surface(end)
        if start == end or start in used or end not in by_quad:
            raise ValueError('Recovery exit must have a unique source and lead to mapped road')
        used.add(start)
        step = entry.get('step', False)
        if type(step) is not bool:
            raise ValueError('Recovery step must be a boolean')
        def joins(a, b):
            return a[0] == b[0] and a[2] == b[2] and 0 <= b[1] - a[1] <= (40 if step else 0)
        targets = [tuple(right[i] for i in row) for row in borders]
        matches = [m for a, m, b in borders for x, y, z in targets if joins(left[m], y) and (
            (joins(left[a], x) and joins(left[b], z)) or (joins(left[b], x) and joins(left[a], z)))]
        if len(matches) != 1:
            raise ValueError('Recovery floors must share one complete edge')
        middle = matches[0]
        result.append(dict(quad=start, area=by_quad[end], middle=middle, mouth=left[middle], step=step))
    return result


def compile_side_exits(nodes, exits):
    """Optional drops, kept separate so the through-road is always usable.

    These are surveyed openings, never inferred from a wall gap in a mesh.
    Store only gates on real floor on each side of the drop. As with an
    ordinary link, the kart has to drive the entry, fall and land itself.
    """
    if len(exits) > 32:
        raise ValueError('Too many optional drops in a single network')
    by_quad = {node['quad']: i for i, node in enumerate(nodes)}

    def anchor(spec, quad, field):
        if quad not in by_quad:
            raise ValueError(f'Unknown {field} quad {quad}')
        p = spec[field]
        if len(p) != 3 or not all(type(v) is int and -32768 <= v <= 32767 for v in p):
            raise ValueError(f'Invalid {field} coordinates')

        def cross(a, b, c):
            return (b[0]-a[0])*(c[2]-a[2]) - (b[2]-a[2])*(c[0]-a[0])

        corners = nodes[by_quad[quad]]['points']
        for k in (1, 2):
            a, b, c = corners[0], corners[k], corners[k+1]
            det = cross(a, b, c)
            if not det:
                continue
            u, v = cross(p, b, c)/det, cross(a, p, c)/det
            w = 1-u-v
            if min(u, v, w) >= -.001 and abs(u*a[1]+v*b[1]+w*c[1]-p[1]) < 80:
                return by_quad[quad], p
        raise ValueError(f'Optional drop {field} is off its specified floor')

    result = []
    for spec in exits:
        source, a = anchor(spec, spec['from_quad'], 'takeoff')
        target, b = anchor(spec, spec['to_quad'], 'landing')
        if a[1] <= b[1] or math.hypot(a[0]-b[0], a[2]-b[2]) < 1:
            raise ValueError('A side exit needs a lower landing and a forward direction')
        if any(edge['source'] == source for edge in result):
            raise ValueError('Duplicate optional exit on the same floor')
        result.append(dict(kind=2, source=source, to=target, a=a, b=b, margin_a=0, margin_b=0))
    return result


def retain_area_order(nodes, order):
    """Keep tie breaks and learned area indices after a collision-only BSP repack.

    Move just the listed road faces between their existing slots. The compiler
    still compares the full practice layout, including every centre and corner
    guide point. A changed road needs fresh practice.
    """
    if not isinstance(order, list) or any(type(q) is not int for q in order):
        raise ValueError('Expected a list of road quad numbers')
    if not order:
        return
    chosen = set(order)
    slots = [i for i, node in enumerate(nodes) if node['quad'] in chosen]
    if len(slots) != len(order) or len(chosen) != len(order):
        raise ValueError('Retained order references a missing or repeated road area')
    lookup = {nodes[i]['quad']: nodes[i] for i in slots}
    for slot, quad in zip(slots, order):
        nodes[slot] = lookup[quad]


def fork_return_costs(nodes, edges, gates):
    """Price crossing a marked fork mouth backwards in the offline search.

    A slow patch on a detour can make even a long U-turn look cheaper than
    completing the detour. The penalty is directional, finite and bounded to
    the road elevation. It does not delete edges or apply to the main road.
    """
    costs = {}
    for gate in gates:
        left, right = gate['left'], gate['right']
        penalty = gate['return_cost']
        if (len(left) != 3 or len(right) != 3 or
                any(type(v) is not int or not -32768 <= v <= 32767 for v in (*left, *right)) or
                type(penalty) is not int or not 0 < penalty <= 65535):
            raise ValueError('Invalid fork mouth coordinates or return cost')
        dx, dy, dz = (b-a for a, b in zip(left, right))
        length2 = dx*dx + dz*dz
        if not length2:
            raise ValueError('Fork mouth must span a road')
        def station(p):
            return (p[0]-left[0])*dz - (p[2]-left[2])*dx
        found = False
        for i, edge in enumerate(edges):
            if edge['kind'] != 0:
                continue
            a, b = nodes[edge['source']]['center'], nodes[edge['to']]['center']
            u, v = station(a), station(b)
            if u < 0 or v >= 0:
                continue
            t = u/(u-v)
            x, y, z = (a[k] + (b[k]-a[k])*t - left[k] for k in range(3))
            ratio = (x*dx + z*dz)/length2
            if 0 <= ratio <= 1 and abs(y - ratio*dy) <= 175:
                costs[i] = max(penalty, costs.get(i, 0))
                found = True
        if not found:
            raise ValueError('No return link at the marked fork mouth')
    return costs


def compile_network(lev, settings, pace=None, line=None, fire=None):
    data = lev.read_bytes()[4:]
    def u32(offset): return struct.unpack_from('<I', data, offset)[0]
    mesh = u32(0)
    quad_count, vertex_count = u32(mesh), u32(mesh + 4)
    quad_base, vertex_base = u32(mesh + 12), u32(mesh + 16)
    cp_count = u32(0x148)
    checkpoints = [struct.unpack_from('<3hH4B', data, u32(0x14c) + i * 12) for i in range(cp_count)]
    # Some imported forks leave their return checkpoint unset (255), or
    # describe a different route to the playable one. Resolve both course
    # distance and forward goals from the same reviewed navigation graph.
    # The game's lap, checkpoint and rescue data stay unchanged.
    for key, targets in settings.get('checkpoint_successors', {}).items():
        cp = int(key)
        if (not 0 <= cp < cp_count or len(targets) not in (1, 2) or
                any(type(k) is not int or not 0 <= k < cp_count for k in targets)):
            raise ValueError(f'Invalid forward checkpoint override {key}: {targets}')
        checkpoints[cp] = checkpoints[cp][:4] + (targets[0], targets[-1] if len(targets) == 2 else 255) + checkpoints[cp][6:]
    # A route may pass an exposed hazard on one side of a wide floor.
    # A nonnegative cost prefers safer neighbours without deleting the
    # connection or changing how fast an engine drives across it.
    exposure = {int(k): v for k, v in settings.get('exposure_cost', {}).items()}
    if any(type(v) is not int or v < 0 or v > 16000 for v in exposure.values()):
        raise ValueError('Exposure costs must be between 0 and 16000')
    checkpoint_overrides = {entry['quad']: entry['checkpoint'] for entry in settings.get('areas', [])}
    steep_areas = {entry['quad'] for entry in settings.get('areas', []) if entry.get('allow_steep')}
    optional_areas = {entry['quad'] for entry in settings.get('areas', []) if entry.get('optional')}
    water_areas = {entry['quad'] for entry in settings.get('areas', []) if entry.get('allow_water')}
    excluded_areas = {entry['quad'] for entry in settings.get('areas', []) if entry.get('exclude')}
    open_course = settings.get('open_course', False)
    if open_course and settings.get('checkpoint_order') != 'sequential':
        raise ValueError('Open routes require sequential checkpoint order')
    # The race controller performs portal transfers. Neither path search
    # nor curve fitting should see the space between stages as a road.
    ends = settings.get('stage_ends', [])
    if ends and (not open_course or any(type(x) is not int or not 0 < x < cp_count - 1 for x in ends)
                 or ends != sorted(set(ends))):
        raise ValueError('Expected increasing intermediate stage ends on an open road')
    stop = [next((end for end in ends if end >= cp), cp_count - 1) for cp in range(cp_count)]
    course_distance = []
    speeds = terrain_speeds() if settings.get('terrain_aware') else {}
    for start in range(cp_count):
        distance = [255] * cp_count
        distance[start] = 0
        queue = collections.deque([start])
        while queue:
            current = queue.popleft()
            for target in checkpoints[current][4:6]:
                if target < cp_count and distance[target] == 255:
                    distance[target] = distance[current] + 1
                    queue.append(target)
        if open_course:
            distance = [target - start if start <= target <= stop[start] else 255 for target in range(cp_count)]
        elif settings.get('checkpoint_order') == 'sequential':
            distance = [(target - start) % cp_count for target in range(cp_count)]
        course_distance.append(distance)

    def adjacent_sector(source, target):
        a, b = nodes[source]['cp'], nodes[target]['cp']
        # The two sides of a fork/rejoin can share actual floor edges even
        # though neither checkpoint is forward of the other. Keep those
        # junction portals; otherwise a cross-junction choice circles the lap.
        peers = bool(settings.get('route_splits')) and shares_junction(checkpoints[a], checkpoints[b], cp_count)
        return course_distance[a][b] <= 4 or course_distance[b][a] <= 1 or peers
    vertices = [struct.unpack_from('<3h', data, vertex_base + i * 16) for i in range(vertex_count)]
    # Large imported rooms can include walkable floors far outside the
    # route. Limit the offline graph only. Keep the full collision mesh.
    radius = settings.get('checkpoint_radius')
    if radius is not None and (type(radius) is not int or radius <= 0):
        raise ValueError('Expected a positive checkpoint radius')
    # A wide floor may consist of dozens of small tiles. Keep the
    # minimum shared edge distinct from the driver's wall clearance.
    min_edge = settings.get('tile_edge', 160)
    if type(min_edge) is not int or not 32 <= min_edge <= 160:
        raise ValueError('Tile edge must be between 32 and 160 units')
    weld = min(55, min_edge * .25) if min_edge < 160 else 55
    # On long stages a checkpoint labels a length of road. Cropping to
    # spheres around the markers alone leaves holes between those spheres.
    corridor = settings.get('corridor_radius')
    if corridor is not None and (type(corridor) is not int or corridor <= 0):
        raise ValueError('Expected a positive corridor radius')
    def near_course(p, cp):
        a = checkpoints[cp][:3]
        if math.dist(p,a) <= corridor:
            return True
        for other in ((cp + 1) % cp_count, (cp - 1) % cp_count):
            if stop[cp] != stop[other] or (open_course and abs(other-cp) != 1):
                continue
            v = [b-x for b,x in zip(checkpoints[other][:3], a)]
            t = sum((y-x)*d for x,y,d in zip(a,p,v)) / max(1,sum(d*d for d in v))
            t = min(1, max(0, t))
            if math.dist(p, [x+t*d for x,d in zip(a,v)]) <= corridor:
                return True
        return False
    # Optional surveyed strip for dense rooms with stacked floors.
    # Retain mesh order so neighbours and tie breaks are reproducible.
    strip = settings.get('road_quads')
    if strip is not None and (not isinstance(strip,list) or not strip or
                              any(type(i) is not int or not 0 <= i < quad_count for i in strip)
                              or sorted(set(strip)) != strip):
        raise ValueError('Expected sorted unique road quad indices')
    nodes = []
    for quad in strip if strip is not None else range(quad_count):
        offset = quad_base + quad * 92
        flags = struct.unpack_from('<H', data, offset + 18)[0]
        terrain, checkpoint = data[offset + 56], data[offset + 62]
        source_checkpoint = checkpoint
        checkpoint = checkpoint_overrides.get(quad, checkpoint)
        if quad in excluded_areas or not flags & 0x1000 or flags & 0x250 or (terrain == 4 and quad not in water_areas) or checkpoint >= cp_count:
            continue
        indices = quad_indices(data, offset)
        points = [vertices[indices[i]] for i in (0, 1, 3, 2)]
        # Exclude steep faces marked ground (cliff sides are not road).
        a, b, c = points[:3]
        ab, ac = [b[i]-a[i] for i in range(3)], [c[i]-a[i] for i in range(3)]
        normal = [ab[1]*ac[2]-ab[2]*ac[1], ab[2]*ac[0]-ab[0]*ac[2], ab[0]*ac[1]-ab[1]*ac[0]]
        if normal[1] == 0 or (quad not in steep_areas and normal[0]**2 + normal[2]**2 > normal[1]**2 * .75):
            continue
        center = tuple(round(sum(p[i] for p in points)/4) for i in range(3))
        if radius and math.dist(center, checkpoints[checkpoint][:3]) > radius:
            continue
        if corridor and not near_course(center, checkpoint):
            continue
        nodes.append(dict(quad=quad, cp=checkpoint, source_cp=source_checkpoint, center=center, points=points, optional=quad in optional_areas, terrain=terrain))
    if strip is not None and len(nodes) != len(strip):
        raise ValueError('Surveyed strip contains non-road geometry')
    retain_area_order(nodes, settings.get('retained_area_order', []))
    by_quad = {n['quad']: i for i, n in enumerate(nodes)}
    if exposure.keys() - by_quad.keys():
        raise ValueError('Exposure cost references missing road area')
    edges = [[] for _ in nodes]
    welded = collections.defaultdict(list)
    for i, n in enumerate(nodes):
        for a, b in zip(n['points'], n['points'][1:] + n['points'][:1]):
            if math.dist(a, b) > min_edge:
                welded[tuple(sorted((a, b)))].append(i)
    for (a, b), owners in welded.items():
        for source in owners:
            for target in owners:
                # Adjacent course sectors and lateral alternatives are legal;
                # crossing the whole circuit through scenery is not.
                if source != target and adjacent_sector(source, target):
                    edges[source].append(dict(to=target, a=a, b=b, kind=0))
    # Retail meshes contain T junctions and small welded-position differences.
    # Connect overlapping boundary intervals, never nearest centres across air.
    def overlap(a, b, c, d):
        dx, dz = b[0]-a[0], b[2]-a[2]
        length = math.hypot(dx, dz)
        if length < min_edge: return None
        ux, uz = dx/length, dz/length
        if max(abs((p[0]-a[0])*uz-(p[2]-a[2])*ux) for p in (c, d)) > weld: return None
        tc, td = [(p[0]-a[0])*ux+(p[2]-a[2])*uz for p in (c, d)]
        if abs(tc-td) < min_edge: return None
        low, high = max(0, min(tc,td)), min(length, max(tc,td))
        if high-low < min_edge: return None
        result = []
        for t in (low, high):
            y = a[1]+(b[1]-a[1])*t/length
            other_y = c[1]+(d[1]-c[1])*(t-tc)/(td-tc)
            if abs(y-other_y) > 80: return None
            result.append(tuple(round(v) for v in (a[0]+ux*t, (y+other_y)/2, a[2]+uz*t)))
        return result
    # Bound the T-junction search by the actual XZ extents. Sorting
    # preserves the original order when two routes have the same cost.
    def bins(node):
        xs, _, zs = zip(*node['points'])
        for x in range(int((min(xs)-weld)//384), int((max(xs)+weld)//384)+1):
            for z in range(int((min(zs)-weld)//384), int((max(zs)+weld)//384)+1):
                yield x, z
    grid = collections.defaultdict(list)
    for i, node in enumerate(nodes):
        for cell in bins(node):
            grid[cell].append(i)
    for i, source in enumerate(nodes):
        for j in sorted({j for cell in bins(source) for j in grid[cell] if j > i}):
            target = nodes[j]
            if math.dist(source['center'], target['center']) > 2600: continue
            if any(e['to']==j for e in edges[i]): continue
            shared = None
            for a,b in zip(source['points'],source['points'][1:]+source['points'][:1]):
                for c,d in zip(target['points'],target['points'][1:]+target['points'][:1]):
                    shared = overlap(a,b,c,d)
                    if shared: break
                if shared: break
            if shared:
                for s,t in ((i,j),(j,i)):
                    if adjacent_sector(s, t):
                        edges[s].append(dict(to=t,a=shared[0],b=shared[1],kind=0))
    for link in settings['links']:
        source, target = by_quad[link['from_quad']], by_quad[link['to_quad']]
        if ends and stop[nodes[source]['cp']] != stop[nodes[target]['cp']]:
            raise ValueError('Road links cannot cross stage portals')
        if link['kind']:
            def contains(point):
                def cross(a,b,c): return (b[0]-a[0])*(c[2]-a[2])-(b[2]-a[2])*(c[0]-a[0])
                points=nodes[target]['points']
                for k in (1,2):
                    a,b,c=points[0],points[k],points[k+1]
                    denominator=cross(a,b,c)
                    if not denominator: continue
                    u,v=cross(point,b,c)/denominator,cross(a,point,c)/denominator
                    if u>=-.02 and v>=-.02 and u+v<=1.02: return True
                return False
            start,end=link['takeoff'],link['landing']
            length=math.hypot(end[0]-start[0],end[2]-start[2])
            if length<1: raise ValueError('Jump/drop link has no direction')
            width=link.get('width',0)
            for side in (-1,0,1):
                point=[end[0]+side*width*(end[2]-start[2])/length,end[1],end[2]-side*width*(end[0]-start[0])/length]
                if not contains(point):
                    raise ValueError(f"Landing gate outside destination quad {link['to_quad']}: {point}")
        if 'launch_direction' in link:
            direction = link['launch_direction']
            if len(direction) != 3 or not all(isinstance(v,int) and -32768 <= v <= 32767 for v in direction) or not (direction[0] or direction[2]):
                raise ValueError('Launch direction must be three signed 16-bit integers with a nonzero ground direction')
        if 'launch_at_gate' in link and type(link['launch_at_gate']) is not bool:
            raise ValueError('launch_at_gate must be a boolean')
        edges[source].append(dict(to=target, a=tuple(link['takeoff']), b=tuple(link['landing']), kind=link['kind'], width=link.get('width', 0),
                                  min_speed=link.get('min_speed', 9600), runup=link.get('runup', 1500), launch_window=link.get('launch_window',500), launch=tuple(link.get('launch_direction', (0,0,0))), launch_at_gate=bool(link.get('launch_at_gate', False)),
                                  **launch_tolerance(link), **jump_cue(link, ROAD_ENGINES), **drop_turn(link, ROAD_ENGINES)))
    # Conditional floor portals retain real shared geometry. Never fabricate
    # a walking connection through an unreviewed air gap.
    for gate in settings.get('gates', []):
        source, target = by_quad[gate['from_quad']], by_quad[gate['to_quad']]
        matches = [edge for edge in edges[source] if edge['to'] == target]
        if not matches:
            a_points, b_points = nodes[source]['points'], nodes[target]['points']
            for a,b in zip(a_points,a_points[1:]+a_points[:1]):
                for c,d in zip(b_points,b_points[1:]+b_points[:1]):
                    shared = overlap(a,b,c,d)
                    if shared:
                        matches = [dict(to=target,a=shared[0],b=shared[1],kind=4)]
                        break
                if matches: break
            if not matches:
                raise ValueError(f'Gate is not a connected floor portal: {gate}')
            edges[source].extend(matches)
        for edge in matches:
            edge['kind'] = 4
    if settings.get('scenery_clearance'):
        obstacles = solid_scenery(data, mesh)
        for i, outgoing in enumerate(edges):
            edges[i] = [part for edge in outgoing for part in
                        (clear_portal(edge, obstacles, settings['scenery_clearance']) if edge['kind'] in (0, 4) else [edge])]
    wall_gap = settings.get('wall_clearance', 0)
    # On finely tiled streets the floor can continue through a timber
    # fence. Clip those shared edges at tall dividers, but retain the
    # short connections at kerbs and drop-offs. Full clearance above and
    # below a bridge and the original minimum span are still the default.
    divider = settings.get('divider_clearance', 0)
    if divider:
        if wall_gap or type(divider) is not int or not 8 <= divider <= 64:
            raise ValueError('Use divider_clearance of 8 to 64 units by itself')
        wall_gap = divider
    elif wall_gap and (type(wall_gap) is not int or not 32 <= wall_gap <= 512):
        raise ValueError('Wall clearance must be between 32 and 512 units')
    if wall_gap:
        # Bin by horizontal position. A portal only needs nearby wall strips.
        grid = collections.defaultdict(list)
        for x, z, r, low, high in wall_footprints(data, mesh, vertices, wall_gap):
            grid[x//1024, z//1024].append((x, z, r, low, high))

        def trim(edge):
            if edge['kind'] not in (0, 4):
                return [edge]
            a, b = edge['a'], edge['b']
            pad = wall_gap * 2
            nearby = (wall
                      for x in range((min(a[0], b[0])-pad)//1024, (max(a[0], b[0])+pad)//1024+1)
                      for z in range((min(a[2], b[2])-pad)//1024, (max(a[2], b[2])+pad)//1024+1)
                      for wall in grid.get((x, z), ()))
            if divider:
                return clear_portal(edge, nearby, wall_gap,
                                    min_span=max(16, min_edge-2*wall_gap), top_margin=80)
            return clear_portal(edge, nearby, wall_gap)

        for i, outgoing in enumerate(edges):
            edges[i] = [part for edge in outgoing for part in trim(edge)]
    apply_approach_windows(edges, by_quad, settings.get('approach_windows', []))
    flat = []
    # Only the outside of the road needs erosion. Shrinking every internal
    # portal treats harmless mesh vertices as obstacles and creates zigzags.
    boundaries=[]
    for i,node in enumerate(nodes):
        for a,b in zip(node['points'],node['points'][1:]+node['points'][:1]):
            dx,dz=b[0]-a[0],b[2]-a[2]
            length=math.hypot(dx,dz)
            if length<1: continue
            intervals=[(0,length)]
            for edge in edges[i]:
                if edge['kind'] not in (0, 4): continue
                c,d=edge['a'],edge['b']
                if max(abs((p[0]-a[0])*dz-(p[2]-a[2])*dx)/length for p in (c,d))>weld: continue
                low,high=sorted(((p[0]-a[0])*dx+(p[2]-a[2])*dz)/length for p in (c,d))
                remainder=[]
                for lo,hi in intervals:
                    if high<=lo or low>=hi: remainder.append((lo,hi))
                    else:
                        if low>lo: remainder.append((lo,low))
                        if high<hi: remainder.append((high,hi))
                intervals=remainder
            for lo,hi in intervals:
                if hi-lo>4:
                    boundaries.append(tuple(tuple(a[k]+(b[k]-a[k])*t/length for k in range(3)) for t in (lo,hi)))
    # Closer than 400 in XZ is the only range that influences erosion.
    from functools import lru_cache
    cells = collections.defaultdict(list)
    for a, b in boundaries:
        for x in range(int(min(a[0], b[0])//512), int(max(a[0], b[0])//512)+1):
            for z in range(int(min(a[2], b[2])//512), int(max(a[2], b[2])//512)+1):
                cells[x,z].append((a,b))
    def close_edges(point):
        for x in range(int((point[0]-400)//512), int((point[0]+400)//512)+1):
            for z in range(int((point[2]-400)//512), int((point[2]+400)//512)+1):
                yield from cells.get((x,z), ())
    def boundary_margin(point):
        return cached_margin(tuple(point))
    @lru_cache(maxsize=None)
    def cached_margin(point):
        nearest=400.0
        for a,b in close_edges(point):
            dx,dz=b[0]-a[0],b[2]-a[2]
            length2=dx*dx+dz*dz
            if length2<1: continue
            t=max(0,min(1,((point[0]-a[0])*dx+(point[2]-a[2])*dz)/length2))
            if abs(point[1]-(a[1]+(b[1]-a[1])*t))>100: continue
            nearest=min(nearest,math.hypot(point[0]-a[0]-dx*t,point[2]-a[2]-dz*t))
        return round(400-nearest)
    for i, node in enumerate(nodes):
        node['first'] = len(flat)
        for e in edges[i]:
            e['margin_a']=boundary_margin(e['a']) if e['kind'] in (0, 4) else 0
            e['margin_b']=boundary_margin(e['b']) if e['kind'] in (0, 4) else 0
            e['source'] = i
            e['cost'] = math.dist(node['center'], nodes[e['to']]['center'])
            if e.get('scenery_clipped'):
                middle = [(a+b)/2 for a,b in zip(e['a'], e['b'])]
                e['cost'] = math.dist(node['center'], middle) + math.dist(middle, nodes[e['to']]['center'])
            e['cost'] += settings.get('boundary_cost', 0) * boundary_margin(nodes[e['to']]['center'])
            e['cost'] *= settings.get('terrain_costs', {}).get(str(nodes[e['to']]['terrain']), 1)
            e['cost'] += exposure.get(nodes[e['to']]['quad'], 0)
            if e['kind']:
                e['cost'] += 120  # takeoff/landing effort, not a speed reward
            flat.append(e)
        node['count'] = len(edges[i])
    returns = fork_return_costs(nodes, flat, settings.get('fork_mouths', []))
    reverse = [[] for _ in nodes]
    for i, edge in enumerate(flat): reverse[edge['to']].append(i)
    # Do not repeat the search when a switch cannot affect the cost.
    mode_mask = (2 if any(edge['kind'] == 4 for edge in flat) else 0)
    if any(speeds.get(node['terrain'], 256) < 256 for node in nodes):
        mode_mask |= 1
    # On a sprint the final checkpoint covers the approach *and* the
    # run-out beyond the timing line. Follow the floor through that sector,
    # rather than ending guidance on the first tile bearing its number.
    terminal = set()
    finishes = ends + [cp_count - 1] if open_course else []
    for finish in finishes:
        last = {i for i, n in enumerate(nodes) if n['cp'] == finish and not n['optional']}
        entrance = {e['to'] for e in flat if e['to'] in last and nodes[e['source']]['cp'] < finish}
        if not entrance:
            raise ValueError('No road enters the finish sector')
        travel = {i: 0 for i in entrance}
        queue = [(0, i) for i in entrance]
        heapq.heapify(queue)
        while queue:
            cost, i = heapq.heappop(queue)
            if cost != travel[i]:
                continue
            area = nodes[i]
            for edge in flat[area['first']:area['first'] + area['count']]:
                j = edge['to']
                if edge['kind'] != 0 or j not in last:
                    continue
                step = math.dist(area['center'], nodes[j]['center'])
                if cost + step < travel.get(j, math.inf):
                    travel[j] = cost + step
                    heapq.heappush(queue, (cost + step, j))
        limit = max(travel.values()) - min_edge
        terminal.update(i for i, cost in travel.items() if cost >= limit)
    flows = []
    for mode in range(4):
        if mode & ~mode_mask:
            flows.append(flows[mode & mode_mask])
            continue
        allow_gates, boosted = bool(mode & 2), bool(mode & 1)
        goals = []
        for goal in range(cp_count):
            distance = [math.inf] * len(nodes)
            next_edge = [65535] * len(nodes)
            heap = []
            for i, node in enumerate(nodes):
                if node['cp'] == goal and (goal not in finishes or i in terminal):
                    distance[i] = 0
                    heapq.heappush(heap, (0, i))
            while heap:
                cost, target = heapq.heappop(heap)
                if cost != distance[target]: continue
                for ei in reverse[target]:
                    edge = flat[ei]
                    if edge['kind'] == 1 or (edge['kind'] == 4 and not allow_gates) or (edge['kind'] == 0 and nodes[edge['to']]['optional']): continue
                    source = edge['source']
                    scale = speeds.get(nodes[edge['to']]['terrain'], 256)
                    # Ordinary routes avoid slow ground. A separate candidate
                    # estimates carrying boost/hops; runtime must afford it.
                    terrain_cost = (1.15 if boosted else 6 * 256 / max(1, scale)) if scale < 256 else 1
                    new_cost = cost + edge['cost'] * terrain_cost
                    if returns:
                        new_cost += returns.get(ei, 0)
                    if new_cost < distance[source]:
                        distance[source], next_edge[source] = new_cost, ei
                        heapq.heappush(heap, (new_cost, source))
            goals.append(next_edge)
        flows.append(goals)
    # Keep an explicit optional-jump candidate as well as the cheapest walk.
    # Centre-distance flow costs overprice small triangles on a raised ledge;
    # the runtime judges this candidate by skill, approach and observed danger.
    def approach(kind):
        result, distance = [65535] * len(nodes), [math.inf] * len(nodes)
        heap = []
        for ei, edge in enumerate(flat):
            if edge['kind'] == kind:
                result[edge['source']], distance[edge['source']] = ei, 0
                heapq.heappush(heap, (0, edge['source']))
        while heap:
            cost, target = heapq.heappop(heap)
            if cost != distance[target]: continue
            for ei in reverse[target]:
                edge = flat[ei]
                if edge['kind']: continue
                source, new_cost = edge['source'], cost + edge['cost']
                if new_cost < distance[source]:
                    distance[source], result[source] = new_cost, ei
                    heapq.heappush(heap, (new_cost, source))
        return result
    goals = []
    for start in range(cp_count):
        goal = start
        for _ in range(8):
            if open_course and goal == stop[start]:
                break
            goal = (goal + 1) % cp_count if settings.get('checkpoint_order') == 'sequential' else checkpoints[goal][4]
            if goal >= cp_count:
                raise ValueError(f'Invalid forward checkpoint in sector {start}')
        for rule in settings.get('goal_overrides', []):
            if rule['first'] <= start <= rule['last']:
                goal = rule['goal']
        starts = [i for i, node in enumerate(nodes) if node['cp'] == start]
        nominal_goal = goal
        for _ in range(min(32, cp_count)):
            # Ahead of a split, aim beyond the common exit. A checkpoint on
            # only one branch cannot serve every floor at the same sector.
            if any(node['cp'] == goal for node in nodes) and all(
                all(mode[goal][i] != 65535 or nodes[i]['cp'] == goal for i in starts)
                for mode in flows): break
            if open_course and goal == stop[start]:
                break  # validate_routes will report an unreachable finish.
            goal = (goal + 1) % cp_count if settings.get('checkpoint_order') == 'sequential' else checkpoints[goal][4]
            if goal == start:
                goal = nominal_goal
                break
        else:
            goal = nominal_goal  # Leave broken physical links visible to validation.
        goals.append(goal)
    side_exits = compile_side_exits(nodes, settings.get('side_exits', []))
    if len(nodes) >= 32767 or len(flat) + len(side_exits) >= 32767:
        raise ValueError('Network IDs exceed the signed driver index format')
    network = dict(nodes=nodes, edges=flat, flows=flows, jump_flow=approach(1), ramp_flow=approach(3), quads=quad_count,
                vertices=vertex_count, checkpoints=cp_count, course_distance=course_distance, goals=goals, settings=settings)
    if side_exits:
        network['side_exits'] = side_exits
    if settings.get('recovery_exits'):
        network['recovery_exits'] = compile_recovery_exits(
            data, quad_base, quad_count, vertices, by_quad, settings['recovery_exits'])
    network['route_splits'] = compile_route_splits(network, settings.get('route_splits', []) +
                                                  settings.get('practised_forks', []))
    if settings.get('practised_sectors'):
        network['practised_sectors'] = compile_sectors(network, settings['practised_sectors'], ROAD_ENGINES)
    if settings.get('practised_arcs'):
        network['arcs'] = compile_arcs(network, ROAD_ENGINES)
    if settings.get('manoeuvres'):
        from road_descent import descent_plan
        descent = descent_plan(network)
        if any(descent):
            network['descent'] = descent
        obstacles = list(wall_footprints(data, mesh, vertices, WALL_MARGIN))
        obstacles.extend(solid_scenery(data, mesh))
        network['corner_guide'] = compile_corner_guide(
            network, speeds or terrain_speeds(), obstacles, *corner_features(data, mesh, vertices))
        apply_pace(network, speeds or terrain_speeds(), obstacles, pace or {}, line, fire)
    if settings.get('racing_guide') is not None:
        options = dict(settings['racing_guide'])
        if 'ghost' in options:
            reference = lev.parent.parent/'relic/data.lev'
            positions, provenance = decode_positions(reference.read_bytes()[4:], settings['level'], options['ghost'])
            options['points'], boundaries = select_lap(positions, network, floor_at, options.get('lap', 1))
            provenance.update(source=str(reference), lap=options.get('lap', 1), lap_boundaries=boundaries)
            network['guide_source'] = provenance
        network['guide'] = compile_guide(data, network, options)

    # A post can obstruct part of a valid floor connection. A steering window
    # narrows only the runtime funnel. Apply it after route costs and all
    # guide curves have been computed so a local clearance edit cannot move
    # distant corner samples or invalidate unrelated practice.
    apply_approach_windows(edges, by_quad, settings.get('steering_windows', []))
    return network


ROAD_TECHNIQUES = ('standard', 'sequence', 'sweep', 'charge')
ROAD_ENGINES = ('balanced', 'accel', 'speed', 'turn')
LANDINGS = ('normal', 'carry', 'settle')
EXIT_MODES = ('normal', 'hold', 'gas', 'tap')
CROSSING_MODES = {'fork': ('normal', 'release', 'tap', 'both'), 'step': ('normal', 'lead', 'close'),
                  'descent': ('normal', 'bank', 'protect')}
ENTRY_MODES = ('normal', 'turn', 'apex')
MOMENTUM_MODES = ('normal', 'lead', 'carry', 'roll', 'exit', 'round')
TRAFFIC_RANGES = (1000, 2200, 3600, 4800, 6400, 8400, 10800)
RESERVE_MODES = ('normal', 'coast', 'bank', 'link', 'guard', 'touch')
BOOST_TIMINGS = ('standard', 'restart', 'chain', 'bank', 'bridge')
DEFAULT_TIMINGS = ('standard',) * len(ROAD_ENGINES)


def top_up_masks(record, count):
    """Pack reviewed final drift windows into a byte per checkpoint."""
    windows = record.get('top_up', {})
    if not isinstance(windows, dict) or set(windows) - set(ROAD_ENGINES):
        raise ValueError('Unknown engine in reserve top-up')
    masks = [0] * count
    for name, ranges in windows.items():
        if not isinstance(ranges, list) or not ranges:
            raise ValueError('Expected reserve top-up sections')
        previous = -1
        for span in ranges:
            if (not isinstance(span, list) or len(span) != 2 or
                    any(type(i) is not int for i in span) or not previous < span[0] <= span[1] < count):
                raise ValueError('Expected ordered, disjoint reserve top-up sections')
            for i in range(span[0], span[1]+1):
                masks[i] |= 1 << ROAD_ENGINES.index(name)
            previous = span[1]
    return masks


def apply_budget(network, record):
    modes = record.get('engines', [])
    ticks = record.get('ticks', [])
    if (len(ticks) != network['checkpoints'] or record.get('layout') != pace_layout(network) or
            any(type(t) is not int or not 0 <= t <= 150 for t in ticks)):
        raise ValueError('Invalid reserve forecast or changed course layout')
    rows = record.get('engine_ticks', {})
    if (not isinstance(rows, dict) or set(rows) - set(ROAD_ENGINES) or
            any(not isinstance(row, list) or len(row) != len(ticks) or
                any(type(t) is not int or not 0 <= t <= 150 for t in row)
                for row in rows.values())):
        raise ValueError('Invalid per-engine reserve forecast')
    for field, label in [('air_carry', 'airborne'), ('drop_hop', 'drop hop')]:
        if field in record:
            limits = record[field]
            if (not isinstance(limits, list) or len(limits) != len(ROAD_ENGINES) or
                    any(type(t) is not int or not 0 <= t <= 150 for t in limits)):
                raise ValueError(f'Invalid {label} reserve threshold')
    timings = record.get('timing', DEFAULT_TIMINGS)
    if (not isinstance(timings, (list, tuple)) or len(timings) != len(ROAD_ENGINES) or
            any(m not in BOOST_TIMINGS for m in timings)):
        raise ValueError('Expected a boost timing policy for each engine')
    if (not isinstance(modes, (list, tuple)) or len(modes) != len(ROAD_ENGINES) or
            any(m not in RESERVE_MODES for m in modes)):
        raise ValueError('Expected a reserve strategy for each engine')
    top_up = top_up_masks(record, len(ticks))
    if (any(m != 'normal' for m in modes) or tuple(timings) != DEFAULT_TIMINGS or any(top_up) or
            any(record.get('air_carry', [])) or any(record.get('drop_hop', []))):
        network['reserve_budget'] = record


def pace_layout(network):
    # Reject stale training even when a revised route has the same gate count.
    data = [network['checkpoints'], network['goals'],
            [[p['cp'], p['center'], p['terrain']] for p in network['nodes']],
            network['corner_guide']['points']]
    return hashlib.sha256(json.dumps(data, sort_keys=True, separators=(',',':')).encode()).hexdigest()[:20]


def pace_rows(network, record):
    """Expand a compact itinerary into constant-time lookups."""
    from build_fast_line import LINES, FIRE_PLANS
    n = network['checkpoints']
    starts = record['starts']
    if (record['checkpoints'] != n or not starts or starts[0] != 0 or
            any(type(i) is not int for i in starts) or starts != sorted(set(starts)) or starts[-1] >= n or
            record.get('layout') != pace_layout(network)):
        raise ValueError('Section data belongs to a different route or has invalid gates')
    engines = record['engines']
    if set(engines) != set(ROAD_ENGINES) or any(len(group) != len(starts) for group in engines.values()):
        raise ValueError('Need one joint strategy per section and engine')
    choices = {line+'_'+fire: (line,fire) for line in LINES for fire in FIRE_PLANS}
    rows = []
    for i,(a,b) in enumerate(zip(starts,starts[1:]+[n])):
        try:
            row = [choices[engines[key][i]] for key in ROAD_ENGINES]
        except KeyError as exc:
            raise ValueError('Unknown section strategy') from exc
        rows.extend([row]*(b-a))
    return rows


def momentum_rows(network, record):
    """Expand one steering choice per connected stretch to a bounded gate lookup."""
    n = network['checkpoints']
    starts = record.get('starts', [])
    choices = record.get('engines', {})
    if (not starts or any(type(x) is not int for x in starts) or starts[0] != 0 or starts[-1] >= n
            or starts != sorted(set(starts)) or record.get('layout') != pace_layout(network)
            or record.get('checkpoints') != n or set(choices) != set(ROAD_ENGINES)
            or any(len(row) != len(starts) or any(m not in MOMENTUM_MODES for m in row) for row in choices.values())):
        raise ValueError('Turn sequences must match the route, gates and engine slots')
    rows = []
    for i, (a, b) in enumerate(zip(starts, starts[1:]+[n])):
        rows.extend([[choices[e][i] for e in ROAD_ENGINES]] * (b-a))
    return rows


def crossing_layout(network):
    """A changed branch or step can invalidate training without moving the guide."""
    data = [pace_layout(network), network.get('route_splits', []),
            [[edge[k] for k in ('source', 'to', 'kind', 'a', 'b')] for edge in network['edges']]]
    return hashlib.sha256(json.dumps(data, sort_keys=True, separators=(',', ':')).encode()).hexdigest()[:20]


def crossing_choices(network, record):
    if not isinstance(record, dict) or record.get('layout') != crossing_layout(network):
        raise ValueError('Crossing practice must match the current route')
    result = {}
    for section, modes in record.items():
        if section == 'layout':
            continue
        if (section not in CROSSING_MODES or not isinstance(modes, list) or len(modes) != len(ROAD_ENGINES)
                or any(mode not in CROSSING_MODES[section] for mode in modes)):
            raise ValueError('Crossing plan must match the section and engine slots')
        if section == 'fork' and not network.get('route_splits'):
            raise ValueError('Fork response requires a route split')
        if section == 'descent' and 'descent' not in network:
            raise ValueError('Descent response requires a curved staircase')
        result[section] = modes
    if not result:
        raise ValueError('Empty crossing plan')
    return result


def practice_key(settings):
    # Custom level IDs depend on installation order. The shared -1 export
    # sentinel is not a valid practice key either.
    if settings.get('level') == -1:
        return settings['identity']
    return str(settings['level'])


def approach_plans(network, approaches):
    """Use the identical layout checks and guide for trials and installed lines."""
    from road_arcs import bend_approach
    if (not isinstance(approaches, dict) or approaches.get('layout') != pace_layout(network)
            or not isinstance(approaches.get('bends'), list) or not approaches['bends']):
        raise ValueError('Stale or empty corner approaches')
    return [bend_approach(network, spec) for spec in approaches['bends']]


def apply_pace(network, speeds, obstacles, records, line=None, fire=None):
    """Store only the alternative guides this grid can actually use."""
    from build_fast_line import build_line, LINES, FIRE_PLANS
    settings = network['settings']
    key = practice_key(settings)
    default = ['standard'] * len(ROAD_ENGINES)
    lines = records.get('lines', {}).get(key, default)
    plans = records.get('fire', {}).get(key, default)
    if line:
        lines = [line] * len(default)
        plans = default
    if fire:
        plans = [fire] * len(default)
    for choices, allowed in ((lines, LINES), (plans, FIRE_PLANS)):
        if len(choices) != len(default) or any(k not in allowed for k in choices):
            raise ValueError('Unknown driving option or incomplete engine roster')
    if not (line or fire):
        approaches = records.get('approaches', {}).get(key)
        if approaches is not None:
            # Practise on the guide for this exact layout. As in field_plan,
            # try these short approaches first, retaining the prior fallback.
            aims = approach_plans(network, approaches)
            options = dict(settings, practised_arcs=aims)
            arcs = compile_arcs(dict(network, settings=options), ROAD_ENGINES)
            arcs.extend(network.get('arcs', []))
            if len(arcs) > 255:
                raise ValueError('Combined approaches exceed native arc index')
            network['arcs'] = arcs
        momentum = records.get('momentum', {}).get(key)
        if momentum is not None:
            network['momentum'] = momentum_rows(network, momentum)
            radius = momentum.get('traffic_range', 1000)
            if type(radius) is not int or radius not in TRAFFIC_RANGES:
                raise ValueError('Unknown turn traffic check')
            if radius != 1000:
                network['traffic_range'] = radius
        crossing = records.get('crossings', {}).get(key)
        if crossing is not None:
            network['crossings'] = crossing_choices(network, crossing)
        exit_plan = records.get('exits', {}).get(key)
        if exit_plan is not None:
            modes = exit_plan.get('engines')
            if (exit_plan.get('layout') != pace_layout(network) or not isinstance(modes, list)
                    or len(modes) != len(ROAD_ENGINES) or any(mode not in EXIT_MODES for mode in modes)):
                raise ValueError('Exit plan must match the route and engine slots')
            network['exit_choices'] = modes
        entry = records.get('entry', {}).get(key)
        if entry is not None:
            modes = entry.get('engines', [])
            if (entry.get('layout') != pace_layout(network) or len(modes) != len(ROAD_ENGINES)
                    or any(mode not in ENTRY_MODES for mode in modes)):
                raise ValueError('Corner entry plans must match the route and engine slots')
            network['entry_choices'] = modes
        budget = records.get('reserves', {}).get(key)
        if budget is not None:
            apply_budget(network, budget)
        landing = records.get('landings', {}).get(key)
        if landing is not None:
            if len(landing) != len(ROAD_ENGINES) or any(x not in LANDINGS for x in landing):
                raise ValueError('Expected a landing policy for each engine')
            network['landing_choices'] = landing
    names = set(lines)
    record = records.get('sections', {}).get(key)
    if record and not (line or fire):
        rows = pace_rows(network, record)
        network['section_pace'] = record
        names.update(pair[0] for row in rows for pair in row)
    if names - {'standard'}:
        network['line_choices'] = lines
        for name in sorted(names-{'standard'}):
            curve = build_line(network, speeds, obstacles, name)
            if curve is None:
                raise ValueError(f'Cannot build {name} line on {settings["symbol"]}')
            network['line_'+name] = curve
    if plans != default or key in records.get('fire', {}):
        network['fire_choices'] = plans


def apply_techniques(network, records, forced=None):
    """Keep single-track and catalogue exports in the same engine order."""
    plan = records.get(practice_key(network['settings']), {})
    tactics = [forced or plan.get(engine, 'standard') for engine in ROAD_ENGINES]
    if any(t not in ROAD_TECHNIQUES for t in tactics):
        raise ValueError('Invalid driving practice data')
    network['techniques'] = tactics
    network.pop('early_crest', None)
    early = plan.get('early_crest', [])
    if not isinstance(early, list) or any(e not in ROAD_ENGINES for e in early) or len(set(early)) != len(early):
        raise ValueError('early_crest expects distinct engine names')
    if early and not forced:
        network['early_crest'] = [e in early for e in ROAD_ENGINES]
    network.pop('carry_ramps', None)
    carry = plan.get('carry_ramps', False)
    if type(carry) is not bool:
        raise ValueError('carry_ramps must be true or false')
    if carry and not forced:
        network['carry_ramps'] = True
    network.pop('sight', None)
    if 'sight' in plan and not forced:
        sight = plan['sight']
        if (not isinstance(sight, list) or len(sight) != len(ROAD_ENGINES)
                or any(type(v) is not int or abs(v) > 60 for v in sight)):
            raise ValueError('Expected one steering distance adjustment per engine in -60..60')
        if any(sight):
            network['sight'] = sight


def apply_sequences(network, archive, forced=None):
    """Attach one validated plan for this circuit, or fall back on a new layout."""
    from learn_sequences import ACTIONS, matrix
    count = network['checkpoints']
    network.pop('sequences', None)
    record = archive.get(practice_key(network['settings']))
    if forced:
        record = {'checkpoints': count, 'starts': [0],
                  'engines': {name: [forced] for name in ROAD_ENGINES}}
    if record:
        if record['checkpoints'] != count:
            raise ValueError('Practice data belongs to a different checkpoint layout')
        rows = matrix(record)
        if any(any(row) for row in rows):
            network['sequences'] = record


def sequence_header(network, symbol):
    from learn_sequences import ACTIONS, matrix
    if 'sequences' not in network:
        return []
    rows = matrix(network['sequences'])
    # Names keep the generated data independent of C enum numbering. The
    # unused custom engine slot is implicitly zero until it has practice.
    return ([f'static const u8 {symbol}_sequences[][NUM_CLASSES] = {{']
            + ['    {' + ','.join('SEQ_'+ACTIONS[t].upper() for t in row) + '},'
               for row in rows] + ['};'])


def write_header(network, path):
    # Append the optional gates beyond the ordinary adjacency ranges.
    # Keep all existing portal and flow indices stable.
    side_exits = network.get('side_exits', [])
    nodes, edges = network['nodes'], network['edges'] + side_exits
    settings = network['settings']
    symbol = 's_road_' + settings['symbol']
    if not settings['symbol'].isidentifier():
        raise ValueError('Invalid C network symbol')
    def vec(p): return '{' + ','.join(map(str, p)) + '}'
    lines = ['/* Generated by scripts/roads/build_road_network.py. Do not hand edit. */',
             f'static const VehAIRoadArea {symbol}_areas[] = {{']
    for n in nodes:
        lines.append('{' + f'{n["quad"]},{n["cp"]},{n["first"]},{n["count"]},' + vec(n['center']) + ',{' + ','.join(vec(p) for p in n['points']) + '},' + str(int(n['optional'])) + ',' + str(n['terrain']) + ',' + str(n['source_cp']) + '},')
    lines += ['};', f'static const VehAIRoadEdge {symbol}_edges[] = {{']
    for e in edges:
        alignment = ',' + ','.join(map(str, e['alignment'])) if 'alignment' in e else ''
        if 'drop_turn' in e or 'late_drop_turn' in e or 'drop_preview' in e:
            alignment = f',0,0,{e.get("drop_turn",0)},{e.get("late_drop_turn",0)}'
            if 'drop_preview' in e:
                alignment += f',{e["drop_preview"]}'
        if 'drop_run_in' in e:
            alignment += f',.runInMask={e["drop_run_in"]}'
        lines.append('{' + f'{e["to"]},{e["kind"]},{e["source"]},' + vec(e['a']) + ',' + vec(e['b']) + ',' + f'{e.get("width",0)},{e["margin_a"]},{e["margin_b"]},{e.get("min_speed",0)},{e.get("runup",0)},{e.get("launch_window",500)}' + ',' + vec(e.get('launch',(0,0,0))) + ',' + str(int(e.get('launch_at_gate',False))) + alignment + '},')
    # A high-density floor often has no gates and no slow surface.
    # Keep the complete schema in JSON, but emit identical planes once.
    planes = network['flows']
    if settings.get('tile_edge') and planes[:2] == planes[2:]:
        planes = planes[:2]
        if planes[0] == planes[1]:
            planes = planes[:1]
    lines += ['};', f'static const u16 {symbol}_flow[{len(planes)}][{network["checkpoints"]}][{len(nodes)}] = {{']
    for mode in planes:
        lines.append('{')
        for goal in mode: lines.append('{' + ','.join(map(str, goal)) + '},')
        lines.append('},')
    lines += ['};']
    for name,key in [('jump','jump_flow'),('ramp','ramp_flow'),('goals','goals')]:
        lines += [f'static const u16 {symbol}_{name}[] = {{' + ','.join(map(str, network[key])) + '};']
    lines += [f'static const u8 {symbol}_distance[{network["checkpoints"]}][{network["checkpoints"]}] = {{']
    lines += ['{' + ','.join(map(str, row)) + '},' for row in network['course_distance']]
    gate = next((edge for edge in edges if edge['kind'] == 4), None)
    anchor = [round((a+b)/2) for a,b in zip(gate['a'],gate['b'])] if gate else [0,0,0]
    lines += ['};']
    extra_jumps = settings.get('extra_jump_sectors', [])
    if any(len(w) != 2 or not 0 <= w[0] <= w[1] < network['checkpoints'] for w in extra_jumps):
        raise ValueError('Shortcut sector windows must be ordered, valid checkpoint pairs')
    lines += [f'static const u16 {symbol}_extraJumps[][2] = {{' + ','.join('{' + ','.join(map(str,w)) + '}' for w in extra_jumps) + '};'] if extra_jumps else []
    def write_curve(key, suffix):
        curve = network.get(key)
        if not curve:
            return 'NULL', 'NULL', 0
        name = f'{symbol}_{suffix}'
        lines.append(f'static const VehAIRacingPoint {name}[] = {{')
        for p in curve['points']:
            stay = ',true' if p.get('stay_down') else ''
            lines.append('{' + vec(p['pos']) + ',' + str(p['cp']) + ',' + str(int(p['valid'])) + stay + '},')
        lines.extend(['};', f'static const u16 {name}Anchors[] = {{' + ','.join(map(str,curve['anchors'])) + '};'])
        return name, name+'Anchors', len(curve['points'])

    guide, anchors, sample_count = write_curve('guide', 'guide')
    corners, corner_anchors, corner_count = write_curve('corner_guide', 'corners')
    line_headers = []
    needed = set()
    if 'section_pace' in network:
        rows = pace_rows(network,network['section_pace'])
        lines.append(f'static const VehAIRoadPace {symbol}_sections[][NUM_CLASSES] = {{')
        for row in rows:
            needed.update(line for line,_ in row)
            lines.append('    {' + ','.join('{LINE_'+line.upper()+',FIRE_'+fire.upper()+'}' for line,fire in row) + '},')
        lines.append('};')
        line_headers.append(f' .sections = {symbol}_sections,')
    if 'landing_choices' in network:
        line_headers.append(' .landingByEngine = {' + ','.join('LANDING_'+t.upper() for t in network['landing_choices']) + '},')
    if 'fire_choices' in network:
        line_headers.append(' .fireByEngine = {' + ','.join('FIRE_'+t.upper() for t in network['fire_choices']) + '},')
    if 'line_choices' in network:
        names = network['line_choices']
        line_headers.append(' .lineByEngine = {' + ','.join('LINE_'+t.upper() for t in names) + '},')
        for t in sorted((set(names) | needed)-{'standard'}):
            points, ids, size = write_curve('line_'+t, 'lane_'+t)
            line_headers.append(f' .lines[LINE_{t.upper()}] = {{{points}, {ids}, {size}, ROAD_CORNER_REJOIN}},')
    corner_data = network.get('corner_guide') or {}
    turns = corner_data.get('hairpins', [])
    staggered = any(p.get('stay_down') for p in corner_data.get('points', []))
    if turns:
        lines += [f'static const VehAIRoadHairpin {symbol}_turns[] = {{' +
                  ','.join('{' + str(i) + ',' + str(a) + '}' for i,a in turns) + '};']
    splits = network.get('route_splits', [])
    for index, split in enumerate(splits):
        lines += [f'static const u16 {symbol}_splitEntries{index}[] = {{' + ','.join(map(str, split['entries'])) + '};']
    if splits:
        lines += [f'static const VehAIRoadSplit {symbol}_splits[] = {{']
        for index, split in enumerate(splits):
            lines += ['{' + f'{symbol}_splitEntries{index},{len(split["entries"])},' + '{' + ','.join(map(str, split['joins'])) + '},' +
                      '{' + ','.join(map(str, split['gates'])) + '},{' + ','.join(map(str, split['costs'])) + '},' +
                      str(split.get('preferred', 0)) + '},']
        lines += ['};']
    if network.get('early_crest'):
        line_headers.append(' .earlyCrest = {' + ','.join('true' if e else 'false' for e in network['early_crest']) + '},')
    if network.get('carry_ramps'):
        line_headers.append(' .carryRamps = true,')
    if network.get('sight'):
        line_headers.append(' .sight = {' + ','.join(map(str, network['sight'])) + '},')
    if len(planes) < 4:
        line_headers.append(f' .flowPlanes = {len(planes)},')
    lines += sequence_header(network, symbol)
    if 'reserve_budget' in network:
        reserve = network['reserve_budget']
        lines.append(f'static const u8 {symbol}_reserveTicks[] = {{' + ','.join(map(str,reserve['ticks'])) + '};')
        modes = ['RESERVE_'+m.upper() if m!='normal' else 'RESERVE_DEFAULT' for m in reserve['engines']]
        line_headers.insert(0, f' .reserveTicks = {symbol}_reserveTicks, .reserveMode = {{' + ','.join(modes) + '},')
        # The pooled table stays valid for older layouts and under-sampled engines.
        pointers = []
        if reserve.get('top_up'):
            masks = top_up_masks(reserve, network['checkpoints'])
            lines.append(f'static const u8 {symbol}_topUp[] = {{' + ','.join(map(str, masks)) + '};')
            line_headers.insert(0, f' .topUpMask = {symbol}_topUp,')
        for key, member in [('air_carry', 'airCarry'), ('drop_hop', 'dropHop')]:
            limits = reserve.get(key, [])
            if any(limits):
                line_headers.insert(0, ' .' + member + ' = {' + ','.join(map(str, limits)) + '},')
        timings = reserve.get('timing', DEFAULT_TIMINGS)
        if tuple(timings) != DEFAULT_TIMINGS:
            names = ','.join('BOOST_TIMING_' + timing.upper() for timing in timings)
            line_headers.insert(0, ' .boostTiming = {' + names + '},')
        for name, mode, timing in zip(ROAD_ENGINES, reserve['engines'], timings):
            row = reserve.get('engine_ticks', {}).get(name)
            if row is None or row == reserve['ticks'] or (mode == 'normal' and timing == 'standard'):
                pointers.append('NULL')
                continue
            table = f'{symbol}_reserve_{name}'
            lines.append(f'static const u8 {table}[] = {{' + ','.join(map(str, row)) + '};')
            pointers.append(table)
        if any(name != 'NULL' for name in pointers):
            line_headers.insert(0, ' .engineReserveTicks = {' + ','.join(pointers) + '},')
    if 'momentum' in network:
        lines.append(f'static const u8 {symbol}_momentum[][NUM_CLASSES] = {{')
        for row in network['momentum']:
            lines.append('{' + ','.join('MOMENTUM_'+m.upper() for m in row) + '},')
        lines.append('};')
        line_headers.insert(0, f' .momentum = {symbol}_momentum,')
        if 'traffic_range' in network:
            line_headers.insert(0, f" .trafficRange = {network['traffic_range']},")
    if 'exit_choices' in network:
        modes = ['AI_EXIT_'+mode.upper() for mode in network['exit_choices']]
        line_headers.insert(0, ' .exitMode = {' + ','.join(modes) + '},')
    if 'entry_choices' in network:
        modes = ['ENTRY_'+mode.upper() for mode in network['entry_choices']]
        line_headers.insert(0, ' .entryMode = {' + ','.join(modes) + '},')
    if 'descent' in network.get('crossings', {}):
        from road_descent import DESCRIPTIONS
        row = ','.join('STAIR_' + DESCRIPTIONS[phase] for phase in network['descent'])
        lines.append(f'static const u8 {symbol}_descent[] = {{{row}}};')
        line_headers.insert(0, f' .descent = {symbol}_descent,')
    for section in reversed(CROSSING_MODES):
        if section in network.get('crossings', {}):
            modes = [f'AI_{section.upper()}_{mode.upper()}' for mode in network['crossings'][section]]
            line_headers.insert(0, f' .{section}Mode = {{' + ','.join(modes) + '},')
    cues = [(i, cue) for i, edge in enumerate(edges)
            for cue in ([edge['jump_cue']] if 'jump_cue' in edge else edge.get('jump_cues', []))]
    if cues:
        lines.append(f'static const VehAIRoadJumpCue {symbol}_jump_cues[] = {{')
        for i, cue in cues:
            params = ('coast_ticks', 'exit_ticks', 'hang_time', 'precision', 'lane')
            count = max((n+1 for n,k in enumerate(params) if k in cue), default=0)
            suffix = ''.join(','+str(int(cue.get(k,0))) for k in params[:count])
            lines.append('{' + f'{i},{cue["min_speed"]},{cue["engines"]},' + vec(cue['takeoff']) + suffix + '},')
        lines.append('};')
        line_headers.append(f' .jumpCues = {symbol}_jump_cues, .jumpCueCount = {len(cues)},')
    if sectors := network.get('practised_sectors'):
        lines.append(f'static const VehAISectorCue {symbol}_sectors[] = {{')
        lines.extend(' {' + ', '.join(map(str, row)) + '},' for row in sectors)
        lines.append('};')
        line_headers.append(f' .sectors = {symbol}_sectors, .sectorCount = {len(sectors)},')
    if returns := network.get('recovery_exits'):
        lines.append(f'static const VehAIRoadReturn {symbol}_returns[] = {{')
        for item in returns:
            lines.append(' {' + f'{item["quad"]},{item["area"]},{item["middle"]},' + vec(item['mouth']) + ',' + str(int(item['step'])) + '},')
        lines.append('};')
        line_headers.append(f' .returns = {symbol}_returns, .returnCount = {len(returns)},')
    emit_arcs(network.get('arcs', []), symbol, lines, line_headers)
    lines += [f'static const VehAIRoadNetwork {symbol} = {{', *line_headers,
              f' .sequences = {symbol}_sequences,' if 'sequences' in network else ' .sequences = NULL,',
              ' .technique = {' + ','.join('ROAD_'+t.upper() for t in network.get('techniques',[])) + '},' if network.get('techniques') else ' .technique = {0},',
              f' .sideExitCount = {len(side_exits)},',
              f' .splits = {symbol+"_splits" if splits else "NULL"}, .splitCount = {len(splits)},',
              f' .guide = {guide}, .guideAnchors = {anchors}, .guideCount = {sample_count},',
              f' .cornerGuide = {corners}, .cornerAnchors = {corner_anchors}, .cornerCount = {corner_count},',
              f' .hairpins = {symbol+"_turns" if turns else "NULL"}, .hairpinCount = {len(turns)}, .staggered = {int(staggered)},',
              f' .level = {settings["level"]}, .numAreas = {len(nodes)}, .numEdges = {len(edges)},',
              f' .quadCount = {network["quads"]}, .vertexCount = {network["vertices"]}, .checkpointCount = {network["checkpoints"]},',
              f' .areas = {symbol}_areas, .edges = {symbol}_edges, .flow = &{symbol}_flow[0][0][0],',
              f' .jumpApproach = {symbol}_jump, .rampApproach = {symbol}_ramp, .goals = {symbol}_goals, .distance = &{symbol}_distance[0][0],',
              f' .jumpFirst = {settings.get("jump_sectors",[-1,-1])[0]}, .jumpLast = {settings.get("jump_sectors",[-1,-1])[1]},',
              f' .extraJumps = {symbol+"_extraJumps" if extra_jumps else "NULL"}, .extraJumpCount = {len(extra_jumps)},',
              f' .rampFirst = {settings.get("ramp_sectors",[-1,-1])[0]}, .rampLast = {settings.get("ramp_sectors",[-1,-1])[1]},',
              f' .gate = {settings.get("gate",0)}, .terrainAware = {int(settings.get("terrain_aware",False))}, .manoeuvres = {int(settings.get("manoeuvres",False))}, .gateAnchor = {vec(anchor)}', '};']
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text('\n'.join(lines) + '\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('lev', type=Path)
    parser.add_argument('settings', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    pace = args.settings.parent / 'pace.json'
    network = compile_network(args.lev, json.loads(args.settings.read_text()),
                              json.loads(pace.read_text()) if pace.is_file() else {})
    records = args.settings.parent / 'techniques.json'
    apply_techniques(network, json.loads(records.read_text()) if records.is_file() else {})
    segments = args.settings.parent / 'sequences.json'
    apply_sequences(network, json.loads(segments.read_text()) if segments.is_file() else {})
    write_header(network, args.output)
    args.output.with_suffix('.json').write_text(json.dumps(network))
    print(f'{len(network["nodes"])} areas, {len(network["edges"])} directed portals; {args.output.stat().st_size} source bytes')
