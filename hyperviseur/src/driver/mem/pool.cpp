#include "pool.h"

#include "../arch/intrin.h"

namespace hv::mem {

void* AllocatePages(SIZE_T pages) {
    if (pages == 0) return nullptr;
    const SIZE_T bytes = pages * PAGE_SIZE;
    void* p = ExAllocatePool2(POOL_FLAG_NON_PAGED, bytes, kPoolTag);
    // ExAllocatePool2 zero-initialises by default; keep an explicit zero as a
    // belt-and-braces measure for post-free poisoning strategies later.
    if (p) RtlZeroMemory(p, bytes);
    return p;
}

void FreePages(void* p) {
    if (p) ExFreePoolWithTag(p, kPoolTag);
}

Page AllocatePage() {
    Page r{};
    r.va = AllocatePages(1);
    if (r.va) r.pa = hv::arch::VaToPa(r.va);
    return r;
}

}  // namespace hv::mem
