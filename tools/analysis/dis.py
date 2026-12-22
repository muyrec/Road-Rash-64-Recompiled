"""dis.py ADDR [ADDR...]: print a function with calls marked"""
import json, sys, struct, rabbitizer as rz
R = open('/home/claude/rr64ed/orig.z64', 'rb').read(); F = dict(map(tuple, json.load(open('funcs.json'))['funcs']))
names = json.load(open('names.json')) if __import__('os').path.exists('names.json') else {}
W = lambda v: struct.unpack_from('>I', R, v - 0x80000400 + 0x1000)[0]
for a in sys.argv[1:]:
    a = int(a, 16); n = F.get(a, 0x40); print(f'--- {a:08x} size {n:#x} {names.get(hex(a), "")}')
    for v in range(a, a + n, 4):
        i = rz.Instruction(W(v), vram=v); t = i.disassemble()
        if i.getOpcodeName() in ('jal', 'j'):
            x = i.getInstrIndexAsVram(); t += '   ; ' + names.get(hex(x), '')
        print(f'{v:08x}  {t}')
