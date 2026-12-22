"""Finds Road Rash 64's functions: start addresses and sizes, for N64Recomp.
Everything is in one code block: ROM 0x1000 -> RAM 0x80000400, ending where .bss starts."""
import struct, sys, json
import rabbitizer as rz
ROM = open(sys.argv[1] if len(sys.argv) > 1 else '/home/claude/rr64ed/orig.z64', 'rb').read()
BASE, END, ROMOFF = 0x80000400, 0x800A98C0, 0x1000
def word(v): return struct.unpack_from('>I', ROM, v - BASE + ROMOFF)[0]
def ins(v): return rz.Instruction(word(v), vram=v)
RSP = (0x8007DC88, 0x8007FD50)   # RSP microcode (rspboot, F3DEX, audio) sits inside the code block
def inseg(v): return BASE <= v < END and not v & 3 and not RSP[0] <= v < RSP[1]
cache = {}
def reg(i, f):
    try: return getattr(i, f)
    except RuntimeError: return None
def I(v):
    if v not in cache: cache[v] = ins(v)
    return cache[v]
def valid(i): return i.isValid() and not i.isImplemented() is False

def jumptable(v):
    """targets of a jr through a table, found from the lui/lw pattern just before it"""
    r = reg(I(v),'rs'); base = None; lo = 0; hi = None; n = None
    for k in range(1, 16):
        p = I(v - 4 * k); m = p.getOpcodeName()
        if m == 'lw' and reg(p,'rt') == r and base is None: base = p.rs; lo = p.getProcessedImmediate()
        elif base is not None and m == 'addiu' and reg(p,'rt') == base and reg(p,'rs') == base: lo += p.getProcessedImmediate()
        elif base is not None and m == 'lui' and reg(p,'rt') == base: hi = p.getProcessedImmediate(); break
        elif m == 'sltiu' and n is None: n = p.getProcessedImmediate()
    for k in range(16, 40):
        p = I(v - 4 * k)
        if n is None and p.getOpcodeName() == 'sltiu': n = p.getProcessedImmediate()
    if hi is None: return None
    t = ((hi << 16) + lo) & 0xFFFFFFFF; out = []
    if not inseg(t): return None
    for e in range(n or 256):
        if not inseg(t + 4 * e): break
        w = word(t + 4 * e)
        if not inseg(w) or abs(w - v) > 0x8000: break
        out.append(w)
    return t, out

starts = {BASE}
other = set()   # starts found from pointers or gaps
def scan_jal():
    for v in range(BASE, END, 4):
        i = I(v)
        if i.getOpcodeName() == 'jal':
            t = i.getInstrIndexAsVram()
            if inseg(t): starts.add(t)
scan_jal()

def explore(s, known):
    seen = set(); work = [s]; tails = set(); bad = False; tables = []
    while work:
        v = work.pop()
        while True:
            if v in seen or not inseg(v): break
            i = I(v)
            if not i.isValid(): bad = True; break
            seen.add(v); m = i.getOpcodeName()
            if i.isBranch() or i.isBranchLikely():
                work.append(i.getBranchVramGeneric()); seen.add(v + 4)
                if i.isUnconditionalBranch(): break
                v += 8; continue
            if m == 'j':
                t = i.getInstrIndexAsVram(); seen.add(v + 4)
                if t in known and t != s: tails.add(t)
                else: work.append(t)
                break
            if i.isJrRa(): seen.add(v + 4); break
            if m == 'jr':
                seen.add(v + 4); jt = jumptable(v)
                if jt: tables.append(jt[0]); work.extend(jt[1])
                break
            if m == 'jal': seen.add(v + 4); v += 8; continue
            if m == 'break': break
            v += 4
    return seen, tails, bad, tables

# pointers in data to code that looks like a function start
def looks_start(v):
    i = I(v); return i.getOpcodeName() == 'addiu' and getattr(reg(i,'rs'),'value',-1) == 29 and getattr(reg(i,'rt'),'value',-1) == 29 and i.getProcessedImmediate() < 0

