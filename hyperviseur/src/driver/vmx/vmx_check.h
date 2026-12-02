// Milestone M1: does this logical processor actually support VMX, is it
// unlocked in BIOS, and can we set CR4.VMXE?
//
// All checks are side-effect free. They touch CPUID and read a handful of
// MSRs. They do NOT execute VMXON. They do NOT set CR4.VMXE.

#pragma once

#include <ntddk.h>

#include "../../shared/hypercall_ids.h"

namespace hv::vmx {

// Fills `out` with the capability snapshot for the currently executing
// logical processor. Call this from PASSIVE_LEVEL, pin to the target core
// with KeSetSystemAffinityThread beforehand if you want per-LP accuracy.
NTSTATUS CheckCapabilities(_Out_ hv_vmx_check_result* out);

// Pretty-print a capability snapshot via DbgPrintEx. Useful at driver load.
void DumpCapabilities(const hv_vmx_check_result& snapshot);

// Convenience: walks every active logical processor, calls CheckCapabilities
// on each and returns STATUS_SUCCESS only if every LP is fit for VMXON.
NTSTATUS CheckAllProcessors();

}  // namespace hv::vmx
