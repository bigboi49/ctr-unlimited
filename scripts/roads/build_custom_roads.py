"""Compile reviewed custom circuits with the same offline planner as the original courses."""
import argparse
import json
from pathlib import Path
import re
import struct

from build_corner_guide import ordinary_loop
from build_road_catalog import validate_routes
from build_road_network import apply_sequences, apply_techniques, compile_network, pace_layout, write_header


def checkpoint_repairs(lev, settings):
    """Publish reviewed missing successors for lap scoring and every checkpoint consumer."""
    data = lev.read_bytes()[4:]
    count, offset = struct.unpack_from('<II', data, 0x148)
    patches = []
    for key, successors in settings.get('checkpoint_successors', {}).items():
        cp = int(key)
        if not 0 <= cp < count or not successors or not 0 <= successors[0] < count:
            raise ValueError('Invalid custom checkpoint repair')
        current, left = struct.unpack_from('<BB', data, offset + 12 * cp + 8)
        if current == 255:
            patches.append('    {"%s", %d, %d, %d, %d},' %
                           (settings['identity'], count, cp, left, successors[0]))
    return patches


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tracks', type=Path, help='Installed assets/tracks directory')
    parser.add_argument('output', type=Path, help='Generated headers directory in the build tree')
    parser.add_argument('--settings', type=Path, default=Path(__file__).parent/'road-networks/custom')
    parser.add_argument('--practice-file', type=Path, help='Saved custom practice by stable track identity')
    args = parser.parse_args()
    path = args.practice_file or args.settings.parent / 'custom-practice.json'
    archive = json.loads(path.read_text(encoding='utf8')) if args.practice_file or path.is_file() else {}
    prepared = {}
    patches = []
    for config in sorted(args.settings.glob('*.json')):
        settings = json.loads(config.read_text(encoding='utf8'))
        identity, symbol = settings['identity'], settings['symbol']
        folder = args.tracks/settings['directory']
        if not folder.joinpath('track.ini').is_file() or not folder.joinpath('track.lev').is_file():
            continue
        # Only the ASCII identity is consumed here. Older editor exports
        # can contain Windows-1252 punctuation in the display title.
        manifest = folder.joinpath('track.ini').read_text(encoding='utf-8-sig', errors='surrogateescape')
        ids = re.findall(r'(?im)^[ \t]*id[ \t]*=[ \t]*(\S+)', manifest)
        if ids != [identity] or identity in prepared or not re.fullmatch(r'[\w:.-]+', identity, re.ASCII):
            raise ValueError(f'{config}: invalid, mismatched or duplicate installed track identity')
        if symbol != config.stem or not re.fullmatch(r'custom_[a-z0-9_]+', symbol):
            raise ValueError(f'{config}: use a unique custom_ symbol matching the filename')
        # Custom level numbers are assigned at scan time. Never use a retail
        # training record or embed the current installation's numeric ID.
        settings['level'] = -1
        patches.extend(checkpoint_repairs(folder/'track.lev', settings))
        record = archive.get(identity, {})
        # Reuse the retail compiler, including all per-engine and section
        # decisions. An unpractised layout always gets the ordinary planner.
        pace = {name: {identity: value} for name, value in record.get('pace', {}).items()}
        network = compile_network(folder/'track.lev', settings, pace)
        if record and record.get('layout') != pace_layout(network):
            raise ValueError(f'{identity}: practice belongs to another road layout')
        try:
            validate_routes(network)
        except ValueError as error:
            raise ValueError(f'{config}: {error}') from error
        loop = ordinary_loop(network)
        visited = {network['nodes'][e['source']]['cp'] for e in loop}
        if settings.get('open_course') and loop:
            visited.update(network['nodes'][e['to']]['cp'] for e in loop)
        required = set(range(network['checkpoints'])) - set(settings.get('branch_checkpoints', []))
        # Parallel strips of a single bend sometimes have different
        # checkpoint numbers. Only allow a bypass if the compiled loop
        # actually walks across the shared road edge, with no air link.
        for cp in settings.get('parallel_lane_checkpoints', []):
            if cp in visited:
                continue
            distance = network['course_distance']
            def crosses(edge):
                start, end = (network['nodes'][edge[key]]['cp'] for key in ('source', 'to'))
                before, after = distance[start][cp], distance[cp][end]
                return (edge['kind'] == 0 and before > 0 and after > 0
                        and before + after == distance[start][end] <= 4)
            if not any(crosses(e) for e in loop):
                raise ValueError(f'{config}: no continuous lane across checkpoint {cp}')
        if not network.get('corner_guide') or not required.issubset(visited):
            raise ValueError(f'{config}: broken main lap, missing {sorted(required - visited)}')
        apply_techniques(network, {identity: record.get('techniques', {})})
        apply_sequences(network, {identity: record.get('sequences')})
        prepared[identity] = network

    args.output.mkdir(parents=True, exist_ok=True)
    lines = ['/* Generated by scripts/roads/build_custom_roads.py. */']
    entries = []
    for identity, network in prepared.items():
        symbol = network['settings']['symbol']
        write_header(network, args.output/(symbol+'.inc'))
        lines.append(f'#include "{symbol}.inc"')
        entries.append(f'    {{"{identity}", &s_road_{symbol}}},')
        print(identity, len(network['nodes']), 'areas,', len(network['edges']), 'portals,',
              len(network['corner_guide']['points']), 'corner samples')
    lines.append('static const struct { const char *identity; const VehAIRoadNetwork *network; } s_customRoadNetworks[] = {')
    if not entries:
        entries.append('    {NULL, NULL},')
    elif patches:
        (args.output/'repairs.inc').write_text(''.join(row + '\n' for row in patches))
    (args.output/'custom.inc').write_text('\n'.join(lines + entries + ['};', '']))


if __name__ == '__main__':
    main()
