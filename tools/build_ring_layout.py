# Ring style (prototype) for Neon Weapon Wheel: turns our edited wheel layout (build_layout_rbf.py output) into a
# donut of 8 rounded slices behind the game's own wheel slots. Every element, binding and behaviour of the game stays:
#
#  - RPAN_WeaponOval (the game's radial panel) becomes a circle and its 8 slots square. The panel spreads its slots
#    unevenly (in game the diagonals sit at ~37.3 degrees, not 45), so the four diagonal slots get margins that move
#    them onto 45 degrees;
#  - the slots' card rectangles are hidden, and their blur picture made transparent (the game switches the blur's
#    Visible from _isSlotEmpty); icons, ammo numbers and the rare / personal / equipped glows stay;
#  - a new panel PRE_RingSlices behind the slots holds the slices:
#      idle: style INVENTORY_TILE_LARGE_BACKGROUND_ENABLED (our dark translucent card; styles with a solid fill work on
#            paths in game, gradients do not) and a faint light rim;
#      selected: a panel per slot, visible only while WeaponWheelRoot._focusedIndex is that slot (as the game switches
#            its background rings from _backgroundId), holding a pastel pink slice, light blue bands that deepen
#            towards the centre (the pink -> cyan of our card) and a neon pink rim;
#  - the game's guide rings are hidden (the donut replaces them).
#
# usage: python -I build_ring_layout.py <our v1 layout .rbf> <output .rbf> [--margin-mode half|full]
import copy
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rbf import Node, load, save  # noqa: E402

RING_R = 500.0              # slot centres (12-19 test 2: 580 was too big for the user)
R_IN, R_OUT = 360.0, 640.0
GAP = 8.0                   # half the gap between slices
RC_OUT, RC_IN = 26.0, 20.0  # corner radii
SLOT = 396.0                # slot box (square)
BOX = 1400.0                # PRE_RingSlices size; centre at BOX / 2
N = 8
GAME_DIAGONAL = 37.3        # where the game's radial panel puts the diagonal slots (measured in game, 12-19)

# colours (names from the game's colour table; default variant)
PINK_FILL = ('COLOR_PINK_LIGHT', 80)                 # #fadbf4
BLUE_BANDS = ('COLOR_BLUE_LIGHT', 13, 6)             # #aedbf2, alpha per band, bands
NEON = 'COLOR_TEXT_CREDITS_FLASH'                    # #ff66e1
NEON_CORE = 'COLOR_PINK_LIGHT'                       # near-white pink core of the tube
# neon edge, as bands between two insets of the slice outline (negative: outside the slice) with their alpha
NEON_LAYERS = [(NEON, -22.0, -13.0, 12), (NEON, -13.0, -6.0, 26), (NEON, -6.0, 0.0, 52), (NEON, 0.0, 7.0, 95),
               (NEON_CORE, 2.2, 4.8, 100)]
IDLE_RIM = ('COLOR_CENTRAL_MESSAGE_DEFAULT', 16, 3.0)  # #f9f9f9
# the slot marks as glows along an edge of the slice: (game element, data key, colour, edge, [(width, alpha)])
# each glow: soft crescents hugging the edge, thickest in the middle and fading out at both ends (as the game's own
# weapon_glow picture does on the card): [(thickness, alpha)]; 12-19 test 3: the full-width bands looked coarse
MARKS = [('IMG_Equipped_Indicator', '_isEquipped', 'COLOR_CURRENCY_STASH', 'outer', [(4, 40), (10, 20), (20, 10), (34, 5)]),
         ('IMG_Item_Owned_Indicator', '_isOwned', 'COLOR_PERSONAL', 'inner', [(4, 40), (10, 20), (20, 10), (34, 5)]),
         ('IMG_Unique_Item_Indicator', '_isUniqueItem', 'COLOR_WEAPON_UNIQUE', 'inner', [(4, 44), (10, 22), (20, 11), (34, 6)])]
GLOW_SPAN = 30.0      # degrees of the slice's 45 the glow covers
GLOW_INSET = 5.0      # from the slice edge
PLUS = ('COLOR_CENTRAL_MESSAGE_DEFAULT', 55, 24.0, 2.0)  # empty slot cross: colour, alpha, half length, half thickness

