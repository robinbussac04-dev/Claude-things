# M2 - VMXON on every logical processor

Goal: every active LP successfully executes `VMXON` without triple-faulting,
and `VMXOFF` returns cleanly on unload.

## Per-LP flow

```
AllocatePage(vmxon_region)
AllocatePage(vmcs_region)
AllocatePages(8, host_stack)              # 32 KiB host stack
write IA32_VMX_BASIC.RevisionId at region[0]

pin CR0/CR4 to the VMX fixed values       # IA32_VMX_CR0/CR4_FIXED0/1
set CR4.VMXE
if IA32_FEATURE_CONTROL not locked:
    lock + enable VMX-outside-SMX

__vmx_on(&vmxon_pa)
    ok    -> vcpu.vmx_on = true
    error -> clear CR4.VMXE, report NTSTATUS
```

Unload / stop:

```
__vmx_off
clear CR4.VMXE
```

Everything runs under `KeSetSystemGroupAffinityThread`, so the function
returning `KeGetCurrentProcessorNumberEx` matches the LP we meant to
target.

## Capabilities we rely on being set before we ever call VMXON

- `IA32_FEATURE_CONTROL` bit 0 (lock) set, bit 2 (VMX outside SMX) set. If
  the MSR is already locked with bit 2 clear, we abort: the BIOS forbade
  VT-x and we cannot unlock it from software.
- `CR4.VMXE` set.
- `CR0` and `CR4` adjusted against `IA32_VMX_CRx_FIXED0/FIXED1` before the
  `VMXON` instruction. Missing this is the single most common reason a
  working-looking VMXON returns a non-zero code on a real box.

## Running

```
> hvctl.exe start-vmx
start-vmx ok
> hvctl.exe stop-vmx
stop-vmx ok
```

Expected DbgView lines after `start-vmx`:

```
[hv] VMXON ok on LP 0
[hv] SetupVmcs LP 0 -> 0x0
[hv] VMXON ok on LP 1
[hv] SetupVmcs LP 1 -> 0x0
...
```

## Where this is NOT yet

- Nothing executes `VMLAUNCH`. VMCS fields are filled (`vmcs_setup.cpp`)
  but `GUEST_RIP` / `GUEST_RSP` / `HOST_RIP` / `HOST_RSP` are left blank,
  and the asm trampoline that does the launch is deliberately absent.
  That is M3b, and it needs M2 validated on real hardware first.
- No EPT. `EPT_POINTER` is zero, secondary controls do not enable EPT,
  and no page tables are built. That is M6.
- No VMEXIT handler. There is no way out of root mode yet because there
  is no way into non-root mode.
