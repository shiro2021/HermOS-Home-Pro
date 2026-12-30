#!/usr/bin/env python3
"""
Add whole Linux driver families to Genode's Linux-based drivers, the way Linux builds them.

  apply.py <genode> config                  kernel config symbols (before the generated-config build)
  apply.py <genode> sources <kconfig>       evaluate the families' kernel Makefiles against the
                                            generated .config: add the files Linux would compile,
                                            their initcalls, include paths
  apply.py <genode> stubs <lib|prog> <base-undef> <new-undef> | <link-log>
                                            stubs for kernel functions the emulation lacks

Families (HermOS doc/HARDWARE.md, "Drivers"):
  pc_wifi (repos/pc):  Realtek rtw88 + rtw89, the rest of rtlwifi, MediaTek mt7921/mt7922/mt7925
  usb_net (repos/dde_linux, virt_linux config): RNDIS (Android USB tethering)

Genode's structure (verified in the 26.02 tree, same in 26.08):
  repos/pc/src/pc_linux/target.inc                        LX_ENABLE -> tinyconfig + olddefconfig
  repos/pc/src/lib/pc_wifi/spec/x86_64/source.list        the Linux files pc_wifi.lib.so compiles
  repos/pc/src/include/lx_emul/initcall_order.h           initcalls not listed never run
  repos/dde_linux/src/virt_linux/target.inc               config of usb_net/usb_hid/...
  repos/dde_linux/src/driver/usb_net/spec/x86_64/source.list
  repos/dde_linux/src/include/virt_linux/spec/x86_64/lx_emul/initcall_order.h
"""
import glob, os, re, sys

G = sys.argv[1]; MODE = sys.argv[2]
MARK = "# HermOS drivers"

WIFI = {
    "enable": "RTW88 RTW88_8821CE RTW88_8822CE RTW88_8822BE RTW88_8723DE RTW88_8814AE "
              "RTW89 RTW89_8851BE RTW89_8852AE RTW89_8852BE RTW89_8852BTE RTW89_8852CE RTW89_8922AE "
              "MT7921E MT7925E "
              "RTL8192DE RTL8192EE RTL8723AE RTL8723BE RTL8821AE RTL8192SE "
              "RTL8XXXU",   # USB sticks: compiled by HermOS' lib/hermos_usb_wifi, not by pc_wifi
    "disable": "RTW88_DEBUG RTW88_DEBUGFS RTW89_DEBUGMSG RTW89_DEBUGFS MT76_LEDS RTW88_LEDS",
    "dirs": ["drivers/net/wireless/realtek/rtw88", "drivers/net/wireless/realtek/rtw89",
             "drivers/net/wireless/realtek/rtlwifi", "drivers/net/wireless/mediatek/mt76"],
    "target_inc": "repos/pc/src/pc_linux/target.inc",
    "source_list": "repos/pc/src/lib/pc_wifi/spec/x86_64/source.list",
    "initcalls": "repos/pc/src/include/lx_emul/initcall_order.h",
    "anchors": ["__initcall_rtl88ee_driver_init6", "__initcall_rtl92ce_driver_init6", "__initcall_iwl_mvm_init6"],
    "inc_mk": "repos/pc/lib/mk/pc_wifi.inc",
}
USBNET = {
    "enable": "USB_NET_RNDIS_HOST",
    "undisable": "USB_NET_RNDIS_HOST",
    "files": ["drivers/net/usb/rndis_host.c"],
    "target_inc": "repos/dde_linux/src/virt_linux/target.inc",
    "source_list": "repos/dde_linux/src/driver/usb_net/spec/x86_64/source.list",
    "initcalls": "repos/dde_linux/src/include/virt_linux/spec/x86_64/lx_emul/initcall_order.h",
    "anchors": ["__initcall_cdc_driver_init6"],
}


def P(rel): return os.path.join(G, rel)


def linux_dir():
    d = [x for x in sorted(glob.glob(f"{G}/contrib/linux-*/src/linux")) if "firmware" not in x]
    if not d: sys.exit("linux port not prepared")
    return d[-1]


def read_config(path):
    cfg = {}
    for l in open(path):
        m = re.match(r"(CONFIG_\w+)=(\S+)", l)
        if m: cfg[m.group(1)] = m.group(2).strip('"')
    return cfg


