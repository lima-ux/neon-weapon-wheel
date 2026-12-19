import os
import sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rbf import load, Node
root, h, names = load(open(sys.argv[1], 'rb').read())
want = sys.argv[2]; limit = int(sys.argv[3]) if len(sys.argv) > 3 else 1; depth_max = int(sys.argv[4]) if len(sys.argv) > 4 else 3
def show(n, d):
    pad = '  ' * d
    if isinstance(n, bytes): print(pad + 'TEXT ' + repr(n)); return
    if n.type != 0: print(pad + '%s = %r (0x%02X)' % (n.name, n.value, n.type)); return
    print(pad + '<%s nattr=%d>' % (n.name, n.nattr))
    if d < depth_max:
        for c in n.children: show(c, d + 1)
found = 0
def walk(n, parents):
    global found
    for c in n.children:
        if isinstance(c, Node) and c.type == 0:
            nm = c.child('Name')
            if nm is not None and nm.text_str() == want and found < limit:
                found += 1; print('== parents:', ' > '.join(parents[-4:])); show(c, 0)
            walk(c, parents + [c.name + ('(' + nm.text_str() + ')' if nm is not None else '')])
walk(root, [])
