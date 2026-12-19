# Tools (reference, Python 3)

These are the Python tools the plugin's edits were worked out with. The plugin does the same work in C++ (`src/wheel_core.hpp`), and `src/test_core.cpp` checks that both give identical bytes. You need your own copies of the game files: none are included.

- `rbf.py` reads and writes the game's RBF0 binary XML.
- `dump_rbf.py` prints one element of a layout.
- `build_layout_rbf.py` takes the wheel layout (MV_HudQuickSelect) and writes our edited layout (the card style).
- `build_ring_layout.py` takes that edited layout and turns both wheels (on foot and trunk) into the ring style.
- `gen_ring_shapes.py` takes the ring layout and writes `src/ring_shapes.h` (only our own shapes: the paths of the slices, the neon edge, the marks and the empty-slot cross).
- `patch_styles.py` takes `styles_catalog.zmt` and writes our patched catalog (colours and edges of the tile styles).
- `gen_catalog_patch.py` takes the original and patched catalogs and writes `src/catalog_patch.h` (the byte changes and SHA-256 checks the plugin uses).

Run them with `python -I <tool> ...`. Each tool's header lists its arguments.
