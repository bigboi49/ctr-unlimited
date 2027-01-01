"""Validate authored normal-road forks using the existing offline flow tables."""

import statistics


def shares_junction(a, b, count):
    """Checkpoint siblings; callers must separately require a shared floor edge."""
    valid = lambda values: {cp for cp in values if cp < count}
    return bool(valid(a[4:6]) & valid(b[4:6]) or valid(a[6:8]) & valid(b[6:8]))


def compile_route_splits(network, definitions):
    nodes, edges = network['nodes'], network['edges']
    count = network['checkpoints']
    prepared = []
    for definition in definitions:
        entries, gates, joins = definition['entries'], definition['gates'], definition['joins']
        indices = entries + gates + joins
        if (not entries or len(gates) != 2 or len(joins) != 2 or len(set(gates)) != 2
                or any(gate == join for gate, join in zip(gates, joins))
                or any(type(cp) is not int or not 0 <= cp < count for cp in indices)
                or any(cp in gates + joins for cp in entries)):
            raise ValueError('A route split needs entrances, two distinct branch gates and a distinct rejoin')
        starts = [i for i, node in enumerate(nodes) if node['cp'] in entries]
        if not starts or any(not any(n['cp'] == cp for n in nodes) for cp in indices):
            raise ValueError('Route split checkpoints must contain admitted road')
        costs = [[], []]
        for mode_index, mode in enumerate(network['flows']):
            for start in starts:
                for option, gate in enumerate(gates):
                    join = joins[option]
                    node, total, visited = start, 0, set()
                    direct_node, direct_cost, direct_seen = start, 0, set()
                    while nodes[direct_node]['cp'] != join:
                        if direct_node in direct_seen or mode[join][direct_node] == 65535:
                            raise ValueError('Route split has no ordinary rejoin')
                        direct_seen.add(direct_node)
                        direct_edge = edges[mode[join][direct_node]]
                        direct_cost += direct_edge['cost']
                        direct_node = direct_edge['to']
                    for destination in (gate, join):
                        while nodes[node]['cp'] != destination:
                            key = (node, destination)
                            if key in visited:
                                raise ValueError('Route split contains a cycle')
                            visited.add(key)
                            edge_index = mode[destination][node]
                            if edge_index == 65535:
                                raise ValueError('Route split branch is disconnected')
                            edge = edges[edge_index]
                            if edge['kind'] not in (0, 2, 3) or nodes[edge['to']]['optional']:
                                raise ValueError('A normal route split cannot require an optional jump or item gate')
                            node = edge['to']
                            cp = nodes[node]['cp']
                            if destination == gate and cp == join:
                                raise ValueError('Route split passes its rejoin before its branch gate')
                            total += edge['cost']
                    if total > direct_cost * 2 + 2000:
                        raise ValueError('Route split detours around the course rather than taking a nearby branch')
                    if mode_index == 0:
                        costs[option].append(total)
        preference = definition.get('faster_gate')
        if preference is not None and (type(preference) is not int or preference not in gates):
            raise ValueError('Practised branch must identify one of its two gates')
        prepared.append(dict(entries=entries, gates=gates, joins=joins,
                             costs=[max(1, round(statistics.mean(option))) for option in costs]))
        if preference is not None:
            prepared[-1]['preferred'] = gates.index(preference) + 1
    if len(prepared) > 255:
        raise ValueError('Too many route splits for the driver choice index')
    return prepared
