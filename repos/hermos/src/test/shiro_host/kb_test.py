#!/usr/bin/env python3
"""Check that the knowledge base is complete and fits the screen: kb_test.py HERMOS_DIR"""
import os, re, sys
repo = os.path.abspath(sys.argv[1]); sys.path.insert(0, f"{repo}/tools/shiro-brain")
from build_kb import start_nodes, app_dirs, entries
from components import COMPONENTS, NETWORK
bad = []
nodes = start_nodes(f"{repo}/run/hermos_monolith.run")
for n in sorted((set(nodes) | app_dirs(repo)) - set(COMPONENTS)): bad.append(f"component '{n}' is not described in components.py")
# who may use the network, according to the run script
nic = {n for n, (_, block) in nodes.items() if re.search(r"service Nic\s*\| \+ child nic_router", block) and n not in ("apps", "app2", "depot_download")}
for n in sorted(nic ^ (set(NETWORK) - {"nic_router", "netsurf"})): bad.append(f"NETWORK in components.py and the run script disagree about '{n}'")
seen = {}
for q, a in entries(repo):
    if not a.isascii() or not q.isascii(): bad.append(f"not ASCII: {q[:40]}")
    lines = sum(max(1, -(-len(l) // 54)) for l in a.split("\n"))
    if lines > 14: bad.append(f"too long for the reply panel ({lines} lines): {q[:50]}")
    for one in q.split(" | "):
        if one.lower() in seen: bad.append(f"asked twice: {one}")
        seen[one.lower()] = 1
print("\n".join(bad) or f"knowledge base complete: {len(nodes)} components in the run script, {len(seen)} wordings")
sys.exit(bool(bad))
