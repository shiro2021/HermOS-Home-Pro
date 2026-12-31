# Small updates (planned for V11.21, first used by the update after it)

`cgz` packs image.elf like gzip, but cuts it into pieces by content and flushes fully after each, so a
piece that did not change has the same bytes in the next version, wherever it lands. A small update =
list of "copy from the running area" / "take from the file". The result is checked with SHA-256 of the
whole area; if it does not match, the complete image is loaded instead.

Measured 11.17 -> 11.19 (16 KiB pieces): 636 of 33617 pieces are new, 6.5 MB instead of 572 MB; `gzip -t` accepts the file.
Not done yet: GRUB start of such an image, the layout of the ext2 area, update_writer, the test.
