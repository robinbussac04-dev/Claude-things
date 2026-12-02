// Per-logical-processor VMX state. We keep the array statically sized to
// the maximum we ever expect to see (256 LPs); sparse entries just stay
// zeroed. Allocating from NonPagedPool at init is fine but a static
// global keeps lifetimes trivial and removes a failure path.

#pragma once

#include <ntddk.h>

namespace hv::vmx {

constexpr ULONG kMaxLogicalProcessors = 256;

struct Vcpu {
    // VMXON region (4 KiB, 4 KiB aligned, VMCS revision id at offset 0).
    void*    vmxon_va;
    uint64_t vmxon_pa;

    // VMCS region (same shape as VMXON region).
    void*    vmcs_va;
    uint64_t vmcs_pa;

    // Host stack used during VM exits. Allocated once, reused.
    void*    host_stack;
    SIZE_T   host_stack_size;

    // Set once the LP has successfully executed VMXON.
    bool     vmx_on;

    // Set once the LP has successfully executed VMLAUNCH (M3).
    bool     launched;
};

struct VcpuArray {
    Vcpu     vcpus[kMaxLogicalProcessors];
    ULONG    count;   // number of LPs present at init
    bool     ready;   // all VMXON regions allocated, no launch yet
};

// Global, zero-initialised at load.
extern VcpuArray g_vcpus;

inline Vcpu* ThisVcpu() {
    const ULONG idx = KeGetCurrentProcessorNumberEx(nullptr);
    if (idx >= kMaxLogicalProcessors) return nullptr;
    return &g_vcpus.vcpus[idx];
}

}  // namespace hv::vmx
