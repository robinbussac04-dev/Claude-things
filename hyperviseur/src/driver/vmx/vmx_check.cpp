#include "vmx_check.h"

#include <intrin.h>

namespace hv::vmx {

namespace {

constexpr uint32_t kMsrIa32FeatureControl   = 0x3A;
constexpr uint32_t kMsrIa32VmxBasic         = 0x480;
constexpr uint32_t kMsrIa32VmxCr0Fixed0     = 0x486;
constexpr uint32_t kMsrIa32VmxCr0Fixed1     = 0x487;
constexpr uint32_t kMsrIa32VmxCr4Fixed0     = 0x488;
constexpr uint32_t kMsrIa32VmxCr4Fixed1     = 0x489;
constexpr uint32_t kMsrIa32VmxProcBased2    = 0x48B;
constexpr uint32_t kMsrIa32VmxEptVpidCap    = 0x48C;

constexpr uint64_t kFeatureControlLockBit           = 1ULL << 0;
constexpr uint64_t kFeatureControlVmxOutsideSmxBit  = 1ULL << 2;

constexpr uint32_t kCpuidVmxBit = 1u << 5;   // CPUID.1:ECX bit 5
constexpr uint64_t kCr4VmxeBit  = 1ULL << 13;

bool IsGenuineIntel() {
    int regs[4] = {};
    __cpuid(regs, 0);
    // "Genu" "ineI" "ntel" in EBX, EDX, ECX.
    return regs[1] == 0x756E6547 &&
           regs[3] == 0x49656E69 &&
           regs[2] == 0x6C65746E;
}

bool Cr4VmxeAllowedByFixedMsrs() {
    const uint64_t fixed0 = __readmsr(kMsrIa32VmxCr4Fixed0);
    const uint64_t fixed1 = __readmsr(kMsrIa32VmxCr4Fixed1);
    // A CR4 bit can hold value v iff fixed0[i] <= v <= fixed1[i]. We want to
    // be able to set VMXE, which means fixed1 must allow a 1 there.
    const bool one_allowed  = (fixed1 & kCr4VmxeBit) != 0;
    const bool zero_allowed = (fixed0 & kCr4VmxeBit) == 0;
    // We need the ability to hold a 1; fixed0 forcing a 0 would be suicidal
    // anyway, so we accept both and just confirm the 1 is reachable.
    return one_allowed && zero_allowed;
}

bool HasUnrestrictedGuest() {
    // IA32_VMX_PROCBASED_CTLS2 layout: low 32 bits say "must be 0", high 32
    // bits say "may be 1". Unrestricted guest is bit 7 of the secondary
    // processor-based controls.
    const uint64_t ctls2 = __readmsr(kMsrIa32VmxProcBased2);
    const uint32_t allowed_one = static_cast<uint32_t>(ctls2 >> 32);
    return (allowed_one & (1u << 7)) != 0;
}

}  // namespace

NTSTATUS CheckCapabilities(hv_vmx_check_result* out) {
    if (out == nullptr) {
        return STATUS_INVALID_PARAMETER;
    }
    RtlZeroMemory(out, sizeof(*out));

    out->intel = IsGenuineIntel() ? 1 : 0;
    if (!out->intel) {
        return STATUS_NOT_SUPPORTED;
    }

    int regs[4] = {};
    __cpuid(regs, 1);
    out->vmx_supported = (regs[2] & kCpuidVmxBit) != 0 ? 1 : 0;
    if (!out->vmx_supported) {
        return STATUS_NOT_SUPPORTED;
    }

    const uint64_t feature_ctl = __readmsr(kMsrIa32FeatureControl);
    out->feature_control_msr    = feature_ctl;
    out->feature_control_locked = (feature_ctl & kFeatureControlLockBit) ? 1 : 0;
    out->vmx_enabled_outside    = (feature_ctl & kFeatureControlVmxOutsideSmxBit) ? 1 : 0;

    // If the MSR is locked but VMX-outside-SMX is off, the BIOS forbids us
    // and we cannot flip it. If unlocked, we would normally set both bits
    // ourselves before VMXON; that write happens in the VMXON path, not here.
    if (out->feature_control_locked && !out->vmx_enabled_outside) {
        return STATUS_ACCESS_DENIED;
    }

    out->cr4_vmxe_allowed = Cr4VmxeAllowedByFixedMsrs() ? 1 : 0;

    const uint64_t vmx_basic = __readmsr(kMsrIa32VmxBasic);
    out->vmx_basic_msr     = vmx_basic;
    out->vmcs_revision_id  = static_cast<uint32_t>(vmx_basic & 0x7FFFFFFFu);
    out->vmcs_region_size  = static_cast<uint32_t>((vmx_basic >> 32) & 0x1FFFu);

    // EPT + VPID capability MSR exists iff secondary proc-based controls
    // "enable EPT" is in the allowed-one mask. Read the cap MSR regardless;
    // if EPT is absent the MSR just reads as zero on most parts.
    const uint64_t ept_cap = __readmsr(kMsrIa32VmxEptVpidCap);
    out->ept_vpid_cap_msr = ept_cap;
    out->ept_supported    = ept_cap != 0 ? 1 : 0;

    out->unrestricted_guest = HasUnrestrictedGuest() ? 1 : 0;

    return STATUS_SUCCESS;
}

void DumpCapabilities(const hv_vmx_check_result& s) {
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
               "[hv] VMX check:\n"
               "  intel=%u vmx=%u ept=%u urg=%u cr4.vmxe-ok=%u\n"
               "  feat-ctl: locked=%u vmx-outside=%u (raw=0x%llx)\n"
               "  vmcs rev=0x%x size=%u\n"
               "  vmx_basic=0x%llx ept_cap=0x%llx\n",
               s.intel, s.vmx_supported, s.ept_supported,
               s.unrestricted_guest, s.cr4_vmxe_allowed,
               s.feature_control_locked, s.vmx_enabled_outside,
               s.feature_control_msr,
               s.vmcs_revision_id, s.vmcs_region_size,
               s.vmx_basic_msr, s.ept_vpid_cap_msr);
}

NTSTATUS CheckAllProcessors() {
    const ULONG count = KeQueryActiveProcessorCountEx(ALL_PROCESSOR_GROUPS);
    for (ULONG i = 0; i < count; ++i) {
        PROCESSOR_NUMBER pn{};
        NTSTATUS st = KeGetProcessorNumberFromIndex(i, &pn);
        if (!NT_SUCCESS(st)) {
            return st;
        }

        GROUP_AFFINITY affinity{};
        affinity.Group = pn.Group;
        affinity.Mask  = AFFINITY_MASK(pn.Number);

        GROUP_AFFINITY previous{};
        KeSetSystemGroupAffinityThread(&affinity, &previous);

        hv_vmx_check_result snap{};
        st = CheckCapabilities(&snap);
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
                   "[hv] LP %lu (group %u index %u): status=0x%x\n",
                   i, pn.Group, pn.Number, st);
        DumpCapabilities(snap);

        KeRevertToUserGroupAffinityThread(&previous);

        if (!NT_SUCCESS(st)) {
            return st;
        }
    }
    return STATUS_SUCCESS;
}

}  // namespace hv::vmx
