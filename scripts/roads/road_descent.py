"""Find sustained curved descents on the ordinary route at export time."""
import math

# All distances are in the same world units as the driving network.
DROP = 2
NO_EDGE = 65535
RUN_UP = 16400
CHARGE_DISTANCE = 11500
ALIGN_DISTANCE = 1700
RUN_OUT = 3650
# These map directly to VehAIDescent. Mirrored bends swap the two drift inputs.
APPROACH, LEFT, RIGHT, EXIT = 1, 2, 3, 4
DESCRIPTIONS = ('NONE', 'APPROACH', 'LEFT', 'RIGHT', 'EXIT')


def _step(edge):
    # Match VehAIRoad_IsStep. Keep mandatory jumps and long landings separate.
    a, b = edge['a'], edge['b']
    return edge['kind'] == DROP and 100 < a[1]-b[1] < 560 and math.dist(a[::2], b[::2]) < 590


def _bend(lips):
    a, b, c = (point[::2] for point in lips)
    first = math.atan2(b[0]-a[0], b[1]-a[1])
    last = math.atan2(c[0]-b[0], c[1]-b[1])
    turn = math.remainder(last-first, 2*math.pi)
    if math.radians(15) <= abs(turn) <= math.radians(110):
        return LEFT if turn > 0 else RIGHT
    return 0


def descent_plan(network):
    """Follow normal flow to three descending lips and tag the lead-in and exit."""
    nodes = network['nodes']
    plan = [0] * len(nodes)
    edges = network['edges']
    if sum(map(_step, edges)) < 3:
        return plan

    def outgoing(i):
        node = nodes[i]
        if node['optional']:
            return None
        index = network['flows'][0][network['goals'][node['cp']]][i]
        if index == NO_EDGE:
            return None
        edge = edges[index]
        if nodes[edge['to']]['optional'] or (edge['kind'] and not _step(edge)):
            return None
        return edge

    for start in range(len(nodes)):
        i, distance = start, 0
        lips = []
        for _ in range(48):
            edge = outgoing(i)
            if not edge:
                break
            pos = nodes[i]['center'][::2]
            if edge['kind'] == DROP:
                lip = edge['a']
                if not lips:
                    approach = distance + math.dist(pos, lip[::2])
                    if approach >= RUN_UP:
                        break
                elif (lip[1] >= lips[-1][1]-64 or
                      not 450 <= math.dist(lips[-1][::2], lip[::2]) <= 1950):
                    break
                lips.append(lip)
                if len(lips) == 3:
                    direction = _bend(lips)
                    if direction:
                        if approach > CHARGE_DISTANCE:
                            plan[start] = APPROACH
                        elif approach > ALIGN_DISTANCE:
                            plan[start] = direction
                        else:
                            plan[start] = EXIT
                    break
            i = edge['to']
            distance += math.dist(pos, nodes[i]['center'][::2])
            if not lips and distance >= RUN_UP:
                break

    # Include parallel landings off the same lip. Traverse the chosen road
    # between drops so unrelated roads underneath cannot inherit this plan.
    pending = [i for i, mode in enumerate(plan) if mode == EXIT]
    seen = set()
    while pending:
        i = pending.pop()
        if i in seen:
            continue
        seen.add(i)
        area = nodes[i]
        for edge in edges[area['first']:area['first']+area['count']]:
            if not _step(edge) or nodes[edge['to']]['optional']:
                continue
            landing = edge['b'][::2]
            j = edge['to']
            for _ in range(12):
                if math.dist(landing, nodes[j]['center'][::2]) > RUN_OUT or plan[j] in (APPROACH, LEFT, RIGHT):
                    break
                plan[j] = EXIT
                pending.append(j)
                link = outgoing(j)
                if not link or link['kind'] == DROP:
                    break
                j = link['to']
    return plan
