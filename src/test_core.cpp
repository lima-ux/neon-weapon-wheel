// Offline check of wheel_core.hpp against the Python tools' output.
//   test_core layout <game RBF0> <expected .rbf>     our C++ layout edit == build_layout_rbf.py's file
//   test_core ring <game RBF0> <expected .rbf>       the same with the ring style == build_ring_layout.py's file
//   test_core catalog <data.rpf> <expected .zmt>     catalog rebuilt from data.rpf + patch table == patch_styles.py's file
#include "wheel_core.hpp"

#include <cstdio>
#include <vector>

static bool read_file(const char* path, std::vector<uint8_t>& out, uint64_t offset = 0, size_t len = 0)
{
    FILE* f = nullptr;
    if (fopen_s(&f, path, "rb") != 0 || !f)
        return false;
    if (!len) {
        _fseeki64(f, 0, SEEK_END);
        len = size_t(_ftelli64(f));
    }
    _fseeki64(f, int64_t(offset), SEEK_SET);
    out.resize(len);
    const bool ok = fread(out.data(), 1, len, f) == len;
    fclose(f);
    return ok;
}

int main(int argc, char** argv)
{
    if (argc != 4)
        return 2;
    std::vector<uint8_t> in, want, got;
    const std::string mode = argv[1];
    std::string err;
    if (mode == "layout" || mode == "ring") {
        if (!read_file(argv[2], in) || !read_file(argv[3], want))
            return 3;
        wheel::EditCounts c;
        std::string ring_err;
        err = wheel::edit_layout(in.data(), in.size(), got, &c, mode == "ring", &ring_err);
        if (!ring_err.empty())
            std::printf("ring: %s\n", ring_err.c_str());
        std::printf("counts tile %d ammo %d focus %d tutorial %d blur %d equipped %d ring %d\n", c.tile_radius,
                    c.ammo_bar_hidden, c.focus_radius, c.tutorial_radius, c.blur_hidden, c.equipped_colour, c.ring_alpha);
    } else if (mode == "catalog") {
        if (!read_file(argv[2], in, wheel::kCatalogRpfOffset, wheel::kCatalogStoredSize) || !read_file(argv[3], want))
            return 3;
        err = wheel::build_catalog(in, got);
    } else {
        return 2;
    }
    if (!err.empty()) {
        std::printf("error: %s\n", err.c_str());
        return 1;
    }
    std::printf("%s: %zu bytes, expected %zu: %s\n", mode.c_str(), got.size(), want.size(), got == want ? "IDENTICAL" : "DIFFERENT");
    return got == want ? 0 : 1;
}
