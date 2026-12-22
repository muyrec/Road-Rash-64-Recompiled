import json, struct, collections, rabbitizer as rz
R = open('/home/claude/rr64ed/orig.z64', 'rb').read(); FL = json.load(open('funcs.json'))['funcs']; F = dict(map(tuple, FL))
names = json.load(open('names.json'))
W = lambda v: struct.unpack_from('>I', R, v - 0x80000400 + 0x1000)[0]
calls = collections.defaultdict(set); callers = collections.defaultdict(set); feat = {}
HW = {0xA404: 'SP', 0xA410: 'DP', 0xA430: 'MI', 0xA440: 'VI', 0xA450: 'AI', 0xA460: 'PI', 0xA480: 'SI', 0xA470: 'RI', 0xA3F0: 'RDRAM', 0xBFC0: 'PIF', 0xB000: 'CART'}
for a, n in FL:
    f = set(); hi = {}
    for v in range(a, a + n, 4):
        i = rz.Instruction(W(v), vram=v); m = i.getOpcodeName()
        if m in ('jal',): calls[a].add(i.getInstrIndexAsVram()); callers[i.getInstrIndexAsVram()].add(a)
        if m == 'j' and i.getInstrIndexAsVram() in F and i.getInstrIndexAsVram() != a: calls[a].add(i.getInstrIndexAsVram()); callers[i.getInstrIndexAsVram()].add(a)
        if m == 'lui':
            k = i.getProcessedImmediate() & 0xFFFF
            if k in HW: f.add(HW[k])
        if m in ('mfc0', 'mtc0'): f.add(m + ':' + str(W(v) >> 11 & 31))
        if m in ('cache', 'eret', 'tlbp', 'tlbr', 'tlbwi', 'cfc1', 'ctc1', 'syscall', 'sync'): f.add(m)
    feat[a] = f
json.dump({'calls': {hex(k): sorted(map(hex, v)) for k, v in calls.items()}, 'callers': {hex(k): sorted(map(hex, v)) for k, v in callers.items()}, 'feat': {hex(k): sorted(v) for k, v in feat.items()}}, open('graph.json', 'w'))
if __name__ == '__main__':
    import sys
    lo = int(sys.argv[1], 16) if len(sys.argv) > 1 else 0x80080000
    for a, n in FL:
        if a < lo: continue
        print(f'{a:08x} {n:5x} in{len(callers[a]):3d} out{len(calls[a]):3d} {names.get(hex(a),""):22s} {",".join(sorted(feat[a]))}')
