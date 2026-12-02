// Thin wrappers around the MSVC x86 intrinsics we use everywhere, plus a
// few that MSVC does not expose and we define with inline assembly stubs
// (see arch/asm.asm).

#pragma once

#include <ntddk.h>
#include <intrin.h>

namespace hv::arch {

// --------------------------------------------------------------------
// CPUID
// --------------------------------------------------------------------
struct CpuidResult {
    uint32_t eax, ebx, ecx, edx;
};

__forceinline CpuidResult Cpuid(uint32_t leaf, uint32_t subleaf = 0) {
    int regs[4] = {};
    __cpuidex(regs, static_cast<int>(leaf), static_cast<int>(subleaf));
    return {static_cast<uint32_t>(regs[0]),
            static_cast<uint32_t>(regs[1]),
            static_cast<uint32_t>(regs[2]),
            static_cast<uint32_t>(regs[3])};
}

// --------------------------------------------------------------------
// MSR / CR / segments
// --------------------------------------------------------------------
__forceinline uint64_t ReadMsr(uint32_t msr)              { return __readmsr(msr); }
__forceinline void     WriteMsr(uint32_t msr, uint64_t v) { __writemsr(msr, v); }

__forceinline uint64_t ReadCr0()  { return __readcr0(); }
__forceinline uint64_t ReadCr3()  { return __readcr3(); }
__forceinline uint64_t ReadCr4()  { return __readcr4(); }
__forceinline void     WriteCr0(uint64_t v) { __writecr0(v); }
__forceinline void     WriteCr4(uint64_t v) { __writecr4(v); }

// --------------------------------------------------------------------
// VMX intrinsics (MSVC exposes all of these in intrin.h)
// --------------------------------------------------------------------
__forceinline unsigned char VmxOn(uint64_t* region_phys)  { return __vmx_on(region_phys); }
__forceinline void          VmxOff()                      { __vmx_off(); }
__forceinline unsigned char VmPtrLd(uint64_t* vmcs_phys)  { return __vmx_vmptrld(vmcs_phys); }
__forceinline unsigned char VmClear(uint64_t* vmcs_phys)  { return __vmx_vmclear(vmcs_phys); }
__forceinline unsigned char VmRead(size_t field, size_t* val) { return __vmx_vmread(field, val); }
__forceinline unsigned char VmWrite(size_t field, size_t val) { return __vmx_vmwrite(field, val); }
__forceinline unsigned char VmLaunch()                    { return __vmx_vmlaunch(); }
__forceinline unsigned char VmResume()                    { return __vmx_vmresume(); }

// --------------------------------------------------------------------
// Things MSVC does not provide: segment selectors, descriptor table regs,
// and reading segment access rights from the GDT. Implemented in asm.asm.
// --------------------------------------------------------------------
struct DescriptorTable {
    uint16_t limit;
    uint64_t base;
};

extern "C" {
    uint16_t AsmReadCs();
    uint16_t AsmReadSs();
    uint16_t AsmReadDs();
    uint16_t AsmReadEs();
    uint16_t AsmReadFs();
    uint16_t AsmReadGs();
    uint16_t AsmReadTr();
    uint16_t AsmReadLdtr();

    void AsmSgdt(DescriptorTable* out);
    void AsmSidt(DescriptorTable* out);

    uint64_t AsmReadRflags();
}

// --------------------------------------------------------------------
// Physical / virtual conversions
// --------------------------------------------------------------------
__forceinline uint64_t VaToPa(void* va) {
    PHYSICAL_ADDRESS pa = MmGetPhysicalAddress(va);
    return static_cast<uint64_t>(pa.QuadPart);
}

__forceinline void* PaToVa(uint64_t pa) {
    PHYSICAL_ADDRESS p;
    p.QuadPart = static_cast<LONGLONG>(pa);
    return MmGetVirtualForPhysical(p);
}

}  // namespace hv::arch
