# M1 — VMX capability check

Goal: confirm, from a loaded driver, that every active logical processor
on the host can host a VMM. No state change, no `VMXON`, no CR4 write.

## What we test

| Signal                           | Source                                   | Must be |
|----------------------------------|------------------------------------------|---------|
| GenuineIntel vendor string       | `CPUID.0`                                | yes     |
| VMX bit                          | `CPUID.1:ECX[5]`                         | 1       |
| IA32_FEATURE_CONTROL lock        | MSR 0x3A bit 0                           | 1 or 0  |
| VMX-outside-SMX enable           | MSR 0x3A bit 2                           | 1       |
| CR4.VMXE settable                | IA32_VMX_CR4_FIXED0/FIXED1 (0x488/0x489) | yes     |
| VMCS revision id                 | IA32_VMX_BASIC (0x480) bits [30:0]       | non-0   |
| VMCS region size                 | IA32_VMX_BASIC bits [44:32]              | ≤ 4096  |
| EPT + VPID capability            | IA32_VMX_EPT_VPID_CAP (0x48C)            | non-0   |
| Unrestricted guest allowed       | IA32_VMX_PROCBASED_CTLS2 (0x48B) bit 39  | 1       |

## Combinations that mean trouble

- **Locked and VMX-outside-SMX off** (`feature_control_locked=1`,
  `vmx_enabled_outside=0`): BIOS hard-disabled VT. The MSR cannot be
  rewritten, and `VMXON` will `#GP`. Reboot into BIOS, enable VT-x, save.
- **Vendor is not GenuineIntel**: we don't support AMD SVM in this project.
- **EPT cap MSR reads zero**: likely a very old part, or BIOS surfaces VT
  without EPT. Aborting here saves a lot of debugging later.

## Running it

After the driver loads:

1. `DbgView` (Sysinternals) with "Capture Kernel" on, filter `[hv]`.
2. Or the usermode client:

```
> hvctl.exe vmx-check
vmx check:
  intel                 : 1
  vmx_supported         : 1
  feature_control_locked: 1
  vmx_enabled_outside   : 1
  cr4_vmxe_allowed      : 1
  ept_supported         : 1
  unrestricted_guest    : 1
  vmcs_revision_id      : 0x0000000D
  vmcs_region_size      : 4096
  ...
```

All green → M2 can start. Any red → fix BIOS or hardware before writing a
single line of `VMXON` code.
