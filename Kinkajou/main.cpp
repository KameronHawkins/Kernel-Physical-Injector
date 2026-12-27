#include "Hooks.h"

#define DEVICE_NAME     L"\\Device\\Kinkajou"
#define SYMLINK_NAME    L"\\DosDevices\\Kinkajou"

PDEVICE_OBJECT g_DeviceObject = NULL;

VOID DriverUnload(PDRIVER_OBJECT DriverObject) {

	// For unhooking the ACPI dispatch routine.
    /*if (DispatchHook::OriginalAcpiDriverObject) {
        DispatchHook::OriginalAcpiDriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = DispatchHook::OriginalAcpiDispatch;
    }*/

    UNICODE_STRING symLink = RTL_CONSTANT_STRING(SYMLINK_NAME);

    IoDeleteSymbolicLink(&symLink);

    if (g_DeviceObject) {
        IoDeleteDevice(g_DeviceObject);
    }

	DbgPrintEx(0, 0, "Goodbye world!\n");
}


NTSTATUS Create(PDEVICE_OBJECT DeviceObject, PIRP Irp) {
	UNREFERENCED_PARAMETER(DeviceObject);

	Irp->IoStatus.Status = STATUS_SUCCESS;
	Irp->IoStatus.Information = 0;

	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return STATUS_SUCCESS;
}

NTSTATUS Close(PDEVICE_OBJECT DeviceObject, PIRP Irp) {
	UNREFERENCED_PARAMETER(DeviceObject);

	Irp->IoStatus.Status = STATUS_SUCCESS;
	Irp->IoStatus.Information = 0;

	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return STATUS_SUCCESS;
}


/*EXTERN_C NTSTATUS DriverEntry(
    _In_ PDRIVER_OBJECT  DriverObject,
    _In_ PUNICODE_STRING RegistryPath) {

	UNREFERENCED_PARAMETER(RegistryPath);

    
    if (!NT_SUCCESS(DispatchHook::HookACPIDispatchRoutine())) {
        return STATUS_UNSUCCESSFUL;
    }

    return STATUS_SUCCESS;
}*/


// For manual mapping, custom entry.
EXTERN_C NTSTATUS DriverEntry() {

    if (!NT_SUCCESS(DispatchHook::HookACPIDispatchRoutine())) {
        return STATUS_UNSUCCESSFUL;
    }
    
    return STATUS_SUCCESS;
}