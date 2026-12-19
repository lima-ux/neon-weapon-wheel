// The parts of the wheel restyle that need no game: SHA-256, zlib inflate, the game's RBF0 layout format and our
// layout edits, and the style catalog rebuilt from the player's own data.rpf with our patch table applied.
// Shared by the plugin (wheel_style.cpp) and the offline check (test_core.cpp), which compares the results with the
// Python tools (build_layout_rbf.py, patch_styles.py).
#pragma once
#include <windows.h>
#include <bcrypt.h>

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "catalog_patch.h"

#include "ring_shapes.h"

namespace wheel {

// ---------------------------------------------------------------- SHA-256 (Windows CNG)
inline bool sha256(const void* data, size_t len, uint8_t out[32])
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
        return false;
    BCRYPT_HASH_HANDLE h = nullptr;
    bool ok = BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0 &&
              BCryptHashData(h, (PUCHAR)data, (ULONG)len, 0) == 0 && BCryptFinishHash(h, out, 32, 0) == 0;
    if (h)
        BCryptDestroyHash(h);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

// ---------------------------------------------------------------- zlib inflate (RFC 1950/1951)
class Inflate {
public:
    // Inflates the zlib stream at in[0..len); appends to out; returns the bytes it used, or 0 on error.
    static size_t zlib(const uint8_t* in, size_t len, std::vector<uint8_t>& out)
    {
        if (len < 6 || (in[0] & 0x0F) != 8 || ((in[0] << 8) | in[1]) % 31 != 0 || (in[1] & 0x20))
            return 0;
        Inflate s(in + 2, len - 2, out);
        const size_t start = out.size();
        if (!s.run())
            return 0;
        if (s.pos_ + 4 > s.len_)
            return 0;
        const uint8_t* a = s.in_ + s.pos_;
        const uint32_t want = (uint32_t(a[0]) << 24) | (uint32_t(a[1]) << 16) | (uint32_t(a[2]) << 8) | a[3];
        uint32_t s1 = 1, s2 = 0;
        for (size_t i = start; i < out.size(); i++) {
            s1 = (s1 + out[i]) % 65521;
            s2 = (s2 + s1) % 65521;
        }
        if (((s2 << 16) | s1) != want)
            return 0;
        return 2 + s.pos_ + 4;
    }

private:
    struct Huff {
        short count[16];
        short symbol[288];
    };
    const uint8_t* in_;
    size_t len_, pos_ = 0;
    uint32_t bitbuf_ = 0;
    int bitcnt_ = 0;
    bool bad_ = false;
    std::vector<uint8_t>& out_;

    Inflate(const uint8_t* in, size_t len, std::vector<uint8_t>& out) : in_(in), len_(len), out_(out) {}

    int bits(int need)
    {
        uint32_t val = bitbuf_;
        while (bitcnt_ < need) {
            if (pos_ >= len_) {
                bad_ = true;
                return 0;
            }
            val |= uint32_t(in_[pos_++]) << bitcnt_;
            bitcnt_ += 8;
        }
        bitbuf_ = val >> need;
        bitcnt_ -= need;
        return int(val & ((1u << need) - 1));
    }

    static bool build(Huff& h, const short* length, int n)
    {
        short offs[16];
        std::memset(h.count, 0, sizeof h.count);
        for (int s = 0; s < n; s++)
            h.count[length[s]]++;
        if (h.count[0] == n)
            return true;
        int left = 1;
        for (int len = 1; len < 16; len++) {
            left <<= 1;
            left -= h.count[len];
            if (left < 0)
                return false;
        }
        offs[1] = 0;
        for (int len = 1; len < 15; len++)
            offs[len + 1] = offs[len] + h.count[len];
        for (int s = 0; s < n; s++)
            if (length[s])
                h.symbol[offs[length[s]]++] = short(s);
        return true;
    }

    int decode(const Huff& h)
    {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len < 16; len++) {
            code |= bits(1);
            if (bad_)
                return -1;
            const int count = h.count[len];
            if (code - count < first)
                return h.symbol[index + (code - first)];
            index += count;
            first += count;
            first <<= 1;
            code <<= 1;
        }
        return -1;
    }

