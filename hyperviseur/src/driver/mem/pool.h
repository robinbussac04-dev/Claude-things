// Small kernel memory helpers. All allocations are NonPagedPoolNx, aligned
// up to PAGE_SIZE and zeroed. Caller frees with FreePage (tag matched).

#pragma once

#include <ntddk.h>

namespace hv::mem {

constexpr ULONG kPoolTag = 'FDL1';  // "1LDF" little-endian in DbgView

// Allocate n contiguous 4 KiB pages. Returns nullptr on failure.
_IRQL_requires_max_(DISPATCH_LEVEL)
void* AllocatePages(SIZE_T pages);

// Free memory returned by AllocatePages.
_IRQL_requires_max_(DISPATCH_LEVEL)
void FreePages(void* p);

// Allocate one 4 KiB page, zeroed. Returns both the VA and the PA.
struct Page {
    void*    va;
    uint64_t pa;
};
_IRQL_requires_max_(DISPATCH_LEVEL)
Page AllocatePage();

}  // namespace hv::mem
