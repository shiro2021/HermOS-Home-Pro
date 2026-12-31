#!/usr/bin/env python3
"""azalia-ring.py <azalia.c>: the driver waits for answers of the sound chip without interrupts and never says "read".
QEMU's chip then stops after its first answer: "No codecs found", and no test of HermOS ever had sound (until V11.21).
A real chip does not mind."""
import re, sys
p = sys.argv[1]; s = open(p).read(); mark = "/* HermOS: answers are read */"
if mark in s: sys.exit(0)
i = s.index("\nazalia_set_command("); a = "\tAZ_WRITE_2(az, CORBWP,"; j = s.index(a, i)
assert j - i < 2000 and "RIRBSTS" in s and "HDA_RIRBSTS_RINTFL" in s
s = s[:j] + "\t" + mark + "\n\tAZ_WRITE_1(az, RIRBSTS, HDA_RIRBSTS_RINTFL | HDA_RIRBSTS_RIRBOIS);\n" + s[j:]
open(p, "w").write(s); print("azalia: tells the chip that its answers are read")
