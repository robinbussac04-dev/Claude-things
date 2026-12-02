# Hyperviseur

Type-2 Intel VT-x hypervisor for Windows 10 / 11 x64.

Blue-pill style: loaded from an already-booted host, every logical processor
enters VMX root mode, Windows continues to run as the guest without noticing.
Target features: EPT identity + per-page split, EPT hooks, stealth memory R/W
exposed to usermode through a custom `VMCALL`-based hypercall ABI.

Not for production. Research / learning project.

## Status

Work in progress. See the roadmap below.

## Automated setup

See [`AGENT_SETUP.md`](AGENT_SETUP.md) for a step-by-step runbook that an
agent with admin on the dev box can follow unattended: preflight, disable
Hyper-V, install VS + WDK + WinDbg + VMware + Sysinternals, configure BCD,
create the target VM, build, deploy, run M1 end to end. All scripts live
under [`scripts/`](scripts/README.md).

## Roadmap

| ID  | Milestone                                | Done |
|-----|------------------------------------------|------|
| M0  | KMDF skeleton + IOCTL ping               | code |
| M1  | VT-x capability checks (CPUID, MSR, CR4) | code |
| M2  | `VMXON` on every logical processor       | code |
| M3a | VMCS field init (controls, host, guest)  | code |
| M3b | `VMLAUNCH` trampoline + VMEXIT skeleton  | TODO |
| M4  | CPUID VMEXIT handler (fingerprint leaf)  |      |
| M5  | `VMCALL` hypercall (ping / version)      |      |
| M6  | EPT identity mapping (2 MB pages)        |      |
| M7  | EPT 4 KB split + exec/no-exec hook       |      |
| M8  | Stealth cross-process R/W via VMCALL     |      |
| M9  | Clean `VMXOFF` + driver unload           |      |
| M10 | Load via BYOVD loader (no signed driver) |      |

## Layout

```
hyperviseur/
  docs/                       # notes, VMCS fields, EPT, handlers
  src/
    driver/                   # kernel module (KMDF, C++17 /kernel)
      vmx/                    # VMXON, VMCS, VMLAUNCH, VMEXIT dispatch
      ept/                    # EPT build + hook
      handlers/               # per-exit handlers
      mem/                    # phys/virt helpers
      arch/                   # asm (vmx intrinsics, save/restore GPRs)
    usermode/                 # CLI client (hypercall from usermode)
    shared/                   # structs/ids shared user <-> kernel
  tools/
    bochs/                    # scripted Bochs env for VMX debugging
    vmware/                   # nested VT-x VM config
  tests/                      # standalone VT-x capability check
```

## Build (Windows)

Requires **Visual Studio 2022** + **WDK for Windows 11, 22H2** (or newer) and
**Spectre-mitigated libs** installed through the VS installer.

Until milestone `M0` lands with its solution file, use this bootstrap:

1. VS 2022 → **File / New / Project** → **Kernel Mode Driver, Empty (KMDF)**.
2. Name it `hyperviseur`, place it so the generated project sits next to
   this `README.md`.
3. Right-click the project, **Add / Existing Item**, add every `.cpp`, `.h`
   and `.asm` under `src/driver/`.
4. Right-click the project, **Properties**:
   - C/C++ / Language / **C++ Language Standard** → `ISO C++17 Standard`.
   - C/C++ / Code Generation / **Enable Enhanced Instruction Set** → *No*.
   - Driver Settings / General / **Target Platform** → *Desktop*.
   - Driver Settings / General / **Target OS Version** → *Windows 10 or later*.
   - Linker / Input / Additional Dependencies → add `ntoskrnl.lib` (KMDF
     already links the rest).
   - Build Events / Pre-Build Event / Command Line →
     `ml64 /c /Fo "$(IntDir)%(Filename).obj" "%(FullPath)"` for every
     `.asm` file (or use MASM build customization).
5. Build → the `.sys` lands in `x64/Debug/hyperviseur.sys`.

## Debug environment

Three stages, each one more realistic than the previous. Use all three.

### 1. Bochs (slow but shows everything)

Bochs emulates VT-x at the instruction level, exposes the full VMCS to its
debugger, and never silently BSODs. Use it to resolve any `VMLAUNCH` fail or
VMEXIT bug where you need exact state.

```bash
./configure \
    --enable-vmx=2 \
    --enable-x86-64 \
    --enable-smp \
    --enable-pci \
    --enable-cpu-level=6 \
    --enable-avx \
    --enable-debugger \
    --enable-debugger-gui \
    --enable-disasm
make -j"$(nproc)"
```

A ready-to-use `bochsrc` lives under `tools/bochs/`.

### 2. VMware Workstation, nested VT-x (iterate fast)

Host (Windows / Linux) must have Hyper-V disabled:

```powershell
bcdedit /set hypervisorlaunchtype off
# Reboot. Also disable Memory Integrity / Core Isolation on Win11.
```

Guest VM settings:

- Processors / **Virtualize Intel VT-x/EPT or AMD-V/RVI** → on.
- Processors / **Virtualize CPU performance counters** → on.

`.vmx` additions (see `tools/vmware/nested.vmx.patch`):

```
vhv.enable = "TRUE"
hypervisor.cpuid.v0 = "FALSE"
vpmc.enable = "TRUE"
```

Inside the guest, enable test signing and kernel debug:

```powershell
bcdedit /set testsigning on
bcdedit /debug on
bcdedit /dbgsettings net hostip:<host> port:50000 key:a.b.c.d
# Reboot.
```

### 3. Real hardware + WinDbg over network (final validation)

Two Intel boxes on the same LAN. Target boots with `bcdedit /debug on` and
net debug. Host runs WinDbg Preview, attaches to the target, loads the
`.pdb`, drops breakpoints inside `VmExitHandler`.

## License

TBD.
