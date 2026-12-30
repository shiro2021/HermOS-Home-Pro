# NOVA r10: endless loop in Pd::xlt_crd on SMP

Text and patch were written by Claude, an AI model, for HermOS. Please check them before you use them.

## Symptom

The whole system stands still, for good. One CPU spins in the kernel with interrupts disabled, the others are idle.
Seen with Genode 26.11 and NOVA r10 (`b5177517`) in QEMU with 4 CPUs.
A laptop with an Intel N97 froze with the same symptom. The cause was not confirmed there.

## Cause

`Pd::revoke` (`src/pd.cpp`), case `kim`:

1. CPU A sees `mdb->next->dpth > mdb->dpth`, so `mdb` has a child. No lock is held at this point.
2. CPU B removes that child, the last one.
3. CPU A calls `mdb->remove_node(false)`. It takes the lock, but does not check again for a child:

       if (!leaf)
           next->prnt = prnt;

`next` is now any other node of the circular list. If `mdb` was the last node, `next` is the root.
If the root is also the parent of `mdb`, the root becomes its own parent.
After that, `for (node = mdb = ...; node; node = node->prnt)` in `Pd::xlt_crd` may never end.

The same line has a second problem, found by reading only: if `mdb` has several children, only the first one
gets the new parent. The others keep a pointer to `mdb`, which is freed through RCU.

## Evidence

Register dumps of 3 frozen machines: CPU 0 is in the loop of `Pd::xlt_crd`, IF=0, and the node register does
not change between samples. The order of events above comes from reading the code; it was not traced.

| Kernel   | CPU sessions through `hold_cpu` | direct to core |
|----------|---------------------------------|----------------|
| original | 3 of 4 frozen (48, 108, 112 s)  | 0 of 4 frozen  |
| patched  | 0 of 8 frozen                   | 0 of 8 frozen  |

Each run lasted up to 900 s.

## Patch

`nova-reparent-children.patch` gives the new parent to all direct children, and only to them.
The loop runs with `Mdb::lock` held, over the subtree of the node. Whether that is acceptable for large
subtrees is a question for the maintainers.

## Related, but not the same

Genode forum, December 2026: "NOVA: Resource leaks and driver stalls under sustained multicore workloads"
https://genode.discourse.group/t/nova-resource-leaks-and-driver-stalls-under-sustained-multicore-workloads/501

- The author reports that kernel memory is not returned when programs are killed while they call across CPUs
  (Genode 26.05). He names the xCPU helpers in `src/syscall.cpp` and `src/ec.cpp`.
- Both problems need programs that start and end on several CPUs. The code is different: his is the lifetime
  of the xCPU helpers, this one is the mapping database. The patch here does not address the leak.
- His analysis was compared with the r10 source by reading only. The leak was not measured here.
- He also describes that `Rtc::Driver::read_timestamp()` waits for the next update of the clock. That code is
  still in 26.11. `rtc-no-wait.patch` waits only while an update is going on. Tested in QEMU, not on hardware.

## Reproduce

Copy `reproducer/` into a repository of a Genode 26.11 build directory, with `KERNEL=nova BOARD=pc`:

    FREEZE_HOLD=1 make run/freeze

The run script never ends by itself. The system is frozen when the "tick" lines stop.
`hold_cpu` is a small CPU service between the programs and core; with it, 3 of 4 runs froze within two minutes.
