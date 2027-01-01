"""Compile reviewed approaches for consecutive corners and jumps.

Aims are level coordinates, never time or controller samples. The live plan
projects the kart onto a short polyline and uses the road planner's current
steering distance. Hop leads are distances before an aim, in level units.
"""
import math
import struct

from build_racing_guide import floor_at


AIR_TURNS = {'none': 'AI_AIR_NONE', 'early': 'AI_AIR_EARLY',
             'tight': 'AI_AIR_TIGHT', 'switchback': 'AI_AIR_SWITCHBACK'}


def _number(value, low, high, field):
    if type(value) is not int or not low <= value <= high:
        raise ValueError(f'Invalid {field} {value}, expected {low}..{high}')
    return value


def _position(coords):
    if not isinstance(coords, list) or len(coords) != 3:
        raise ValueError('A corner aim requires x, y and z')
    return [_number(v, -32768, 32767, 'coordinate') for v in coords]


def _pairs(values, size, low, high, field):
    pairs = {}
    for index, value in values:
        _number(index, 0, size-1, 'aim index')
        if index in pairs:
            raise ValueError(f'Duplicate {field} at aim {index}')
        pairs[index] = _number(value, low, high, field)
    return pairs


def _native(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


def _matches_branch(network, first, last, gate):
    # A pilot can line up a little after picking the fork. Follow the same
    # directed floor edges as the chooser, never a numeric checkpoint range
    # from the entry to the gate (branch numbers can be disjoint).
    nodes = network['nodes']
    for split in network.get('route_splits', []):
        if gate not in split['gates']:
            continue
        for start, area in enumerate(nodes):
            if area['cp'] not in split['entries']:
                continue
            for mode in network['flows']:
                node = start
                seen = set()
                while node not in seen:
                    seen.add(node)
                    cp = nodes[node]['cp']
                    if first <= cp <= last:
                        return True
                    if cp == gate:
                        break
                    edge = mode[gate][node]
                    if edge == 65535:
                        break
                    node = network['edges'][edge]['to']
    return False


def _profiles(specs):
    """Share the same spatial route between engine-specific approaches."""
    for spec in specs:
        if 'variants' not in spec:
            yield spec
            continue
        shared = dict(spec)
        choices = shared.pop('variants')
        if not choices or 'engines' in shared:
            raise ValueError('Specify engines on each approach variant')
        seen = set()
        for choice in choices:
            keys = {'engines', 'sight', 'hops', 'speed', 'reserves', 'narrow', 'release', 'air_turn', 'charge', 'linked_hops', 'entry'}
            if set(choice) - keys or not choice.get('engines') or seen.intersection(choice['engines']):
                raise ValueError('Invalid or overlapping approach variants')
            seen.update(choice['engines'])
            yield {**shared, **choice}


def jump_cue(link, engines):
    """A second aim on the same lip, with the same landing and collision."""
    if 'jump_cues' in link:
        specs = link['jump_cues']
        if 'jump_cue' in link or not isinstance(specs, list) or not 1 <= len(specs) <= len(engines):
            raise ValueError('Expected a single cue or a list of separate engine cues')
        cues = [_compile_cue(link, spec, engines) for spec in specs]
        used = 0
        for cue in cues:
            if cue['engines'] & used:
                raise ValueError('One cue per engine per jump')
            used |= cue['engines']
        return {'jump_cues': cues}
    if 'jump_cue' not in link:
        return {}
    return {'jump_cue': _compile_cue(link, link['jump_cue'], engines)}


def _compile_cue(link, cue, engines):
    if not isinstance(cue, dict):
        raise ValueError('A launch cue must be a mapping')
    if link['kind'] in (2, 3):
        if not link.get('width') or set(cue) - {'lane'} != {'engines', 'precision'}:
            raise ValueError('Only a lane preference is allowed on a surveyed ramp or drop')
        cue = dict(cue, takeoff=list(link['takeoff']), min_speed=link.get('min_speed', 9600))
    else:
        options = {'coast_ticks', 'exit_ticks', 'hang_time', 'precision', 'lane'}
        if link['kind'] != 1 or set(cue) - options != {'engines', 'takeoff', 'min_speed'}:
            raise ValueError('A jump cue needs engines, takeoff and min_speed on a jump')
    names = cue['engines']
    if (not isinstance(names, list) or not names or any(e not in engines for e in names)
            or len(names) != len(set(names))):
        raise ValueError('Expected distinct engine types for the jump cue')
    point = _position(cue['takeoff'])
    if (point[1] != link['takeoff'][1] or math.dist(point, link['takeoff']) > 128
            or (point[0], point[2]) == (link['landing'][0], link['landing'][2])):
        raise ValueError('Keep the alternate takeoff on the same lip')
    result = dict(takeoff=point, engines=sum(1 << engines.index(e) for e in names),
                  min_speed=_number(cue['min_speed'], 1, 32767, 'minimum speed'))
    if 'coast_ticks' in cue:
        result['coast_ticks'] = _number(cue['coast_ticks'], 1, 18, 'downhill approach coast ticks')
    if 'exit_ticks' in cue:
        result['exit_ticks'] = _number(cue['exit_ticks'], 1, 12, 'landing steering preview')
    if 'hang_time' in cue:
        if type(cue['hang_time']) is not bool:
            raise ValueError('hang_time must be a boolean')
        result['hang_time'] = cue['hang_time']
    if 'lane' in cue and 'precision' not in cue:
        raise ValueError('A preferred lane needs an aim precision')
    if 'precision' in cue:
        result['precision'] = _number(cue['precision'], 1, 100, 'aim precision')
        result['lane'] = _number(cue.get('lane', 0), -100, 100, 'aim within the jump lane')
    return result


def launch_tolerance(link):
    """Optional trained alignment envelope for a reviewed takeoff gate."""
    if 'alignment' not in link:
        return {}
    pair = link['alignment']
    if (link['kind'] != 1 or not link.get('launch_at_gate') or
            not isinstance(pair, list) or len(pair) != 2):
        raise ValueError('Launch alignment needs a gate jump and [lateral, heading] limits')
    return {'alignment': [_number(pair[0], 1, 255, 'launch offset'),
                          _number(pair[1], 1, 512, 'launch heading')]}


def drop_turn(link, engines):
    """Compile independent approach and exit preferences for reviewed drops."""
    result = {}
    for phase in ('drop_turn', 'late_drop_turn', 'drop_preview', 'drop_run_in'):
        if phase not in link:
            continue
        selected = link[phase]
        height = link['takeoff'][1] - link['landing'][1]
        if phase == 'drop_run_in':
            span = math.dist(link['takeoff'][::2], link['landing'][::2])
            if height <= 190 or height <= span / 2 or link.get('launch_at_gate'):
                raise ValueError('An angled run-in needs a steep drop without a fixed launch')
        elif height <= 640:
            raise ValueError('Exit preview and air turns require a high drop')
        if (link['kind'] != 2 or
                not isinstance(selected, list) or not selected or len(engines) > 8 or
                any(e not in engines for e in selected) or len(selected) != len(set(selected))):
            raise ValueError('Specify engine names for a practised drop')
        result[phase] = sum(1 << engines.index(e) for e in selected)
    if result.get('drop_run_in', 0) & result.get('drop_preview', 0):
        raise ValueError('An engine cannot approach the lip and aim beyond it at the same time')
    if result.get('drop_turn', 0) & result.get('late_drop_turn', 0):
        raise ValueError('Each engine must use only one drop turn strategy')
    return result


def _charge(plan, points, release):
    """A section of road where a driver can budget drift boosts before a constraint."""
    charge = plan['charge']
    keys = {'begin', 'end', 'target', 'sweep', 'carry'}
    if not isinstance(charge, dict) or set(charge) - keys:
        raise ValueError('Invalid charge settings')
    begin = _number(charge.get('begin'), 0, release-1, 'charge start')
    end = _number(charge.get('end'), begin+1, release, 'charge end')
    target = _number(charge.get('target'), 32, 12000, 'charge target')
    sweep = charge.get('sweep', False)
    if type(sweep) is not bool or plan.get('air_turn', 'none') != 'none':
        raise ValueError('A charge section owns its own turn decisions')
    direction = 0
    if sweep:
        # Unwrap successive road tangents. A spiral can turn more than 180°.
        angles = [math.atan2(q[0]-p[0], q[2]-p[2])
                  for p, q in zip(points[begin:end], points[begin+1:end+1])]
        turns = [math.remainder(b-a, math.tau) for a, b in zip(angles, angles[1:])]
        total = sum(turns)
        if abs(total) < math.pi/5 or abs(total) < .6*sum(map(abs, turns)):
            raise ValueError('A charge sweep needs one dominant bend direction')
        direction = 1 if total > 0 else -1
    values = (begin, end, target, direction)
    if 'carry' in charge:
        carry = charge['carry']
        if not isinstance(carry, list) or len(carry) != 2:
            raise ValueError('Charge carry needs [minimum reserves, maximum steering demand]')
        values += (_number(carry[0], 32, 12000, 'minimum carry reserves'),
                   _number(carry[1], 1, 1024, 'maximum carry angle'))
    return values


def _entry(plan, speed, bank):
    """Only apply a learned line inside the envelope that was practised."""
    limits = plan['entry']
    if not limits or not isinstance(limits, dict) or set(limits) - {'offset', 'heading', 'max_speed', 'max_reserves'}:
        raise ValueError('Invalid learned entry envelope')
    values = []
    for name, low, high in [('offset', -32768, 32767), ('heading', -2048, 2047)]:
        pair = limits.get(name, [low, high])
        if not isinstance(pair, list) or len(pair) != 2:
            raise ValueError(f'Invalid entry {name}')
        lo = _number(pair[0], low, high, f'minimum {name}')
        values += [lo, _number(pair[1], lo, high, f'maximum {name}')]
    return (*values, _number(limits.get('max_speed', 65535), speed, 65535, 'maximum speed'),
            _number(limits.get('max_reserves', 65535), bank, 65535, 'maximum reserves'))


def _jump_edge(network, plan, path, release, hops):
    """Tie a rehearsed flight to an admitted optional jump, never a course skip."""
    jump = plan['jump']
    if (not plan.get('shortcut') or not plan.get('narrow') or not hops or
            not isinstance(jump, list) or len(jump) != 2 or any(type(n) is not int for n in jump)):
        raise ValueError('A rehearsed flight needs a narrow shortcut, hop and two quads')
    nodes = network['nodes']
    for i, edge in enumerate(network['edges']):
        if (edge['kind'] == 1 and nodes[edge['source']]['quad'] == jump[0] and
                nodes[edge['to']]['quad'] == jump[1]):
            gate = min(hops, key=lambda j: math.dist(path[j][0], edge['a']))
            if (math.dist(path[gate][0], edge['a']) > 520 or
                    not any(math.dist(p[0], edge['b']) < 960 for p in path[gate+1:release+1])):
                raise ValueError('The flight must span its declared takeoff and landing')
            return i + 1
    raise ValueError('No admitted road jump matches this flight')


def compile_sectors(network, specs, engines):
    """Encode short engine-specific steering and boost preferences for the same driver."""
    if not isinstance(specs, list) or len(specs) > 256:
        raise ValueError('Expected a list of up to 256 sector preferences')
    out = []
    occupied = set()
    for spec in specs:
        if not isinstance(spec, dict) or set(spec) - {
                'first', 'last', 'max_bank', 'engines', 'tap', 'retry', 'crest', 'sight'}:
            raise ValueError('Invalid sector setting')
        selected = spec.get('engines', list(engines))
        if (not isinstance(selected, list) or not selected or
                any(name not in engines for name in selected) or len(selected) != len(set(selected))):
            raise ValueError('Invalid sector engine list')
        mask = sum(1 << engines.index(name) for name in selected)
        row = [spec.get('first'), spec.get('last'), spec.get('max_bank', 0), mask,
               spec.get('tap', 0), spec.get('retry', 0), spec.get('crest', 0), spec.get('sight', 0)]
        first, last, bank, _, tap, retry, crest, sight = row
        if (not all(type(x) is int for x in row) or
                not 0 <= first <= last < network['checkpoints'] or not 0 <= bank <= 65535 or
                not 0 <= tap <= 15 or retry not in (0, 6, 9, 12) or crest not in (0, 1, 2) or
                not -32 <= sight <= 30 or not any(row[4:])):
            raise ValueError('Sector preference out of range')
        for name in selected:
            for cp in range(first, last + 1):
                if (name, cp) in occupied:
                    raise ValueError(f'Overlapping sector preferences at {name} checkpoint {cp}')
                occupied.add((name, cp))
        out.append(row)
    return out


def _exit_corridor(network, quads):
    """Convert a chain of adjacent floor tiles into ordinary practice aims.

    Use the shared portals so a late bend can be planned through its exit,
    without depending on raw world coordinates or crossing an unmarked gap.
    """
    if not isinstance(quads, list) or not 4 <= len(quads) <= 55 or any(type(q) is not int for q in quads):
        raise ValueError('A corner corridor requires 4 to 55 floor quads')
    areas = network['nodes']
    lookup = {area['quad']: i for i, area in enumerate(areas) if not area['optional']}
    if len(set(quads)) != len(quads) or any(q not in lookup for q in quads):
        raise ValueError('Use distinct admitted floors for a corner corridor')
    points = [list(areas[lookup[quads[0]]]['center'])]
    for start, end in zip(quads, quads[1:]):
        a = areas[lookup[start]]
        outgoing = network['edges'][a['first']:a['first'] + a['count']]
        options = [e for e in outgoing if e['kind'] == 0 and e['to'] == lookup[end]]
        if not options:
            raise ValueError(f'No continuous pavement between quads {start} and {end}')
        edge = max(options, key=lambda e: math.dist(e['a'], e['b']))
        points.append([round((x + y) / 2) for x, y in zip(edge['a'], edge['b'])])
    points.append(list(areas[lookup[quads[-1]]]['center']))
    return points


BEND_MODES = ('commit', 'steer', 'drift', 'sweep')


def bend_approach(network, spec):
    """Draft a spatial approach from the same sampled guide used by live AI.

    The entry opens on the outside of the turn. Adjacent opposite bends
    contribute to the same offset so the exit sets up the following bend.
    Screen the result with field_plan before putting it in a practice record.
    """
    allowed = {'entries', 'through', 'width', 'sight', 'hop_before', 'drop', 'engines', 'span',
               'mode', 'target', 'inside', 'entry', 'speed'}
    if (not isinstance(spec, dict) or set(spec) - allowed or
            not isinstance(spec.get('entries'), list) or len(spec['entries']) != 2):
        raise ValueError('Invalid corner entry settings')
    first, last = spec['entries']
    end = network['checkpoints'] - 1
    _number(first, 0, end, 'first checkpoint')
    _number(last, first, end, 'last entry')
    through = _number(spec.get('through'), last + 1, end, 'exit checkpoint')
    width = _number(spec.get('width', 100), 0, 240, 'line displacement')
    sight = _number(spec.get('sight', 1200), 500, 1600, 'steering preview')
    hop = _number(spec.get('hop_before', 0), 0, 8, 'hop lead in samples')
    inside = spec.get('inside', False)
    if type(inside) is not bool:
        raise ValueError('Invalid inside line setting')
    mode = spec.get('mode', 'commit')
    if mode not in BEND_MODES:
        raise ValueError('Invalid corner mode')
    charging = mode in ('drift', 'sweep')
    if (charging and hop) or ('target' in spec and not charging):
        raise ValueError('A drift approach owns hop timing and its reserve target')
    # Wide sweepers may change heading slowly across several guide samples.
    # Extend only the window that measures curvature, never the takeoff limits.
    span_samples = _number(spec.get('span', 3), 3, 7, 'curvature preview')
    drop = spec.get('drop', False)
    if type(drop) is not bool or any(first <= gate <= through for pair in network.get('route_splits', [])
                                    for gate in pair['entries']):
        raise ValueError('Keep branch decisions with the route chooser')

    guide = network['corner_guide']['points']
    window = [p for p in guide if first <= p['cp'] <= through]
    if (not 7 <= len(window) <= 56 or window[0]['cp'] != first or window[-1]['cp'] != through or
            any(a['cp'] > b['cp'] for a, b in zip(window, window[1:]))):
        raise ValueError('Select a continuous forward section of the guide')
    points = [p['pos'] for p in window]
    entry = max(i for i, p in enumerate(window) if p['cp'] <= last)
    release = len(points) - 4  # Leave three samples of tangent for steering out.
    _number(entry, 1, release - 1, 'entry length')
    nodes = network['nodes']
    gaps = [e for e in network['edges'] if e.get('kind') and first <= nodes[e['source']]['cp'] <= through]
    # A takeoff needs its ordinary link. Only allow a reviewed step down
    # after the setup, with all unsupported samples confined to its span.
    if gaps or drop:
        if (not drop or len(gaps) != 1 or gaps[0]['kind'] != 2 or
                nodes[gaps[0]['source']]['cp'] <= last or nodes[gaps[0]['to']]['cp'] > through):
            raise ValueError('Unsupported crossing in approach')

    def frame(i):
        a, b, c = points[max(0, i - span_samples)], points[i], points[min(len(points) - 1, i + span_samples)]
        dx, dz = c[0] - a[0], c[2] - a[2]
        span = max(1, math.hypot(dx, dz))
        angle = math.atan2(c[0] - b[0], c[2] - b[2]) - math.atan2(b[0] - a[0], b[2] - a[2])
        turn = math.atan2(math.sin(angle), math.cos(angle)) if 0 < i < len(points) - 1 else 0
        return dz / span, -dx / span, turn

    frames = [frame(i) for i in range(len(points))]
    peaks = [i for i, (_, _, turn) in enumerate(frames) if abs(turn) > .38 and
             abs(turn) == max(abs(t) for _, _, t in frames[max(0, i - 4):i + 5])]
    if not peaks:
        raise ValueError('No significant turn in approach')
    aims = []
    for i, (p, (nx, nz, turn)) in enumerate(zip(points, frames)):
        if inside:
            # Follow sustained curvature without repeatedly moving outside.
            bias = turn / .38
        else:
            # Ease outward roughly six samples before the apex, then cut in.
            bias = sum(math.copysign(1, frames[j][2]) * (math.exp(-((i-j)/3.1)**2) -
                       math.exp(-((i-j+5.5)/3.5)**2)) for j in peaks)
        # Fix both ends for handoff.
        side = width * max(-1, min(1, bias)) * min(1, i / 3, (len(points)-1-i) / 3)
        aims.append([round(p[0] + nx * side), p[1], round(p[2] + nz * side)])

    if floor_at(nodes, aims[-1], 190) is None:
        raise ValueError('Exit tangent is off the mapped floor')
    for i, (p, q) in enumerate(zip(aims, aims[1:])):
        if math.dist(p, q) > 460 and not (drop and entry < i < release):
            raise ValueError('Discontinuous road in approach')
        for sample in (p, [(u + v) / 2 for u, v in zip(p, q)]):
            if floor_at(nodes, sample, 190) is not None:
                continue
            if drop and entry < i < release:
                a, b = gaps[0]['a'], gaps[0]['b']
                if math.dist(a, sample) + math.dist(sample, b) <= math.dist(a, b) + 160:
                    continue
            raise ValueError('Approach leaves the mapped floor')
    result = dict(entries=[first, last], points=aims, enter_until=entry, release=release,
                  radius=900, speed=6000, narrow=mode != 'steer', sight=[[0, sight]])
    if 'speed' in spec:
        result['speed'] = _number(spec['speed'], 6000, 40000, 'minimum speed')
    if 'entry' in spec:
        # Reuse the native entry check. A kart pushed sideways or facing the
        # wrong way can stay on the ordinary recovery line.
        result['entry'] = spec['entry']
        _entry(result, result['speed'], 0)
    # A steering hint leaves ordinary braking and drifting available. On a
    # charging line request real powerslides via the existing reserve planner.
    # A sweep also requires a consistent bend direction (checked by _charge).
    if charging:
        result['charge'] = dict(begin=0, end=release, sweep=mode == 'sweep',
                                target=_number(spec.get('target', 3600), 32, 12000, 'reserve target'))
    if hop:
        result['hops'] = [[i, 0] for i in sorted({max(1, j-hop) for j in peaks if j-hop <= release})]
    if 'engines' in spec:
        result['engines'] = spec['engines']
    return result


def compile_arcs(network, engines):
    settings = network['settings']
    specs = list(_profiles(settings.get('practised_arcs', [])))
    if not specs:
        return []
    if not settings.get('manoeuvres') or len(specs) > 255:
        raise ValueError('Practised approaches require the manoeuvre planner and at most 255 arcs')
    anchors = network['nodes']
    result = []
    for plan in specs:
        first, last = plan['entries']
        _number(first, 0, network['checkpoints']-1, 'first checkpoint')
        _number(last, first, network['checkpoints']-1, 'last checkpoint')
        if ('corridor' in plan) == ('points' in plan):
            raise ValueError('Choose either a connected corridor or explicit practice aims')
        aims = _exit_corridor(network, plan['corridor']) if 'corridor' in plan else plan['points']
        points = [_position(p) for p in aims]
        n = _number(len(points), 4, 56, 'number of aims')
        approach = _number(plan['enter_until'], 1, n-3, 'last entry aim')
        release = _number(plan['release'], approach+1, n-2, 'release aim')
        width = _number(plan['radius'], 64, 1800, 'approach radius')
        speed = _number(plan['speed'], 6000, 40000, 'minimum speed')
        bank = _number(plan.get('reserves', 0), 0, 32000, 'required reserve')
        selected = plan.get('engines', engines)
        if not selected or len(set(selected)) != len(selected) or set(selected)-set(engines):
            raise ValueError('Invalid engine selection')
        turn = plan.get('air_turn', 'none')
        if not isinstance(turn, str) or turn not in AIR_TURNS:
            raise ValueError('Invalid air turn')
        for switch in ('narrow', 'shortcut'):
            if type(plan.get(switch, False)) is not bool:
                raise ValueError(f'Invalid {switch} setting')
        branch = _number(plan.get('branch', 0), 0, network['checkpoints']-1, 'branch')
        if branch and not _matches_branch(network, first, last, branch):
            raise ValueError('Approach does not match a reviewed fork')
        if not any(first <= a['cp'] <= last and any(math.dist(a['center'], p) < width+640
                   for p in points[:approach+1]) for a in anchors):
            raise ValueError('No nearby road for approach entrance')
        if floor_at(anchors, points[release], 420) is None:
            raise ValueError('Release must be over admitted road')
        # Between entry and release the aims can lead a real jump or cross
        # rough terrain. Disallow distant anchors and malformed segments.
        sight = _pairs(plan.get('sight', []), n, 500, 1600, 'preview factor')
        hops = _pairs(plan.get('hops', []), release+1, -500, 750, 'hop lead')
        path = []
        distance = 0
        factor = 1000
        for j, p in enumerate(points):
            if j:
                last_p = points[j-1]
                step = _native(math.hypot(p[0]-last_p[0], p[2]-last_p[2]))
                if not 24 <= step <= 2200 or abs(p[1]-last_p[1]) > 1600:
                    raise ValueError(f'Implausible segment at aim {j}')
                distance = _native(distance + step)
            if not any(math.dist(a['center'], p) < 2450 for a in anchors):
                raise ValueError(f'Aim {j} is too far from the road')
            factor = sight.get(j, factor)
            path.append((p, distance, factor, hops.get(j)))
        gate = None
        if 'check' in plan:
            g = plan['check']
            after = _number(g['after'], approach, release-1, 'check activation')
            position = _position(g['position'])
            heading = _number(g['heading'], 0, 4095, 'heading')
            yaw = heading*math.tau/4096
            offset = [(p[0]-position[0])*math.sin(yaw) + (p[2]-position[2])*math.cos(yaw)
                      for p in points[after:release+1]]
            if offset[0] >= 0 or max(offset) <= 0 or min(math.dist(p, position) for p in points[after:release+1]) > 1300:
                raise ValueError('Check plane must cross the intended approach before release')
            gate = (position, after, heading, _number(g['width'], 1, width, 'check width'),
                    _number(g['tolerance'], 1, 1024, 'heading tolerance'),
                    _number(g['speed'], 6000, 40000, 'check speed'),
                    _number(g.get('reserves', 0), 0, 32000, 'check reserve'))
        result.append(dict(first=first,last=last,width=width,speed=speed,bank=bank,branch=branch,
                           approach=approach,release=release,narrow=plan.get('narrow',False),
                           air_turn=turn,shortcut=plan.get('shortcut',False),engines=[e in selected for e in engines],
                           path=path,gate=gate))
        if 'exit_clearance' in plan:
            if not plan.get('narrow') or 'corridor' not in plan or hops or 'charge' in plan:
                raise ValueError('Exit braking requires a narrow continuous ground corridor')
            result[-1]['exit_clearance'] = _number(plan['exit_clearance'], 50, width, 'exit clearance')
        if 'patrol' in plan:
            patrol = plan['patrol']
            if not isinstance(patrol, dict) or set(patrol) != {'width','clearance','lead'}:
                raise ValueError('Invalid patrol settings')
            result[-1]['patrol'] = (_number(patrol['width'], 32, min(width,600), 'patrol width'),
                                    _number(patrol['clearance'], 100, 400, 'clearance'),
                                    _number(patrol['lead'], 4, 40, 'patrol preview'))
        if 'jump' in plan:
            result[-1]['jump_edge'] = _jump_edge(network, plan, path, release, hops)
        if 'entry' in plan:
            result[-1]['entry'] = _entry(plan, speed, bank)
        if 'charge' in plan:
            result[-1]['charge'] = _charge(plan, points, release)
        if 'linked_hops' in plan:
            # A narrow shortcut sometimes needs an airborne turn between two
            # aimed hops. The second approach still has to pass a live check.
            link = plan['linked_hops']
            if (not gate or not plan.get('shortcut') or not plan.get('narrow') or
                    turn != 'none' or 'charge' in plan or not isinstance(link, dict) or
                    set(link) - {'begin', 'end', 'short_drift'}):
                raise ValueError('Linked hops need a checked, narrow shortcut')
            start = _number(link.get('begin'), 0, release-1, 'linked hop start')
            stop = _number(link.get('end'), start+1, gate[1], 'linked hop end')
            drift = link.get('short_drift', False)
            if (type(drift) is not bool or not any(start <= i < stop for i in hops)
                    or not any(stop <= i <= gate[1] for i in hops)):
                raise ValueError('Expected a short_drift flag and two linked hops')
            result[-1]['linked_hops'] = (start, stop, int(drift))
    return result


def emit_arcs(arcs, symbol, lines, header):
    if not arcs:
        return
    def values(nums):
        return '{'+','.join(str(int(x)) for x in nums)+'}'
    rows = []
    group = symbol + '_arcs'
    for i,a in enumerate(arcs):
        name = group + str(i)
        lines.append(f'static const VehAIArcPoint {name}[] = {{')
        for p,d,s,h in a['path']:
            lead = h if h is not None else 'ROAD_ARC_DISABLED_HOP'
            lines.append(f'{{{values(p)},{d:.8f}f,{s},{lead}}},')
        lines.append('};')
        gate = 'NULL'
        if a['gate']:
            p,*tests = a['gate']
            lines.append(f'static const VehAIArcGate {name}_check = {{'+values(p)+','+','.join(map(str,tests))+'};')
            gate = '&'+name+'_check'
        fields = [a[k] for k in ('first','last','width','speed','bank','branch')]
        fields += [len(a['path']),a['approach'],a['release'],a['narrow'],a['shortcut']]
        suffix = ',' + AIR_TURNS[a['air_turn']] if a['air_turn'] != 'none' else ''
        if a.get('charge'):
            suffix = ',' + AIR_TURNS[a['air_turn']] + ',' + values(a['charge'])
        if a.get('linked_hops'):
            suffix = ',AI_AIR_NONE,{0},' + values(a['linked_hops'])
        if a.get('entry') or a.get('jump_edge') or a.get('patrol'):
            suffix = (',' + AIR_TURNS[a['air_turn']] + ',' + values(a.get('charge', [0]*4)) +
                      ',' + values(a.get('linked_hops', [0]*3)) + ',' + values(a.get('entry', [0]*6)) + ',' + values(a.get('patrol', [0]*3)) + ',' + str(a.get('jump_edge', 0)))
        if 'exit_clearance' in a:
            suffix += ',.exitClearance=' + str(a['exit_clearance'])
        rows.append('{'+name+','+gate+','+','.join(str(int(x)) for x in fields)+','+values(a['engines'])+suffix+'},')
    lines += [f'static const VehAIArc {group}[] = {{', *rows, '};']
    header.append(f' .arcs = {group}, .arcCount = {len(rows)},')
