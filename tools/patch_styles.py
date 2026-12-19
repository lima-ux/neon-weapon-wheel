# Patches the game's UI style catalog (platform:/data/ui/styles_catalog.zmt, a PSO file) so the quick-select wheel's
# tiles take the look of our GTA V wheel: selected tile = pastel pink -> pale cyan with a thin neon pink -> cyan edge
# (the game's separate focus frame is hidden), idle tile = dark translucent slate. Only values and pointers inside these styles change, in
# place: the file keeps its size and layout.
#
# PSO layout (game 1.0.2.1, worked out on this file):
#   'PSIN' + size, then a block table of 16-byte entries (8 bytes 0xAA, struct hash u32, block size u32).
#   Block id 1 is the array store right after the table (0x1F0); table entry i is block id i + 2.
#   A pointer is a u64: block id in the low 20 bits, byte offset in that block above them (v >> 20).
#   Styles (ebbc845f, 24 bytes): name hash u32, pad, variants array pointer (id 1), u16 count, u16 capacity.
#   Variant (936422a6, 32 bytes): Properties pointer (id 1) at +0, count at +8, field 7c3938a2 u32 at +0x14.
#   Stroke property (50465cd1, 32 bytes): colour pointer at +8, thickness f32 at +16.
#   Fill property (6909ec99, 16 bytes): pointer to a solid colour or a gradient at +0.
#   Solid colour (b9ff6d54, 16 bytes): colour hash u32 at +0, alpha u32 at +4.
#   Gradient (cb35f060, 80 bytes): records pointer at +0x40, count at +0x48.
#   Gradient record (4706e03d, 12 bytes): ratio f32, colour hash u32, alpha u32.
# Colour hashes are joaat of the lower-case colour name (main_colortable.zmt); each colour has four variants.
#
# usage: python -I patch_styles.py <COMPLETE original styles_catalog (595,480 bytes; raw\styles_catalog.original.zmt)> <output file> <SixNG JSON of the same file>
# (SixNG extract --raw cuts this file at 0x90000: do not use that copy; the game refuses it and crashes at startup)
import struct
import sys

def joaat(s):
    h = 0
    for c in s.lower().encode():
        h = (h + c) & 0xFFFFFFFF
        h = (h + (h << 10)) & 0xFFFFFFFF
        h ^= h >> 6
    h = (h + (h << 3)) & 0xFFFFFFFF
    h ^= h >> 11
    return (h + (h << 15)) & 0xFFFFFFFF

# colours (same in all four variants of the colour table)
PINK = 0x872133AA   # #ff5693
CYAN = 0xF9F9024B   # #7fffff
SLATE = 0x2ACB4E1D  # #282834 (color_app_vehicle_management_background_secondary)
CARD_IDLE = 0xE1F91A09  # #0f0f1a, nearest game colour to the GTA V idle card (#0a0e16 at 21%, from slot_idle.png)
WHITE = joaat('color_background_light')  # #f9f9f9
# the GTA V card, matched to the nearest colours of the game's table (same in all four variants)
CARD_TOP = 0xB4DA4C93     # #ffc3ec pastel pink
CARD_BOTTOM = 0x46F9C3FF  # #aedbf2 pale cyan
EDGE_TOP = 0x819B7692     # #ff7fff neon pink
EDGE_BOTTOM = 0x5F4DF270  # #e9fffb near-white cyan (color_meter_stamina_refill)
FRAME = 'INVENTORY_TRAY_COMBAT_CROSS_ITEM_SELECTED'  # the focus outline around the selected tile

SELECTED = ['INVENTORY_TILE_LARGE_BACKGROUND_SELECTED', 'INVENTORY_TILE_SMALL_BACKGROUND_SELECTED']
ENABLED = ['INVENTORY_TILE_LARGE_BACKGROUND_ENABLED', 'INVENTORY_TILE_SMALL_BACKGROUND_ENABLED']

STRUCT_STYLE, STRUCT_VARIANT = 0xEBBC845F, 0x936422A6
STRUCT_STROKE, STRUCT_FILL = 0x50465CD1, 0x6909EC99
STRUCT_SOLID, STRUCT_GRADIENT, STRUCT_RECORD = 0xB9FF6D54, 0xCB35F060, 0x4706E03D

