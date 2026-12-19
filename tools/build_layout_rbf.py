# Builds our version of the quick-select wheel's main layout (MV_HudQuickSelect, data.rpf@11e94000, 1,094,224 bytes)
# in the game's own binary format (RBF0), from the original file. Only looks change; every element, binding and
# behaviour stays as the game has it:
#
#  - tiles (RECT_Background with an INVENTORY_TILE_*_BACKGROUND_ENABLED style), their tutorial highlight and focus
#    outline get rounded corners (the outline itself is hidden by styles_catalog.zmt, which also gives the tiles the
#    GTA V card colours and edge);
#  - clean cards as on GTA V: the dark ammo bar behind the ammo numbers and the blur picture beside each tile are
#    hidden; the numbers and icons stay, and so do the glows that mark a rare weapon (yellow, IMG_Unique_Item_Indicator)
#    and a personal one (teal, IMG_Item_Owned_Indicator): rare weapons should stand out;
#  - the equipped mark (IMG_Equipped_Indicator) turns a soft cyan instead of pink;
#  - the background rings are drawn fainter, as on GTA V (alpha 30 -> 18).
#
# The 12-19 XML version of this file was accepted by the game but drew nothing: the game's own format is used now.
#
# usage: python -I build_layout_rbf.py <original 11e94000 RBF0> <output .rbf>
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rbf import Node, load, save  # noqa: E402

RADIUS = 16.0
EQUIPPED_ALPHA = 45
EQUIPPED_COLOR = b'COLOR_CURRENCY_STASH\0'  # #22e8cd in the colour table
RING_ALPHA = 18
EXPECT = {'tile radius': 20, 'ammo bar hidden': 20, 'focus radius': 21, 'tutorial radius': 20, 'blur hidden': 20, 'equipped colour': 16,
          'ring alpha': 10}

src, dst = sys.argv[1], sys.argv[2]
data = open(src, 'rb').read()
root, header, names = load(data)
assert save(root, header) == data, 'reader does not round-trip this file'
assert 'RadiusProperties' not in names

counts = dict.fromkeys(EXPECT, 0)
tile_style = re.compile(r'INVENTORY_TILE_(LARGE|SMALL)_BACKGROUND_ENABLED$')


def name_of(item):
    n = item.child('Name')
    return n.text_str() if n is not None else None


def size_of(item):
    lp = item.child('LayoutParams')
    if lp is None:
        return None
    v = {c.name: c.value for c in lp.children if isinstance(c, Node) and c.type == 0x40}
    return (v['width'], v['height']) if 'width' in v and 'height' in v else None


def add_radius(item, radius=RADIUS):
    assert item.child('RadiusProperties') is None
    r = Node('RadiusProperties', 0)
    r.children = [Node('RadiusX', 0x40, radius), Node('RadiusY', 0x40, radius)]
    item.children.append(r)


def set_value(item, name, type_, value):
    for c in item.children[item.nattr:]:
        if isinstance(c, Node) and c.name == name and c.type != 0:
            c.type, c.value = type_, value
            return
    item.children.append(Node(name, type_, value))


focus_radii = {}


def walk(node, owner=None):
    items = [c for c in node.elements() if c.name == 'Item']
    tile_here = False
    for it in items:
        nm = name_of(it)
        if nm == 'RECT_Background':
            st = it.child('Style')
            if st is not None and tile_style.match(st.text_str() or ''):
                add_radius(it)
                counts['tile radius'] += 1
                tile_here = True
            elif st is not None and st.text_str() == 'INVENTORY_TILE_AMMO_COUNTER_BACKGROUND':
                set_value(it, 'Visible', 0x30, False)
                counts['ammo bar hidden'] += 1
        elif nm == 'RECT_FocusElement':
            # the outline fills its owner; the tile (PAN_VisualSize) sits centred in it, smaller by a gap all round
            outer = size_of(owner) if owner is not None else None
            vis = [size_of(x) for x in items if name_of(x) == 'PAN_VisualSize']
            gap = 8.0  # where sizes come from styles (quick-use tiles, the items list): every sized tile has 8
            if outer and vis and vis[0]:
                gap = min(outer[0] - vis[0][0], outer[1] - vis[0][1]) / 2
                assert 0 <= gap <= 32, gap
            add_radius(it, RADIUS + gap)
            focus_radii[RADIUS + gap] = focus_radii.get(RADIUS + gap, 0) + 1
            counts['focus radius'] += 1
        elif nm == 'RECT_BackgroundTutorial':
            add_radius(it)
            counts['tutorial radius'] += 1
        elif nm == 'IMG_Equipped_Indicator':
            col = it.child('Color')
            if col is not None and col.text_str() == 'COLOR_OBJECTIVE':
                col.children = [EQUIPPED_COLOR if isinstance(c, bytes) else c for c in col.children]
                set_value(it, 'Alpha', 0x10, EQUIPPED_ALPHA)
                counts['equipped colour'] += 1
        elif nm and re.fullmatch(r'PATH_BackgroundRing[0-4]', nm):
            for c in it.children[it.nattr:]:
                if isinstance(c, Node) and c.name == 'Alpha' and c.type == 0x10 and c.value == 30:
                    c.value = RING_ALPHA
                    counts['ring alpha'] += 1
    if tile_here:
        for it in items:
            if name_of(it) == 'IMG_Blur':
                set_value(it, 'Visible', 0x30, False)
                counts['blur hidden'] += 1
    for c in node.elements():
        walk(c, node if node.name == 'Item' else owner)


walk(root)
print(counts, 'focus radii', focus_radii)
assert counts == EXPECT, 'counts differ from what this layout should have: %r' % counts
out = save(root, header)
again, h2, _ = load(out)
assert save(again, h2) == out
open(dst, 'wb').write(out)
print('wrote', dst, len(out), 'bytes (original', len(data), ')')
