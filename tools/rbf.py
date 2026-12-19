# RBF0 (the game's binary XML) read into a tree and written back.
#
# Layout of the stream after the 'RBF0' magic (worked out from MV_HudQuickSelect, data.rpf@11e94000):
#   FB FF <u16>               header (value 1)
#   FF FF                     close the current element
#   FD FF <u32 n> <n bytes>   text content of the current element (strings end in a NUL)
#   <u8 index> <u8 type> ...  a node; index == number of names so far means a new name follows: <u16 len> <name>
#     type 0x00  element: <u16 a> <u16 b> <u16 attribute count>; its first <count> children are its attributes
#     type 0x10  i64; 0x20 true; 0x30 false; 0x40 f64; 0x50 3 x f32 (unseen); 0x60 <u16 len> <string>
import struct


class Node:
    __slots__ = ('name', 'type', 'value', 'children', 'a', 'b', 'nattr')

    def __init__(self, name, type_, value=None):
        self.name, self.type, self.value = name, type_, value
        self.children, self.a, self.b, self.nattr = [], 0, 0, 0

    # element helpers
    def attrs(self):
        return self.children[:self.nattr]

    def elements(self):
        return [c for c in self.children[self.nattr:] if isinstance(c, Node) and c.type == 0]

    def text(self):
        for c in self.children[self.nattr:]:
            if isinstance(c, bytes):
                return c
        return None

    def child(self, name):
        for c in self.elements():
            if c.name == name:
                return c
        return None

    def text_str(self):
        t = self.text()
        return t.rstrip(b'\0').decode('latin-1') if t is not None else None


def load(data):
    assert data[:4] == b'RBF0', 'not RBF0'
    p = 4
    names = []
    root = Node('#root', 0)
    stack = [root]
    header = None
    n = len(data)
    while p < n:
        i, t = data[p], data[p + 1]
        p += 2
        if i == 0xFB and t == 0xFF:
            header = struct.unpack_from('<H', data, p)[0]
            p += 2
            continue
        if i == 0xFF and t == 0xFF:
            stack.pop()
            continue
        if i == 0xFD and t == 0xFF:
            ln = struct.unpack_from('<I', data, p)[0]
            stack[-1].children.append(bytes(data[p + 4:p + 4 + ln]))
            p += 4 + ln
            continue
        if i == len(names):
            ln = struct.unpack_from('<H', data, p)[0]
            names.append(data[p + 2:p + 2 + ln].decode('latin-1'))
            p += 2 + ln
        elif i > len(names):
            raise ValueError('name index %d past %d names at 0x%X' % (i, len(names), p - 2))
        node = Node(names[i], t)
        if t == 0x00:
            node.a, node.b, node.nattr = struct.unpack_from('<HHH', data, p)
            p += 6
            stack[-1].children.append(node)
            stack.append(node)
            continue
        if t == 0x10:
            node.value = struct.unpack_from('<q', data, p)[0]; p += 8
        elif t == 0x20:
            node.value = True
        elif t == 0x30:
            node.value = False
        elif t == 0x40:
            node.value = struct.unpack_from('<d', data, p)[0]; p += 8
        elif t == 0x50:
            node.value = struct.unpack_from('<3f', data, p); p += 12
        elif t == 0x60:
            ln = struct.unpack_from('<H', data, p)[0]
            node.value = data[p + 2:p + 2 + ln].decode('latin-1'); p += 2 + ln
        else:
            raise ValueError('unknown type 0x%02X at 0x%X' % (t, p - 1))
        stack[-1].children.append(node)
    assert len(stack) == 1, 'unclosed elements: %d' % (len(stack) - 1)
    return root, header, names


def save(root, header):
    out = bytearray(b'RBF0')
    if header is not None:
        out += b'\xFB\xFF' + struct.pack('<H', header)
    names = {}

    def name_ref(node):
        idx = names.get(node.name)
        if idx is None:
            idx = len(names)
            if idx >= 0xFB:
                raise ValueError('too many names')
            names[node.name] = idx
            enc = node.name.encode('latin-1')
            out.extend(bytes((idx, node.type)) + struct.pack('<H', len(enc)) + enc)
        else:
            out.extend(bytes((idx, node.type)))

    def emit(node):
        name_ref(node)
        t = node.type
        if t == 0x00:
            out.extend(struct.pack('<HHH', node.a, node.b, node.nattr))
            for c in node.children:
                if isinstance(c, bytes):
                    out.extend(b'\xFD\xFF' + struct.pack('<I', len(c)) + c)
                else:
                    emit(c)
            out.extend(b'\xFF\xFF')
        elif t == 0x10:
            out.extend(struct.pack('<q', node.value))
        elif t == 0x40:
            out.extend(struct.pack('<d', node.value))
        elif t == 0x50:
            out.extend(struct.pack('<3f', *node.value))
        elif t == 0x60:
            enc = node.value.encode('latin-1')
            out.extend(struct.pack('<H', len(enc)) + enc)

    for c in root.children:
        emit(c)
    return bytes(out)


if __name__ == '__main__':
    import sys
    from collections import Counter
    data = open(sys.argv[1], 'rb').read()
    root, header, names = load(data)
    again = save(root, header)
    print('header', header, 'names', len(names), 'round trip', 'EXACT' if again == data else 'DIFFERENT (%d vs %d)' % (len(again), len(data)))
    ab = Counter()
    types = Counter()

    def walk(n):
        for c in n.children:
            if isinstance(c, Node):
                types[c.type] += 1
                if c.type == 0:
                    ab[(c.a, c.b)] += 1
                    walk(c)
    walk(root)
    print('types', dict(types))
    print('element a,b values', ab.most_common(8))
