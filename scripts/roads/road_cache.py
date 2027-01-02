"""RAI1 writer for portable setup. See VehAIRoadCache.h for block order.

Only the original 18 course recipes are needed here. Compare every output
against ctr_pack_roads --original before accepting a new set of signatures.
This writes data only. The game does not execute any code from a cache.
"""
from itertools import chain
from struct import Struct, pack

from build_fast_line import LINES
from build_road_network import (
    BOOST_TIMINGS, CROSSING_MODES, DEFAULT_TIMINGS, ENTRY_MODES, EXIT_MODES,
    LANDINGS, MOMENTUM_MODES, RESERVE_MODES, ROAD_ENGINES, ROAD_TECHNIQUES,
    pace_rows, top_up_masks,
)
from learn_sequences import matrix
from road_arcs import AIR_TURNS

# Enum order in VehAIRoad.h differs from the order used to try fire plans.
FIRE = ('standard', 'lift', 'hop', 'sustain', 'launch')
CLASSES = len(ROAD_ENGINES) + 1  # CUSTOM_MAX has no practice record.
REJOIN = 1050
NO_HOP = -32768


def padded(row, size):
    row = tuple(row)
    if len(row) > size:
        raise ValueError("Too many values for a route field")
    return row + (0,) * (size - len(row))


def engines(row=(), options=None):
    if options is not None:
        row = (options.index(item) for item in row)
    return pack(f'<{CLASSES}b', *padded(row, CLASSES))


def words(row):
    return pack(f'<{len(row)}H', *row)


def records(layout, rows):
    encode = Struct('<' + layout).pack
    return b''.join(encode(*row) for row in rows)


def edge_row(edge):
    alignment = edge.get('alignment', (0, 0))
    if any(k in edge for k in ('drop_turn', 'late_drop_turn', 'drop_preview')):
        alignment = (0, 0)
    return (edge['to'], edge['kind'], edge['source'], *edge['a'], *edge['b'],
            edge.get('width', 0), edge['margin_a'], edge['margin_b'], edge.get('min_speed', 0),
            edge.get('runup', 0), edge.get('launch_window', 500), *edge.get('launch', (0, 0, 0)),
            edge.get('launch_at_gate', False), *alignment, edge.get('drop_turn', 0),
            edge.get('late_drop_turn', 0), edge.get('drop_preview', 0), edge.get('drop_run_in', 0))


def curve_blocks(curve, lane=False):
    curve = curve or {}
    points = curve.get('points', [])
    yield pack('<i', len(points))
    if lane:
        yield pack('<i', REJOIN if points else 0)
    yield records('3hHBB', ((*p['pos'], p['cp'], p['valid'], p.get('stay_down', False)) for p in points))
    yield words(curve.get('anchors', []))


def arc_blocks(arc):
    # Pointer-free tail of VehAIArc. The two C pointers are reconstructed on load.
    yield b''.join((
        pack('<6H5B', arc['first'], arc['last'], arc['width'], arc['speed'], arc['bank'], arc['branch'],
             len(arc['path']), arc['approach'], arc['release'], arc['narrow'], arc['shortcut']),
        engines(arc['engines']),
        pack('<Bx', tuple(AIR_TURNS).index(arc['air_turn'])),
        pack('<BBHbxHH', *padded(arc.get('charge', ()), 6)),
        pack('<3Bx', *padded(arc.get('linked_hops', ()), 3)),
        pack('<4h2H', *padded(arc.get('entry', ()), 6)),
        pack('<3H', *padded(arc.get('patrol', ()), 3)),
        pack('<HH', arc.get('jump_edge', 0), arc.get('exit_clearance', 0)),
    ))
    yield records('3h2xfHh', ((*p, float(f'{dist:.8f}'), sight, NO_HOP if hop is None else hop)
                              for p, dist, sight, hop in arc['path']))
    if arc['gate']:
        position, *tests = arc['gate']
        yield pack('<3h6H', *position, *tests)
    else:
        yield b''


