// Tiny CLI client. Opens \\.\Hyperviseur and runs:
//   hvctl ping
//   hvctl vmx-check
//
// Build as a plain console exe (x64, any VS workload). No deps other than
// user32/advapi32 (already linked by default). Link with no CRT fancy stuff:
// a bare /SUBSYSTEM:CONSOLE project works.

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <cstdint>

// Keep this header kernel-agnostic; it is shared with the driver.
#define CTL_CODE(dev, fn, meth, acc) \
    (((dev) << 16) | ((acc) << 14) | ((fn) << 2) | (meth))
#include "../shared/hypercall_ids.h"

namespace {

const wchar_t* kDevicePath = L"\\\\.\\Hyperviseur";

HANDLE OpenDriver() {
    HANDLE h = CreateFileW(kDevicePath,
                           GENERIC_READ | GENERIC_WRITE,
                           0,
                           nullptr,
                           OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL,
                           nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        std::fprintf(stderr,
                     "[hvctl] CreateFile(%ls) failed: %lu\n",
                     kDevicePath, GetLastError());
    }
    return h;
}

int CmdPing(HANDLE h) {
    uint32_t reply = 0;
    DWORD got = 0;
    if (!DeviceIoControl(h, HV_IOCTL_PING,
                         nullptr, 0,
                         &reply, sizeof(reply),
                         &got, nullptr)) {
        std::fprintf(stderr,
                     "[hvctl] PING ioctl failed: %lu\n", GetLastError());
        return 1;
    }
    std::printf("ping ok: 0x%08X (%u bytes)\n", reply, got);
    return 0;
}

int CmdVmxCheck(HANDLE h) {
    hv_vmx_check_result r{};
    DWORD got = 0;
    if (!DeviceIoControl(h, HV_IOCTL_VMX_CHECK,
                         nullptr, 0,
                         &r, sizeof(r),
                         &got, nullptr)) {
        std::fprintf(stderr,
                     "[hvctl] VMX_CHECK ioctl failed: %lu\n", GetLastError());
        return 1;
    }
    std::printf("vmx check:\n");
    std::printf("  intel                 : %u\n", r.intel);
    std::printf("  vmx_supported         : %u\n", r.vmx_supported);
    std::printf("  feature_control_locked: %u\n", r.feature_control_locked);
    std::printf("  vmx_enabled_outside   : %u\n", r.vmx_enabled_outside);
    std::printf("  cr4_vmxe_allowed      : %u\n", r.cr4_vmxe_allowed);
    std::printf("  ept_supported         : %u\n", r.ept_supported);
    std::printf("  unrestricted_guest    : %u\n", r.unrestricted_guest);
    std::printf("  vmcs_revision_id      : 0x%08X\n", r.vmcs_revision_id);
    std::printf("  vmcs_region_size      : %u\n", r.vmcs_region_size);
    std::printf("  feature_control_msr   : 0x%016llX\n",
                (unsigned long long)r.feature_control_msr);
    std::printf("  vmx_basic_msr         : 0x%016llX\n",
                (unsigned long long)r.vmx_basic_msr);
    std::printf("  ept_vpid_cap_msr      : 0x%016llX\n",
                (unsigned long long)r.ept_vpid_cap_msr);
    return 0;
}

int CmdSimple(HANDLE h, DWORD code, const char* label) {
    DWORD got = 0;
    if (!DeviceIoControl(h, code, nullptr, 0, nullptr, 0, &got, nullptr)) {
        std::fprintf(stderr, "[hvctl] %s ioctl failed: %lu\n",
                     label, GetLastError());
        return 1;
    }
    std::printf("%s ok\n", label);
    return 0;
}

void Usage() {
    std::printf(
        "usage: hvctl <command>\n"
        "commands:\n"
        "  ping         handshake with the driver\n"
        "  vmx-check    dump VMX capabilities for the current LP\n"
        "  start-vmx    VMXON on every LP, VMCS setup (no VMLAUNCH yet)\n"
        "  stop-vmx     VMXOFF on every LP\n");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        Usage();
        return 1;
    }

    HANDLE h = OpenDriver();
    if (h == INVALID_HANDLE_VALUE) {
        return 2;
    }

    int rc = 1;
    if (std::strcmp(argv[1], "ping") == 0) {
        rc = CmdPing(h);
    } else if (std::strcmp(argv[1], "vmx-check") == 0) {
        rc = CmdVmxCheck(h);
    } else if (std::strcmp(argv[1], "start-vmx") == 0) {
        rc = CmdSimple(h, HV_IOCTL_START_VMX, "start-vmx");
    } else if (std::strcmp(argv[1], "stop-vmx") == 0) {
        rc = CmdSimple(h, HV_IOCTL_STOP_VMX, "stop-vmx");
    } else {
        Usage();
    }

    CloseHandle(h);
    return rc;
}
