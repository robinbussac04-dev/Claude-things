#include "vmxon.h"

#include "vcpu.h"
#include "vmx_check.h"
#include "../arch/intrin.h"
#include "../mem/pool.h"

namespace hv::vmx {

VcpuArray g_vcpus = {};

namespace {

constexpr uint32_t kMsrIa32VmxBasic         = 0x480;
constexpr uint32_t kMsrIa32FeatureControl   = 0x3A;
constexpr uint32_t kMsrIa32VmxCr0Fixed0     = 0x486;
constexpr uint32_t kMsrIa32VmxCr0Fixed1     = 0x487;
constexpr uint32_t kMsrIa32VmxCr4Fixed0     = 0x488;
constexpr uint32_t kMsrIa32VmxCr4Fixed1     = 0x489;

constexpr uint64_t kCr4Vmxe = 1ULL << 13;

constexpr uint64_t kFeatCtlLock           = 1ULL << 0;
constexpr uint64_t kFeatCtlVmxOutsideSmx  = 1ULL << 2;

// Clamp CRx so every bit that MUST be 1 is 1 and every bit that MUST be 0
// is 0, per the IA32_VMX_CRx_FIXEDn MSRs. VMX refuses to start if we leave
// CR0 or CR4 in a state that violates these.
uint64_t AdjustCr(uint64_t value, uint64_t fixed0, uint64_t fixed1) {
    value |=  fixed0;   // bits that must be 1
    value &=  fixed1;   // bits that must be 0 are cleared in fixed1
    return value;
}

void PinCr0Cr4ForVmx() {
    const uint64_t cr0_fixed0 = hv::arch::ReadMsr(kMsrIa32VmxCr0Fixed0);
    const uint64_t cr0_fixed1 = hv::arch::ReadMsr(kMsrIa32VmxCr0Fixed1);
    const uint64_t cr4_fixed0 = hv::arch::ReadMsr(kMsrIa32VmxCr4Fixed0);
    const uint64_t cr4_fixed1 = hv::arch::ReadMsr(kMsrIa32VmxCr4Fixed1);

    uint64_t cr0 = hv::arch::ReadCr0();
    cr0 = AdjustCr(cr0, cr0_fixed0, cr0_fixed1);
    hv::arch::WriteCr0(cr0);

    uint64_t cr4 = hv::arch::ReadCr4() | kCr4Vmxe;
    cr4 = AdjustCr(cr4, cr4_fixed0, cr4_fixed1);
    hv::arch::WriteCr4(cr4);
}

void ClearCr4Vmxe() {
    const uint64_t cr4 = hv::arch::ReadCr4() & ~kCr4Vmxe;
    hv::arch::WriteCr4(cr4);
}

NTSTATUS UnlockFeatureControlIfNeeded() {
    uint64_t v = hv::arch::ReadMsr(kMsrIa32FeatureControl);
    if (v & kFeatCtlLock) {
        return (v & kFeatCtlVmxOutsideSmx) ? STATUS_SUCCESS : STATUS_ACCESS_DENIED;
    }
    v |= kFeatCtlLock | kFeatCtlVmxOutsideSmx;
    hv::arch::WriteMsr(kMsrIa32FeatureControl, v);
    return STATUS_SUCCESS;
}

void WriteVmcsRevisionId(void* region) {
    const uint32_t rev =
        static_cast<uint32_t>(hv::arch::ReadMsr(kMsrIa32VmxBasic) & 0x7FFFFFFFu);
    *static_cast<uint32_t*>(region) = rev;
}

// DPC body: "turn VMX on on this LP".
void NTAPI DpcEnterVmx(KDPC*, PVOID ctx, PVOID arg1, PVOID arg2) {
    UNREFERENCED_PARAMETER(arg1);

    auto* status_out = static_cast<volatile NTSTATUS*>(arg2);
    Vcpu* v = ThisVcpu();
    if (!v || !v->vmxon_va) {
        InterlockedExchange(reinterpret_cast<volatile LONG*>(status_out),
                            STATUS_DEVICE_NOT_READY);
        KeSignalCallDpcDone(ctx);
        return;
    }

    NTSTATUS st = UnlockFeatureControlIfNeeded();
    if (!NT_SUCCESS(st)) {
        InterlockedExchange(reinterpret_cast<volatile LONG*>(status_out), st);
        KeSignalCallDpcDone(ctx);
        return;
    }

    PinCr0Cr4ForVmx();
    WriteVmcsRevisionId(v->vmxon_va);

    uint64_t pa = v->vmxon_pa;
    const unsigned char rc = hv::arch::VmxOn(&pa);
    if (rc != 0) {
        ClearCr4Vmxe();
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "[hv] VMXON failed on LP %lu (rc=%u)\n",
                   KeGetCurrentProcessorNumberEx(nullptr), rc);
        InterlockedExchange(reinterpret_cast<volatile LONG*>(status_out),
                            STATUS_HV_OPERATION_FAILED);
    } else {
        v->vmx_on = true;
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
                   "[hv] VMXON ok on LP %lu\n",
                   KeGetCurrentProcessorNumberEx(nullptr));
    }