for rnd in range(12):
    known = sorted(starts); funcs = {}; tables = set()
    for k, s in enumerate(known):
        seen, tails, bad, tb = explore(s, starts)
        nxt = known[k + 1] if k + 1 < len(known) else END
        body = [x for x in seen if s <= x < nxt]
        funcs[s] = (max(body) + 4 - s if body else 4, bad)
        tables.update(tb)
    tabwords = set()
    for t in tables:
        for e in range(256):
            if not inseg(t + 4 * e): break
            tabwords.add(t + 4 * e)
    covered = set()
    for s, (n, _) in funcs.items(): covered.update(range(s, s + n, 4))
    added = 0
    # function pointers in data
    for v in range(BASE, END, 4):
        if v in covered or v in tabwords: continue
        w = word(v)
        if inseg(w) and w not in starts and w not in covered and looks_start(w): starts.add(w); other.add(w); added += 1
    # code right after a function that starts with a stack frame
    for s, (n, _) in funcs.items():
        v = s + n
        while inseg(v) and word(v) == 0 and v not in starts: v += 4
        if inseg(v) and v not in starts and v not in covered and looks_start(v): starts.add(v); other.add(v); added += 1
    # leaf functions without a stack frame, reached only through pointers: fill gaps with clean code
    ordered = sorted(funcs.items()); prev = BASE
    for gs, (gn, _) in ordered + [(END, (0, 0))]:
        a = prev
        while a < gs:
            while a < gs and word(a) == 0: a += 4
            if a >= gs: break
            seen, _t, bad, _tb = explore(a, starts)
            if not bad and seen and max(seen) < gs and min(seen) >= a and a not in starts and I(a).isValid():
                starts.add(a); other.add(a); added += 1; a = max(seen) + 4
            else:
                a += 4
                while a < gs and not (word(a - 8) == 0x03E00008 or (word(a - 8) >> 26) in (2,) or not inseg(a - 4)): a += 4
        prev = max(prev, gs + gn)
    # keep only call targets that real code calls (jal-looking words also turn up in data and RSP code)
    good = set()
    for st, (n, b) in funcs.items():
        if not b: good.update(range(st, st + n, 4))
    called = set()
    for v in good:
        i = I(v)
        if i.getOpcodeName() == 'jal': called.add(i.getInstrIndexAsVram())
    for st, (n, b) in list(funcs.items()):
        if b and st not in other and st not in called: starts.discard(st); added += 1
    print('round', rnd, 'functions', len(funcs), 'new', added, file=sys.stderr)
    if not added: break

# a start found only by looking at gaps must be referenced somewhere: a data word or a lui/addiu pair in code
refs = set()
for v in range(BASE, END, 4):
    w = word(v)
    if inseg(w): refs.add(w)
hi = {}
for st, (n, b) in funcs.items():
    for v in range(st, st + n, 4):
        i = I(v); m = i.getOpcodeName()
        if m == 'lui': hi[reg(i, 'rt')] = i.getProcessedImmediate() << 16
        elif m in ('addiu', 'ori') and reg(i, 'rs') in hi:
            refs.add((hi[reg(i, 'rs')] + (i.getProcessedImmediate() if m == 'addiu' else i.getImmediate())) & 0xFFFFFFFF)
called = set()
for st, (n, b) in funcs.items():
    for v in range(st, st + n, 4):
        i = I(v)
        if i.getOpcodeName() in ('jal', 'j'): called.add(i.getInstrIndexAsVram())
dropped = [st for st in funcs if st in other and st not in refs and st not in called and st != BASE and not looks_start(st)]
# keep clean unreferenced gap code (some is reached only through pointers built at runtime),
# but not data that happens to decode: wild branches, traps, 64-bit ops, odd opcodes
BADOPS = ('tnei','teqi','tgei','tlti','tne','teq','tge','tlt','tltu','tgeu','tgei','tltiu','tgeiu','syscall','cache','eret',
          'ldl','ldr','sdl','sdr','lld','scd','ll','sc','lwl','lwr','swl','swr','mfc0','mtc0','ctc1','cfc1','lwc2','swc2','ldc2','sdc2')
def plausible(st, n):
    if n < 8 or not I(st + n - 8).isJrRa(): return False
    for v in range(st, st + n, 4):
        if word(v) == 0: continue
        if I(v).modifiesRd() and getattr(reg(I(v), 'rd'), 'value', -1) == 0: return False
        if I(v).modifiesRt() and getattr(reg(I(v), 'rt'), 'value', -1) == 0: return False
        i = I(v); m = i.getOpcodeName()
        if m in BADOPS or (m.startswith('d') and m not in ('div','divu','div.s','div.d')): return False
        if i.isBranch() or i.isBranchLikely():
            t = i.getBranchVramGeneric()
            if not (st <= t < st + n + 8): return False
        if m in ('j', 'jal') and not inseg(i.getInstrIndexAsVram()): return False
    return True
guesses = set(dropped)
realstarts = starts - guesses
reach = set()
for st in realstarts:
    seen, _t, _b, _tb = explore(st, realstarts)
    reach.update(seen)
