#include "Hooks.h"
#include "ntapi.h"
#include "Memory.h"
#include "Comm.h"

EXTERN_C NTSTATUS ZwProtectVirtualMemory(IN HANDLE ProcessHandle, IN PVOID* BaseAddress, IN SIZE_T* NumberOfBytesToProtect, IN ULONG NewAccessProtection, OUT PULONG OldAccessProtection);

typedef NTSTATUS(__fastcall* PspGetContextThreadInternal_t)(PETHREAD, PCONTEXT, int, int, int);

typedef NTSTATUS(__fastcall* PspSetcontextThreadInternal_t)(PETHREAD, PCONTEXT, int, int, int);

typedef NTSTATUS(__fastcall* PsSuspendThread_t)(PETHREAD, OUT PLONG OPTIONAL);

typedef NTSTATUS(__fastcall* PsResumeThread_t)(PETHREAD, OUT PLONG OPTIONAL);

EXTERN_C const char* PsGetProcessImageFileName(PEPROCESS);


PDRIVER_DISPATCH DispatchHook::OriginalAcpiDispatch = nullptr;
PDRIVER_OBJECT DispatchHook::OriginalAcpiDriverObject = nullptr;
PVOID DispatchHook::gAcpiHookBuffer = nullptr;
HANDLE DispatchHook::gProcessId = NULL;

const unsigned char JmpBuffer[] = { 0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // mov rax, 0xDEADBEEFBABECOF0
                                    0xFF, 0xE0 };												  // jmp rax