MODNAME = {}   # source -> Linux module name (KBUILD_MODNAME: Genode's default, the file name, collides,
               # e.g. every rtlwifi chip has sw.c -> "Driver 'sw' is already registered")


def kbuild_sources(lx, rel, cfg, out):
    """Evaluate one kernel Makefile (and the directories it descends into) against cfg."""
    mk = os.path.join(lx, rel, "Makefile")
    if not os.path.exists(mk): return
    text = open(mk).read().replace("\\\n", " ")
    sub = lambda s: re.sub(r"\$\((CONFIG_\w+)\)", lambda m: "y" if cfg.get(m.group(1)) in ("y", "m") else "n", s)
    vars_ = {}
    objs = []
    for line in text.splitlines():
        line = line.split("#", 1)[0].strip()
        m = re.match(r"([\w\-\.\$\(\)]+)\s*(:=|\+=|=)\s*(.*)", line)
        if not m: continue
        name, op, val = sub(m.group(1)), m.group(2), m.group(3).split()
        if name == "obj-y":
            objs += val
        elif name.endswith("-y") or name.endswith("-objs"):
            base = name[:-2] if name.endswith("-y") else name[:-5]
            vars_[base] = (vars_.get(base, []) if op == "+=" else []) + val
    for o in objs:
        if o.endswith("/"):
            kbuild_sources(lx, os.path.join(rel, o[:-1]), cfg, out)
            continue
        base = o[:-2]
        parts = vars_.get(base, [o])
        for p in parts:
            c = os.path.join(rel, p[:-2] + ".c")
            if p.endswith(".o") and os.path.exists(os.path.join(lx, c)) and c not in out:
                out.append(c)
                MODNAME[c] = base.replace("-", "_")


def add_initcalls(srcs, lx, order_rel, anchors):
    calls = []
    for s in srcs:
        c = open(os.path.join(lx, s), errors="ignore").read()
        for macro in ("module_pci_driver", "module_usb_driver"):
            calls += [f"__initcall_{m}_init6" for m in re.findall(rf"^{macro}\((\w+)\)", c, re.M)]
        calls += [f"__initcall_{m}6" for m in re.findall(r"^module_init\((\w+)\)", c, re.M)]
    o = open(P(order_rel)).read()
    new = [x for i, x in enumerate(calls) if x not in calls[:i] and f'"{x}"' not in o]
    if new:
        pos = max(o.rfind(f'"{a}",') for a in anchors)
        if pos < 0: sys.exit(f"{order_rel}: no anchor")
        eol = o.index("\n", pos) + 1
        o = o[:eol] + "".join(f'\t"{x}",\n' for x in new) + o[eol:]
        open(P(order_rel), "w").write(o)
    return new


def add_sources(sl_rel, srcs):
    have = open(P(sl_rel)).read().split()
    add = [x for x in srcs if x not in have]
    open(P(sl_rel), "w").write("\n".join(sorted(set(have + add))) + "\n")
    return add


if MODE == "config":
    t = P(WIFI["target_inc"]); s = open(t).read()
    if MARK not in s:
        open(t, "a").write(f"\n{MARK}: Wi-Fi families\nLX_ENABLE += {WIFI['enable']}\nLX_DISABLE += {WIFI['disable']}\n")
    t = P(USBNET["target_inc"]); s = open(t).read()
    if MARK not in s:
        s = re.sub(rf"^LX_DISABLE \+= {USBNET['undisable']}\s*$", "", s, flags=re.M)
        s += f"\n{MARK}: Android USB tethering\nLX_ENABLE += {USBNET['enable']}\n"
        open(t, "w").write(s)
    print("kernel config: Wi-Fi families + RNDIS enabled")