src, dst = sys.argv[1], sys.argv[2]
b = bytearray(open(src, 'rb').read())
assert b[:4] == b'PSIN'
u32 = lambda o: struct.unpack_from('<I', b, o)[0]
u64 = lambda o: struct.unpack_from('<Q', b, o)[0]
f32 = lambda o: struct.unpack_from('<f', b, o)[0]

# block table: id -> struct hash; starts are found from the data below (blocks are padded to each struct's alignment)
ids = {}
o = 0x10
while b[o:o + 8] == b'\xAA' * 8:
    ids[len(ids) + 2] = u32(o + 8)
    o += 16
ARRAYS = o
assert ARRAYS == 0x1F0, hex(ARRAYS)
by_struct = {h: i for i, h in ids.items()}
sizes = {}
o = 0x10
for i in sorted(ids):
    sizes[i] = u32(o + 12)
    o += 16

def est_starts():
    pos, out = ARRAYS + 0x14BF8, {}
    for i in sorted(ids):
        out[i] = pos
        pos += sizes[i]
    return out
EST = est_starts()

def ptr(v):
    return v & 0xFFFFF, v >> 20

def find_start(bid, check):
    # the real start is the estimate plus alignment padding; exactly one candidate may pass
    hits = []
    for adj in range(-0x40, 0x80, 4):
        try:
            if check(EST[bid] + adj):
                hits.append(EST[bid] + adj)
        except (struct.error, AssertionError, KeyError):
            pass
    if len(hits) != 1:
        raise SystemExit('block %d (%08x): %d candidate starts %s' % (bid, ids[bid], len(hits), [hex(h) for h in hits]))
    return hits[0]

# style block: the name hashes of the four styles must sit 24 bytes apart in order of the decoded list
STY = by_struct[STRUCT_STYLE]
def style_ok(s):
    n = sizes[STY] // 24
    return all(u32(s + 24 * k + 4) == 0 and (u64(s + 24 * k + 8) & 0xFFFFF) in (0, 1) for k in (0, 1, n - 1))
