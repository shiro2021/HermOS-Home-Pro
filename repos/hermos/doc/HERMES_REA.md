# Hermes: what he must be able to do (REA behaviour spec)

Date 2026-12-31. Decisions behind it: "create a proper Hermes Agent for HermOS" (Shiro, 5 December), native
C++ (6 December, D-023), "I need full Hermes capability" (31 December). Observer part of REA: behaviour of
Nous Research's Hermes Agent (MIT licence) taken from its public documentation only, told in our own words.
None of its code was read or copied. The Builder part is a native HermOS component.

Status words: THERE = a person can use it. PART = code exists, not usable alone. MISSING.

| # | What Hermes does there | How it is in HermOS | Status |
|---|---|---|---|
| 1 | Answers, chooses among many AIs | hermes_agent + mykee_router, System > AI | THERE |
| 2 | Works in steps with tools until the task is done | plan of steps; each step is one ability of a program | MISSING |
| 3 | Tools are grouped and can be switched off | abilities are the rights of the agent; what is not given does not exist for him | MISSING |
| 4 | Skills: written instructions, only a short index is always known, the full text is read when needed; he writes and improves them himself | a plan that worked is kept as a procedure with a name; index in the prompt; an improvement is shown before it replaces the old one | MISSING |
| 5 | Memory: two very small notebooks (what he learned, who you are), read at the start of each conversation; doubles are refused; entries are checked for planted instructions | files Hermes/Memory.txt and Hermes/You.txt, small limits, both readable and editable in Notes; same checks | MISSING |
| 6 | Finds things in old conversations | Hermes/Diary, one file for each day, search | MISSING |
| 7 | Scheduled jobs from a sentence: once, every so often, at a time; pause, resume, run now, change, remove; stop a running one | the same; schedule belongs to the agent | MISSING |
| 8 | A job starts fresh, without the chat; a job cannot create jobs | the same, and enforced: the ability does not exist inside a run | MISSING |
| 9 | A job can run without any AI | the normal case here: after the yes, only steps marked "ask the AI" cost anything | MISSING |
| 10 | Helpers: fresh context, only what they are told, no more rights than the parent, flat by default, limited number and steps, no talking to the person | hermes_director + hermes_worker: own cell, rights as a subset, at most 4, at most 20 steps | PART |
| 11 | Asks before dangerous commands; can be set to let a second AI judge, or switched off | hermos_agent/core.h: every change waits for a yes to exactly this plan. No AI judges, no switch to turn it off | PART |
| 12 | Failed runs are always reported | diary and a message on the desktop, also when nobody watched | MISSING |
| 13 | Named agents with own model, memory, routines | each agent: name, task, AI, rights, schedule, diary | MISSING |
| 14 | Reads the web, searches, uses a browser | web_reader (each page in a cell of its own), search_agent | PART |
| 15 | Files, terminal, running code | files: yes, folder by folder. A shell for agents: no. New programs: hermos_forge checks them, a person approves | PART |
| 16 | Messengers (Telegram and others), voice, pictures, plug-in protocol (MCP) | later, each a program of its own | MISSING |

## What is different on purpose

* There the borders are lists of forbidden commands and an optional container. Here the border is the kernel:
  an agent gets sessions, not a shell, and what he was not given he cannot name.
* An AI writes the plan, never runs it. The rights are worked out from the approved steps, not asked for by the AI.
* Text from web pages, files and answers is content for the next step, never a new step.
* Deleting is no ability at all in the first version.

## Order of building

1. `include/hermos_agent/agents.h`: agents, abilities, plans, schedules, diary; plain C++, host test.
2. Component `hermes` in the group of the programs: web, AI, notes, clock, message to the person.
3. Panel: list of real agents, "New agent" by a sentence, the plan with yes and no, pause, run now, diary, delete.
4. Memory (5, 6). 5. Procedures learned from runs (4). 6. Helpers in cells of their own (10).
