#include "vmcs_setup.h"

#include "vmcs_fields.h"
#include "../arch/intrin.h"

namespace hv::vmx {

namespace {

constexpr uint32_t kMsrIa32Debugctl        = 0x1D9;
constexpr uint32_t kMsrIa32SysenterCs      = 0x174;
constexpr uint32_t kMsrIa32SysenterEsp     = 0x175;
constexpr uint32_t kMsrIa32SysenterEip     = 0x176;
constexpr uint32_t kMsrIa32FsBase          = 0xC0000100;
constexpr uint32_t kMsrIa32GsBase          = 0xC0000101;
constexpr uint32_t kMsrIa32Efer            = 0xC0000080;
constexpr uint32_t kMsrIa32Pat             = 0x277;

inline void W(uint32_t field, uint64_t value) {
    hv::arch::VmWrite(field, static_cast<size_t>(value));
}

// Adjust a 32-bit control value against the pair of capability MSRs:
// bits that are 1 in bits[31:0] of the MSR MUST be 1 in the control,
// bits that are 0 in bits[63:32] MUST be 0. Returns the clamped value.
uint32_t AdjustControls(uint32_t desired, uint32_t cap_msr) {
    const uint64_t cap = hv::arch::ReadMsr(cap_msr);
    const uint32_t fixed_one  = static_cast<uint32_t>(cap);          // must be 1
    const uint32_t allowed_1  = static_cast<uint32_t>(cap >> 32);    // may be 1
    uint32_t v = desired;
    v |=  fixed_one;
    v &=  allowed_1;
    return v;
}

// Compute segment access rights (VMCS format, SDM 24.4.1):
//   [bit 0..3]   segment type (from GDT descriptor byte 5 bits 0..3)
//   [bit 4]      S bit
//   [bit 5..6]   DPL
//   [bit 7]      P
//   [bit 12..15] limit bits 19..16   <- NOT stored here
//   [bit 16..22] AVL, L, D/B, G, 0 bit
//   [bit 16]     1 if selector is unusable
//
// We derive it from the GDT. For a null selector or TR/LDTR we return
// "unusable" where appropriate.
uint32_t SegmentAccessRights(uint16_t selector, uint64_t gdt_base) {
    if ((selector & 0xFFF8) == 0) {
        return 0x10000;  // unusable
    }
    const uint64_t* desc =
        reinterpret_cast<const uint64_t*>(gdt_base + (selector & 0xFFF8));
    const uint64_t d = *desc;
    // d[40..47] = access byte, d[52..55] = flags nibble
    const uint32_t access = static_cast<uint32_t>((d >> 40) & 0xF3);
    const uint32_t flags  = static_cast<uint32_t>((d >> 52) & 0x0F);
    uint32_t ar = access | (flags << 12);
    ar &= ~(1u << 16);  // ensure "unusable" bit is clear
    return ar;
}

uint64_t SegmentBase(uint16_t selector, uint64_t gdt_base) {
    if ((selector & 0xFFF8) == 0) return 0;
    const uint64_t* desc =
        reinterpret_cast<const uint64_t*>(gdt_base + (selector & 0xFFF8));
    const uint64_t d = *desc;
    uint64_t base = ((d >> 16) & 0xFFFFFF) | (((d >> 56) & 0xFF) << 24);
    // 64-bit system descriptors (TSS, LDT) store the upper 32 bits in the
    // next 8 bytes.
    const uint32_t type = static_cast<uint32_t>((d >> 40) & 0xF);
    const bool is_system = ((d >> 44) & 1) == 0;
    if (is_system && (type == 0x9 || type == 0xB || type == 0x2)) {
        const uint64_t hi = desc[1] & 0xFFFFFFFFull;
        base |= hi << 32;
    }
    return base;
}

uint32_t SegmentLimit(uint16_t selector) {
    if ((selector & 0xFFF8) == 0) return 0;
    // __segmentlimit reads the access-rights adjusted limit. Perfect.
    return __segmentlimit(selector);
}

}  // namespace

NTSTATUS InitHostArea(Vcpu* v) {
    UNREFERENCED_PARAMETER(v);

    // Selectors (RPL and TI cleared per SDM 26.2.3)
    W(HOST_CS_SELECTOR, hv::arch::AsmReadCs() & 0xF8);
    W(HOST_SS_SELECTOR, hv::arch::AsmReadSs() & 0xF8);
    W(HOST_DS_SELECTOR, hv::arch::AsmReadDs() & 0xF8);
    W(HOST_ES_SELECTOR, hv::arch::AsmReadEs() & 0xF8);
    W(HOST_FS_SELECTOR, hv::arch::AsmReadFs() & 0xF8);
    W(HOST_GS_SELECTOR, hv::arch::AsmReadGs() & 0xF8);
    W(HOST_TR_SELECTOR, hv::arch::AsmReadTr() & 0xF8);

    // Control regs
    W(HOST_CR0, hv::arch::ReadCr0());
    W(HOST_CR3, hv::arch::ReadCr3());
    W(HOST_CR4, hv::arch::ReadCr4());

    // Descriptor tables
    hv::arch::DescriptorTable gdt{}, idt{};
    hv::arch::AsmSgdt(&gdt);
    hv::arch::AsmSidt(&idt);
    W(HOST_GDTR_BASE, gdt.base);
    W(HOST_IDTR_BASE, idt.base);

    // FS/GS/TR bases via MSRs; TR base via GDT.
    W(HOST_FS_BASE, hv::arch::ReadMsr(kMsrIa32FsBase));
    W(HOST_GS_BASE, hv::arch::ReadMsr(kMsrIa32GsBase));
    W(HOST_TR_BASE, SegmentBase(hv::arch::AsmReadTr(), gdt.base));

    // SYSENTER MSRs
    W(HOST_IA32_SYSENTER_CS,  hv::arch::ReadMsr(kMsrIa32SysenterCs));
    W(HOST_SYSENTER_ESP,      hv::arch::ReadMsr(kMsrIa32SysenterEsp));
    W(HOST_SYSENTER_EIP,      hv::arch::ReadMsr(kMsrIa32SysenterEip));

    // IA32_PAT and IA32_EFER (only if VM-exit controls say "load host" for them;
    // writing them unconditionally is harmless, VM-entry ignores them when the
    // matching control bit is off.
    W(HOST_IA32_PAT,  hv::arch::ReadMsr(kMsrIa32Pat));
    W(HOST_IA32_EFER, hv::arch::ReadMsr(kMsrIa32Efer));

    // HOST_RSP and HOST_RIP are set just before VMLAUNCH by the asm stub:
    //   W(HOST_RSP, <top of v->host_stack>)
    //   W(HOST_RIP, <AsmVmExitTrampoline>)

    return STATUS_SUCCESS;
}

NTSTATUS InitGuestArea(Vcpu* v) {
    UNREFERENCED_PARAMETER(v);

    hv::arch::DescriptorTable gdt{}, idt{};
    hv::arch::AsmSgdt(&gdt);
    hv::arch::AsmSidt(&idt);

    // Selectors
    const uint16_t cs = hv::arch::AsmReadCs();
    const uint16_t ss = hv::arch::AsmReadSs();
    const uint16_t ds = hv::arch::AsmReadDs();
    const uint16_t es = hv::arch::AsmReadEs();
    const uint16_t fs = hv::arch::AsmReadFs();
    const uint16_t gs = hv::arch::AsmReadGs();
    const uint16_t tr = hv::arch::AsmReadTr();
    const uint16_t ldtr = hv::arch::AsmReadLdtr();

    W(GUEST_CS_SELECTOR, cs); W(GUEST_SS_SELECTOR, ss);
    W(GUEST_DS_SELECTOR, ds); W(GUEST_ES_SELECTOR, es);
    W(GUEST_FS_SELECTOR, fs); W(GUEST_GS_SELECTOR, gs);
    W(GUEST_TR_SELECTOR, tr); W(GUEST_LDTR_SELECTOR, ldtr);

    // Bases
    W(GUEST_CS_BASE, SegmentBase(cs, gdt.base));
    W(GUEST_SS_BASE, SegmentBase(ss, gdt.base));
    W(GUEST_DS_BASE, SegmentBase(ds, gdt.base));
    W(GUEST_ES_BASE, SegmentBase(es, gdt.base));
    W(GUEST_FS_BASE, hv::arch::ReadMsr(kMsrIa32FsBase));
    W(GUEST_GS_BASE, hv::arch::ReadMsr(kMsrIa32GsBase));
    W(GUEST_TR_BASE,   SegmentBase(tr, gdt.base));
    W(GUEST_LDTR_BASE, SegmentBase(ldtr, gdt.base));

    // Limits
    W(GUEST_CS_LIMIT, SegmentLimit(cs));
    W(GUEST_SS_LIMIT, SegmentLimit(ss));
    W(GUEST_DS_LIMIT, SegmentLimit(ds));
    W(GUEST_ES_LIMIT, SegmentLimit(es));
    W(GUEST_FS_LIMIT, SegmentLimit(fs));
    W(GUEST_GS_LIMIT, SegmentLimit(gs));
    W(GUEST_TR_LIMIT, SegmentLimit(tr));
    W(GUEST_LDTR_LIMIT, SegmentLimit(ldtr));
    W(GUEST_GDTR_LIMIT, gdt.limit);
    W(GUEST_IDTR_LIMIT, idt.limit);

    // Access rights
    W(GUEST_CS_AR_BYTES, SegmentAccessRights(cs, gdt.base));
    W(GUEST_SS_AR_BYTES, SegmentAccessRights(ss, gdt.base));
    W(GUEST_DS_AR_BYTES, SegmentAccessRights(ds, gdt.base));
    W(GUEST_ES_AR_BYTES, SegmentAccessRights(es, gdt.base));
    W(GUEST_FS_AR_BYTES, SegmentAccessRights(fs, gdt.base));
    W(GUEST_GS_AR_BYTES, SegmentAccessRights(gs, gdt.base));
    W(GUEST_TR_AR_BYTES, SegmentAccessRights(tr, gdt.base));
    W(GUEST_LDTR_AR_BYTES, SegmentAccessRights(ldtr, gdt.base));

    W(GUEST_GDTR_BASE, gdt.base);
    W(GUEST_IDTR_BASE, idt.base);

    // Control regs mirror host (the guest *is* the current context).
    W(GUEST_CR0, hv::arch::ReadCr0());
    W(GUEST_CR3, hv::arch::ReadCr3());
    W(GUEST_CR4, hv::arch::ReadCr4());

    W(GUEST_DR7, 0x400);
    W(GUEST_RFLAGS, hv::arch::AsmReadRflags());

    W(GUEST_IA32_DEBUGCTL, hv::arch::ReadMsr(kMsrIa32Debugctl));
    W(GUEST_IA32_PAT,  hv::arch::ReadMsr(kMsrIa32Pat));
    W(GUEST_IA32_EFER, hv::arch::ReadMsr(kMsrIa32Efer));

    W(GUEST_SYSENTER_CS,  hv::arch::ReadMsr(kMsrIa32SysenterCs));
    W(GUEST_SYSENTER_ESP, hv::arch::ReadMsr(kMsrIa32SysenterEsp));
    W(GUEST_SYSENTER_EIP, hv::arch::ReadMsr(kMsrIa32SysenterEip));

    W(VMCS_LINK_POINTER, 0xFFFFFFFFFFFFFFFFull);
    W(GUEST_ACTIVITY_STATE, 0);
    W(GUEST_INTERRUPTIBILITY_INFO, 0);

    // GUEST_RSP and GUEST_RIP are written by the asm stub right before
    // VMLAUNCH; they must be the values at the exact point of transition.
    return STATUS_SUCCESS;
}

NTSTATUS InitControls(Vcpu* v) {
    UNREFERENCED_PARAMETER(v);

    // Choose which capability MSR family to use. If IA32_VMX_BASIC bit 55
    // is set, the "true" MSRs are supported and preferred; they report the
    // minimal fixed-one constraints.
    const uint64_t basic = hv::arch::ReadMsr(kMsrVmxBasic);
    const bool use_true = (basic & (1ULL << 55)) != 0;

    const uint32_t pin_msr    = use_true ? kMsrVmxTruePinBased  : kMsrVmxPinBased;
    const uint32_t proc_msr   = use_true ? kMsrVmxTrueProcBased : kMsrVmxProcBased;
    const uint32_t exit_msr   = use_true ? kMsrVmxTrueExit      : kMsrVmxExit;
    const uint32_t entry_msr  = use_true ? kMsrVmxTrueEntry     : kMsrVmxEntry;

    // Pin-based: start minimal. No external-interrupt exiting; no NMI exits.
    W(PIN_BASED_VM_EXEC_CONTROL, AdjustControls(0, pin_msr));

    // Primary processor-based: enable secondary controls, MSR bitmaps off
    // for now (we are fine with "every MSR access exits" since we don't
    // allow any yet).
    const uint32_t proc_desired = kCpuSecondaryCtls;
    W(CPU_BASED_VM_EXEC_CONTROL, AdjustControls(proc_desired, proc_msr));

    // Secondary: enable EPT, VPID, unrestricted guest, RDTSCP, INVPCID, XSAVES.
    // EPT itself is not wired yet (EPT_POINTER left zero), M6 turns it on.
    const uint32_t sec_desired = kSecEnableRdtscp | kSecEnableInvpcid |
                                 kSecEnableXsaves;
    W(SECONDARY_VM_EXEC_CONTROL, AdjustControls(sec_desired, kMsrVmxProcBased2));

    // Exit controls: host runs in long mode, load host PAT and EFER.
    const uint32_t exit_desired = kExitHostLongMode |
                                  kExitLoadIa32Pat | kExitSaveIa32Pat |
                                  kExitLoadIa32Efer | kExitSaveIa32Efer;
    W(VM_EXIT_CONTROLS, AdjustControls(exit_desired, exit_msr));

    // Entry controls: guest enters in long mode, load PAT and EFER.
    const uint32_t entry_desired = kEntryGuestLongMode |
                                   kEntryLoadIa32Pat | kEntryLoadIa32Efer;
    W(VM_ENTRY_CONTROLS, AdjustControls(entry_desired, entry_msr));

    // Exception bitmap: no exceptions cause VM exits at launch.
    W(EXCEPTION_BITMAP, 0);
    W(PAGE_FAULT_ERROR_CODE_MASK, 0);
    W(PAGE_FAULT_ERROR_CODE_MATCH, 0);

    // CR masks: we don't trap CR writes yet.
    W(CR0_GUEST_HOST_MASK, 0);
    W(CR4_GUEST_HOST_MASK, 0);
    W(CR0_READ_SHADOW, hv::arch::ReadCr0());
    W(CR4_READ_SHADOW, hv::arch::ReadCr4());
    W(CR3_TARGET_COUNT, 0);

    W(VM_EXIT_MSR_STORE_COUNT, 0);
    W(VM_EXIT_MSR_LOAD_COUNT,  0);
    W(VM_ENTRY_MSR_LOAD_COUNT, 0);

    return STATUS_SUCCESS;
}

NTSTATUS SetupVmcs(Vcpu* v) {
    if (!v || !v->vmcs_va) return STATUS_INVALID_PARAMETER;

    uint64_t vmcs_pa = v->vmcs_pa;

    if (hv::arch::VmClear(&vmcs_pa) != 0) {
        return STATUS_HV_OPERATION_FAILED;
    }
    if (hv::arch::VmPtrLd(&vmcs_pa) != 0) {
        return STATUS_HV_OPERATION_FAILED;
    }

    NTSTATUS st = InitControls(v);
    if (!NT_SUCCESS(st)) return st;
    st = InitHostArea(v);
    if (!NT_SUCCESS(st)) return st;
    st = InitGuestArea(v);
    if (!NT_SUCCESS(st)) return st;

    // HOST_RSP, HOST_RIP, GUEST_RSP, GUEST_RIP are left for the launch asm.
    return STATUS_SUCCESS;
}

}  // namespace hv::vmx