args = [a for a in sys.argv[1:] if not a.startswith('--')]
src, dst = args[0], args[1]
MARGIN_MODE = 'half'
if '--margin-mode' in sys.argv:
    MARGIN_MODE = sys.argv[sys.argv.index('--margin-mode') + 1]


def slot_angle(k):
    # slot 0 at the top, clockwise (checked in game: focus index 2 is the right-hand slot)
    return 90.0 - 45.0 * k


data = open(src, 'rb').read()
root, header, names = load(data)


def nm(it):
    n = it.child('Name')
    return n.text_str() if n is not None else None


def find(n, want):
    for c in n.elements():
        if c.name == 'Item' and nm(c) == want:
            return c
        r = find(c, want)
        if r is not None:
            return r
    return None


def text_node(name, s):
    e = Node(name, 0)
    e.children = [s.encode('latin-1') + b'\0']
    return e


def set_value(item, name, type_, value):
    for c in item.children[item.nattr:]:
        if isinstance(c, Node) and c.name == name and c.type != 0:
            c.type, c.value = type_, value
            return
    item.children.append(Node(name, type_, value))


def set_lp(item, **vals):
    lp = item.child('LayoutParams')
    for k, v in vals.items():
        for c in lp.children:
            if isinstance(c, Node) and c.name == k:
                if c.type == 0:
                    c.children = [v.encode('latin-1') + b'\0']
                else:
                    c.value = float(v)
                break
        else:
            node = text_node(k, v) if isinstance(v, str) else Node(k, 0x40, float(v))
            lp.children.insert(0, node)


# ---------------------------------------------------------------- geometry
# Maths coordinates around the ring centre (y up), written out in SVG coordinates (y down) of each path's box.
# A slice: outer and inner arcs, straight sides parallel to its boundary rays (gap away from them), corners rounded
# with fillets tangent to side and arc.
C = BOX / 2


def unit(a_deg):
    a = math.radians(a_deg)
    return (math.cos(a), math.sin(a))


def arc_about(cx, cy, r, a0, a1):
    segs = max(1, int(math.ceil(abs(a1 - a0) / math.radians(45.0))))
    step = (a1 - a0) / segs
    out = []
    for i in range(segs):
        s0, s1 = a0 + i * step, a0 + (i + 1) * step
        k = 4.0 / 3.0 * math.tan((s1 - s0) / 4.0)
        p0 = (cx + r * math.cos(s0), cy + r * math.sin(s0))
        p3 = (cx + r * math.cos(s1), cy + r * math.sin(s1))
        p1 = (p0[0] - k * r * math.sin(s0), p0[1] + k * r * math.cos(s0))
        p2 = (p3[0] + k * r * math.sin(s1), p3[1] - k * r * math.cos(s1))
        out.append((p1, p2, p3))
    return out


def fillet(edge_deg, side, ring_r, outer, rc, gap):
    u = unit(edge_deg)
    n = (-u[1] * side, u[0] * side)
    d = gap + rc
    rr = ring_r - rc if outer else ring_r + rc
    t = math.sqrt(rr * rr - d * d)
    c = (t * u[0] + d * n[0], t * u[1] + d * n[1])
    on_edge = (t * u[0] + gap * n[0], t * u[1] + gap * n[1])
    m = math.hypot(*c)
    return c, on_edge, (c[0] / m * ring_r, c[1] / m * ring_r)


def angle_of(p, c=(0.0, 0.0)):
    return math.atan2(p[1] - c[1], p[0] - c[0])


def short_sweep(a0, a1):
    return a0, a0 + (a1 - a0 + math.pi) % (2 * math.pi) - math.pi


