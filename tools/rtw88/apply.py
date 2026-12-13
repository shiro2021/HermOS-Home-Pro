#!/usr/bin/env python3
"""
Add Linux rtw88 (Realtek RTL8821CE/RTL8822CE/... PCIe Wi-Fi) to Genode's pc_wifi driver library.

  apply.py <genode-dir> config     kernel config + source list + include path (before building)
  apply.py <genode-dir> dummies <base-undef.txt> <new-undef.txt>
                                   writes stubs for kernel functions rtw88 needs that the emulation
                                   lacks (like Genode's generated_dummies.c: they trace and stop)

Genode's pc_wifi is built from (repos/pc): src/pc_linux/target.inc (LX_ENABLE -> tinyconfig),
src/lib/pc_wifi/spec/x86_64/source.list (the Linux files compiled) and lib/mk/pc_wifi.inc.
The rtw88 file list comes from the kernel's own rtw88 Makefile.
"""
import glob, os, re, sys

G = sys.argv[1]; mode = sys.argv[2]
PC = f"{G}/repos/pc"
MARK = "# HermOS: rtw88"

def linux_dir():
    d = sorted(glob.glob(f"{G}/contrib/linux-*/src/linux"))
    d = [x for x in d if "legacy" not in x and "firmware" not in x]
    if not d: sys.exit("linux port not prepared")
    return d[-1]

def rtw88_sources(lx):
    mk = open(f"{lx}/drivers/net/wireless/realtek/rtw88/Makefile").read().replace("\\\n", " ")
    want = {"rtw88_core": ["y", "$(CONFIG_PM)"], "rtw88_8821c": ["objs", "y"], "rtw88_8821ce": ["objs", "y"],
            "rtw88_pci": ["objs", "y"]}
    objs = []
    for line in mk.splitlines():
        m = re.match(r"\s*(rtw88_\w+?)-(y|objs|\$\(CONFIG_PM\))\s*[:+]?=\s*(.*)", line)
        if m and m.group(1) in want and m.group(2) in want[m.group(1)]:
            objs += m.group(3).split()
    srcs = [f"drivers/net/wireless/realtek/rtw88/{o[:-2]}.c" for o in objs if o.endswith(".o")]
    srcs = [s for s in srcs if os.path.exists(f"{lx}/{s}")]
    if not any(s.endswith("rtw8821ce.c") for s in srcs): sys.exit(f"rtw88 Makefile not understood: {objs}")
    return srcs

