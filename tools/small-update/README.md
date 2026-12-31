# Small updates (planned for V11.21, first used by the update after it)

`cgz` packs image.elf like gzip, but cuts it into pieces by content and flushes fully after each, so a
piece that did not change has the same bytes in the next version, wherever it lands. A small update =
list of "copy from the running area" / "take from the file". The result is checked with SHA-256 of the
whole area; if it does not match, the complete image is loaded instead.

Measured 11.17 -> 11.19 (16 KiB pieces): 636 of 33617 pieces are new, 6.5 MB instead of 572 MB; `gzip -t` accepts the file.
Written for V11.23: change.h + slot_writer.h (update_writer), mkchange.cc, tools/genode/pack-in-pieces.patch, publish-iso.yml. 11.21 -> 11.22 packed this way: 33.5 MB instead of 604. V11.22 and older can only load a complete system, so the first small one is the update after V11.23. NOT TESTED in a running system yet (tools/update-test/test.py).