def outline(centre_deg, r_in, r_out, gap, rc_out, rc_in):
    # closed outline, counter-clockwise; list of ('M'|'L', p) / ('C', c1, c2, p)
    lo, hi = centre_deg - 22.5, centre_deg + 22.5
    lo_out = fillet(lo, +1, r_out, True, rc_out, gap)
    hi_out = fillet(hi, -1, r_out, True, rc_out, gap)
    hi_in = fillet(hi, -1, r_in, False, rc_in, gap)
    lo_in = fillet(lo, +1, r_in, False, rc_in, gap)
    segs = [('M', lo_out[1])]

    def corner(f, rc, start, end):
        a0, a1 = short_sweep(angle_of(start, f[0]), angle_of(end, f[0]))
        for c1, c2, p in arc_about(f[0][0], f[0][1], rc, a0, a1):
            segs.append(('C', c1, c2, p))

    corner(lo_out, rc_out, lo_out[1], lo_out[2])
    a0, a1 = angle_of(lo_out[2]), angle_of(hi_out[2])
    if a1 < a0:
        a1 += 2 * math.pi
    for c1, c2, p in arc_about(0, 0, r_out, a0, a1):
        segs.append(('C', c1, c2, p))
    corner(hi_out, rc_out, hi_out[2], hi_out[1])
    segs.append(('L', hi_in[1]))
    corner(hi_in, rc_in, hi_in[1], hi_in[2])
    a0, a1 = angle_of(hi_in[2]), angle_of(lo_in[2])
    if a1 > a0:
        a1 -= 2 * math.pi
    for c1, c2, p in arc_about(0, 0, r_in, a0, a1):
        segs.append(('C', c1, c2, p))
    corner(lo_in, rc_in, lo_in[2], lo_in[1])
    segs.append(('L', lo_out[1]))
    return segs


def reverse(segs):
    # the same closed outline walked the other way
    pts = [segs[0][1]]
    for s in segs[1:]:
        pts.append(s[-1])
    out = [('M', pts[-1])]
    for i in range(len(segs) - 1, 0, -1):
        s, start = segs[i], pts[i - 1]
        out.append(('C', s[2], s[1], start) if s[0] == 'C' else ('L', start))
    return out


def inset(centre_deg, s):
    return outline(centre_deg, R_IN + s, R_OUT - s, GAP + s, RC_OUT - s, max(RC_IN - s, 2.0))


def ring_band(centre_deg, s0, s1):
    # the part of the slice outline between insets s0 < s1 (negative: grown outwards)
    return [inset(centre_deg, s0), reverse(inset(centre_deg, s1))]


def edge_glow(centre_deg, edge, thick, steps=48):
    # crescent: the edge arc (inset GLOW_INSET) and, inside it, a curve thick * sin(pi u) ** 0.7 away
    r0 = R_OUT - GLOW_INSET if edge == 'outer' else R_IN + GLOW_INSET
    sign = -1 if edge == 'outer' else 1
    a0 = centre_deg - GLOW_SPAN / 2
    edge_pts, in_pts = [], []
    for i in range(steps + 1):
        u = i / steps
        a = math.radians(a0 + GLOW_SPAN * u)
        t = thick * math.sin(math.pi * u) ** 0.7
        edge_pts.append((r0 * math.cos(a), r0 * math.sin(a)))
        in_pts.append(((r0 + sign * t) * math.cos(a), (r0 + sign * t) * math.sin(a)))
    pts = edge_pts + in_pts[::-1][1:-1]
    return [[('M', pts[0])] + [('L', q) for q in pts[1:]]]


def plus_shape():
    # a thin cross centred on the slot (SHIFT holds the slot centre)
    L, T = PLUS[2], PLUS[3]
    cx, cy = SHIFT
    pts = [(-T, L), (T, L), (T, T), (L, T), (L, -T), (T, -T), (T, -L), (-T, -L), (-T, -T), (-L, -T), (-L, T), (-T, T)]
    pts = [(cx + x, cy + y) for x, y in pts]
    return [[('M', pts[0])] + [('L', q) for q in pts[1:]]]


def slice_shape(centre_deg):
    return [outline(centre_deg, R_IN, R_OUT, GAP, RC_OUT, RC_IN)]


def band_shape(centre_deg, r_out):
    return [outline(centre_deg, R_IN, r_out, GAP, min(RC_OUT, (r_out - R_IN) / 2 - 1), RC_IN)]


