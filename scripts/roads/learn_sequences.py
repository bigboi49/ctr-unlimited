"""Learn compatible corner sequences from real, isolated 16-kart practice runs.

The only output used at race time is a driving approach per engine and
checkpoint range. Never use reference clocks, opponent state or ghost input.
"""
import argparse
import csv
import json
import math
from collections import defaultdict
from pathlib import Path
from statistics import mean, median
from typing import NamedTuple

from build_road_network import ROAD_ENGINES

ACTIONS = ('default', 'bank', 'sweep', 'apex', 'link', 'runout', 'carry', 'setup')
TICKS = 960


class Split(NamedTuple):
    driver: int
    engine: int
    clock: int
    lap: int
    cp: int
    x: int
    z: int
    speed: int
    reserves: int
    fire: int
    yaw: int
    state: int


def traces(path, count):
    """Use genuine lap edges. Exclude post-finish driving and backwards crossings."""
    lines = defaultdict(dict)
    end = {}
    engines = {}
    with path.open(newline='') as stream:
        for row in csv.reader(stream):
            s = Split(*map(int, row))
            if not (0 <= s.driver < 16 and 0 <= s.engine < 4 and 0 <= s.cp < count):
                raise ValueError(f'Bad practice sample in {path}')
            if s.engine != engines.setdefault(s.driver, s.engine):
                raise ValueError('Engine changed between laps')
            if not 0 <= s.lap <= 3:
                continue
            key = s.driver, s.lap
            # Lap is authoritative at the start. A checkpoint can briefly
            # still be the last one of the previous lap.
            end.setdefault(key, s)
            if s.lap < 3 and s.clock > end[key].clock and s.cp != count-1:
                lines[key].setdefault(s.cp, s)
    if len(engines) != 16 or len(end) != 64 or len(lines) != 48:
        raise ValueError(f'Incomplete practice in {path}')
    for (driver, lap), line in lines.items():
        line[0] = end[driver, lap]
        line[count] = end[driver, lap+1]
        if line[count].clock <= line[0].clock:
            raise ValueError('Invalid lap clock')
    return dict(lines)


def gates(runs, count, spacing):
    """Split near common straights. Avoid measuring on diverging paths."""
    lines = [line for field in runs for line in field.values()]
    candidates = []
    for cp in range(3, count-2):
        samples = [r[cp] for r in lines if cp in r]
        if len(samples) < len(lines)*.96:
            continue
        phase = [(r[cp].clock-r[0].clock)/(r[count].clock-r[0].clock) for r in lines if cp in r]
        mid = median(phase)
        if not .04 < mid < .96 or mean(abs(x-mid) for x in phase) > .052:
            continue
        # A consistent heading is a better handoff than the apex itself.
        angles = [r.yaw*math.tau/4096 for r in samples]
        straight = math.hypot(mean(map(math.sin, angles)), mean(map(math.cos, angles)))
        speed = median(s.speed for s in samples)
        quality = (1-straight)*2 + max(0, 15500-speed)/20000 + 1-len(samples)/len(lines)
        candidates.append((cp, mid, quality))
    seconds = median((r[count].clock-r[0].clock)/TICKS for r in lines)
    parts = max(3, round(seconds / spacing))
    boundary = [0]
    last = 0
    for i in range(1, parts):
        choices = [(abs(t*parts-i)+q,cp,t) for cp,t,q in candidates
                   if cp > boundary[-1] and (t-last)*parts > .55 and abs(t*parts-i) < .48]
        if choices:
            _, cp, last = min(choices)
            boundary.append(cp)
    return boundary+[count]


def energy(s):
    # A fast exit with enough reserve to carry the next section can
    # be worth more than a slightly faster crossing of the timing gate.
    return min(max(0,s.reserves),2400)/13000 + max(0,min(s.speed,23000)-10000)/45000