NTSTATUS HandleAllocMemory(PIRP Irp)
{
    auto args = (PREQUEST_ALLOC)Irp->AssociatedIrp.SystemBuffer;

    if (!args || !args->RegionSize || !args->Protect || !args->ProcessId) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    PEPROCESS process = nullptr;
    NTSTATUS status = PsLookupProcessByProcessId((HANDLE)args->ProcessId, &process);

    if (!NT_SUCCESS(status)) {
        Irp->IoStatus.Status = status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return status;
    }

    PVOID base_address = nullptr;
    SIZE_T region_size = args->RegionSize;

    KeAttachProcess(process);

    status = ZwAllocateVirtualMemory(NtCurrentProcess(), &base_address, 0, &region_size, MEM_COMMIT | MEM_RESERVE, args->Protect);
    if (NT_SUCCESS(status)) {

        status = ZwLockVirtualMemory((HANDLE)-1, &base_address, &region_size, 1 | 2);
        if (!NT_SUCCESS(status)) {
            ZwFreeVirtualMemory(NtCurrentProcess(), &base_address, &region_size, MEM_RELEASE);
            base_address = nullptr;
        }
        if (args->Protect == PAGE_EXECUTE_READ) {
            uintptr_t end_address = (uintptr_t)base_address + region_size;
            for (uintptr_t address = (uintptr_t)base_address; address < end_address; address += PAGE_SIZE)
            {
                PTE_64* pte = nullptr;
                if (NT_SUCCESS(Memory::Physical::GetPTE((PVOID)address, &pte)))
                {
                    pte->Write = 1;
                    pte->Write1 = 1;
                }
            }
        }
    }
    KeDetachProcess();
    ObDereferenceObject(process);
    


    *(PVOID*)Irp->AssociatedIrp.SystemBuffer = base_address;
    Irp->IoStatus.Information = sizeof(base_address);
    Irp->IoStatus.Status = status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

NTSTATUS HandleFreeMemory(PIRP Irp)
{
    auto args = (PREQUEST_FREE)Irp->AssociatedIrp.SystemBuffer;
    if (!args->BaseAddress || !args->ProcessId)
    {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    PEPROCESS process = nullptr;
    NTSTATUS status = PsLookupProcessByProcessId((HANDLE)args->ProcessId, &process);
    if (NT_SUCCESS(status))
    {
        SIZE_T region_size = 0;

        KeAttachProcess(process);
        ZwFreeVirtualMemory(NtCurrentProcess(), &args->BaseAddress, &region_size, MEM_RELEASE);
        KeDetachProcess();
        ObDereferenceObject(process);
    }

    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
}

BOOLEAN SafeCopy(PVOID dest, PVOID src, SIZE_T size) {
    SIZE_T returnSize = 0;
    if (NT_SUCCESS(MmCopyVirtualMemory(PsGetCurrentProcess(), src, PsGetCurrentProcess(), dest, size, KernelMode, &returnSize)) && returnSize == size) {
        return TRUE;
    }

    return FALSE;
}

NTSTATUS HandleReadPhysicalMemory(PIRP Irp) {
    PREAD_PHYSICAL Request = (PREAD_PHYSICAL)Irp->AssociatedIrp.SystemBuffer;

    if (!Request) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    SIZE_T BytesRead = 0;
    NTSTATUS Status = Memory::Physical::ReadProcessMemoryPhysical(
        (HANDLE)Request->ProcessID,
        Request->AddressToRead,
        Request->Buffer,
        Request->Size,
        &BytesRead
    );

    if (NT_SUCCESS(Status)) {
        Irp->IoStatus.Information = sizeof(PREAD_PHYSICAL);
        Irp->IoStatus.Status = STATUS_SUCCESS;
    }
    else {
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
    }

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NTSTATUS HandleWritePhysicalMemory(PIRP Irp) {
    PWRITE_PHYSICAL Request = (PWRITE_PHYSICAL)Irp->AssociatedIrp.SystemBuffer;

    SIZE_T BytesWritten = 0;

    NTSTATUS Status = Memory::Physical::WriteProcessMemoryPhysical((HANDLE)Request->ProcessID, Request->AddressToWrite, Request->SourceAddress, Request->Size, &BytesWritten);

    if (NT_SUCCESS(Status)) {
        Irp->IoStatus.Status = STATUS_SUCCESS;
        Irp->IoStatus.Information = sizeof(WRITE_PHYSICAL);
    }
    else {
        Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
        Irp->IoStatus.Information = 0;
    }

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NTSTATUS HandleGetProcessID(PIRP Irp) {
    PGET_PROCESS_ID Request = (PGET_PROCESS_ID)Irp->AssociatedIrp.SystemBuffer;

    Request->ProcessID = Memory::Process::GetProcessIDByName(Request->ProcessName);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = sizeof(GET_PROCESS_ID);

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS HandleAllocateAndExpose(PIRP Irp) {
    PIO_STACK_LOCATION StackLoc = IoGetCurrentIrpStackLocation(Irp);
    PALLOCATE_AND_EXPOSE Request = (PALLOCATE_AND_EXPOSE)Irp->AssociatedIrp.SystemBuffer;

    if (!Request) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    PVOID AllocatedAddress = nullptr;

    Status = Memory::Process::AllocateAndExposeMemory((HANDLE)Request->TargetProcessID, Request->DllSize, &AllocatedAddress, (HANDLE)Request->LocalProcessID);

    if (NT_SUCCESS(Status)) {


        if (NT_SUCCESS(KeInvalidateAllCaches())) {
            *(PVOID*)Irp->AssociatedIrp.SystemBuffer = AllocatedAddress;
            Irp->IoStatus.Status = STATUS_SUCCESS;
            Irp->IoStatus.Information = sizeof(PVOID);
        }
        else {
            Irp->IoStatus.Status = Status;
            Irp->IoStatus.Information = 0;
        }
    }
    else {
        Irp->IoStatus.Status = Status;
        Irp->IoStatus.Information = 0;
    }

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

NTSTATUS HandleGetPeb(PIRP Irp) {
    PGET_PEB_CMD Request = (PGET_PEB_CMD)Irp->AssociatedIrp.SystemBuffer;

    if (!Request) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }


    PEPROCESS TargetProcess = NULL;
    PsLookupProcessByProcessId((HANDLE)Request->pid, &TargetProcess);

    if (!TargetProcess) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    PPEB peb = PsGetProcessPeb(TargetProcess);

    if (!peb) {
        return STATUS_UNSUCCESSFUL;
    }

    Request->peb_address = (ULONG64)peb;

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = sizeof(GET_PEB_CMD);

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS HandleFindRWXRegions(PIRP Irp) {
    PFIND_RWX_REGION Request = (PFIND_RWX_REGION)Irp->AssociatedIrp.SystemBuffer;

    if (!Request) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    if (!NT_SUCCESS(Memory::Process::FindRwxRegions((HANDLE)Request->ProcessId, Request->RWXRegions, Request->RWXRegionSize))) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = sizeof(FIND_RWX_REGION);

    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS HandleCheckIfRunning(PIRP Irp) {
    PCHECK_RUNNING_CMD Request = (PCHECK_RUNNING_CMD)Irp->AssociatedIrp.SystemBuffer;

	if (!Request) {
		Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
		IoCompleteRequest(Irp, IO_NO_INCREMENT);
		return STATUS_INVALID_PARAMETER;
	}

	Request->IsRunning = TRUE;
	Request->MagicCode = (PVOID)0xDEADBEEF;

	Irp->IoStatus.Status = STATUS_SUCCESS;
	Irp->IoStatus.Information = sizeof(CHECK_RUNNING_CMD);

	IoCompleteRequest(Irp, IO_NO_INCREMENT);
	return STATUS_SUCCESS;
}

NTSTATUS HandleInitOffsets(PIRP Irp) {
    PINIT_OFFSETS Request = (PINIT_OFFSETS)Irp->AssociatedIrp.SystemBuffer;

    if (!Request) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    if (!Request->gMiSystemPartitionInformation || !Request->pMiGetPage || !Request->pMiReservePtes || !Request->pKeFlushSingleTb) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }
    uintptr_t ntosBase = Memory::Kernel::GetKernelModule("ntoskrnl.exe");

    if (!ntosBase) {
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_UNSUCCESSFUL;
    }

    /*gMiSystemPteInformation = ntosBase + Request->gMiSystemPteInformation;*/ // sig scanning in kernel now.

    /*uintptr_t MiSystemPteInformationFromKrnl = IntelDrv.FindPatternInSectionAtKernel(skCrypt("PAGE").decrypt(),
        gNtosBase,
        (PUCHAR)skCrypt("\x48\x8D\x0D\xCC\xCC\xCC\xCC\xE8\xCC\xCC\xCC\xCC\x48\x8B\xD8\x48\x85\xC0\x74\x6D").decrypt(),
        skCrypt("xxx????x????xxxxxxxx").decrypt());

    if (!MiSystemPteInformationFromKrnl) {
        SendDiscordMessage(DEBUG_FAILURE_IDS::OFFSETS_LOAD_FAILED, skCrypt("o no2").decrypt());
        //Util::UnloadIntelDriver();
        return false;
    }

    PVOID gMiSystemPteInformation = IntelDrv.ResolveRelativeAddress((PVOID)MiSystemPteInformationFromKrnl, 3, 7);*/

    uintptr_t MiSystemPteInformationFromKrnl = (uintptr_t)Memory::Kernel::FindPatternImage((PCHAR)ntosBase, (PCHAR)"\x48\x8D\x0D\xCC\xCC\xCC\xCC\xE8\xCC\xCC\xCC\xCC\x48\x8B\xD8\x48\x85\xC0\x74\x6D", (PCHAR)"xxx????x????xxxxxxxx");

	if (!MiSystemPteInformationFromKrnl) {
		Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
		IoCompleteRequest(Irp, IO_NO_INCREMENT);
		return STATUS_UNSUCCESSFUL;
	}
    
    PVOID MiSystemPteInformation = RELATIVE_ADDR_CUSTOM(MiSystemPteInformationFromKrnl, 3, 7);

	if (!MiSystemPteInformation) {
		Irp->IoStatus.Status = STATUS_UNSUCCESSFUL;
		IoCompleteRequest(Irp, IO_NO_INCREMENT);
		return STATUS_UNSUCCESSFUL;
	}


	gMiSystemPteInformation                 = reinterpret_cast<uintptr_t>(MiSystemPteInformation);
    gMiSystemPartition                      = ntosBase + Request->gMiSystemPartitionInformation;
    MiGetPage                               = reinterpret_cast<MiGetPage_t>(ntosBase + Request->pMiGetPage);
    MiReservePtes                           = reinterpret_cast<MiReservePtes_t>(ntosBase + Request->pMiReservePtes);
    MiReleasePtes                           = reinterpret_cast<MiReleasePtes_t>(ntosBase + Request->pMiReleasePtes);
    MiMakeValidPte                          = reinterpret_cast<MiMakeValidPte_t>(ntosBase + Request->pMiMakeValidPte);
    KeFlushSingleTb                         = reinterpret_cast<KeFlushSingleTb_t>(ntosBase + Request->pKeFlushSingleTb);





    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = sizeof(PINIT_OFFSETS);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

NTSTATUS HkACPIDispatchRoutine(PDEVICE_OBJECT pDeviceObject, PIRP Irp) {
    PIO_STACK_LOCATION StackLocation = IoGetCurrentIrpStackLocation(Irp);

    if (!MmIsAddressValid(StackLocation)) {
        return DispatchHook::OriginalAcpiDispatch(pDeviceObject, Irp);
    }

    switch (StackLocation->Parameters.DeviceIoControl.IoControlCode)
    {
    case IOCTL_ALLOC_MEMORY:
    {
        return HandleAllocMemory(Irp);
    }
    case IOCTL_FREE_MEMORY:
    {
        return HandleFreeMemory(Irp);
    }
    case IOCTL_READ_PHYSICAL_MEMORY:
        return HandleReadPhysicalMemory(Irp);

    case IOCTL_WRITE_PHYSICAL_MEMORY:
        return HandleWritePhysicalMemory(Irp);

    case IOCTL_GET_PROCESS_ID:
        return HandleGetProcessID(Irp);

    case IOCTL_ALLOCATE_AND_EXPOSE:
        return HandleAllocateAndExpose(Irp);

    case IOCTL_GET_PEB:
        return HandleGetPeb(Irp);

    case IOCTL_FIND_RWX_REGIONS:
        return HandleFindRWXRegions(Irp);

	case IOCTL_CHECK_IF_RUNNING:
		return HandleCheckIfRunning(Irp);

    case IOCTL_INIT_OFFSETS:
        return HandleInitOffsets(Irp);

    default:
        return DispatchHook::OriginalAcpiDispatch(pDeviceObject, Irp);
    }
}

BOOLEAN CompareStringCaseInsensitive(const CHAR* BaseString, const CHAR* Substring) {
    ULONG BaseLength = strlen(BaseString);
    ULONG SubstringLength = strlen(Substring);

    if (SubstringLength > BaseLength) {
        return FALSE;
    }
    for (ULONG i = 0; i < SubstringLength; ++i) {
        if (tolower(BaseString[i]) != tolower(Substring[i])) {
            return FALSE;
        }
    }
    return TRUE;
}

void PcreateProcessNotifyRoutine(HANDLE ParentId, HANDLE ProcessId, BOOLEAN Create) {
    NTSTATUS status;
    PEPROCESS Process;

    if (Create) {
        if (DispatchHook::gProcessId != NULL)
            return;

        status = PsLookupProcessByProcessId(ProcessId, &Process);
        if (!NT_SUCCESS(status)) {
            return;
        }

        CHAR* ProcessName = (CHAR*)PsGetProcessImageFileName(Process);
        if (ProcessName) {
            if (CompareStringCaseInsensitive(ProcessName, "notepad.exe")) { // Change me, to the target we wish to clear the dll from memory on game close.
                DispatchHook::gProcessId = ProcessId;
            }
        }

        ObDereferenceObject(Process);
    }
    else {
        if (DispatchHook::gProcessId != NULL && ProcessId == DispatchHook::gProcessId) {
            Memory::Physical::FreePteMemory(gDllPte, gDllPageCount);
            gDllPte = nullptr;
            gDllPageCount = -1;
            DispatchHook::gProcessId = NULL;
        }
    }
}

NTSTATUS DispatchHook::HookACPIDispatchRoutine() {
    NTSTATUS Status = STATUS_UNSUCCESSFUL;

    // ======================  For hiding the ACPI IO hook from AC checks, falls within legit memory inside the module. (patch guard protected apparently.)  =================================================
    UNICODE_STRING uAcpi = {0};
    RtlInitUnicodeString(&uAcpi, L"\\Driver\\acpi");

    Status = ObReferenceObjectByName(&uAcpi, OBJ_CASE_INSENSITIVE, NULL, NULL, *IoDriverObjectType, KernelMode, NULL, (PVOID*)&OriginalAcpiDriverObject);

    if (!NT_SUCCESS(Status)) {
        return STATUS_UNSUCCESSFUL;
    }

    PIMAGE_SECTION_HEADER DiscardableSectionHdr = Memory::Kernel::GetDiscardableSectionHeader(OriginalAcpiDriverObject);

    if (DiscardableSectionHdr == nullptr) {
        ObDereferenceObject(OriginalAcpiDriverObject);
        OriginalAcpiDriverObject = nullptr;
        return STATUS_UNSUCCESSFUL;
    }

    const auto DiscardableSectionAddr = Memory::Kernel::GetDiscardableSectionAddress(OriginalAcpiDriverObject, DiscardableSectionHdr);
    PTE_64* DiscardableSectionPte = Memory::Physical::GetPteForAddress(DiscardableSectionAddr);

    gAcpiHookBuffer = ExAllocatePool(NonPagedPool, 0x1000);

    if (!gAcpiHookBuffer) {
        return STATUS_UNSUCCESSFUL;
    }

    PTE_64* AllocatedBufferPte = Memory::Physical::GetPteForAddress(gAcpiHookBuffer);

    if (DiscardableSectionPte == nullptr || AllocatedBufferPte == nullptr) {
        if (gAcpiHookBuffer)
            ExFreePool(gAcpiHookBuffer);

        ObDereferenceObject(OriginalAcpiDriverObject);
        OriginalAcpiDriverObject = nullptr;
        return STATUS_UNSUCCESSFUL;
    }


    *DiscardableSectionPte = *AllocatedBufferPte;

    if (DiscardableSectionPte->ExecuteDisable) {
        DiscardableSectionPte->ExecuteDisable = 0;
    }

    memcpy(DiscardableSectionAddr, JmpBuffer, sizeof(JmpBuffer));
    *reinterpret_cast<void**>(&reinterpret_cast<unsigned char*>(DiscardableSectionAddr)[2]) = &HkACPIDispatchRoutine;
    





	//============================ For bypassing patch guard, registering a process notify routine in legit memory. =============================================

    DispatchHook::OriginalAcpiDispatch = OriginalAcpiDriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL];
    DispatchHook::OriginalAcpiDriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = reinterpret_cast<DRIVER_DISPATCH*>(DiscardableSectionAddr);

    PVOID RealPcCreateNotifyAddr = (PVOID)((uintptr_t)DiscardableSectionAddr + 0x10);
    memcpy((PVOID)((uintptr_t)RealPcCreateNotifyAddr), JmpBuffer, sizeof(JmpBuffer));
   *reinterpret_cast<void**>(&reinterpret_cast<unsigned char*>(RealPcCreateNotifyAddr)[2]) = &PcreateProcessNotifyRoutine;
  



    Status = PsSetCreateProcessNotifyRoutine(reinterpret_cast<PCREATE_PROCESS_NOTIFY_ROUTINE>(PcreateProcessNotifyRoutine), FALSE);

    if (!NT_SUCCESS(Status)) {
        return Status;
    }

    return Status;
}

NTSTATUS DispatchHook::SetupIoDispatch(PDRIVER_OBJECT pDriverObject) {
    pDriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = nullptr;


	pDriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = HkACPIDispatchRoutine;


    if (!pDriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL])
        return STATUS_UNSUCCESSFUL;

	if (pDriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] != nullptr)
		return STATUS_SUCCESS;

    return STATUS_ABANDONED;
}
