"""Offline spatial reference import, matching game/GhostReplay.c's retail format.

No ghost state, speed or input is applied to a live racer. The guide compiler
still validates floor support and the road graph owns allowed shortcuts.
"""
import struct


def decode_positions(data, level, kind='oxide', *, timed=False):
    if kind not in ('tropy', 'oxide'):
        raise ValueError('Reference ghost must be tropy or oxide')
    def u32(at):
        if at < 0 or at+4 > len(data): raise ValueError('Truncated ghost table')
        return struct.unpack_from('<I', data, at)[0]
    table=u32(0x134)
    if u32(table)<6: raise ValueError('Level has no original ghost pair')
    header=u32(table+4+(4 if kind=='tropy' else 5)*4)
    if header+40>len(data): raise ValueError('Truncated ghost header')
    version,size,track,character=struct.unpack_from('<4h',data,header)
    if version!=-4 or track!=level or size<=0 or header+40+size>len(data):
        raise ValueError('Invalid reference ghost header')
    tape=data[header+40:header+40+size]
    sizes={128:11,129:3,130:6,131:2,132:1}
    pos=None; points=[]; at=0; anchors=[]; clock=0
    signed16=lambda x:(x+32768)%65536-32768
    while at<len(tape):
        op=tape[at]; size=sizes.get(op,5)
        if at+size>len(tape): raise ValueError('Truncated ghost packet')
        if op==128:
            if anchors:
                clock += struct.unpack_from('>H', tape, at+7)[0]
            anchors.append((len(points), clock))
            pos=[signed16(v*8) for v in struct.unpack_from('>3h',tape,at+1)]
            points.append(pos.copy())
        elif op==132:
            if pos is None: raise ValueError('Idle before absolute ghost position')
            points.append(pos.copy())
        elif op not in sizes:
            if pos is None: raise ValueError('Velocity before absolute ghost position')
            pos=[signed16(p+v*8) for p,v in zip(pos,struct.unpack_from('3b',tape,at))]
            points.append(pos.copy())
        at+=size
    if len(points)<3: raise ValueError('Ghost has no usable trajectory')
    metadata = {'kind':kind,'character':character,'race_units':u32(header+16),'position_packets':len(points)}
    if timed:
        # GhostReplay interpolates position packets between absolute timestamp
        # anchors. Animation/boost packets consume no position interval.
        if anchors[-1][0] != len(points)-1:
            raise ValueError('Timed reference needs a closing absolute position')
        times = [0.0] * len(points)
        for (first, start), (last, end) in zip(anchors, anchors[1:]):
            if end < start:
                raise ValueError('Ghost timestamps must be monotonic')
            for index in range(first, last+1):
                times[index] = start + (end-start)*(index-first)/(last-first)
        metadata['sample_clock_units'] = times
    return points, metadata


def select_lap(points, network, floor_at, lap=1):
    """Use checkpoint wrap, not proximity across nearby opposing lanes."""
    count=network['checkpoints']; previous=None; boundaries=[0]
    for i,p in enumerate(points):
        support=floor_at(network['nodes'],p)
        if support is None: continue
        cp=network['nodes'][support[1]]['cp']
        if previous is not None and previous>count*.75 and cp<count*.25 and i-boundaries[-1]>20:
            boundaries.append(i)
        previous=cp
    boundaries.append(len(points))
    if lap<0 or lap+1>=len(boundaries): raise ValueError('Requested complete reference lap is unavailable')
    chosen=points[boundaries[lap]:boundaries[lap+1]]
    if len(chosen)<20: raise ValueError('Reference lap is too short')
    return chosen, boundaries
