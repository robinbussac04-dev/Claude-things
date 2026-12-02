# AGENT_SETUP — automated bring-up runbook

Audience: a coding agent (Claude Code, Cursor, Codex-style) running on
He's personal Windows 10 or 11 x64 box with **admin rights**, **VT-x
available in BIOS**, **a working internet connection**, and **winget on
PATH**. Everything is reproducible, idempotent, and scripted. Scripts
live under `scripts/` and refuse to run unless preconditions are met.

> If any phase fails: **stop, print the full error, do not advance**.
> Reboots are explicit. After every reboot, re-enter the repo and run
> the next phase manually. Do NOT chain phases across reboots in a
> single script.

## Phase map

| #  | Phase                           | Script                                      | Reboot after |
|----|---------------------------------|---------------------------------------------|--------------|
| 0  | Preflight                       | `scripts/windows/00_preflight.ps1`          | no           |
| 1  | Disable Hyper-V / HVCI          | `scripts/windows/01_disable_hyperv.ps1`     | **yes**      |
| 2  | Install build + debug tools     | `scripts/windows/02_install_tools.ps1`      | optional     |
| 3  | Install WDK                     | `scripts/windows/03_install_wdk.ps1`        | no           |
| 4  | Install VMware Workstation      | `scripts/windows/04_install_vmware.ps1`     | no           |
| 5  | Configure BCD (test sign + dbg) | `scripts/windows/05_configure_bcd.ps1`      | **yes**      |
| 6  | Create test-sign certificate    | `scripts/windows/06_create_cert.ps1`        | no           |
| 7  | Create target VM (VMware)       | `scripts/vm/07_create_vm.ps1`               | no           |
| 8  | (Optional) WSL + Bochs          | `scripts/windows/08_setup_wsl_bochs.ps1`    | no           |
| 9  | Build driver + hvctl            | `scripts/windows/09_build.ps1`              | no           |
| 10 | Deploy and run M1               | `scripts/windows/10_deploy_and_run.ps1`     | no           |

A convenience wrapper `scripts/windows/bootstrap.ps1` runs **0 → 4**
without touching BCD. BCD + build + deploy stay separate because they
each require a reboot or a running VM.

## Prerequisites the agent MUST verify before anything else

```powershell
# All of these must hold. The preflight script enforces them.
#   1. OS: Windows 10 build 19041+  OR  Windows 11
#   2. Admin: the shell is elevated
#   3. Arch: x64 (AMD64)
#   4. VT-x: CPUID.1:ECX.VMX = 1 and BIOS enabled
#   5. Disk: >= 80 GB free on C:
#   6. Net : winget reachable, github.com reachable
```

If any fails, **halt and report**. Do not try to "fix" VT-x from code;
the agent cannot change BIOS settings.

## Phase 0 — Preflight

```powershell
cd <repo>\hyperviseur
powershell -ExecutionPolicy Bypass -File .\scripts\windows\00_preflight.ps1
```

Output ends with `PREFLIGHT OK` on success. Anything else → stop.

## Phase 1 — Disable Hyper-V and HVCI

Nested VT-x in VMware / VirtualBox requires that Windows **not** be
running inside its own Hyper-V root partition. The script turns off
the Hyper-V feature, VBS, HVCI (Memory Integrity), and the hypervisor
boot entry. Then **reboot**.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\windows\01_disable_hyperv.ps1
Restart-Computer
```

Validate after reboot:

```powershell
Get-ComputerInfo | Select-Object HyperVisorPresent,HyperVRequirementVirtualizationFirmwareEnabled
# HyperVisorPresent must be False.
```

## Phase 2 — Install build + debug tools

Installs Visual Studio 2022 Community with the exact workloads needed
for KMDF drivers, plus WinDbg, DebugView, and the Sysinternals suite.
Uses `winget` with `--override` to pass the VS Installer the right
components. Skips any package already present.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\windows\02_install_tools.ps1
```

Verify: `where cl`, `where ml64`, `where signtool`, `where WinDbgX`.

## Phase 3 — Install WDK