elif MODE == "sources":
    lx = linux_dir()
    cfg = read_config(sys.argv[3])
    missing = [k for k in WIFI["enable"].split() if cfg.get("CONFIG_" + k) not in ("y", "m")]
    print("Wi-Fi config symbols not set by olddefconfig:", " ".join(missing) or "none")
    # Genode's Linux emulation has no PCI bridges: 'bridge' is NULL, and the RTL8821CE driver (only this
    # chip) read bridge->vendor and died silently after "Firmware version ..." (ACEMAGIC N97, V11.13-V11.19).
    # Unknown bridge: treat it as Intel's, whose power saving (ASPM L1) makes this chip hang while receiving.
    f = os.path.join(lx, "drivers/net/wireless/realtek/rtw88/pci.c"); t = open(f).read()
    bad  = "RTW_CHIP_TYPE_8821C && bridge->vendor == PCI_VENDOR_ID_INTEL"
    good = "RTW_CHIP_TYPE_8821C && (!bridge || bridge->vendor == PCI_VENDOR_ID_INTEL)"
    if good not in t:
        if t.count(bad) != 1: sys.exit("rtw88/pci.c changed: check the bridge of the RTL8821CE")
        open(f, "w").write(t.replace(bad, good))
    print("rtw88_8821ce: runs without a PCI bridge")
    srcs = []
    for d in WIFI["dirs"]:
        kbuild_sources(lx, d, cfg, srcs)
    add = add_sources(WIFI["source_list"], srcs)
    calls = add_initcalls(srcs, lx, WIFI["initcalls"], WIFI["anchors"])
    print(f"pc_wifi: +{len(add)} files; initcalls: {' '.join(calls)}")
    inc = P(WIFI["inc_mk"]); s = open(inc).read()
    if MARK not in s:
        s += f"\n{MARK}\n" + "".join(f"CC_C_OPT += -I$(LX_SRC_DIR)/{d}\n" for d in WIFI["dirs"])
        s += "".join(f"KBUILD_MODNAME_{x[:-2]} := {MODNAME[x]}\n" for x in add
                     if x in MODNAME and f"KBUILD_MODNAME_{x[:-2]} " not in s)
        open(inc, "w").write(s)
    print("module names:", " ".join(sorted(set(MODNAME[x] for x in add if x in MODNAME))))
    add = add_sources(USBNET["source_list"], USBNET["files"])
    calls = add_initcalls(USBNET["files"], lx, USBNET["initcalls"], USBNET["anchors"])
    calls = add_initcalls(["drivers/net/wireless/realtek/rtl8xxxu/core.c"], lx, WIFI["initcalls"], WIFI["anchors"])
    print(f"hermos_usb_wifi: initcalls: {' '.join(calls)}")
    print(f"usb_net: +{' '.join(add)}; initcalls: {' '.join(calls)}")

elif MODE == "stubs":
    kind = sys.argv[3]
    known = {
        "_bcd2bin":            "unsigned _bcd2bin(unsigned char v) { return (v & 0x0f) + (v >> 4) * 10; }",
        "pci_set_power_state": "int pci_set_power_state(void *dev, int state) { (void)dev; (void)state; return 0; }",
        "pci_enable_wake":     "int pci_enable_wake(void *dev, int state, int enable) { (void)dev; (void)state; (void)enable; return 0; }",
        "rtw_led_init":        "void rtw_led_init(void *rtwdev) { (void)rtwdev; }",
        "rtw_led_deinit":      "void rtw_led_deinit(void *rtwdev) { (void)rtwdev; }",
    }
    if kind == "lib":
        base = set(open(sys.argv[4]).read().split()); new = set(open(sys.argv[5]).read().split())
        missing = sorted(new - base)
        out = P("repos/pc/src/lib/pc_wifi/hermos_dummies.c"); inc = P(WIFI["inc_mk"])
        line = "SRC_C += hermos_dummies.c\n"
    else:
        log = open(sys.argv[4], errors="ignore").read()
        missing = sorted(set(re.findall(r"undefined reference to `(\w+)'", log)))
        out = P("repos/dde_linux/src/driver/usb_net/spec/x86_64/hermos_dummies.c")
        inc = P("repos/dde_linux/src/driver/usb_net/target.inc")
        line = "SRC_C += $(notdir $(wildcard $(PRG_DIR)/hermos_dummies.c))\n"
    old = open(out).read() if os.path.exists(out) else ""
    with open(out, "a") as f:
        if not old:
            f.write("/* HermOS: kernel functions the added drivers use that Genode's emulation lacks (tools/drivers) */\n"
                    "extern void lx_emul_trace_and_stop(char const *func) __attribute__((noreturn));\n\n")
        for sym in missing:
            if f" {sym}(" in old: continue
            f.write((known[sym] if sym in known else
                     f'void {sym}(void);\nvoid {sym}(void) {{ lx_emul_trace_and_stop("{sym}"); }}') + "\n\n")
    s = open(inc).read()
    if "hermos_dummies.c" not in s: open(inc, "a").write(line)
    print(f"{kind}: {len(missing)} stub(s): {' '.join(missing)}")
