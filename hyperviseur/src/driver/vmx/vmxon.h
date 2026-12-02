// Milestone M2: VMXON on every active logical processor.
//
// Flow per LP (executed inside a DPC on that LP):
//   1. Allocate VMXON region (one 4 KiB page from NonPagedPoolNx).
//   2. Write IA32_VMX_BASIC.RevisionId into region[0].
//   3. Enable CR4.VMXE.
//   4. Enable IA32_FEATURE_CONTROL.VMX-outside-SMX + lock if unlocked.
//   5. Execute VMXON.
//   6. Report success back to the controller through the vcpu entry.
//
// Teardown is the inverse (VMXOFF, clear CR4.VMXE, free region).

#pragma once

#include <ntddk.h>

namespace hv::vmx {

// Allocate per-LP state and VMXON regions. Returns STATUS_SUCCESS only if
// every active LP's region was allocated.
NTSTATUS AllocateAll();

// Free every per-LP VMXON region. Must only run when VMX is off.
void FreeAll();

// Execute VMXON on every active logical processor. Returns STATUS_SUCCESS
// only if every LP entered VMX root mode.
NTSTATUS EnterVmxOnAll();

// Execute VMXOFF on every LP that successfully entered VMX root mode.
void ExitVmxOnAll();

}  // namespace hv::vmx