def strategy_blocks(net):
    reserve = net.get('reserve_budget', {})
    crossings = net.get('crossings', {})
    sections = pace_rows(net, net['section_pace']) if 'section_pace' in net else []
    names = net.get('line_choices', [])
    needed = set(names) | {line for row in sections for line, _ in row}
    yield engines(net.get('techniques', []), ROAD_TECHNIQUES)
    yield engines(net.get('early_crest', []))
    yield pack('<?', net.get('carry_ramps', False))
    yield engines(net.get('sight', []))
    sequences = matrix(net['sequences']) if 'sequences' in net else []
    yield b''.join(engines(row) for row in sequences)
    for line in LINES:
        curve = net.get('line_' + line) if line != 'standard' and line in needed else None
        yield from curve_blocks(curve, lane=True)
    yield engines(names, LINES)
    yield engines(net.get('fire_choices', []), FIRE)
    yield engines(net.get('landing_choices', []), LANDINGS)
    yield engines(reserve.get('engines', []), RESERVE_MODES)
    timings = reserve.get('timing', DEFAULT_TIMINGS)
    yield engines(timings, BOOST_TIMINGS)
    yield engines(reserve.get('air_carry', []))
    yield engines(reserve.get('drop_hop', []))
    yield engines(net.get('entry_choices', []), ENTRY_MODES)
    yield engines(net.get('exit_choices', []), EXIT_MODES)
    for key in ('fork', 'step', 'descent'):
        yield engines(crossings.get(key, []), CROSSING_MODES[key])
    yield bytes(net['descent']) if 'descent' in crossings else b''
    yield b''.join(engines(row, MOMENTUM_MODES) for row in net.get('momentum', []))
    yield pack('<H', net.get('traffic_range', 0) if 'momentum' in net else 0)
    yield bytes(reserve.get('ticks', []))
    for i, key in enumerate(ROAD_ENGINES):
        row = reserve.get('engine_ticks', {}).get(key)
        if row and row != reserve['ticks'] and (reserve['engines'][i] != 'normal' or timings[i] != 'standard'):
            yield bytes(row)
        else:
            yield b''
    yield b''  # CUSTOM_MAX
    yield bytes(top_up_masks(reserve, net['checkpoints'])) if reserve.get('top_up') else b''
    yield b''.join(bytes(chain.from_iterable((LINES.index(line), FIRE.index(fire)) for line, fire in row))
                   + bytes(2) for row in sections)


def blocks(net):
    config = net['settings']
    nodes = net['nodes']
    side = net.get('side_exits', [])
    edges = net['edges'] + side
    if len(net['flows']) != 4 or config.get('tile_edge'):
        raise ValueError("Expected the four original course navigation modes")
    yield b'RAI1'
    for value in (config['level'], len(nodes), len(edges), net['quads'], net['vertices'], net['checkpoints']):
        yield pack('<i', value)
    yield bytes(1)  # full four-plane table
    yield records('4H15h3Bx', ((n['quad'], n['cp'], n['first'], n['count'], *n['center'],
                                *chain.from_iterable(n['points']), n['optional'], n['terrain'], n['source_cp'])
                               for n in nodes))
    yield records('3H6h6H3hBBH3B5xBx', map(edge_row, edges))
    yield b''.join(words(row) for plane in net['flows'] for row in plane)
    for key in ('jump_flow', 'ramp_flow', 'goals'):
        yield words(net[key])
    yield bytes(chain.from_iterable(net['course_distance']))
    for key in ('jump_sectors', 'ramp_sectors'):
        for value in config.get(key, (-1, -1)):
            yield pack('<i', value)
    yield pack('<i', config.get('gate', 0))
    extra = config.get('extra_jump_sectors', [])
    yield pack('<i', len(extra))
    yield records('HH', extra)
    yield pack('<?', config.get('terrain_aware', False))
    yield pack('<?', config.get('manoeuvres', False))
    gate = next((edge for edge in edges if edge['kind'] == 4), None)
    center = [round((a+b)/2) for a, b in zip(gate['a'], gate['b'])] if gate else [0] * 3
    yield pack('<3h', *center)
    yield from curve_blocks(net.get('guide'))
    corner = net.get('corner_guide') or {}
    yield from curve_blocks(corner)
    yield pack('<i', len(side))
    returns = net.get('recovery_exits', [])
    yield pack('<i', len(returns))
    yield records('3H3hBx', ((r['quad'], r['area'], r['middle'], *r['mouth'], r['step']) for r in returns))
    hairpins = corner.get('hairpins', [])
    yield pack('<i', len(hairpins))
    yield records('Hh', hairpins)
    yield pack('<?', any(p.get('stay_down') for p in corner.get('points', [])))
    yield from strategy_blocks(net)
    splits = net.get('route_splits', [])
    yield pack('<i', len(splits))
    for split in splits:
        yield pack('<i', len(split['entries']))
        yield words(split['entries'])
        yield words(split['joins'])
        yield words(split['gates'])
        yield pack('<2I', *split['costs'])
        yield pack('<B', split.get('preferred', 0))
    arcs = net.get('arcs', [])
    yield pack('<B', len(arcs))
    for arc in arcs:
        yield from arc_blocks(arc)
    cues = [(i, cue) for i, e in enumerate(edges)
            for cue in ([e['jump_cue']] if 'jump_cue' in e else e.get('jump_cues', []))]
    yield pack('<H', len(cues))
    yield records('HHBx3h4Bbx', ((i, c['min_speed'], c['engines'], *c['takeoff'], c.get('coast_ticks', 0),
                                  c.get('exit_ticks', 0), c.get('hang_time', 0), c.get('precision', 0),
                                  c.get('lane', 0)) for i, c in cues))
    sectors = net.get('practised_sectors', [])
    yield pack('<H', len(sectors))
    yield records('3H4Bbx', sectors)


def serialize(net):
    return b''.join(pack('<I', len(data)) + data + bytes(-len(data) % 4) for data in blocks(net))