S_STY = find_start(STY, style_ok)
names = {u32(S_STY + 24 * k): k for k in range(sizes[STY] // 24)}

def style_variants(name):
    k = names[joaat(name)]
    so = S_STY + 24 * k
    bid, off = ptr(u64(so + 8))
    count = struct.unpack_from('<H', b, so + 16)[0]
    assert bid == 1, name
    return [u64(ARRAYS + off + 8 * i) for i in range(count)]

S_SOLID = find_start(by_struct[STRUCT_SOLID], lambda s: u32(s) == joaat('color_white') and u32(s + 4) == 100 and u32(s + 16) == joaat('color_white'))
VAR, STROKE, FILL = by_struct[STRUCT_VARIANT], by_struct[STRUCT_STROKE], by_struct[STRUCT_FILL]
SOLID, GRAD, REC = by_struct[STRUCT_SOLID], by_struct[STRUCT_GRADIENT], by_struct[STRUCT_RECORD]

def props_of(var_ptr, s_var):
    bid, off = ptr(var_ptr)
    assert bid == VAR
    vo = s_var + off
    pbid, poff = ptr(u64(vo))
    cnt = struct.unpack_from('<H', b, vo + 8)[0]
    assert pbid == 1 and 1 <= cnt <= 8
    return [u64(ARRAYS + poff + 8 * i) for i in range(cnt)]

# variant block start: every variant's Properties pointer is in the array store
probe = [v for n in SELECTED + ENABLED for v in style_variants(n)]
# variant block start: checked against every style's variants as SixNG decoded them (field 7c3938a2, property count)
import json
dec = json.load(open(sys.argv[3], encoding='utf-8'))
dec_styles = next(v for k, v in dec['objects'].items() if k.endswith('ebbc845f'))
expect = []
for k, st in enumerate(dec_styles):
    so = S_STY + 24 * k
    assert u32(so) == st['9d86e860'], 'style order'
    vb, voff = ptr(u64(so + 8))
    for i, dv in enumerate(st['6fa8e478'] or []):
        expect.append((u64(ARRAYS + voff + 8 * i), dv['7c3938a2'], len(dv['Properties'] or [])))
def var_ok(s):
    for vp, f, n in expect:
        vo = s + ptr(vp)[1]
        if u32(vo + 0x14) != f or struct.unpack_from('<H', b, vo + 8)[0] != n or (n and ptr(u64(vo))[0] != 1):
            return False
    return True
S_VAR = find_start(VAR, var_ok)
props = {n: [p for v in style_variants(n) for p in props_of(v, S_VAR)] for n in SELECTED + ENABLED}
strokes = [p for n in props for p in props[n] if ptr(p)[0] == STROKE]
fills = [p for n in props for p in props[n] if ptr(p)[0] == FILL]
def stroke_ok(s):
    for p in strokes:
        so = s + ptr(p)[1]
        cb, co = ptr(u64(so + 8))
        if cb != SOLID or abs(f32(so + 16) - 3.0) > 1e-6:
            return False
        if u32(S_SOLID + co) != joaat('color_stroke_dark') or u32(S_SOLID + co + 4) != 30:
            return False
    return True
# fills: the selected styles fill with a gradient, the enabled ones with a solid colour (as decoded)
want = [(p, GRAD if n in SELECTED else SOLID) for n in props for p in props[n] if ptr(p)[0] == FILL]
S_STROKE = find_start(STROKE, stroke_ok)
def fill_ok(s):
    for p, t in want:
        tb, to = ptr(u64(s + ptr(p)[1]))
        if tb != t:
            return False
        if t == SOLID and (u32(S_SOLID + to) != joaat('color_background_light') or u32(S_SOLID + to + 4) != 10):
            return False
    return True
S_FILL = find_start(FILL, fill_ok)

# solid block: the first solids of the decoded list are colour_white at alpha 100
# gradients and records: the first decoded gradient has rotation -79
S_GRAD = find_start(GRAD, lambda s: abs(f32(s + 0x28) + 79.0) < 1e-4 and ptr(u64(s + 0x40))[0] == REC)
S_REC = None
# record block: the -79 gradient's records are (0.2, background_dark, 100), (1.0, background_dark, 80)
rbid, roff = ptr(u64(S_GRAD + 0x40))
for adj in range(-0x40, 0x80, 4):
    s = EST[REC] + adj
    if abs(f32(s + roff) - 0.2) < 1e-6 and u32(s + roff + 4) == joaat('color_background_dark') and u32(s + roff + 8) == 100:
        S_REC = s
        break
assert S_REC, 'record block'

starts = {SOLID: S_SOLID, GRAD: S_GRAD, REC: S_REC}

def refs_to(bid, off):
    # how many pointers in the whole data point at this instance (must be 1: not shared with other styles)
    v = struct.pack('<Q', (off << 20) | bid)
    n, i = 0, b.find(v)
    while i >= 0:
        if i % 4 == 0:
            n += 1
        i = b.find(v, i + 1)
    return n

edits = []
def put(fmt, at, val, what):
    old = struct.unpack_from(fmt, b, at)[0]
    struct.pack_into(fmt, b, at, val)
    edits.append('%-44s %-26s 0x%06X %s -> %s' % (cur, what, at, old if fmt == '<f' or old < 1000 else '%08x' % old,
                                                   val if fmt == '<f' or val < 1000 else '%08x' % val))

def solid_at(p):
    bid, off = ptr(p)
    assert bid == SOLID
    assert refs_to(bid, off) == 1, 'shared solid'
    return S_SOLID + off

for cur in SELECTED + ENABLED:
    for p in props[cur]:
        bid, off = ptr(p)
        if bid == STROKE:
            so = S_STROKE + off
            sa = solid_at(u64(so + 8))
            if cur in ENABLED:
                put('<I', sa + 4, 0, 'rim alpha')
        elif bid == FILL:
            fo = S_FILL + off
            tb, to = ptr(u64(fo))
            if tb == SOLID:
                assert cur in ENABLED
                sa = solid_at(u64(fo))
                put('<I', sa, CARD_IDLE, 'fill colour')
                put('<I', sa + 4, 21, 'fill alpha')
            else:
                assert tb == GRAD and cur in SELECTED and refs_to(tb, to) == 1
                go = S_GRAD + to
                rb, ro = ptr(u64(go + 0x40))
                cnt = struct.unpack_from('<H', b, go + 0x48)[0]
                assert rb == REC and cnt == 2 and refs_to(rb, ro) == 1
                r0, r1 = S_REC + ro, S_REC + ro + 12
                assert u32(r0 + 4) == joaat('color_background_light') and u32(r1 + 4) == joaat('color_background_light')
                put('<I', r0 + 4, CARD_TOP, 'gradient top colour')
                put('<I', r0 + 8, 80, 'gradient top alpha')
                put('<f', r1, 1.0, 'gradient bottom ratio')
                put('<I', r1 + 4, CARD_BOTTOM, 'gradient bottom colour')
                put('<I', r1 + 8, 72, 'gradient bottom alpha')

# GTA V edge: the selected tiles' rim becomes a thin neon pink -> pale cyan gradient. It needs a gradient of its own and
# the file keeps its layout, so: the small selected tile's fill gradient is identical to the large one's (checked), the
# small tile's fill is pointed at the large one's, and the freed gradient becomes both rims' paint.
cur = 'selected rims'
grads = {}
rims = []
for n in SELECTED:
    for p in props[n]:
        if ptr(p)[0] == FILL:
            fo = S_FILL + ptr(p)[1]
            grads[n] = (fo, ptr(u64(fo))[1])
        elif ptr(p)[0] == STROKE:
            assert refs_to(STROKE, ptr(p)[1]) == 1, 'shared rim stroke'
            rims.append(S_STROKE + ptr(p)[1])
(fl, gl), (fs, gs) = grads[SELECTED[0]], grads[SELECTED[1]]
GL, GS = S_GRAD + gl, S_GRAD + gs
assert gl != gs and b[GL:GL + 0x40] == b[GS:GS + 0x40] and b[GL + 0x48:GL + 0x50] == b[GS + 0x48:GS + 0x50], 'gradients differ'
rl, rs = S_REC + ptr(u64(GL + 0x40))[1], S_REC + ptr(u64(GS + 0x40))[1]
assert b[rl:rl + 24] == b[rs:rs + 24], 'gradient records differ'
put('<Q', fs, (gl << 20) | GRAD, 'small tile fill -> large gradient')
assert refs_to(GRAD, gs) == 0
put('<I', rs + 4, EDGE_TOP, 'edge top colour')
put('<I', rs + 8, 100, 'edge top alpha')
put('<I', rs + 12 + 4, EDGE_BOTTOM, 'edge bottom colour')
put('<I', rs + 12 + 8, 100, 'edge bottom alpha')
assert len(rims) == 2
for so in rims:
    assert ptr(u64(so + 8))[0] == SOLID and abs(f32(so + 16) - 3.0) < 1e-6
    put('<Q', so + 8, (gs << 20) | GRAD, 'rim paint -> edge gradient')
assert refs_to(GRAD, gs) == 2

# The game's own focus frame (FRAME, a white 8-unit stroke a few units outside the selected tile) is hidden: the GTA V
# card has only its own edge. (Tried 12-19 as a pink line: its rounded corners came out cut off in game.)
cur = FRAME
frame_strokes = [p for v in style_variants(FRAME) for p in props_of(v, S_VAR) if ptr(p)[0] == STROKE]
assert len(frame_strokes) == 1
so = S_STROKE + ptr(frame_strokes[0])[1]
assert refs_to(STROKE, ptr(frame_strokes[0])[1]) == 1, 'shared frame stroke'
sa = solid_at(u64(so + 8))
assert u32(sa) == WHITE and u32(sa + 4) == 100
put('<I', sa + 4, 0, 'frame alpha')

print('blocks: styles 0x%X variants 0x%X strokes 0x%X fills 0x%X solids 0x%X gradients 0x%X records 0x%X'
      % (S_STY, S_VAR, S_STROKE, S_FILL, S_SOLID, S_GRAD, S_REC))
print('\n'.join(edits))
assert len(b) == len(open(src, 'rb').read())
open(dst, 'wb').write(b)
print('wrote', dst, len(b), 'bytes,', len(edits), 'values changed')