def frame(samples):
    return (median(s.x for s in samples), median(s.z for s in samples),
            mean(math.sin(s.yaw*math.tau/4096) for s in samples),
            mean(math.cos(s.yaw*math.tau/4096) for s in samples),
            median(s.speed for s in samples), median(s.reserves for s in samples))


def handoff(a,b):
    # Penalise changing approaches if the assumed entry could not
    # reasonably follow the previous exit. Time units are seconds.
    distance = math.hypot(a[0]-b[0],a[1]-b[1])
    heading = math.hypot(a[2]-b[2],a[3]-b[3])
    return (.035 + distance/4200 + heading*.35 + max(0,b[4]-a[4])/34000 +
            max(0,min(2200,b[5])-max(0,a[5]))/9200)


def sequence_cost(samples, weight):
    costs = [(b.clock-a.clock)/TICKS + weight*(energy(a)-energy(b)) for a,b in samples]
    # Include the slower runs. Falling or losing a chain costs real time.
    return .48*mean(costs) + .32*median(costs) + .2*sorted(costs)[len(costs)//4]



def runway(lines, cp, end):
    """How much charge would bridge the next gap between real boosts?

    Look forward through the next connected section. The reserve countdown
    stops falling at a pad and climbs on a boost. An abrupt loss indicates
    a collision or braking, which cannot be covered by banking extra time.
    """
    windows = []
    for line in lines:
        if cp not in line or end not in line:
            continue
        entry = line[cp]
        previous = entry
        for sample in sorted((s for s in line.values() if entry.clock < s.clock <= line[end].clock),
                             key=lambda s:s.clock):
            spent = previous.reserves - sample.reserves
            elapsed = sample.clock - previous.clock
            if spent > elapsed + 64:
                # Lost a chain during this interval.
                break
            if sample.reserves > max(0, previous.reserves-elapsed) + 64:
                windows.append(min(3200, previous.clock-entry.clock + elapsed/2))
                break
            if sample is line[end] or sample.clock-entry.clock >= 3200:
                windows.append(min(3200, sample.clock-entry.clock))
                break
            previous = sample
    if not windows:
        return 0
    return sorted(windows)[int(.65*(len(windows)-1))]


def budgeted_cost(pairs, need):
    """Reward charge on the exit only where practice found a use for it."""
    costs = []
    for a,b in pairs:
        value = min(need, max(0,b.reserves)) * min(1.2, b.fire/3600) / TICKS
        costs.append((b.clock-a.clock)/TICKS + .75*energy(a) - .22*value
                     - min(b.speed,20000)/85000)
    return .44*mean(costs) + .26*median(costs) + .30*sorted(costs)[len(costs)//4]


def plan(runs, boundaries, engine, weight=1):
    """Shortest path through the practiced approaches with compatible exits."""
    fields = [[v for v in r.values() if v[0].engine == engine] for r in runs]
    if min(map(len,fields)) < 6:
        raise ValueError('Insufficient samples for an engine')
    states = {}
    for index,(a,b) in enumerate(zip(boundaries, boundaries[1:])):
        need = 0
        if weight is None and index+2 < len(boundaries):
            need = runway([line for group in fields for line in group], b,boundaries[index+2])
        next_states = {}
        for tactic,lines in enumerate(fields):
            pairs = [(r[a],r[b]) for r in lines if a in r and b in r and r[b].clock>r[a].clock]
            if len(pairs)<.72*len(lines):
                continue
            start,end = [frame([p[k] for p in pairs]) for k in (0,1)]
            score = budgeted_cost(pairs,need) if weight is None else sequence_cost(pairs,weight)
            score += 0 if not tactic else .024
            switch = (0,[])
            if states:
                switch = min((cost + (handoff(exit_pos,start) if prev!=tactic else 0), path)
                             for prev,(cost,path,exit_pos) in states.items())
            next_states[tactic] = switch[0]+score, switch[1]+[tactic], end
        if not next_states:
            return [0]*(len(boundaries)-1)
        states = next_states
    return min(states.values())[1]


def learn(paths, count, spacing=5, weight=1):
    runs = [traces(p,count) for p in paths]
    for run in runs[1:]:
        if any(r[0].engine!=runs[0][k][0].engine for k,r in run.items()):
            raise ValueError('Incompatible practice engines')
    cuts = gates(runs,count,spacing)
    return {'checkpoints':count, 'starts':cuts[:-1],
            'engines':{name:[ACTIONS[i] for i in plan(runs,cuts,e,weight)] for e,name in enumerate(ROAD_ENGINES)}}


def matrix(record):
    sections = record['starts']
    count = record['checkpoints']
    if not sections or sections[0]!=0 or sections!=sorted(set(sections)) or sections[-1]>=count:
        raise ValueError('Invalid sequence boundaries')
    rows = [record['engines'][k] for k in ROAD_ENGINES]
    if any(len(r)!=len(sections) for r in rows):
        raise ValueError('Each engine needs one approach per section')
    output = []
    for i,(a,b) in enumerate(zip(sections, sections[1:]+[count])):
        output.extend([[ACTIONS.index(r[i]) for r in rows]] * (b-a))
    return output

def grade(grid):
    times = [row['race_clock_units']/TICKS for row in grid]
    return .45*median(times)+.35*mean(times)+.2*min(times)


def promote(records, groups):
    """Only admit tactics that survive whole races on independent test seeds."""
    seeds = sorted(groups['default'])
    if len(seeds)<2 or any(sorted(g)!=seeds for g in groups.values()):
        raise ValueError('Compare at least two equal sets of validation seeds')
    learned = {}
    for level in records[next(iter(records))]:
        n = int(level)
        # Exposed hazards vary with arrival time. A clean engine subset
        # cannot certify a new line that trips the rest of a clean field.
        clean = {name: all(not row['rescues'] for field in runs.values() for row in field[n])
                 for name,runs in groups.items()}
        choices = {}
        for e,key in enumerate(ROAD_ENGINES):
            costs = {}
            incidents = {}
            for name in groups:
                costs[name] = []
                incidents[name] = []
                for seed in seeds:
                    rows = groups[name][seed][n]
                    for x,y in zip(groups['default'][seed][n], rows):
                        if any(x[k]!=y[k] for k in ('character_id','engine','start','seed')):
                            raise ValueError('Incomparable grids')
                    drivers = [row for row in rows if row['engine']==e]
                    costs[name].append(grade(drivers))
                    incidents[name].append(sum(r['rescues'] for r in drivers))
            best = .10
            choices[key] = 'default'
            for name in records:
                gains = [u-v for u,v in zip(costs['default'],costs[name])]
                penalty = sum(incidents['default'])-sum(incidents[name])
                if clean['default'] and not clean[name]:
                    continue
                if penalty<0 or min(gains)<-.15:
                    continue
                score = mean(gains)*.6 + min(gains)*.4 + min(1,penalty)*.2
                if score>best:
                    best = score
                    choices[key] = name
        # Merge different segmentations for the four engines, coalescing
        # equal neighbours. Unreliable combinations use the original logic.
        count = records[next(iter(records))][level]['checkpoints']
        data = {key:matrix(r[level]) for key,r in records.items()}
        grid = [[data[name][cp][e] if name!='default' else 0
                 for e,name in enumerate(choices.values())] for cp in range(count)]
        starts = [0]+[i for i in range(1,count) if grid[i]!=grid[i-1]]
        learned[level] = {'checkpoints':count, 'starts':starts, 'engines':{
            key:[ACTIONS[grid[i][e]] for i in starts] for e,key in enumerate(ROAD_ENGINES)}}
    return learned

def extract_splits(root, labels, output):
    """Convert normal CTR_AI_TRACE=1 validation logs into compact training data."""
    from compare_trial_fields import read_group
    results, (_,seed) = read_group(root, labels)
    output.mkdir(parents=True, exist_ok=True)
    for label in labels:
        folder = root/'debug/spectator-ai'/label
        for level in json.loads((folder/'results.json').read_text())['tracks']:
            n = int(level)
            rows = results[n]
            last = {}
            with (folder/f'{n:02}/race.csv').open(newline='') as source:
                reader = csv.reader(source)
                header = next(reader)
                indexes = [header.index(k) for k in ('driver','ms','laps','checkpoint','x','z',
                                                     'forward_speed','reserves','fire_cap','yaw','state')]
                event = header.index('event')
                with (output/f'{n}.csv').open('w',newline='') as destination:
                    writer = csv.writer(destination)
                    for row in reader:
                        if row[event] not in ('control_sample','link_sample','lap'):
                            continue
                        d,clock,lap,cp,*values = map(int, map(row.__getitem__,indexes))
                        if last.get(d)!=(lap,cp):
                            writer.writerow([d,rows[d]['engine'],max(0,clock-32),lap,cp,*values])
                            last[d] = lap,cp
            if len(last)!=16 or any(lap!=3 for lap,cp in last.values()):
                raise ValueError(f'Missing lap gates in {folder}/{n:02}')
            if sum(1 for _ in (output/f'{n}.csv').read_text().splitlines()) <= 64:
                raise ValueError('Re-run practice with CTR_AI_TRACE=1')
    return seed


def candidates(navigation, folder):
    """Each input is the result of --drill <action> for the whole catalogue."""
    plans = {'near':{}, 'full':{}, 'budget':{}}
    for path in sorted(navigation.glob('*.json')):
        network = json.loads(path.read_text())
        n = str(network['settings']['level'])
        count = network['checkpoints']
        files = [folder/name/(n+'.csv') for name in ACTIONS]
        plans['near'][n] = learn(files[:4], count, 3.6, 1.6)
        plans['full'][n] = learn(files, count, 5.7, .82)
        plans['budget'][n] = learn(files, count, 4.2, None)
    if not plans['near']:
        raise ValueError('Missing navigation data')
    return plans


def select_fields(root, labels):
    from compare_trial_fields import read_group
    groups = {}
    for name,fields in labels.items():
        groups[name] = {}
        binary = None
        for group in fields:
            grid,(digest,seed) = read_group(root,group)
            if seed in groups[name] or binary not in (None,digest):
                raise ValueError('Duplicate validation seed or mismatched build')
            binary = digest
            groups[name][seed] = grid
    return groups


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('root', type=Path, help='Native game root')
    parser.add_argument('workspace', type=Path, help='Separate offline practice output directory')
    parser.add_argument('--practice', type=Path, help='JSON mapping each drill name to its validation labels')
    parser.add_argument('--select', type=Path, help='JSON mapping default and candidate names to groups of labels')
    parser.add_argument('--fit',action='store_true',help='Fit again using already extracted split files')
    args = parser.parse_args()
    if not any((args.practice,args.select,args.fit)):
        parser.error('Provide a practice manifest, --fit or --select')
    root = args.root.absolute()
    folder = args.workspace
    if args.practice:
        labels = json.loads(args.practice.read_text())
        seeds = {extract_splits(root,labels[name],folder/name) for name in ACTIONS}
        if len(seeds)!=1:
            raise ValueError('Use matching practice seeds')
        (folder/'seed.txt').write_text(str(seeds.pop()))
    if args.practice or args.fit:
        for name,records in candidates(root/'game/Vehicle/navigation',folder).items():
            (folder/(name+'.json')).write_text(json.dumps(records,indent=1)+'\n')
    if args.select:
        groups = select_fields(root,json.loads(args.select.read_text()))
        if set(groups) != {'default','near','full','budget'}:
            raise ValueError('Expected default, near, full and budget groups')
        if int((folder/'seed.txt').read_text()) in groups['default']:
            raise ValueError('Practice and selection must use different seeds')
        records = {k:json.loads((folder/(k+'.json')).read_text()) for k in groups if k!='default'}
        chosen = promote(records,groups)
        (folder/'sequences.json').write_text(json.dumps(chosen,indent=1)+'\n')


if __name__ == '__main__':
    main()
