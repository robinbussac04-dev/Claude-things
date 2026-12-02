// Driver skeleton (milestone M0).
//
// Creates a control device at \Device\Hyperviseur with a user-facing symlink
// \DosDevices\Hyperviseur so a usermode client can send IOCTLs. For now the
// only live IOCTLs are PING (handshake) and VMX_CHECK (M1).

#include <ntddk.h>

#include "vmx/vmx_check.h"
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

    case HV_IOCTL_START_VMX:
    case HV_IOCTL_STOP_VMX:
        // Reserved for milestones M2+.
        return CompleteIrp(irp, STATUS_NOT_IMPLEMENTED, 0);

    default:
        return CompleteIrp(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
    }
}

void DriverUnload(PDRIVER_OBJECT driver) {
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

    return STATUS_SUCCESS;
}
