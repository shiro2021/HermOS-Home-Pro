# Shiro-Mini model (HermOS Shiro Brain)

`model/shiro-mini.gguf` is the Shiro Brain model shipped in HermOS V8, V9 and V9.01
(GGUF v3, 48 tensors, 16.8 MB). It was extracted unchanged from the `shiro.gguf` boot
module of the V9.01 Beta installer ISO (branch `iso/V9.01-beta`, ISO sha256 0203a5a6…).

Build a release with it:

    HERMOS_GENODE_DIR=<Genode tree> HERMOS_BRAIN_MODEL=$PWD/model/shiro-mini.gguf tools/build-hermos-v9-beta.sh

(check `sha256sum -c model/SHA256SUMS` first).