    bool codes(const Huff& lencode, const Huff& distcode)
    {
        static const short lbase[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                        31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const short dbase[30] = {1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                        193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        for (;;) {
            int sym = decode(lencode);
            if (sym < 0)
                return false;
            if (sym < 256) {
                out_.push_back(uint8_t(sym));
                continue;
            }
            if (sym == 256)
                return true;
            sym -= 257;
            if (sym >= 29)
                return false;
            const int len = lbase[sym] + bits(lext[sym]);
            const int dsym = decode(distcode);
            if (dsym < 0 || dsym >= 30)
                return false;
            const size_t dist = size_t(dbase[dsym]) + bits(dext[dsym]);
            if (bad_ || dist > out_.size())
                return false;
            const size_t from = out_.size() - dist;
            for (int i = 0; i < len; i++)
                out_.push_back(out_[from + i]);
        }
    }

    bool stored()
    {
        bitbuf_ = 0;
        bitcnt_ = 0;
        if (pos_ + 4 > len_)
            return false;
        const unsigned n = in_[pos_] | (in_[pos_ + 1] << 8);
        const unsigned nn = in_[pos_ + 2] | (in_[pos_ + 3] << 8);
        pos_ += 4;
        if (n != (~nn & 0xFFFF) || pos_ + n > len_)
            return false;
        out_.insert(out_.end(), in_ + pos_, in_ + pos_ + n);
        pos_ += n;
        return true;
    }

    bool fixed()
    {
        static Huff lencode, distcode;
        static bool made = false;
        if (!made) {
            short lengths[288];
            int s = 0;
            for (; s < 144; s++) lengths[s] = 8;
            for (; s < 256; s++) lengths[s] = 9;
            for (; s < 280; s++) lengths[s] = 7;
            for (; s < 288; s++) lengths[s] = 8;
            build(lencode, lengths, 288);
            for (s = 0; s < 30; s++) lengths[s] = 5;
            build(distcode, lengths, 30);
            made = true;
        }
        return codes(lencode, distcode);
    }

    bool dynamic()
    {
        static const short order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
        short lengths[320];
        const int nlen = bits(5) + 257, ndist = bits(5) + 1, ncode = bits(4) + 4;
        if (bad_ || nlen > 286 || ndist > 30)
            return false;
        int idx = 0;
        for (; idx < ncode; idx++)
            lengths[order[idx]] = short(bits(3));
        for (; idx < 19; idx++)
            lengths[order[idx]] = 0;
        Huff lencode, distcode;
        if (bad_ || !build(lencode, lengths, 19))
            return false;
        idx = 0;
        while (idx < nlen + ndist) {
            int sym = decode(lencode);
            if (sym < 0)
                return false;
            if (sym < 16) {
                lengths[idx++] = short(sym);
                continue;
            }
            int len = 0, rep;
            if (sym == 16) {
                if (idx == 0)
                    return false;
                len = lengths[idx - 1];
                rep = 3 + bits(2);
            } else if (sym == 17) {
                rep = 3 + bits(3);
            } else {
                rep = 11 + bits(7);
            }
            if (bad_ || idx + rep > nlen + ndist)
                return false;
            while (rep--)
                lengths[idx++] = short(len);
        }
        if (lengths[256] == 0)
            return false;
        if (!build(lencode, lengths, nlen) || !build(distcode, lengths + nlen, ndist))
            return false;
        return codes(lencode, distcode);
    }

    bool run()
    {
        int last;
        do {
            last = bits(1);
            const int type = bits(2);
            if (bad_)
                return false;
            const bool ok = type == 0 ? stored() : type == 1 ? fixed() : type == 2 ? dynamic() : false;
            if (!ok || bad_)
                return false;
        } while (!last);
        return true;
    }
};

// ---------------------------------------------------------------- the style catalog
// styles_catalog.zmt sits in data.rpf (build 1.0.2.1) at kCatalogRpfOffset as 64 KB zlib chunks, each starting on a
// 16-byte boundary, and a last, partial chunk stored as is.
constexpr uint64_t kCatalogRpfOffset = 473165824ull;
constexpr uint32_t kCatalogStoredSize = 0x1B0E8;

// stored: the kCatalogStoredSize bytes at kCatalogRpfOffset. Fills `out` with our patched catalog; returns "" or why not.
inline std::string build_catalog(const std::vector<uint8_t>& stored, std::vector<uint8_t>& out)
{
    out.clear();
    out.reserve(kCatalogSize);
    size_t pos = 0;
    while (out.size() < kCatalogSize) {
        pos = (pos + 15) & ~size_t(15);
        const size_t want = kCatalogSize - out.size();
        if (want >= 65536) {
            const size_t before = out.size();
            const size_t used = pos < stored.size() ? Inflate::zlib(&stored[pos], stored.size() - pos, out) : 0;
            if (!used || out.size() - before != 65536)
                return "a compressed chunk of the catalog did not unpack";
            pos += used;
        } else {
            if (pos + want > stored.size())
                return "the catalog's last chunk is cut short";
            out.insert(out.end(), stored.begin() + pos, stored.begin() + pos + want);
        }
    }
    uint8_t h[32];
    if (!sha256(out.data(), out.size(), h) || std::memcmp(h, kCatalogOriginalSha, 32) != 0)
        return "this data.rpf's style catalog is not the 1.0.2.1 one";
    for (const CatalogPatch& p : kCatalogPatches) {
        if (std::memcmp(&out[p.offset], p.old_bytes, p.len) != 0)
            return "the catalog differs where we change it";
        std::memcpy(&out[p.offset], p.new_bytes, p.len);
    }
    if (!sha256(out.data(), out.size(), h) || std::memcmp(h, kCatalogPatchedSha, 32) != 0)
        return "the patched catalog came out wrong";
    return "";
}

// ---------------------------------------------------------------- RBF0, the game's binary XML
// After the 'RBF0' magic:
//   FB FF <u16>               header
//   FF FF                     close the current element
//   FD FF <u32 n> <n bytes>   text of the current element (ends in a NUL)
//   <u8 index> <u8 type> ...  a node; index == names so far: a new name follows (<u16 len> <name>)
//     0x00 element: <u16 a> <u16 b> <u16 attribute count>; 0x10 i64; 0x20 true; 0x30 false; 0x40 f64;
//     0x50 3 x f32; 0x60 <u16 len> <string>
constexpr uint8_t kText = 0xFD; // our marker for a text child

struct Node {
    std::string name;
    uint8_t type = 0;
    int64_t i = 0;
    double d = 0;
    float f3[3] = {};
    std::string s; // string value, or the text of a kText child
    uint16_t a = 0, b = 0, nattr = 0;
    std::vector<Node> kids;

    static Node text(std::string bytes)
    {
        Node n;
        n.type = kText;
        n.s = std::move(bytes);
        return n;
    }
    Node* child(const char* nm)
    {
        for (size_t k = nattr; k < kids.size(); k++)
            if (kids[k].type == 0 && kids[k].name == nm)
                return &kids[k];
        return nullptr;
    }
    bool text_str(std::string& t) const
    {
        for (size_t k = nattr; k < kids.size(); k++)
            if (kids[k].type == kText) {
                t = kids[k].s;
                while (!t.empty() && t.back() == '\0')
                    t.pop_back();
                return true;
            }
        return false;
    }
};

class Rbf {
public:
    // Returns false if the data is not RBF0 this reader understands.
    static bool load(const uint8_t* p, size_t n, Node& root, int& header)
    {
        if (n < 4 || std::memcmp(p, "RBF0", 4) != 0)
            return false;
        size_t q = 4;
        std::vector<std::string> names;
        root = Node();
        root.name = "#root";
        std::vector<Node*> stack{&root};
        header = -1;
        auto u16 = [&](size_t at) { return uint16_t(p[at] | (p[at + 1] << 8)); };
        while (q < n) {
            if (q + 2 > n)
                return false;
            const uint8_t ix = p[q], t = p[q + 1];
            q += 2;
            if (ix == 0xFB && t == 0xFF) {
                if (q + 2 > n) return false;
                header = u16(q);
                q += 2;
                continue;
            }
            if (ix == 0xFF && t == 0xFF) {
                if (stack.size() < 2) return false;
                stack.pop_back();
                continue;
            }
            if (ix == 0xFD && t == 0xFF) {
                if (q + 4 > n) return false;
                uint32_t ln;
                std::memcpy(&ln, p + q, 4);
                if (q + 4 + ln > n) return false;
                stack.back()->kids.push_back(Node::text(std::string(reinterpret_cast<const char*>(p + q + 4), ln)));
                q += 4 + ln;
                continue;
            }
            if (ix == names.size()) {
                if (q + 2 > n) return false;
                const uint16_t ln = u16(q);
                if (q + 2 + ln > n) return false;
                names.emplace_back(reinterpret_cast<const char*>(p + q + 2), ln);
                q += 2 + ln;
            } else if (ix > names.size()) {
                return false;
            }
            Node node;
            node.name = names[ix];
            node.type = t;
            switch (t) {
            case 0x00:
                if (q + 6 > n) return false;
                node.a = u16(q);
                node.b = u16(q + 2);
                node.nattr = u16(q + 4);
                q += 6;
                stack.back()->kids.push_back(std::move(node));
                stack.push_back(&stack.back()->kids.back());
                continue;
            case 0x10:
                if (q + 8 > n) return false;
                std::memcpy(&node.i, p + q, 8);
                q += 8;
                break;
            case 0x20:
            case 0x30:
                break;
            case 0x40:
                if (q + 8 > n) return false;
                std::memcpy(&node.d, p + q, 8);
                q += 8;
                break;
            case 0x50:
                if (q + 12 > n) return false;
                std::memcpy(node.f3, p + q, 12);
                q += 12;
                break;
            case 0x60: {
                if (q + 2 > n) return false;
                const uint16_t ln = u16(q);
                if (q + 2 + ln > n) return false;
                node.s.assign(reinterpret_cast<const char*>(p + q + 2), ln);
                q += 2 + ln;
                break;
            }
            default:
                return false;
            }
            stack.back()->kids.push_back(std::move(node));
        }
        return stack.size() == 1;
    }

    static bool save(const Node& root, int header, std::vector<uint8_t>& out)
    {
        out.assign({'R', 'B', 'F', '0'});
        if (header >= 0) {
            out.push_back(0xFB);
            out.push_back(0xFF);
            put16(out, uint16_t(header));
        }
        std::map<std::string, int> names;
        for (const Node& c : root.kids)
            if (!emit(c, names, out))
                return false;
        return true;
    }

private:
    static void put16(std::vector<uint8_t>& o, uint16_t v)
    {
        o.push_back(uint8_t(v));
        o.push_back(uint8_t(v >> 8));
    }
    static void put(std::vector<uint8_t>& o, const void* v, size_t n)
    {
        const uint8_t* b = static_cast<const uint8_t*>(v);
        o.insert(o.end(), b, b + n);
    }
    static bool emit(const Node& node, std::map<std::string, int>& names, std::vector<uint8_t>& o)
    {
        if (node.type == kText) {
            o.push_back(0xFD);
            o.push_back(0xFF);
            const uint32_t ln = uint32_t(node.s.size());
            put(o, &ln, 4);
            put(o, node.s.data(), node.s.size());
            return true;
        }
        auto it = names.find(node.name);
        if (it == names.end()) {
            const int idx = int(names.size());
            if (idx >= 0xFB)
                return false;
            names[node.name] = idx;
            o.push_back(uint8_t(idx));
            o.push_back(node.type);
            put16(o, uint16_t(node.name.size()));
            put(o, node.name.data(), node.name.size());
        } else {
            o.push_back(uint8_t(it->second));
            o.push_back(node.type);
        }
        switch (node.type) {
        case 0x00:
            put16(o, node.a);
            put16(o, node.b);
            put16(o, node.nattr);
            for (const Node& c : node.kids)
                if (!emit(c, names, o))
                    return false;
            o.push_back(0xFF);
            o.push_back(0xFF);
            break;
        case 0x10: put(o, &node.i, 8); break;
        case 0x40: put(o, &node.d, 8); break;
        case 0x50: put(o, node.f3, 12); break;
        case 0x60:
            put16(o, uint16_t(node.s.size()));
            put(o, node.s.data(), node.s.size());
            break;
        default: break;
        }
        return true;
    }
};

// ---------------------------------------------------------------- our edits to MV_HudQuickSelect (as build_layout_rbf.py)
constexpr uint32_t kWheelLayoutSize = 1094224; // the game's file, build 1.0.2.1
constexpr double kRadius = 16.0;
constexpr int64_t kEquippedAlpha = 45;
constexpr int64_t kRingAlpha = 18;

struct EditCounts {
    int tile_radius = 0, ammo_bar_hidden = 0, focus_radius = 0, tutorial_radius = 0, blur_hidden = 0,
        equipped_colour = 0, ring_alpha = 0;
    bool as_expected() const
    {
        return tile_radius == 20 && ammo_bar_hidden == 20 && focus_radius == 21 && tutorial_radius == 20 &&
               blur_hidden == 20 && equipped_colour == 16 && ring_alpha == 10;
    }
};

class LayoutEdit {
public:
    EditCounts counts;
    bool clash = false; // an element already had what we add

    void walk(Node& node, Node* owner = nullptr)
    {
        std::vector<size_t> items;
        for (size_t k = node.nattr; k < node.kids.size(); k++)
            if (node.kids[k].type == 0 && node.kids[k].name == "Item")
                items.push_back(k);
        bool tile_here = false;
        for (size_t k : items) {
            Node& it = node.kids[k];
            std::string nm;
            if (!name_of(it, nm))
                continue;
            if (nm == "RECT_Background") {
                Node* st = it.child("Style");
                std::string sv;
                if (st && st->text_str(sv)) {
                    if (sv == "INVENTORY_TILE_LARGE_BACKGROUND_ENABLED" || sv == "INVENTORY_TILE_SMALL_BACKGROUND_ENABLED") {
                        add_radius(it, kRadius);
                        counts.tile_radius++;
                        tile_here = true;
                    } else if (sv == "INVENTORY_TILE_AMMO_COUNTER_BACKGROUND") {
                        set_value(it, "Visible", 0x30, 0);
                        counts.ammo_bar_hidden++;
                    }
                }
            } else if (nm == "RECT_FocusElement") {
                double gap = 8.0;
                double ow, oh, vw, vh;
                if (owner && size_of(*owner, ow, oh)) {
                    for (size_t j : items) {
                        std::string xn;
                        if (name_of(node.kids[j], xn) && xn == "PAN_VisualSize") {
                            if (size_of(node.kids[j], vw, vh)) {
                                gap = (ow - vw < oh - vh ? ow - vw : oh - vh) / 2;
                                if (gap < 0 || gap > 32)
                                    clash = true;
                            }
                            break;
                        }
                    }
                }
                add_radius(it, kRadius + gap);
                counts.focus_radius++;
            } else if (nm == "RECT_BackgroundTutorial") {
                add_radius(it, kRadius);
                counts.tutorial_radius++;
            } else if (nm == "IMG_Equipped_Indicator") {
                Node* col = it.child("Color");
                std::string cv;
                if (col && col->text_str(cv) && cv == "COLOR_OBJECTIVE") {
                    for (Node& c : col->kids)
                        if (c.type == kText)
                            c.s = std::string("COLOR_CURRENCY_STASH", 20) + '\0';
                    set_value(it, "Alpha", 0x10, kEquippedAlpha);
                    counts.equipped_colour++;
                }
            } else if (nm.size() == 20 && nm.compare(0, 19, "PATH_BackgroundRing") == 0 && nm[19] >= '0' && nm[19] <= '4') {
                for (size_t j = it.nattr; j < it.kids.size(); j++) {
                    Node& c = it.kids[j];
                    if (c.type == 0x10 && c.name == "Alpha" && c.i == 30) {
                        c.i = kRingAlpha;
                        counts.ring_alpha++;
                    }
                }
            }
        }
        if (tile_here) {
            for (size_t k : items) {
                std::string xn;
                if (name_of(node.kids[k], xn) && xn == "IMG_Blur") {
                    set_value(node.kids[k], "Visible", 0x30, 0);
                    counts.blur_hidden++;
                }
            }
        }
        Node* next_owner = node.name == "Item" ? &node : owner;
        for (size_t k = node.nattr; k < node.kids.size(); k++)
            if (node.kids[k].type == 0)
                walk(node.kids[k], next_owner);
    }

private:
    static bool name_of(Node& item, std::string& out)
    {
        Node* n = item.child("Name");
        return n && n->text_str(out);
    }
    static bool size_of(Node& item, double& w, double& h)
    {
        Node* lp = item.child("LayoutParams");
        if (!lp)
            return false;
        bool hw = false, hh = false;
        for (Node& c : lp->kids) {
            if (c.type != 0x40)
                continue;
            if (c.name == "width") { w = c.d; hw = true; }
            else if (c.name == "height") { h = c.d; hh = true; }
        }
        return hw && hh;
    }
    void add_radius(Node& item, double r)
    {
        if (item.child("RadiusProperties"))
            clash = true;
        Node rp;
        rp.name = "RadiusProperties";
        Node rx, ry;
        rx.name = "RadiusX";
        ry.name = "RadiusY";
        rx.type = ry.type = 0x40;
        rx.d = ry.d = r;
        rp.kids = {rx, ry};
        item.kids.push_back(std::move(rp));
    }
    static void set_value(Node& item, const char* nm, uint8_t type, int64_t v)
    {
        for (size_t k = item.nattr; k < item.kids.size(); k++) {
            Node& c = item.kids[k];
            if (c.type != 0 && c.type != kText && c.name == nm) {
                c.type = type;
                c.i = v;
                return;
            }
        }
        Node n;
        n.name = nm;
        n.type = type;
        n.i = v;
        item.kids.push_back(std::move(n));
    }
};

// ---------------------------------------------------------------- the ring style (as build_ring_layout.py)
// Both copies of the wheel (SUB_Weapons, SUB_Weapons_Trunk) become a donut of 8 rounded slices behind the game's own
// slots: the radial panel turns into a circle with square slots (the diagonal ones moved onto 45 degrees by margins),
// the card rectangles are hidden and the blur made transparent, and new paths draw the idle slices, the focused slice
// (a panel per slot shown by WeaponWheelRoot._focusedIndex) and the equipped / personal / rare marks and the empty
// slot cross (panels shown by the slot's own data). Every element, binding and behaviour of the game stays.
class RingEdit {
public:
    int slots = 0, diagonals = 0, cards = 0, blurs = 0, rings = 0, marks = 0, plus = 0, wheels = 0;
    std::string error;

    bool as_expected() const
    {
        return error.empty() && slots == 16 && diagonals == 8 && cards == 16 && blurs == 16 && rings == 10 && marks == 48 &&
               plus == 8 && wheels == 2;
    }

    void run(Node& root)
    {
        Node* r0 = find(root, "PATH_BackgroundRing0");
        Node* tp = find(root, "PRE_BackgroundRings");
        if (!r0 || !tp || !r0->child("BindingSet")) {
            error = "no background ring";
            return;
        }
        ring0_ = *r0;
        panel_ = *tp;
        wheel(root, "SUB_Weapons", true);
        if (error.empty())
            wheel(root, "SUB_Weapons_Trunk", false);
    }

private:
    Node ring0_, panel_;

    static bool name_of(Node& item, std::string& out)
    {
        Node* n = item.child("Name");
        return n && n->text_str(out);
    }
    static Node* find(Node& n, const std::string& want)
    {
        for (size_t k = n.nattr; k < n.kids.size(); k++) {
            Node& c = n.kids[k];
            if (c.type != 0)
                continue;
            std::string nm;
            if (c.name == "Item" && name_of(c, nm) && nm == want)
                return &c;
            if (Node* r = find(c, want))
                return r;
        }
        return nullptr;
    }
    static std::vector<Node*> elements(Node& n)
    {
        std::vector<Node*> v;
        for (size_t k = n.nattr; k < n.kids.size(); k++)
            if (n.kids[k].type == 0)
                v.push_back(&n.kids[k]);
        return v;
    }
    static size_t index_of(Node& parent, const Node* child)
    {
        for (size_t k = 0; k < parent.kids.size(); k++)
            if (&parent.kids[k] == child)
                return k;
        return parent.kids.size();
    }
    static Node f64(const char* name, double v)
    {
        Node n;
        n.name = name;
        n.type = 0x40;
        n.d = v;
        return n;
    }
    static Node text_node(const char* name, const std::string& s)
    {
        Node e;
        e.name = name;
        e.kids.push_back(Node::text(s + '\0'));
        return e;
    }
    static void set_text(Node& e, const std::string& s)
    {
        e.kids.clear();
        e.kids.push_back(Node::text(s + '\0'));
    }
    static void set_value(Node& item, const char* nm, uint8_t type, int64_t v)
    {
        for (size_t k = item.nattr; k < item.kids.size(); k++) {
            Node& c = item.kids[k];
            if (c.type != 0 && c.type != kText && c.name == nm) {
                c.type = type;
                c.i = v;
                return;
            }
        }
        Node n;
        n.name = nm;
        n.type = type;
        n.i = v;
        item.kids.push_back(std::move(n));
    }
    // as set_lp in the script: an existing value is changed, a new one goes in front
    static void set_lp(Node& item, const char* key, double v)
    {
        Node* lp = item.child("LayoutParams");
        if (!lp)
            return;
        for (Node& c : lp->kids)
            if (c.type != kText && c.name == key) {
                c.d = v;
                return;
            }
        lp->kids.insert(lp->kids.begin(), f64(key, v));
    }
    static bool erase_child(Node& n, const char* nm)
    {
        Node* c = n.child(nm);
        if (!c)
            return false;
        n.kids.erase(n.kids.begin() + index_of(n, c));
        return true;
    }

    Node make_path(const RingPath& s)
    {
        Node p = ring0_;
        Node* lp = p.child("LayoutParams");
        lp->kids = {f64("leftMargin", s.left), f64("topMargin", s.top), f64("width", s.width), f64("height", s.height),
                    text_node("widthContentMode", "CONTENT_MODE_RAW"), text_node("heightContentMode", "CONTENT_MODE_RAW"),
                    text_node("horizontalAlignment", "HALIGN_LEFT"), text_node("verticalAlignment", "VALIGN_TOP")};
        erase_child(p, "BindingSet");
        set_value(p, "Visible", 0x20, 0);
        set_text(*p.child("Name"), s.name);
        set_value(p, "Alpha", 0x10, s.alpha);
        set_text(*p.child("Data"), s.data);
        for (Node& c : p.child("ContentSize")->kids) {
            if (c.name == "x" && c.type == 0x40)
                c.d = s.width;
            else if (c.name == "y" && c.type == 0x40)
                c.d = s.height;
        }
        if (s.color)
            set_text(*p.child("Color"), s.color);
        if (s.style) {
            const size_t i = index_of(p, p.child("Color"));
            p.kids.insert(p.kids.begin() + i + 1, text_node("Style", s.style));
        }
        return p;
    }

    Node make_panel(const std::string& name, std::vector<Node> children, int focus_slot = -1)
    {
        Node panel = panel_;
        set_text(*panel.child("Name"), name);
        Node* lp = panel.child("LayoutParams");
        std::vector<Node> keep;
        for (Node& c : lp->kids)
            if (!(c.type != kText && c.name.size() >= 6 && c.name.compare(c.name.size() - 6, 6, "Margin") == 0))
                keep.push_back(c);
        lp->kids = std::move(keep);
        set_lp(panel, "width", kRingBox);
        set_lp(panel, "height", kRingBox);
        erase_child(panel, "BindingSet");
        if (focus_slot >= 0) {
            Node b = *ring0_.child("BindingSet");
            Node* req = elements(*b.child("LinkRequests"))[0];
            set_text(*req->child("BindingSetup")->child("Path"), "WeaponWheelRoot._focusedIndex");
            set_value(*req->child("Converter")->child("TargetValue"), "value", 0x10, focus_slot);
            const size_t i = index_of(panel, panel.child("Name"));
            panel.kids.insert(panel.kids.begin() + i, std::move(b));
            set_value(panel, "Visible", 0x30, 0);
        }
        panel.child("Children")->kids = std::move(children);
        return panel;
    }

    static Node* data_template(Node& dts, const char* key)
    {
        Node* found = nullptr;
        int n = 0;
        for (Node* d : elements(dts)) {
            std::vector<std::string> keys;
            for (Node& x : d->kids)
                if (x.type != 0 && x.type != kText && x.name == "key")
                    keys.push_back(x.s);
            if (keys.size() == 1 && keys[0] == key) {
                found = d;
                n++;
            }
        }
        return n == 1 ? found : nullptr;
    }
    static void point_at(Node& target, std::initializer_list<const char*> parts)
    {
        Node* pe = target.child("TargetElement")->child("pathElements");
        Node tmpl = *elements(*pe)[0];
        pe->kids.clear();
        for (const char* x : parts) {
            Node e = tmpl;
            set_text(e, x);
            pe->kids.push_back(std::move(e));
        }
    }

    void wheel(Node& root, const char* sub_name, bool with_plus)
    {
        Node* sub = find(root, sub_name);
        Node* cross = sub ? find(*sub, "PAN_CombatCrossContainer") : nullptr;
        Node* rpan = cross ? find(*cross, "RPAN_WeaponOval") : nullptr;
        if (!rpan) {
            error = std::string("no wheel in ") + sub_name;
            return;
        }
        wheels++;
        set_lp(*rpan, "width", kRingPanelSize);
        set_lp(*rpan, "height", kRingPanelSize);
        for (int k = 0; k < 8; k++) {
            Node* it = find(*rpan, "PRE_Item_" + std::to_string(k));
            Node* vs = it ? find(*it, "PAN_VisualSize") : nullptr;
            if (!vs || !vs->child("Children")) {
                error = "slot " + std::to_string(k);
                return;
            }
            set_lp(*it, "width", kRingSlot);
            set_lp(*it, "height", kRingSlot);
            slots++;
            if (k % 2) {
                const double* m = kRingDiagonal[k / 2];
                set_lp(*it, "leftMargin", m[0]);
                set_lp(*it, "rightMargin", m[1]);
                set_lp(*it, "topMargin", m[2]);
                set_lp(*it, "bottomMargin", m[3]);
                diagonals++;
            }
            for (Node* c : elements(*vs->child("Children"))) {
                std::string nm, st;
                if (!name_of(*c, nm))
                    continue;
                Node* s = c->child("Style");
                if (nm == "RECT_Background" && s && s->text_str(st) && st.compare(0, 31, "INVENTORY_TILE_LARGE_BACKGROUND") == 0) {
                    set_value(*c, "Visible", 0x30, 0);
                    cards++;
                } else if (nm == "IMG_Blur") {
                    set_value(*c, "Alpha", 0x10, 0);
                    blurs++;
                }
            }
        }
        for (int k = 0; k < 5; k++) {
            Node* r = find(*cross, "PATH_BackgroundRing" + std::to_string(k));
            if (!r) {
                error = "ring " + std::to_string(k);
                return;
            }
            set_value(*r, "Alpha", 0x10, 0);
            rings++;
        }
        std::vector<Node> kids;
        for (const RingPath& p : kRingIdle)
            kids.push_back(make_path(p));
        for (int k = 0; k < 8; k++) {
            std::vector<Node> layers;
            for (const RingPath& p : kRingFocus[k])
                layers.push_back(make_path(p));
            kids.push_back(make_panel("PAN_RingFocus" + std::to_string(k), std::move(layers), k));
        }
        static const char* const kMarkElem[3] = {"IMG_Equipped_Indicator", "IMG_Item_Owned_Indicator", "IMG_Unique_Item_Indicator"};
        static const char* const kMarkKey[3] = {"_isEquipped", "_isOwned", "_isUniqueItem"};
        for (int k = 0; k < 8; k++) {
            Node* it = find(*rpan, "PRE_Item_" + std::to_string(k));
            Node* vs = find(*it, "PAN_VisualSize");
            Node* bs = it->child("BindingSet");
            Node* lr = bs ? bs->child("LinkRequests") : nullptr;
            std::vector<Node*> reqs = lr ? elements(*lr) : std::vector<Node*>();
            Node* conv = reqs.empty() ? nullptr : reqs[0]->child("Converter");
            Node* dts = conv ? conv->child("DataTemplates") : nullptr;
            if (!dts) {
                error = "slot data " + std::to_string(k);
                return;
            }
            std::vector<Node> fresh;
            for (int m = 0; m < 3; m++) {
                Node* g = find(*vs, kMarkElem[m]);
                Node* dt = data_template(*dts, kMarkKey[m]);
                if (!g || !dt || !dt->child("Targets") || elements(*dt->child("Targets")).empty()) {
                    error = std::string("mark ") + kMarkElem[m];
                    return;
                }
                set_value(*g, "Alpha", 0x10, 0);
                const std::string pname = std::string("PAN_Ring") + (kMarkElem[m] + 4);
                std::vector<Node> paths;
                for (const RingPath& p : kRingMarks[k][m])
                    paths.push_back(make_path(p));
                Node pn = make_panel(pname, std::move(paths));
                set_value(pn, "Visible", 0x30, 0);
                fresh.push_back(std::move(pn));
                Node* tg = dt->child("Targets");
                Node t = *elements(*tg)[0];
                point_at(t, {"Children", "PAN_VisualSize", "Children", pname.c_str(), "Visible"});
                tg->kids.push_back(std::move(t));
                marks++;
            }
            Node* vc = vs->child("Children");
            vc->kids.insert(vc->kids.begin(), std::make_move_iterator(fresh.begin()), std::make_move_iterator(fresh.end()));
            if (with_plus) {
                Node* dt = data_template(*dts, "_isSlotEmpty");
                Node* tg = dt ? dt->child("Targets") : nullptr;
                Node* src = nullptr;
                if (tg)
                    for (Node* x : elements(*tg)) {
                        Node* c = x->child("Converter");
                        if (c && c->nattr && c->kids[0].type == 0x60 && c->kids[0].s == "rage__fwuiBoolValueConversion") {
                            src = x;
                            break;
                        }
                    }
                if (!src) {
                    error = "empty slot binding";
                    return;
                }
                Node t = *src;
                Node* c = t.child("Converter");
                std::vector<Node> keep;
                for (Node& x : c->kids)
                    if (!(x.type != kText && x.name == "Invert"))
                        keep.push_back(x);
                c->kids = std::move(keep);
                point_at(t, {"Children", "PAN_RingEmptyPlus", "Visible"});
                tg->kids.push_back(std::move(t));
                Node pn = make_panel("PAN_RingEmptyPlus", {make_path(kRingPlus[k])});
                set_value(pn, "Visible", 0x30, 0);
                it->child("Children")->kids.push_back(std::move(pn)); // vs is not used after this
                plus++;
            }
        }
        Node panel = make_panel("PRE_RingSlices", std::move(kids));
        if (Node* sc = rpan->child("Scale")) {
            Node copy = *sc;
            const size_t i = index_of(panel, panel.child("Name"));
            panel.kids.insert(panel.kids.begin() + i, std::move(copy));
        }
        Node* ch = cross->child("Children");
        Node* info = find(*cross, "SP_Center_Info_Text");
        const size_t at = info ? index_of(*ch, info) : ch->kids.size();
        if (at >= ch->kids.size()) {
            error = "no centre text";
            return;
        }
        ch->kids.insert(ch->kids.begin() + at, std::move(panel));
    }
};

// The game's wheel layout -> ours. Returns "" or why not (then the game keeps its own). ring: the ring style on top of
// the card edits; if only the ring part does not fit this layout, *ring_error says why and the cards are used.
inline std::string edit_layout(const uint8_t* data, size_t len, std::vector<uint8_t>& out, EditCounts* counts = nullptr,
                               bool ring = false, std::string* ring_error = nullptr)
{
    Node root;
    int header;
    if (!Rbf::load(data, len, root, header))
        return "not an RBF0 file this plugin can read";
    LayoutEdit e;
    e.walk(root);
    if (counts)
        *counts = e.counts;
    if (e.clash || !e.counts.as_expected())
        return "the layout is not the one this plugin knows (another game version or another mod?)";
    if (ring) {
        Node ringed = root;
        RingEdit r;
        r.run(ringed);
        if (r.as_expected())
            root = std::move(ringed);
        else if (ring_error)
            *ring_error = r.error.empty() ? "the ring edits did not fit this layout" : r.error;
    }
    if (!Rbf::save(root, header, out))
        return "could not write the layout back";
    return "";
}

} // namespace wheel
