#!/usr/bin/env python3
"""
Build Shiro's knowledge from the curated facts (facts.py), the components (components.py), and the run script.

  build_kb.py HERMOS_DIR OUT_DIR        (HERMOS_DIR is repos/hermos)

writes OUT_DIR/kb.txt   what the agent reads (hermes_agent_cpp/knowledge.h), one entry per paragraph:
                        "Q: question | other wording | ..." and "A: answer", which may span several lines
       OUT_DIR/kb.json  the same entries for the trainer

The design documents are deliberately not a source: they describe many past states of HermOS, and an old
sentence such as "Wi-Fi: absent" is indistinguishable from a current one.
"""
import json, os, re, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from facts import FACTS
from components import COMPONENTS, NETWORK, NOT_IN_IMAGE

def start_nodes(run_script):
    """name -> (ram text, whole block) of every component in the run script"""
    text = open(run_script, encoding="utf-8").read()
    marks = list(re.finditer(r"(?m)^(?:set brain_child_text \")?\+ start ([a-z0-9_]+)([^\n]*)$", text))
    nodes = {}
    for m, following in zip(marks, marks[1:] + [None]):
        ram = re.search(r"ram: (\d+[KMG])\b", m[2])
        block = text[m.start():following.start() if following else len(text)]
        nodes.setdefault(m[1], (ram[1] if ram else None, re.split(r"\n[}\-]", block)[0]))
    return nodes

def app_dirs(repo):
    names = set()
    for sub in ("app", "server"):
        for d in os.listdir(f"{repo}/src/{sub}"):
            if os.path.exists(f"{repo}/src/{sub}/{d}/target.mk"):
                names.add({"hermes_agent_cpp": "hermes_agent"}.get(d, d))
    return names

def list_text(names):
    names = sorted(names)
    return ", ".join(names[:-1]) + " and " + names[-1]

def entries(repo):
    nodes = start_nodes(f"{repo}/run/hermos_monolith.run")
    out = [(q, a) for q, a in FACTS]

    for name, (aliases, text) in COMPONENTS.items():
        ram, _ = nodes.get(name, (None, ""))
        extra = ""
        if name in NOT_IN_IMAGE: extra = " It is not part of the normal image."
        else:
            if ram: extra += f" It has {ram[:-1]} {ram[-1]}B of memory."
            if name in NETWORK and name != "nic_router": extra += " It may use the internet."
            elif name in ("w1", "w1_script", "web_reader", "w1_browser", "hermes_agent", "shiro_brain", "hermos_files", "web_cell", "desktop_builder",
                          "hermos_app", "hermos_pdf", "hermos_media", "lyra", "notes", "calendar", "clock", "calculator", "hermos_folders"):
                extra += " It has no network access."
        q = f"What is {name}? | What does {name} do | {name} | what is the job of {name}" + (f" | {aliases}" if aliases else "")
        out.append((q, f"{name} is a component of HermOS. {text}{extra}"))

    # answers over all components, always complete
    image = set(COMPONENTS) - NOT_IN_IMAGE
    drivers = {n for n in ("acpi acpica pci_decode platform usb usb_host usb_hid ps2 event_filter nic usb_net wifi audio ahci nvme hermos_hardware hermos_fb pc_rtc".split())}
    web = {n for n in ("w1 w1_browser w1_script web_reader page_fetch web_cell web_rom netsurf".split())}
    ai = {"hermes_agent", "mykee_router", "shiro_brain"}
    desktop = {"desktop_builder", "theme_engine", "bottom_dock", "event_to_input", "apps", "hermos_files", "hermos_pdf", "hermos_media", "lyra", "notes", "calendar", "clock", "calculator", "hermos_folders"}
    system = {"nic_router", "report_rom", "secret_rom", "timer", "log_tap", "mixer"}
    out.append(("Which components does HermOS have? | list all components | list of components | which cells are there | "
                "name the components | what components are running | all cells | what is a component",
                f"Desktop: {list_text(desktop)}.\nWeb: {list_text(web)}.\nAI: {list_text(ai)}.\nSystem: {list_text(system)}.\n"
                f"Drivers: ask \"list the drivers\".\nAsk me about any of them."))
    out.append(("List the drivers | which drivers does HermOS have | which drivers are there | driver list | all drivers | which hardware drivers are there",
                f"Drivers in HermOS: {list_text(drivers)}. Each runs in a sandbox of its own. Ask me about any of them."))
    out.append(("Which components have internet access? | which components can use the network | who can access the internet | "
                "which cells have network | which cells can use the internet | components with network access",
                "Only these can reach the internet: " + ", ".join(f"{n} ({w})" for n, w in sorted(NETWORK.items()) if n != "nic_router")
                + ". All others, among them the desktop, the W1 cells, the local AI, Files and the Terminal, cannot."))
    out.append(("Which components make up the AI? | ai components | components of the ai | which components belong to the ai | how does the ai work | what happens when i ask a question",
                "1. desktop_builder hands your question to hermes_agent.\n2. hermes_agent answers from the built-in knowledge if it can.\n"
                "3. Otherwise mykee_router asks the AI chosen at System > AI, if it has a key, or shiro_brain, the local model.\n4. The answer goes back to the desktop."))
    out.append(("Which components belong to the web reader? | web components | components for the web | cells of the web browser | which components belong to the web",
                f"{list_text(web)}. Only page_fetch and netsurf have network access."))

    # each wording belongs to one entry, the first one
    seen, unique = set(), []
    for q, a in out:
        qs = [x for x in q.split(" | ") if x.lower() not in seen]
        seen |= {x.lower() for x in qs}
        if qs: unique.append((" | ".join(qs), a))
    return unique

def main(repo, out):
    os.makedirs(out, exist_ok=True)
    es = entries(repo)
    known = set(COMPONENTS)
    for n in sorted((set(start_nodes(f"{repo}/run/hermos_monolith.run")) | app_dirs(repo)) - known):
        print(f"WARNING: component '{n}' is missing in components.py: Shiro does not know it")
    with open(f"{out}/kb.txt", "w", encoding="utf-8") as f:
        f.write("\n\n".join(f"Q: {q}\nA: {a}" for q, a in es) + "\n")
    items = [{"text": f"{q.split(' | ')[0]} {a}", "answer": a, "questions": q.split(" | ")} for q, a in es]
    json.dump(items, open(f"{out}/kb.json", "w"), ensure_ascii=False, indent=0)
    print(len(es), "entries,", sum(len(a) for _, a in es), "characters")

if __name__ == "__main__": main(sys.argv[1], sys.argv[2])