dropped = [st for st in dropped if st in reach or not plausible(st, funcs[st][0])]
for st in dropped: starts.discard(st)
print('unreferenced gap starts dropped', len(dropped), file=sys.stderr)
# sizes again, now that those false starts no longer cut their neighbours short
known = sorted(starts); funcs = {}
for k, s0 in enumerate(known):
    seen, tails, bad, tb = explore(s0, starts)
    nxt = known[k + 1] if k + 1 < len(known) else END
    body = [x for x in seen if s0 <= x < nxt]
    funcs[s0] = (max(body) + 4 - s0 if body else 4, bad)
jaltargets = set(); datarefs = set()
for v in range(BASE, END, 4):
    i = I(v)
    if i.getOpcodeName() == 'jal': jaltargets.add(i.getInstrIndexAsVram())
    if inseg(word(v)): datarefs.add(word(v))
# functions with a stack frame hiding in gaps after data (reached only through pointers)
for rnd2 in range(6):
    covered = set()
    for st, (n, b) in funcs.items(): covered.update(range(st, st + n, 4))
    add2 = 0
    for v in range(BASE, END, 4):
        if v in covered or v in starts or not inseg(v) or not looks_start(v): continue
        cand = set(starts)
        for _ in range(4):
            seen, _t, bad, _tb = explore(v, cand)
            inner = [x for x in cand if x in seen and x > v]
            if not inner: break
            if any(x in jaltargets or x in datarefs for x in inner): bad = True; break
            for x in inner: cand.discard(x)
        if bad or not seen or not any(I(x).isJrRa() or (I(x).getOpcodeName() == 'j' and I(x).getInstrIndexAsVram() in seen) for x in seen): continue
        if any(x in covered and x not in starts and not any(st in seen for st in starts if st <= x < st + funcs.get(st, (0,0))[0]) for x in seen): continue
        for x in set(starts) - cand: starts.discard(x); print('merged false start', hex(x), 'into', hex(v), file=sys.stderr)
        starts.add(v); other.add(v); add2 += 1
    known = sorted(starts); funcs = {}
    for k, s0 in enumerate(known):
        seen, tails, bad, tb = explore(s0, starts)
        nxt = known[k + 1] if k + 1 < len(known) else END
        body = [x for x in seen if s0 <= x < nxt]
        funcs[s0] = (max(body) + 4 - s0 if body else 4, bad)
    print('frame starts in gaps', add2, file=sys.stderr)
    if not add2: break


# any code address that data or a lui/addiu pair points at, outside known functions, is a function
for rnd3 in range(4):
    covered = set()
    for st, (n, b) in funcs.items(): covered.update(range(st, st + n, 4))
    ptr = set()
    for v in range(BASE, END, 4):
        if v in covered: continue
        w = word(v)
        if inseg(w): ptr.add(w)
    for st, (n, b) in funcs.items():
        hi = {}
        for v in range(st, st + n, 4):
            i = I(v); m = i.getOpcodeName()
            if m == 'lui': hi[reg(i, 'rt')] = i.getProcessedImmediate() << 16
            elif m == 'addiu' and reg(i, 'rs') in hi:
                t = (hi[reg(i, 'rs')] + i.getProcessedImmediate()) & 0xFFFFFFFF
                if inseg(t): ptr.add(t)
    add3 = 0
    solid = set()   # code of functions that are not unverified gap guesses
    for st, (n, b) in funcs.items():
        if st not in other or st in ptr: solid.update(range(st, st + n, 4))
    for t in sorted(ptr):
        if t in solid or t in starts: continue
        seen, _t, bad, _tb = explore(t, starts)
        if bad or not seen or min(seen) < t: continue
        if any(x in solid for x in seen): continue
        if not any(I(x).isJrRa() or (I(x).getOpcodeName() == 'j' and I(x).getInstrIndexAsVram() in seen) for x in seen): continue
        starts.add(t); add3 += 1
        solid.update(seen)
    known = sorted(starts); funcs = {}
    for k, s0 in enumerate(known):
        seen, tails, bad, tb = explore(s0, starts)
        nxt = known[k + 1] if k + 1 < len(known) else END
        body = [x for x in seen if s0 <= x < nxt]
        funcs[s0] = (max(body) + 4 - s0 if body else 4, bad)
    print('pointer-only functions', add3, file=sys.stderr)
    if not add3: break
out = sorted((s, n) for s, (n, bad) in funcs.items())
bad = [hex(s) for s, (n, b) in funcs.items() if b]
code = sum(n for s, n in out)
print('functions', len(out), 'code bytes', hex(code), 'of', hex(END - BASE), 'stopped on bad instruction:', len(bad), bad[:8], file=sys.stderr)
overl = [(hex(a), hex(b)) for (a, n), (b, _) in zip(out, out[1:]) if a + n > b]
print('overlaps', len(overl), overl[:5], file=sys.stderr)
json.dump({'funcs': out, 'tables': sorted(tables)}, open('funcs.json', 'w'))