def rim_shape(centre_deg, w):
    # the slice minus the slice inset by w: an outline band (the inner outline reversed, so either fill rule cuts it out)
    inner = outline(centre_deg, R_IN + w, R_OUT - w, GAP + w, RC_OUT - w, max(RC_IN - w, 4.0))
    return [outline(centre_deg, R_IN, R_OUT, GAP, RC_OUT, RC_IN), reverse(inner)]


SHIFT = [0.0, 0.0]  # ring centre relative to the box centre's owner (a slot's centre for the slot marks)


def to_svg(p):
    return (C + p[0] - SHIFT[0], C - (p[1] - SHIFT[1]))


def bbox(shape, centre_deg):
    pts = [to_svg(q) for o in shape for s in o for q in s[1:]]
    for k in range(46):  # the outer arc bulges past its end points
        u = unit(centre_deg - 22.5 + k)
        pts.append(to_svg(((R_OUT + 16) * u[0], (R_OUT + 16) * u[1])))
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    x0, y0 = math.floor(min(xs)) - 2, math.floor(min(ys)) - 2
    return x0, y0, math.ceil(max(xs)) + 2 - x0, math.ceil(max(ys)) + 2 - y0


def path_data(shape, ox, oy):
    def f(p):
        q = to_svg(p)
        return '%.2f %.2f' % (q[0] - ox, q[1] - oy)
    d = []
    for o in shape:
        for s in o:
            d.append(s[0] + ' '.join(f(q) for q in s[1:]))
        d.append('Z')
    return ''.join(d)


# ---------------------------------------------------------------- edits
ring0 = copy.deepcopy(find(root, 'PATH_BackgroundRing0'))
template_panel = copy.deepcopy(find(root, 'PRE_BackgroundRings'))
counts = {'slots squared': 0, 'diagonals moved': 0, 'cards hidden': 0, 'blur transparent': 0, 'rings hidden': 0,
          'marks': 0, 'plus': 0, 'wheels': 0}


def make_path(name, shape, centre_deg, style=None, color=None, alpha=100):
    p = copy.deepcopy(ring0)
    x0, y0, w, h = bbox(shape, centre_deg)
    p.child('LayoutParams').children = [
        Node('leftMargin', 0x40, float(x0)), Node('topMargin', 0x40, float(y0)),
        Node('width', 0x40, float(w)), Node('height', 0x40, float(h)),
        text_node('widthContentMode', 'CONTENT_MODE_RAW'), text_node('heightContentMode', 'CONTENT_MODE_RAW'),
        text_node('horizontalAlignment', 'HALIGN_LEFT'), text_node('verticalAlignment', 'VALIGN_TOP')]
    p.children.remove(p.child('BindingSet'))
    set_value(p, 'Visible', 0x20, True)
    p.child('Name').children = [name.encode() + b'\0']
    set_value(p, 'Alpha', 0x10, alpha)
    p.child('Data').children = [path_data(shape, x0, y0).encode() + b'\0']
    for c in p.child('ContentSize').children:
        if isinstance(c, Node) and c.name == 'x':
            c.value = float(w)
        elif isinstance(c, Node) and c.name == 'y':
            c.value = float(h)
    if color:
        p.child('Color').children = [color.encode() + b'\0']
    if style:
        i = p.children.index(p.child('Color'))
        p.children.insert(i + 1, text_node('Style', style))
    return p




def make_panel(name, children, focus_slot=None):
    panel = copy.deepcopy(template_panel)
    panel.child('Name').children = [name.encode() + b'\0']
    lp = panel.child('LayoutParams')
    lp.children = [c for c in lp.children if not (isinstance(c, Node) and c.name.endswith('Margin'))]
    set_lp(panel, width=BOX, height=BOX)
    old = panel.child('BindingSet')
    if old is not None:
        panel.children.remove(old)
    if focus_slot is not None:
        b = copy.deepcopy(ring0.child('BindingSet'))
        req = b.child('LinkRequests').elements()[0]
        req.child('BindingSetup').child('Path').children = [b'WeaponWheelRoot._focusedIndex\0']
        set_value(req.child('Converter').child('TargetValue'), 'value', 0x10, focus_slot)
        panel.children.insert(panel.children.index(panel.child('Name')), b)
        set_value(panel, 'Visible', 0x30, False)
    panel.child('Children').children = children
    return panel


