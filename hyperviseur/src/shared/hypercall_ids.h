// Shared user <-> kernel ABI for custom VMCALL hypercalls.
// Keep this file free of kernel/usermode-only headers.

#pragma once

#include <stdint.h>

// Magic placed in RCX on every VMCALL so the host can tell our hypercalls
// apart from a stray guest VMCALL. Chosen to look deliberate in a trace.
#define HV_HYPERCALL_MAGIC  0x4C44464855563031ULL  // "LDFHUV01"

// Hypercall ids are passed in RDX. Payload pointer in R8, payload size in R9.
enum hv_hypercall_id : uint32_t {
    HV_HC_PING              = 0x0001,  // no args, returns version in RAX
    HV_HC_VERSION           = 0x0002,  // same, kept explicit
    HV_HC_READ_PROC_MEM     = 0x0010,  // stealth cross-process read
    HV_HC_WRITE_PROC_MEM    = 0x0011,  // stealth cross-process write
    HV_HC_EPT_HOOK_INSTALL  = 0x0020,
    HV_HC_EPT_HOOK_REMOVE   = 0x0021,
    HV_HC_UNLOAD            = 0x00FF,  // VMXOFF + teardown
};

// CPUID fingerprint leaf. Reading CPUID with EAX = this returns our signature
// so a usermode tool can confirm the hypervisor is live without a VMCALL.
#define HV_CPUID_FINGERPRINT    0x40000000u
#define HV_CPUID_SIGNATURE_0    0x7274654Cu  // "Letr" (little-endian "LDFH")
#define HV_CPUID_SIGNATURE_1    0x48464448u
#define HV_CPUID_SIGNATURE_2    0x30315655u
#define HV_CPUID_SIGNATURE_3    0x00000000u

// IOCTL codes for the usermode <-> driver control device.
// FILE_DEVICE_UNKNOWN (0x22) + custom function + METHOD_BUFFERED + FILE_ANY_ACCESS.
#define HV_IOCTL_PING           CTL_CODE(0x22, 0x800, 0, 0)
#define HV_IOCTL_START_VMX      CTL_CODE(0x22, 0x801, 0, 0)
#define HV_IOCTL_STOP_VMX       CTL_CODE(0x22, 0x802, 0, 0)
#define HV_IOCTL_VMX_CHECK      CTL_CODE(0x22, 0x803, 0, 0)

// Result buffer for HV_IOCTL_VMX_CHECK. Every bool is 1 byte.
#pragma pack(push, 1)
struct hv_vmx_check_result {
    uint8_t  intel;                  // GenuineIntel vendor string
    uint8_t  vmx_supported;          // CPUID.1:ECX.VMX[bit 5]
    uint8_t  feature_control_locked; // IA32_FEATURE_CONTROL bit 0
    uint8_t  vmx_enabled_outside;    // IA32_FEATURE_CONTROL bit 2
    uint8_t  cr4_vmxe_allowed;       // IA32_VMX_CR4_FIXED0/1 allow setting CR4.VMXE
    uint8_t  ept_supported;          // IA32_VMX_EPT_VPID_CAP non-zero
    uint8_t  unrestricted_guest;     // IA32_VMX_PROCBASED_CTLS2 unrestricted guest
    uint8_t  reserved;
    uint32_t vmcs_revision_id;       // IA32_VMX_BASIC[30:0]
    uint32_t vmcs_region_size;       // IA32_VMX_BASIC[44:32]
    uint64_t feature_control_msr;    // full MSR for debugging
    uint64_t vmx_basic_msr;
    uint64_t ept_vpid_cap_msr;
};
#pragma pack(pop)
