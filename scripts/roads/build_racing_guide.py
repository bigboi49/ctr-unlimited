"""Prepare a preferred curve from authored points or a cleaned retail NAV route.

The road graph still owns route legality. Unsupported recording sections are
broken, never smoothed across missing ground. Runtime can fall back to the graph.
"""
import math
import struct


def floor_at(nodes, point, max_height=260):
    best = None
    for index, area in enumerate(nodes):
        if area['optional']:
            continue
        a = area['points'][0]
        for j in (1, 2):
            b, c = area['points'][j:j+2]
            cross = lambda p, q, r: (q[0]-p[0])*(r[2]-p[2])-(q[2]-p[2])*(r[0]-p[0])
            denominator = cross(a, b, c)
            if abs(denominator) < 1:
                continue
            u, v = cross(point, b, c)/denominator, cross(a, point, c)/denominator
            if min(u, v, 1-u-v) < -0.001:
                continue
            height = u*a[1]+v*b[1]+(1-u-v)*c[1]
            difference = abs(height-point[1])
            if difference <= max_height and (best is None or difference < best[0]):
                best = (difference, index, height)
    return best


def compile_guide(data, network, options):
    nodes = network['nodes']
    if 'points' in options:
        if len(options['points']) < 3 or any(len(p) != 3 or not all(math.isfinite(v) and -32768 <= v <= 32767 for v in p) for p in options['points']):
            raise ValueError('A racing guide needs at least three XYZ points in signed 16-bit level coordinates')
        raw = [(p, True) for p in options['points']]
    else:
        if options.get('nav_path', 0) not in (0, 1, 2):
            raise ValueError('Retail NAV path must be 0, 1 or 2')
        table = struct.unpack_from('<I', data, 0x188)[0]
        route = struct.unpack_from('<I', data, table+4*options.get('nav_path', 0))[0]
        count = struct.unpack_from('<h', data, route+2)[0]
        if count < 3 or count > 20000:
            raise ValueError('Invalid racing guide NAV source')
        raw = []
        for i in range(count):
            offset = route+0x4c+i*20
            point = struct.unpack_from('<3h', data, offset)
            flags = struct.unpack_from('<H', data, offset+14)[0]
            raw.append((point, not flags & 0x4200))
    # Keep a uniform maximum spacing, including abrupt bends in the recording.
    points = []
    spacing = options.get('spacing', 180)
    if not 80 <= spacing <= 300:
        raise ValueError('Guide spacing must be 80..300 world units')
    for i, (a, valid) in enumerate(raw):
        b, next_valid = raw[(i+1) % len(raw)]
        length = math.dist(a, b)
        steps = max(1, math.ceil(length/spacing)) if length < 1500 else 1
        for step in range(steps):
            p = [a[k]+(b[k]-a[k])*step/steps for k in range(3)]
            support = floor_at(nodes, p)
            ok = valid and next_valid and length < 1500 and support is not None
            points.append({'pos': [round(p[0]), round(support[2]) if support else round(p[1]), round(p[2])],
                           'cp': nodes[support[1]]['cp'] if support else 255, 'valid': ok})
    # Decimate dense recordings without discarding corners or break markers.
    compact = []
    for p in points:
        if not compact or p['valid'] != compact[-1]['valid'] or p['cp'] != compact[-1]['cp'] or math.dist(p['pos'], compact[-1]['pos']) >= spacing*.65:
            compact.append(p)
    points = compact
    if len(points) < 3 or len(points) >= 65535:
        raise ValueError('Racing guide must contain 3..65534 samples')
    for _ in range(3):
        moved = []
        for i, p in enumerate(points):
            before, after = points[i-1], points[(i+1) % len(points)]
            proposal = [(before['pos'][k]+2*p['pos'][k]+after['pos'][k])/4 for k in range(3)]
            support = floor_at(nodes, proposal, 120) if before['valid'] and p['valid'] and after['valid'] else None
            moved.append(dict(p, pos=[round(proposal[0]),round(support[2]),round(proposal[2])]) if support else p)
        points = moved
    for i, p in enumerate(points):
        q = points[(i+1) % len(points)]
        if not p['valid'] or not q['valid'] or math.dist(p['pos'],q['pos']) > 600:
            p['valid'] = False
            continue
        for t in (.25,.5,.75):
            probe = [p['pos'][k]+(q['pos'][k]-p['pos'][k])*t for k in range(3)]
            if floor_at(nodes, probe, 100) is None:
                p['valid'] = False
                break
    anchors = []
    for node in nodes:
        candidates = [(math.dist(node['center'], p['pos']),i) for i,p in enumerate(points)
                      if p['valid'] and p['cp'] == node['cp'] and abs(p['pos'][1]-node['center'][1]) < 260]
        anchors.append(min(candidates)[1] if candidates else 65535)
    return {'points':points,'anchors':anchors}