def ring_wheel(sub_name, with_plus):
    sub = find(root, sub_name)
    cross = find(sub, 'PAN_CombatCrossContainer')
    rpan = find(cross, 'RPAN_WeaponOval')
    assert cross is not None and rpan is not None
    counts['wheels'] += 1

    set_lp(rpan, width=2 * RING_R + SLOT, height=2 * RING_R + SLOT)
    for k in range(N):
        it = find(rpan, 'PRE_Item_%d' % k)
        assert it is not None
        set_lp(it, width=SLOT, height=SLOT)
        counts['slots squared'] += 1
        want = slot_angle(k)
        if k % 2:
            # the game puts this slot at its diagonal angle; move it to `want`
            sx = 1 if math.cos(math.radians(want)) > 0 else -1
            sy = 1 if math.sin(math.radians(want)) > 0 else -1
            game = math.degrees(math.atan2(sy * math.sin(math.radians(GAME_DIAGONAL)), sx * math.cos(math.radians(GAME_DIAGONAL))))
            dx = RING_R * (math.cos(math.radians(want)) - math.cos(math.radians(game)))
            dy = -RING_R * (math.sin(math.radians(want)) - math.sin(math.radians(game)))  # y down
            if MARGIN_MODE == 'half':   # child centred in its slot rect less the margins: moves by (left - right) / 2
                set_lp(it, leftMargin=dx, rightMargin=-dx, topMargin=dy, bottomMargin=-dy)
            else:                       # margins move it by their full value
                set_lp(it, leftMargin=2 * dx if dx > 0 else 0, rightMargin=-2 * dx if dx < 0 else 0,
                       topMargin=2 * dy if dy > 0 else 0, bottomMargin=-2 * dy if dy < 0 else 0)
            counts['diagonals moved'] += 1
        vs = find(it, 'PAN_VisualSize')
        for c in vs.child('Children').elements():
            st = c.child('Style')
            if nm(c) == 'RECT_Background' and st is not None and st.text_str().startswith('INVENTORY_TILE_LARGE_BACKGROUND'):
                set_value(c, 'Visible', 0x30, False)
                counts['cards hidden'] += 1
            elif nm(c) == 'IMG_Blur':
                set_value(c, 'Alpha', 0x10, 0)
                counts['blur transparent'] += 1

    for k in range(5):
        set_value(find(cross, 'PATH_BackgroundRing%d' % k), 'Alpha', 0x10, 0)
        counts['rings hidden'] += 1


    kids = []
    for k in range(N):
        a = slot_angle(k)
        kids.append(make_path('PATH_RingSlice%d' % k, slice_shape(a), a, style='INVENTORY_TILE_LARGE_BACKGROUND_ENABLED'))
        kids.append(make_path('PATH_RingSliceRim%d' % k, rim_shape(a, IDLE_RIM[2]), a, color=IDLE_RIM[0], alpha=IDLE_RIM[1]))
    for k in range(N):
        a = slot_angle(k)
        layers = [make_path('PATH_RingFocusFill%d' % k, slice_shape(a), a, color=PINK_FILL[0], alpha=PINK_FILL[1])]
        col, alpha, n = BLUE_BANDS
        for i in range(n):
            r = R_OUT - (R_OUT - R_IN) * (i + 1) / (n + 1)
            layers.append(make_path('PATH_RingFocusBand%d_%d' % (k, i), band_shape(a, r), a, color=col, alpha=alpha))
        for i, (col, s0, s1, alpha) in enumerate(NEON_LAYERS):
            layers.append(make_path('PATH_RingFocusNeon%d_%d' % (k, i), ring_band(a, s0, s1), a, color=col, alpha=alpha))
        kids.append(make_panel('PAN_RingFocus%d' % k, layers, focus_slot=k))
    # the slot marks: panels inside each slot's PAN_VisualSize (centred on the slot), shown by the slot's own data
    for k in range(N):
        a = slot_angle(k)
        it = find(rpan, 'PRE_Item_%d' % k)
        vs = find(it, 'PAN_VisualSize')
        dts = it.child('BindingSet').child('LinkRequests').elements()[0].child('Converter').child('DataTemplates')
        SHIFT[:] = [RING_R * math.cos(math.radians(a)), RING_R * math.sin(math.radians(a))]
        new = []
        for elem, key, col, edge, layers in MARKS:
            g = find(vs, elem)
            set_value(g, 'Alpha', 0x10, 0)
            pname = 'PAN_Ring' + elem[4:]
            paths = [make_path('PATH_%s_%d' % (pname[4:], i), edge_glow(a, edge, w), a, color=col, alpha=al)
                     for i, (w, al) in enumerate(layers)]
            pn = make_panel(pname, paths)
            set_value(pn, 'Visible', 0x30, False)
            new.append(pn)
            dt = [d for d in dts.elements() if [x.value for x in d.children if isinstance(x, Node) and x.name == 'key'] == [key]]
            assert len(dt) == 1, key
            tg = dt[0].child('Targets')
            t = copy.deepcopy(tg.elements()[0])
            pe = t.child('TargetElement').child('pathElements')
            parts = ['Children', 'PAN_VisualSize', 'Children', pname, 'Visible']
            items = pe.elements()
            tmpl = items[0]
            pe.children = []
            for x in parts:
                e = copy.deepcopy(tmpl)
                e.children = [x.encode() + b'\0']
                pe.children.append(e)
            tg.children.append(t)
            counts['marks'] += 1
        vc = vs.child('Children')
        vc.children[0:0] = new
        if with_plus:
            # a cross on empty slots, at the slot's own level: the empty slot's PAN_VisualSize is faded by the game
            dt = [d for d in dts.elements() if [x.value for x in d.children if isinstance(x, Node) and x.name == 'key'] == ['_isSlotEmpty']]
            assert len(dt) == 1
            tg = dt[0].child('Targets')
            t = copy.deepcopy([x for x in tg.elements() if x.child('Converter') is not None and
                               [c for c in x.child('Converter').attrs() if isinstance(c, Node)][0].value == 'rage__fwuiBoolValueConversion'][0])
            conv = t.child('Converter')
            conv.children = [c for c in conv.children if not (isinstance(c, Node) and c.name == 'Invert')]
            pe = t.child('TargetElement').child('pathElements')
            tmpl = pe.elements()[0]
            pe.children = []
            for x in ['Children', 'PAN_RingEmptyPlus', 'Visible']:
                e = copy.deepcopy(tmpl)
                e.children = [x.encode() + b'\0']
                pe.children.append(e)
            tg.children.append(t)
            pn = make_panel('PAN_RingEmptyPlus', [make_path('PATH_RingEmptyPlus', plus_shape(), a, color=PLUS[0], alpha=PLUS[1])])
            set_value(pn, 'Visible', 0x30, False)
            it.child('Children').children.append(pn)
            counts['plus'] += 1
    SHIFT[:] = [0.0, 0.0]
    panel = make_panel('PRE_RingSlices', kids)
    sc = rpan.child('Scale')
    if sc is not None:
        panel.children.insert(panel.children.index(panel.child('Name')), copy.deepcopy(sc))
    ch = cross.child('Children')
    ch.children.insert(ch.children.index(find(cross, 'SP_Center_Info_Text')), panel)



ring_wheel('SUB_Weapons', True)
ring_wheel('SUB_Weapons_Trunk', False)  # the trunk's empty slots have the game's own + picture
print(counts)
assert counts == {'slots squared': 16, 'diagonals moved': 8, 'cards hidden': 16, 'blur transparent': 16, 'rings hidden': 10,
                  'marks': 48, 'plus': 8, 'wheels': 2}, counts
out = save(root, header)
again, h2, _ = load(out)
assert save(again, h2) == out
open(dst, 'wb').write(out)
print('wrote', dst, len(out), 'bytes; diagonal margins:', MARGIN_MODE)
