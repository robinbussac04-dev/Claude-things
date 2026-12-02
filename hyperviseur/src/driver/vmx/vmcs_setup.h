// Milestone M3 (in progress): VMCS field initialisation.
//
// InitHostArea()  - fills host-state fields from the current CPU context;
//                   called inside the DPC that will later VMLAUNCH.
// InitGuestArea() - fills guest-state fields from the current CPU context;
//                   the guest "becomes" the thread of control that was
//                   running when we flipped into VMX root mode.
// InitControls()  - fills every VM-execution/exit/entry control field,
//                   adjusting them against the capability MSRs so the
//                   write does not immediately get rejected by VMLAUNCH.
//
// None of these execute VMLAUNCH. Doing that lives in vmlaunch.asm once
// M2 is validated on hardware.

#pragma once

#include <ntddk.h>

#include "vcpu.h"

namespace hv::vmx {

NTSTATUS InitHostArea(Vcpu* v);
NTSTATUS InitGuestArea(Vcpu* v);
NTSTATUS InitControls(Vcpu* v);

// Convenience: VMPTRLD + call the three Init* in order. Must run on the
// LP that owns `v`, under its affinity, after VMXON has succeeded.
NTSTATUS SetupVmcs(Vcpu* v);

}  // namespace hv::vmx
