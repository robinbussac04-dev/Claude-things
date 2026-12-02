// Driver skeleton (milestone M0).
//
// Creates a control device at \Device\Hyperviseur with a user-facing symlink
// \DosDevices\Hyperviseur so a usermode client can send IOCTLs. For now the
// only live IOCTLs are PING (handshake) and VMX_CHECK (M1).

#include <ntddk.h>

#include "vmx/vmx_check.h"
#include "vmx/vmxon.h"
#include "vmx/vmcs_setup.h"
#include "vmx/vcpu.h"
#include "../shared/hypercall_ids.h"

namespace {

UNICODE_STRING kDeviceName    = RTL_CONSTANT_STRING(L"\\Device\\Hyperviseur");
UNICODE_STRING kSymbolicLink  = RTL_CONSTANT_STRING(L"\\DosDevices\\Hyperviseur");

PDEVICE_OBJECT g_device = nullptr;

NTSTATUS DispatchCreateClose(PDEVICE_OBJECT, PIRP irp) {
    irp->IoStatus.Status      = STATUS_SUCCESS;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS CompleteIrp(PIRP irp, NTSTATUS status, ULONG_PTR info) {
    irp->IoStatus.Status      = status;
    irp->IoStatus.Information = info;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS DispatchDeviceControl(PDEVICE_OBJECT, PIRP irp) {
    auto* stack = IoGetCurrentIrpStackLocation(irp);
    const ULONG code     = stack->Parameters.DeviceIoControl.IoControlCode;
    const ULONG in_len   = stack->Parameters.DeviceIoControl.InputBufferLength;
    const ULONG out_len  = stack->Parameters.DeviceIoControl.OutputBufferLength;
    void* const buffer   = irp->AssociatedIrp.SystemBuffer;

    UNREFERENCED_PARAMETER(in_len);

    switch (code) {
    case HV_IOCTL_PING: {
        if (out_len < sizeof(uint32_t)) {
            return CompleteIrp(irp, STATUS_BUFFER_TOO_SMALL, 0);
        }
        *static_cast<uint32_t*>(buffer) = 0x4C44464855u;  // "LDFHU"
        return CompleteIrp(irp, STATUS_SUCCESS, sizeof(uint32_t));
    }

    case HV_IOCTL_VMX_CHECK: {
        if (out_len < sizeof(hv_vmx_check_result)) {
            return CompleteIrp(irp, STATUS_BUFFER_TOO_SMALL, 0);
        }
        auto* out = static_cast<hv_vmx_check_result*>(buffer);
        const NTSTATUS st = hv::vmx::CheckCapabilities(out);
        hv::vmx::DumpCapabilities(*out);
        return CompleteIrp(irp,
                           st,
                           NT_SUCCESS(st) ? sizeof(*out) : 0);
    }

    case HV_IOCTL_START_VMX: {
        // M2: VMXON on every logical processor. VMCS setup (M3) is attempted
        // for every LP that successfully entered VMX root mode, but VMLAUNCH
        // itself is not executed yet; that lives behind vmlaunch.asm which
        // waits on M2 validation.
        NTSTATUS st = hv::vmx::EnterVmxOnAll();
        if (!NT_SUCCESS(st)) {
            return CompleteIrp(irp, st, 0);
        }
        // Per-LP VMCS setup (no launch). Any failure here does not tear
        // down VMX; the caller can stop it with HV_IOCTL_STOP_VMX.
        for (ULONG i = 0; i < hv::vmx::g_vcpus.count; ++i) {
            PROCESSOR_NUMBER pn{};
            if (!NT_SUCCESS(KeGetProcessorNumberFromIndex(i, &pn))) continue;
            GROUP_AFFINITY ga{}; ga.Group = pn.Group; ga.Mask = AFFINITY_MASK(pn.Number);
            GROUP_AFFINITY prev{};
            KeSetSystemGroupAffinityThread(&ga, &prev);
            NTSTATUS s2 = hv::vmx::SetupVmcs(&hv::vmx::g_vcpus.vcpus[i]);
            DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
                       "[hv] SetupVmcs LP %lu -> 0x%x\n", i, s2);
            KeRevertToUserGroupAffinityThread(&prev);
        }
        return CompleteIrp(irp, STATUS_SUCCESS, 0);
    }

    case HV_IOCTL_STOP_VMX: {
        hv::vmx::ExitVmxOnAll();
        return CompleteIrp(irp, STATUS_SUCCESS, 0);
    }

    default:
        return CompleteIrp(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

void DriverUnload(PDRIVER_OBJECT driver) {
    // If an interactive user-mode client forgot to stop VMX, do it here
    // before freeing anything underneath it.
    hv::vmx::ExitVmxOnAll();
    hv::vmx::FreeAll();

    IoDeleteSymbolicLink(&kSymbolicLink);
    if (g_device) {
        IoDeleteDevice(g_device);
        g_device = nullptr;
    }
    UNREFERENCED_PARAMETER(driver);
    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL, "[hv] unloaded\n");
}

}  // namespace

extern "C" NTSTATUS DriverEntry(PDRIVER_OBJECT driver,
                                PUNICODE_STRING registry_path) {
    UNREFERENCED_PARAMETER(registry_path);

    DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_INFO_LEVEL,
               "[hv] DriverEntry (build %s %s)\n", __DATE__, __TIME__);

    NTSTATUS st = IoCreateDevice(driver,
                                 0,
                                 &kDeviceName,
                                 FILE_DEVICE_UNKNOWN,
                                 FILE_DEVICE_SECURE_OPEN,
                                 FALSE,
                                 &g_device);
    if (!NT_SUCCESS(st)) {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "[hv] IoCreateDevice: 0x%x\n", st);
        return st;
    }

    st = IoCreateSymbolicLink(&kSymbolicLink, &kDeviceName);
    if (!NT_SUCCESS(st)) {
        IoDeleteDevice(g_device);
        g_device = nullptr;
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "[hv] IoCreateSymbolicLink: 0x%x\n", st);
        return st;
    }

    driver->MajorFunction[IRP_MJ_CREATE]         = DispatchCreateClose;
    driver->MajorFunction[IRP_MJ_CLOSE]          = DispatchCreateClose;
    driver->MajorFunction[IRP_MJ_DEVICE_CONTROL] = DispatchDeviceControl;
    driver->DriverUnload                         = DriverUnload;

    // Run M1 immediately so we see the result in DbgView even before any
    // usermode client connects.
    (void)hv::vmx::CheckAllProcessors();

    // Pre-allocate all per-LP VMX regions at load time. Failing here aborts
    // the load; we don't want to discover we're out of NonPagedPool mid-run.
    st = hv::vmx::AllocateAll();
    if (!NT_SUCCESS(st)) {
        DbgPrintEx(DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL,
                   "[hv] vmx::AllocateAll: 0x%x\n", st);
        IoDeleteSymbolicLink(&kSymbolicLink);
        IoDeleteDevice(g_device);
        g_device = nullptr;
        return st;
    }

    return STATUS_SUCCESS;
}