    KeSignalCallDpcDone(ctx);
}

// DPC body: "turn VMX off on this LP".
void NTAPI DpcLeaveVmx(KDPC*, PVOID ctx, PVOID, PVOID) {
    Vcpu* v = ThisVcpu();
    if (v && v->vmx_on) {
        hv::arch::VmxOff();
        ClearCr4Vmxe();
        v->vmx_on = false;
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
                   "[hv] VMXOFF ok on LP %lu\n",
                   KeGetCurrentProcessorNumberEx(nullptr));
    }
    KeSignalCallDpcDone(ctx);
}

}  // namespace

NTSTATUS AllocateAll() {
    if (g_vcpus.ready) return STATUS_SUCCESS;

    const ULONG count = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    if (count == 0 || count > kMaxLogicalProcessors) {
        return STATUS_NOT_SUPPORTED;
    }
    g_vcpus.count = count;

    for (ULONG i = 0; i < count; ++i) {
        auto* v = &g_vcpus.vcpus[i];

        auto vmxon = hv::mem::AllocatePage();
        if (!vmxon.va) {
            FreeAll();
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        v->vmxon_va = vmxon.va;
        v->vmxon_pa = vmxon.pa;

        auto vmcs = hv::mem::AllocatePage();
        if (!vmcs.va) {
            FreeAll();
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        v->vmcs_va = vmcs.va;
        v->vmcs_pa = vmcs.pa;

        constexpr SIZE_T kHostStackPages = 8;  // 32 KiB host stack per LP
        void* stack = hv::mem::AllocatePages(kHostStackPages);
        if (!stack) {
            FreeAll();
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        v->host_stack      = stack;
        v->host_stack_size = kHostStackPages * PAGE_SIZE;

        // Write the VMCS revision id into both regions now; VMXON needs it in
        // the VMXON region, VMPTRLD will need it in the VMCS region later.
        WriteVmcsRevisionId(v->vmxon_va);
        WriteVmcsRevisionId(v->vmcs_va);
    }

    g_vcpus.ready = true;
    return STATUS_SUCCESS;
}

void FreeAll() {
    for (ULONG i = 0; i < kMaxLogicalProcessors; ++i) {
        auto* v = &g_vcpus.vcpus[i];
        if (v->vmxon_va)   { hv::mem::FreePages(v->vmxon_va);   v->vmxon_va = nullptr; }
        if (v->vmcs_va)    { hv::mem::FreePages(v->vmcs_va);    v->vmcs_va  = nullptr; }
        if (v->host_stack) { hv::mem::FreePages(v->host_stack); v->host_stack = nullptr; }
        v->vmxon_pa = v->vmcs_pa = 0;
        v->host_stack_size = 0;
        v->vmx_on = false;
        v->launched = false;
    }
    g_vcpus.count = 0;
    g_vcpus.ready = false;
}

NTSTATUS EnterVmxOnAll() {
    if (!g_vcpus.ready) {
        NTSTATUS st = AllocateAll();
        if (!NT_SUCCESS(st)) return st;
    }

    // Walk each LP, run a DPC on it, collect per-LP status.
    NTSTATUS first_fail = STATUS_SUCCESS;
    for (ULONG i = 0; i < g_vcpus.count; ++i) {
        volatile NTSTATUS lp_status = STATUS_SUCCESS;

        PROCESSOR_NUMBER pn{};
        if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(i, &pn))) continue;

        GROUP_AFFINITY ga{}; ga.Group = pn.Group; ga.Mask = AFFINITY_MASK(pn.Number);
        GROUP_AFFINITY prev{};
        KeSetSystemGroupAffinityThread(&ga, &prev);

        DpcEnterVmx(nullptr, nullptr, nullptr, (PVOID)&lp_status);

        KeRevertToUserGroupAffinityThread(&prev);

        if (!NT_SUCCESS(lp_status) && NT_SUCCESS(first_fail)) {
            first_fail = lp_status;
        }
    }

    if (!NT_SUCCESS(first_fail)) {
        // Partial success: roll back any LP that entered VMX.
        ExitVmxOnAll();
    }
    return first_fail;
}

void ExitVmxOnAll() {
    for (ULONG i = 0; i < g_vcpus.count; ++i) {
        PROCESSOR_NUMBER pn{};
        if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(i, &pn))) continue;

        GROUP_AFFINITY ga{}; ga.Group = pn.Group; ga.Mask = AFFINITY_MASK(pn.Number);
        GROUP_AFFINITY prev{};
        KeSetSystemGroupAffinityThread(&ga, &prev);

        DpcLeaveVmx(nullptr, nullptr, nullptr, nullptr);

        KeRevertToUserGroupAffinityThread(&prev);
    }
}

}  // namespace hv::vmx
