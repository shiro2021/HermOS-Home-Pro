# HermOS V10 Beta: QEMU test results (2026-12-06)

ISO: branch `iso/V10-beta`, `HermOS-V10-beta.iso` (85,157,888 bytes, `sha256sum -c SHA256SUMS`: OK).
Built by GitHub Actions run 47714222665 from commit 276561e, Genode tag 26.08 (d18ee9e), tool chain
25.05 (genode-x86-gcc 14.2.0), Shiro-Mini model sha256 01c1d94b..., hardware cell on, no AI URL.

Test: QEMU 9.2.4 TCG (no KVM), q35, edk2 UEFI, 2 vCPUs, 2 GiB, fresh 16 GB target disk.
Scripts: full_test.py (live, install, Reboot Now, installed disk) + two short live sessions.
This is emulation, not bare metal.

| Check | Status | Evidence |
|---|---|---|
| Live ISO boots to the desktop | PASS | 1536x1024 after 69 s |
| acpica starts | PASS | serial log |
| Hardware cell runs and reports | PASS | `hardware: 4 working, 2 found, 0 without a HermOS driver`; report in report_rom |
| System > Hardware page | PASS | lists QEMU graphics, USB 3 controller, 2 SATA controllers, USB tablet, USB keyboard with states |
| Meta+D hide/show | PASS | serial log |
| Install refused without confirmation | PASS | no install started |
| Install + read-back verification | PASS | "HermOS installation complete ... Installed and verified" |
| Reboot Now restarts the machine | PASS | QMP RESET (guest-reset), `<system state="reset"/>` |
| Installed disk boots without the ISO | PASS | desktop from the 16 GB disk |
| Installed system screen mode | PASS | 1920x1080 (was 1280x800 before the gfxpayload fix) |
| Data partition found | PASS | serial log |
| Shiro Brain answers | NOT TESTED (too slow in emulation) | model loads ("Shiro Brain: model ready, context 2048, 2 threads"); no answer within 5 minutes under TCG; Hermes shows "Waiting for an answer..." |
| Terminal / file survives power-off | FAIL (test could not run) | Terminal window opens, but bash never starts (init state `incomplete`), so no prompt; persistence not checked. To investigate. |

Not tested: bare metal, PS/2 on real hardware, Wi-Fi/Bluetooth (no drivers), partition warning with an
existing partitioned disk.
