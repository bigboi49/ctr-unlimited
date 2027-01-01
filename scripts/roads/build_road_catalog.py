"""Build reviewed road networks and their immutable runtime registry offline."""
import argparse
import json
from pathlib import Path
from build_road_network import ROAD_TECHNIQUES, apply_sequences, apply_techniques, compile_network, write_header


def validate_routes(network):
    """Every admitted floor must have a forward ordinary route in every mode."""
    nodes, edges = network['nodes'], network['edges']
    for mode in network['flows']:
        for start, area in enumerate(nodes):
            node, seen = start, set()
            goal = network['goals'][area['cp']]
            while node not in seen:
                seen.add(node)
                edge = mode[goal][node]
                if edge == 65535:
                    break
                node = edges[edge]['to']
            if nodes[node]['cp'] != goal:
                raise ValueError(f"No ordinary forward route from quad {area['quad']} to course gate {goal}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tracks', type=Path, help='Extracted bigfile/levels/tracks directory')
    parser.add_argument('output', type=Path, help='Game game/Vehicle/navigation directory')
    parser.add_argument('--catalog', type=Path, default=Path(__file__).parent/'road-networks/catalog.json')
    parser.add_argument('--practice', choices=ROAD_TECHNIQUES,
                        help='Force one approach when building an isolated practice catalogue')
    parser.add_argument('--techniques',type=Path,help='Optional trained circuit approaches')
    from learn_sequences import ACTIONS
    parser.add_argument('--sequences', type=Path, help='Learned checkpoint approaches by engine')
    parser.add_argument('--drill', choices=ACTIONS, help='Hold a single approach for offline practice')
    from build_fast_line import LINES, FIRE_PLANS
    parser.add_argument('--pace', type=Path, help='Practice results for line and reserve decisions')
    parser.add_argument('--line', choices=LINES, help='Hold one line throughout practice, optionally with --fire')
    parser.add_argument('--fire', choices=FIRE_PLANS, help='Try one fire strategy on the selected lines')
    from build_road_network import LANDINGS, ROAD_ENGINES, RESERVE_MODES, ENTRY_MODES
    parser.add_argument('--landing', choices=LANDINGS, help='Try a fixed landing policy on practised racing lines')
    parser.add_argument('--reserve-mode', choices=RESERVE_MODES, help='Practice one approach against observed recharge gaps')
    parser.add_argument('--budgets', type=Path, help='Reserve forecasts produced by learn_reserves.py')
    parser.add_argument('--entry',choices=ENTRY_MODES,help='Override expert steering responses in a practice build')
    from build_road_network import MOMENTUM_MODES, EXIT_MODES, CROSSING_MODES
    parser.add_argument('--fork', choices=CROSSING_MODES['fork'], help='Practise drift timing at active route splits')
    parser.add_argument('--descent', choices=CROSSING_MODES['descent'], help='Practise the approach to curved stairs')
    parser.add_argument('--step', choices=CROSSING_MODES['step'], help='Practise steering down curved steps')
    parser.add_argument('--exit-mode', choices=EXIT_MODES, help='Try one corner exit response on every engine')
    parser.add_argument('--momentum', choices=MOMENTUM_MODES, help='Practise one linked turn response over the whole lap')
    args = parser.parse_args()
    earlier = args.reserve_mode or args.landing or args.line or args.fire or args.practice or args.sequences or args.drill or args.entry
    crossing_trial = args.fork or args.step or args.descent
    if crossing_trial and (earlier or args.momentum or args.exit_mode):
        parser.error('Keep earlier plans fixed during crossing trials')
    if args.exit_mode and (earlier or args.momentum):
        parser.error('Exit practice needs the other layers held fixed')
    if args.momentum and earlier:
        parser.error('Finish earlier practice layers before testing linked turns')
    if args.entry and (args.reserve_mode or args.landing or args.line or args.fire or args.practice or args.sequences or args.drill):
        parser.error('Entry trials require the earlier driving plans to stay fixed')
    if bool(args.reserve_mode) != bool(args.budgets):
        parser.error('Supply both --reserve-mode and --budgets for a practice build')
    if args.reserve_mode and (args.landing or args.line or args.fire or args.practice or args.sequences or args.drill):
        parser.error('Reserve practice requires the earlier training layers to be fixed')
    if args.landing and (args.line or args.fire or args.drill or args.practice or args.sequences):
        parser.error('Complete earlier training before selecting a landing policy')
    if (args.practice or args.drill) and (args.line or args.fire or args.pace):
        parser.error('Use separate builds for the two practice stages')
    pace = args.pace or args.catalog.parent / 'pace.json'
    if args.pace and not pace.is_file():
        parser.error(f'Missing pace settings {pace}')
    learned = json.loads(pace.read_text()) if pace.is_file() and not (args.practice or args.drill) else {}
    # Earlier practice layers must never use later learned section choices.
    if args.sequences and not args.pace:
        learned.pop('sections', None)
        learned.pop('landings', None)
    if args.landing or args.sequences or args.line or args.fire:
        learned.pop('reserves', None)
    if args.landing or args.sequences or args.line or args.fire or args.reserve_mode or args.entry:
        learned.pop('entry', None)
    if earlier or args.momentum or args.exit_mode or args.fork or args.step:
        learned.pop('crossings', None)
    if earlier or args.momentum or args.exit_mode:
        learned.pop('exits', None)
    if earlier or args.momentum:
        learned.pop('momentum', None)
    if args.reserve_mode:
        learned['reserves'] = json.loads(args.budgets.read_text())
        for entry in learned['reserves'].values():
            entry['engines'] = [args.reserve_mode] * len(ROAD_ENGINES)
    if sum(bool(v) for v in (args.practice, args.sequences, args.drill)) > 1:
        parser.error('Select one of --practice, --sequences or --drill')
    segments = args.sequences or args.catalog.parent / 'sequences.json'
    if args.sequences and not segments.is_file():
        parser.error(f'Missing sequence plan {segments}')
    archive = json.loads(segments.read_text()) if segments.is_file() and not args.practice else {}
    records = args.techniques or args.catalog.parent/'techniques.json'
    if args.techniques and not records.is_file():
        parser.error(f'Missing practice file {records}')
    choices = json.loads(records.read_text()) if records.is_file() else {}
    prepared, symbols, levels = [], set(), set()
    for entry in json.loads(args.catalog.read_text()):
        settings = json.loads((args.catalog.parent / entry['settings']).read_text())
        if settings['symbol'] in symbols or settings['level'] in levels:
            raise ValueError('Duplicate catalog symbol or level ID')
        symbols.add(settings['symbol']); levels.add(settings['level'])
        if args.landing:
            learned.setdefault('landings', {})[str(settings['level'])] = [args.landing]*len(ROAD_ENGINES)
        network = compile_network(args.tracks/entry['track']/'1P/data.lev', settings, learned, args.line, args.fire)
        if args.entry:
            network['entry_choices'] = [args.entry] * len(ROAD_ENGINES)
        if args.descent and 'descent' in network:
            # Descent practice builds on top of the accepted fork and steering choices.
            if args.descent != 'normal':
                network.setdefault('crossings', {})['descent'] = [args.descent] * len(ROAD_ENGINES)
            elif 'crossings' in network:
                network['crossings'].pop('descent', None)
                if not network['crossings']:
                    del network['crossings']
        if crossing_trial:
            for section, mode in [('fork', args.fork), ('step', args.step)]:
                if mode and mode != 'normal' and (section != 'fork' or network['route_splits']):
                    network.setdefault('crossings', {})[section] = [mode] * len(ROAD_ENGINES)
        if args.exit_mode and args.exit_mode != 'normal':
            network['exit_choices'] = [args.exit_mode] * len(ROAD_ENGINES)
        if args.momentum and args.momentum != 'normal':
            network['momentum'] = [[args.momentum]*len(ROAD_ENGINES)]*network['checkpoints']
        validate_routes(network)
        apply_techniques(network, choices, args.practice)
        apply_sequences(network, archive, args.drill)
        prepared.append(network)
    # Validate the entire batch before replacing any accepted output.
    args.output.mkdir(parents=True, exist_ok=True)
    lines = ['/* Generated by scripts/roads/build_road_catalog.py. */']
    for network in prepared:
        symbol = network['settings']['symbol']
        destination = args.output/(symbol+'.inc')
        write_header(network, destination)
        lines.append(f'#include "{symbol}.inc"')
        print(f"{symbol}: {len(network['nodes'])} areas, {len(network['edges'])} portals")
    lines.append('static const VehAIRoadNetwork *const s_roadNetworks[] = {')
    lines.extend('    &s_road_'+n['settings']['symbol']+',' for n in prepared)
    lines.append('};')
    (args.output/'catalog.inc').write_text('\n'.join(lines)+'\n')


if __name__ == '__main__':
    main()
