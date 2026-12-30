#!/usr/bin/env python3
"""The sound chip driver (OpenBSD azalia) tells the steps of its output amplifiers and which one is 0 dB: azalia-info.py <azalia_codec.c>"""
import sys
p = sys.argv[1]; s = open(p).read(); mark = "/* HermOS: levels */"
if mark in s: sys.exit(0)
i = s.index("/* get default value for play group master */"); a = "\t\tmc.type = AUDIO_MIXER_VALUE;\n"; j = s.index(a, i)
s = s[:j] + "\t\t" + mark + '\n\t\tprintf("output amp %d: %d steps, 0 dB at step %d, %d/4 dB each\\n",\n\t\t    w->nid, COP_AMPCAP_NUMSTEPS(w->outamp_cap), COP_AMPCAP_OFFSET(w->outamp_cap),\n\t\t    COP_AMPCAP_STEPSIZE(w->outamp_cap) + 1);\n' + s[j:]
open(p, "w").write(s); print("azalia: tells its levels")