if mode == "config":
    lx = linux_dir()
    t = f"{PC}/src/pc_linux/target.inc"; s = open(t).read()
    if MARK not in s:
        open(t, "a").write(f"\n{MARK} (RTL8821CE, RTL8822CE, RTL8822BE, RTL8723DE)\n"
                           "LX_ENABLE += RTW88 RTW88_8821CE RTW88_8822CE RTW88_8822BE RTW88_8723DE\n")
    srcs = rtw88_sources(lx)
    # the other chips' files too: the Makefile names them rtw88_8822c(e) etc.
    mk = open(f"{lx}/drivers/net/wireless/realtek/rtw88/Makefile").read().replace("\\\n", " ")
    for chip in ("8822c", "8822ce", "8822b", "8822be", "8723d", "8723de", "8723x"):
        m = re.search(rf"rtw88_{chip}-objs\s*:?=\s*(.*)", mk)
        if m:
            srcs += [f"drivers/net/wireless/realtek/rtw88/{o[:-2]}.c" for o in m.group(1).split() if o.endswith(".o")]
    srcs = [x for i, x in enumerate(srcs) if x not in srcs[:i] and os.path.exists(f"{lx}/{x}")]
    for arch in ("x86_64",):
        sl = f"{PC}/src/lib/pc_wifi/spec/{arch}/source.list"
        have = open(sl).read().split()
        add = [x for x in srcs if x not in have]
        lines = sorted(set(have + add))
        open(sl, "w").write("\n".join(lines) + "\n")
        print(f"source.list ({arch}): +{len(add)} rtw88 files: {' '.join(os.path.basename(a) for a in add)}")
    # Genode runs only the Linux initcalls listed in initcall_order.h (lx_emul/init.cc: others are
    # "unknown in initcall database" and never run): add rtw88's module_init/module_pci_driver ones
    calls = []
    for src in srcs:
        c = open(f"{lx}/{src}", errors="ignore").read()
        calls += [f"__initcall_{m}_init6" for m in re.findall(r"^module_pci_driver\((\w+)\)", c, re.M)]
        calls += [f"__initcall_{m}6" for m in re.findall(r"^module_init\((\w+)\)", c, re.M)]
    order = f"{PC}/src/include/lx_emul/initcall_order.h"
    o = open(order).read()
    new_calls = [x for x in calls if f'"{x}"' not in o]
    if new_calls:
        anchor = max((o.rfind(f'"{a}",') for a in ("__initcall_rtl88ee_driver_init6", "__initcall_rtl92ce_driver_init6",
                                                    "__initcall_iwl_mvm_init6", "__initcall_ath9k_init6")))
        if anchor < 0: sys.exit("initcall_order.h: no wifi driver anchor found")
        eol = o.index("\n", anchor) + 1
        o = o[:eol] + "".join(f'\t"{x}",\n' for x in new_calls) + o[eol:]
        open(order, "w").write(o)
    print(f"initcalls added: {' '.join(new_calls) or 'none'}")
    if not any("8821ce" in x for x in calls): sys.exit("no RTL8821CE initcall found")
    inc = f"{PC}/lib/mk/pc_wifi.inc"; s = open(inc).read()
    if MARK not in s:
        s += (f"\n{MARK}\nCC_C_OPT += -I$(LX_SRC_DIR)/drivers/net/wireless/realtek/rtw88\n")
        open(inc, "w").write(s)
    print("rtw88 config applied")

elif mode == "dummies":
    base = set(open(sys.argv[3]).read().split()); new = set(open(sys.argv[4]).read().split())
    missing = sorted(new - base)
    out = f"{PC}/src/lib/pc_wifi/hermos_rtw88_dummies.c"
    with open(out, "w") as f:
        f.write("/* HermOS: kernel functions rtw88 references that Genode's emulation lacks (tools/rtw88) */\n"
                "/* no kernel headers: the stubs must not clash with their real prototypes */\n"
                "extern void lx_emul_trace_and_stop(char const *func) __attribute__((noreturn));\n\n")
        # functions whose right behaviour here is known: real bodies, not stops
        known = {
            "_bcd2bin":            "unsigned _bcd2bin(unsigned char v) { return (v & 0x0f) + (v >> 4) * 10; }",
            "pci_set_power_state": "int pci_set_power_state(void *dev, int state) { (void)dev; (void)state; return 0; }",
            "pci_enable_wake":     "int pci_enable_wake(void *dev, int state, int enable) { (void)dev; (void)state; (void)enable; return 0; }",
            "rtw_led_init":        "void rtw_led_init(void *rtwdev) { (void)rtwdev; }   /* no LED class here */",
            "rtw_led_deinit":      "void rtw_led_deinit(void *rtwdev) { (void)rtwdev; }",
        }
        for sym in [m for m in missing if m in known]:
            f.write(known[sym] + "\n\n")
        missing = [m for m in missing if m not in known]
        for sym in missing:
            f.write(f"void {sym}(void);\nvoid {sym}(void) {{ lx_emul_trace_and_stop(\"{sym}\"); }}\n\n")
    inc = f"{PC}/lib/mk/pc_wifi.inc"; s = open(inc).read()
    if "hermos_rtw88_dummies.c" not in s:
        s += "SRC_C += hermos_rtw88_dummies.c\nCC_OPT_hermos_rtw88_dummies += -DKBUILD_MODNAME='\"hermos_dummies\"'\n"
        open(inc, "w").write(s)
    print(f"{len(missing)} stub(s): {' '.join(missing)}")
