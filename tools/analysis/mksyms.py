"""Writes the N64Recomp symbol file and config from funcs.json and names.json."""
import json
F = json.load(open('funcs.json'))['funcs']; names = json.load(open('names.json'))
ignore = json.load(open('ignore.json')) if __import__('os').path.exists('ignore.json') else []
REIMPL = set(open('reimpl.txt').read().split())
stubs = ['osSyncPrintf'] + (open('extra_stubs.txt').read().split() if __import__('os').path.exists('extra_stubs.txt') else [])
# functions with instructions a recompiled program can't run (cache control, exceptions, TLB, timer registers)
g = json.load(open('graph.json'))['feat']
for a, n in F:
    nm = names.get(hex(a), f'func_{a:08X}')
    bad = [f for f in g.get(hex(a), []) if f in ('cache', 'eret', 'tlbp', 'tlbr', 'tlbwi', 'sync') or (f.startswith('m') and 'c0:' in f and not f.endswith(':12'))]
    if bad and nm not in stubs and nm not in REIMPL: stubs.append(nm)
# libultra internals only reached from replaced functions: not needed, and some are exception-vector code
calls = json.load(open('graph.json'))['callers']; LIB = 0x80088CD0
dead = {hex(a) for a, n in F if a >= LIB and names.get(hex(a)) not in REIMPL}
gamerefs = set(json.load(open('gamerefs.json'))) if __import__('os').path.exists('gamerefs.json') else set()
changed = True
while changed:
    changed = False
    for a in list(dead):
        live = [c for c in calls.get(a, []) if c not in dead and names.get(c) not in REIMPL]
        if live or a in gamerefs: dead.discard(a); changed = True
for a, n in F:
    nm = names.get(hex(a), f'func_{a:08X}')
    if hex(a) in dead and nm not in stubs: stubs.append(nm)
print('stubbed', len(stubs))
BASE, END = 0x80000400, 0x800A98C0
# code that jumps into the middle of a neighbouring function (shared tails): cover that function too
import struct, bisect, rabbitizer as rz
R = open('rom.z64', 'rb').read(); W = lambda v: struct.unpack_from('>I', R, v - BASE + 0x1000)[0]
starts = [a for a, n in F]; size = dict(F); grown = 0
for _ in range(3):
    for a, n in F:
        for v in range(a, a + size[a], 4):
            i = rz.Instruction(W(v), vram=v); m = i.getOpcodeName()
            t = i.getInstrIndexAsVram() if m == 'j' else i.getBranchVramGeneric() if (i.isBranch() or i.isBranchLikely()) else None
            if t is None or a <= t < a + size[a] or t in size: continue
            k = bisect.bisect_right(starts, t) - 1
            if k >= 0 and starts[k] < t < starts[k] + size[starts[k]]:
                end = starts[k] + size[starts[k]]
                if end - a > size[a]: size[a] = end - a; grown += 1
F = [(a, size[a]) for a, n in F]
print('functions grown to cover shared code', grown)
out = ['[[section]]', 'name = ".text"', f'rom = 0x1000', f'vram = {BASE:#x}', f'size = {END - BASE:#x}', '', 'functions = [']
for a, n in F:
    nm = names.get(hex(a), f'func_{a:08X}')
    out.append(f'    {{ name = "{nm}", vram = {a:#x}, size = {n:#x} }},')
out.append(']')
open('syms.toml', 'w').write('\n'.join(out) + '\n')
cfg = f'''[input]
entrypoint = {BASE:#x}
output_func_path = "out/funcs"
symbols_file_path = "syms.toml"
rom_file_path = "rom.z64"
functions_per_output_file = 50

[patches]
stubs = {json.dumps(stubs)}
ignored = {json.dumps(ignore)}
'''
open('rr64.toml', 'w').write(cfg)
print(len(F), 'functions,', len(names), 'named,', len(ignore), 'ignored')