WDK is not reliably in winget. The script downloads the official WDK
MSI matching the installed SDK and runs it silently. It also triggers
the VS Installer "WDK integration" step automatically.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\windows\03_install_wdk.ps1
```

Verify: `(Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin' -Directory).Name`
contains a `10.0.*` directory, and inside it `x64\devcon.exe` exists.

## Phase 4 — Install VMware Workstation Pro

Workstation Pro is free for personal use since mid-2024 and distributes
through Broadcom. `winget` currently ships it as `VMware.WorkstationPro`.
If the package disappears, fall back to the direct Broadcom link, which
the script tries second.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\windows\04_install_vmware.ps1
```

## Phase 5 — Configure BCD

Enables test signing, enables kernel debugging over network (port 50000,
key auto-generated and saved to `.\secrets\kdnet.key`), writes a short
report. **Reboot required** before the setting takes effect.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\windows\05_configure_bcd.ps1
Restart-Computer
```

Validate after reboot: lower-right watermark says "Test Mode". `bcdedit`
output lists `testsigning Yes` and `debug Yes`.

## Phase 6 — Create test-sign certificate

Generates a CN=HyperviseurTest cert in `PrivateCertStore`, exports a
public `.cer` to `.\secrets\hv-test.cer` so the agent can import it into
the target VM's Trusted Root + Trusted Publishers stores later.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\windows\06_create_cert.ps1
```

## Phase 7 — Create the target VM

Builds a VMware VM named `hyperviseur-target` with:

- 4 vCPU, 8 GB RAM, 60 GB disk
- Nested VT-x + EPT + perf counters on
- E1000 NIC bridged to host
- CD attached to a Windows 10 LTSC evaluation ISO (auto-downloaded)
- `vhv.enable = TRUE`, `hypervisor.cpuid.v0 = FALSE`, `vpmc.enable = TRUE`
  patched into the `.vmx`

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\vm\07_create_vm.ps1
```

Then install Windows **inside the VM manually** (no scripted answer
file provided here — a two-hour saved snapshot is faster for the agent
to restore to than a scripted install).

After install, inside the guest, as admin:

```powershell
bcdedit /set testsigning on
bcdedit /debug on
bcdedit /dbgsettings net hostip:<host-ip> port:50000 key:<copied from .\secrets\kdnet.key>
# Reboot the guest.
```

Then take a snapshot named `clean`. Every deploy restores to this.

## Phase 8 — (Optional) WSL + Bochs

For the deeper VMX bugs where the VMware guest BSODs without a useful
clue, build Bochs under WSL with `--enable-vmx=2` and the full debugger.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\windows\08_setup_wsl_bochs.ps1
```

This provisions an Ubuntu 24.04 WSL distro, clones Bochs, configures
and builds it, places the binary at `\\wsl$\Ubuntu-24.04\opt\bochs\bin\bochs`.

## Phase 9 — Build

Builds `hyperviseur.sys` (driver) and `hvctl.exe` (usermode client)
from the sources already in the repo. The script generates the `.sln`
and two `.vcxproj` files on first run (this is easier than hand-maintaining
them in-tree) and caches them under `build/`.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\windows\09_build.ps1
```

Output: `build\x64\Debug\hyperviseur.sys`, `build\x64\Debug\hvctl.exe`.

## Phase 10 — Deploy and run M1

1. Copies `hyperviseur.sys` + `hvctl.exe` + `.\secrets\hv-test.cer` to
   the target VM (SMB share, or `scp` if sshd is set up).
2. Imports the cert into Trusted Root + Trusted Publishers in the guest.
3. `sc create hyperviseur type= kernel binPath= C:\hv\hyperviseur.sys`
4. `sc start hyperviseur`
5. Launches DbgView.exe with `-k -g -l hv.log` in the guest to capture.
6. Runs `hvctl.exe vmx-check` and prints its output on the dev host.
7. On success: `sc stop hyperviseur; sc delete hyperviseur`.

```powershell
powershell -ExecutionPolicy Bypass -File .\scripts\windows\10_deploy_and_run.ps1 -VmName hyperviseur-target
```

Expected final line on stdout: `M1 OK` or `M1 FAIL: <reason>`.

## Troubleshooting checklist (agent-readable)

| Symptom                                           | Likely cause                                   | Fix                                                         |
|---------------------------------------------------|------------------------------------------------|-------------------------------------------------------------|
| `VT-x disabled` in preflight                      | BIOS                                           | Ask the user. Cannot fix from software.                     |
| Hyper-V still present after Phase 1               | Core Isolation / Device Guard registry         | See `scripts/windows/01_disable_hyperv.ps1`, manual branch. |
| `VMware says VT-x not available`                  | Hyper-V still up, or bcdedit hypervisor on     | Re-run Phase 1. Confirm `bcdedit` has `hypervisorlaunchtype Off`. |
| Driver fails to start, `Error 577 virus or PUP`   | Cert not in Trusted Publishers in guest        | Phase 10 step 2 missed.                                     |
| Driver fails to start, `Error 1275`               | Test signing off in guest                      | Check guest `bcdedit`.                                      |
| `hvctl.exe` says `CreateFile ... 2`               | Driver not loaded or symlink missing           | Check DbgView for `[hv] DriverEntry`.                       |
| `vmx_supported = 0` from `hvctl vmx-check`        | Nested VT-x off in the target VM `.vmx`        | Re-run Phase 7 or hand-edit `.vmx`.                         |
| `ept_supported = 0`                               | VMware exposes VT without EPT (very old setup) | Update VMware, or choose a newer host CPU.                  |

## Files the agent writes outside the repo

None, by design. All generated keys, certs, ISOs and VM disks live under
`hyperviseur/secrets/` (gitignored) and `hyperviseur/build/` (gitignored).
No system-wide configuration is changed beyond what Phase 1 / 5 / 2 / 3 / 4
install, and those are the documented side effects of the whole setup.
