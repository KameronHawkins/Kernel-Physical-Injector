#include <iostream>
#include "Driver.h"
#include "Util.h"

uintptr_t gMiGetPageOffset                  = NULL;
uintptr_t gMiReservePtesOffset              = NULL;
uintptr_t gMiSystemPteInfoOffset            = NULL;
uintptr_t gMiSystemPartitionOffset          = NULL;
uintptr_t gKeFlushSingleTbOffset            = NULL;
uintptr_t gMiMakeValidPteOffset             = NULL;
uintptr_t gMiReleasePtesOffset              = NULL;


bool Driver::ReadPhysicalMemory(PVOID address, PVOID buffer, SIZE_T size)
{
    READ_PHYSICAL request = { 0 };
    request.AddressToRead = address;
    request.ProcessID = gProcessId;
    request.Size = size;
    request.Buffer = buffer;

    DWORD bytes_returned = 0;
    if (!DeviceIoControl(gAcpiHandle, IOCTL_READ_PHYSICAL_MEMORY, &request, sizeof(request), &request, sizeof(request), &bytes_returned, NULL))
    {
        return false;
    }

    memcpy(buffer, request.Buffer, size);
    return true;
}

bool Driver::WritePhysicalMemory(PVOID address, PVOID buffer, SIZE_T size)
{
    WRITE_PHYSICAL request = { 0 };
    request.AddressToWrite = address;
    request.ProcessID = gProcessId;
    request.Size = size;
    request.SourceAddress = buffer;

    DWORD bytes_returned = 0;
    if (!DeviceIoControl(gAcpiHandle, IOCTL_WRITE_PHYSICAL_MEMORY, &request, sizeof(request), &request, sizeof(request), &bytes_returned, NULL)) {
        return false;
    }

    return true;
}

DWORD Driver::GetProcessIDByName(HANDLE DeviceHandle, const wchar_t* ProcessName) {
    GET_PROCESS_ID Request{ 0 };

    wcscpy_s(Request.ProcessName, sizeof(Request.ProcessName) / sizeof(wchar_t), ProcessName);

    DWORD BytesReturned = 0;

    
    BOOL result = DeviceIoControl(
        DeviceHandle,
        IOCTL_GET_PROCESS_ID,
        &Request,
        sizeof(Request),
        &Request,
        sizeof(Request),
        &BytesReturned,
        NULL
    );

    return (DWORD)Request.ProcessID;
}

PVOID Driver::AllocateAndExpose(SIZE_T DllSize) {
    ALLOCATE_AND_EXPOSE Request{ 0 };
    Request.DllSize = DllSize;
    Request.TargetProcessID = gProcessId;
    Request.LocalProcessID = GetCurrentProcessId();
    PVOID AllocatedAddress = 0;

    DWORD BytesReturned = 0;

    BOOL result = DeviceIoControl(
        gAcpiHandle,
        IOCTL_ALLOCATE_AND_EXPOSE,
        &Request,
        sizeof(Request),
        &AllocatedAddress,
        sizeof(AllocatedAddress),
        &BytesReturned,
        NULL
    );

    if (!result) {
        return NULL;
    }

    return AllocatedAddress;
}

PVOID Driver::AllocMemory(SIZE_T region_size, ULONG protect)
{
    PVOID out_address = nullptr;

    REQUEST_ALLOC request = { 0 };
    request.RegionSize = region_size;
    request.Protect = protect;
    request.ProcessId = (DWORD)gProcessId;

    DWORD bytes_returned = 0;
    if (!DeviceIoControl(gAcpiHandle, IOCTL_ALLOC_MEMORY, &request, sizeof(request), &out_address, sizeof(out_address), &bytes_returned, NULL))
    {
        return nullptr;
    }

    return out_address;
}

bool Driver::FreeMemory(PVOID base_address)
{
    REQUEST_FREE request = { 0 };
    request.BaseAddress = base_address;
    request.ProcessId = (DWORD)gProcessId;

    DWORD bytes_returned = 0;
    if (!DeviceIoControl(gAcpiHandle, IOCTL_FREE_MEMORY, &request, sizeof(request), &request, sizeof(request), &bytes_returned, NULL))
    {
        return false;
    }

    return true;
}

PVOID Driver::GetProcessPEB() {
    _GET_PEB_CMD request = { 0 };
    request.pid = (DWORD)gProcessId;

    DWORD BytesReturned = 0;
    if (!DeviceIoControl(gAcpiHandle, IOCTL_GET_PEB, &request, sizeof(request), &request, sizeof(request), &BytesReturned, NULL)) {
        return NULL;
    }

    return (PVOID)request.peb_address;
}

bool Driver::FindRWXRegions(PVOID* RWXRegions, SIZE_T* RWXSizes) {
    FIND_RWX_REGION request = { 0 };
    request.ProcessId = (DWORD)gProcessId;
 
    DWORD BytesReturned = 0;
    if (!DeviceIoControl(gAcpiHandle, IOCTL_FIND_CODE_CAVE, &request, sizeof(request), &request, sizeof(request), &BytesReturned, NULL)) {
        return false;
    }

    memcpy(RWXRegions, request.RWXRegions, sizeof(request.RWXRegions));
    memcpy(RWXSizes, request.RWXRegionSize, sizeof(request.RWXRegionSize));

    return true;
}

bool Driver::CheckIfRunning() {

	auto sDriverName = skCrypt("\\\\.\\Kinkajou"); // Can change me, but change the symbloic link name as well in driver.

    gAcpiHandle = CreateFileA(sDriverName, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    sDriverName.clear();
    if (gAcpiHandle == INVALID_HANDLE_VALUE) {
        return false;
    }

    CHECK_RUNNING_CMD request = { 0 };

    DWORD BytesReturned = 0;
    if (!DeviceIoControl(gAcpiHandle, IOCTL_CHECK_IF_RUNNING, &request, sizeof(request), &request, sizeof(request), &BytesReturned, NULL)) {
        return false;
    }
    
	if (request.IsRunning == TRUE && request.MagicCode == (PVOID)0xDEADBEEF)
		return true;


    return false;
}

bool Driver::InitKernelOffsets() {
    INIT_OFFSETS request = { 0 };
    request.pMiGetPage                      = gMiGetPageOffset;
    request.pMiReservePtes                  = gMiReservePtesOffset;
    request.gMiSystemPartitionInformation   = gMiSystemPartitionOffset;
    request.gMiSystemPteInformation         = gMiSystemPteInfoOffset;
    request.pKeFlushSingleTb                = gKeFlushSingleTbOffset;
    request.pMiMakeValidPte                 = gMiMakeValidPteOffset;
    request.pMiReleasePtes                  = gMiReleasePtesOffset;


    /*std::cout << "1: 0x" << std::hex << gMiGetPageOffset << std::dec << "\n";
    std::cout << "2: 0x" << std::hex << gMiReservePtesOffset << std::dec << "\n";
    std::cout << "3: 0x" << std::hex << gMiSystemPartitionOffset << std::dec << "\n";
    std::cout << "4: 0x" << std::hex << gMiSystemPteInfoOffset << std::dec << "\n";
    std::cout << "5: 0x" << std::hex << gKeFlushSingleTbOffset << std::dec << "\n";
    std::cout << "6: 0x" << std::hex << gMiMakeValidPteOffset << std::dec << "\n";
    std::cout << "7: 0x" << std::hex << gMiReleasePtesOffset << std::dec << "\n";*/
    if (!request.pMiGetPage || !request.pMiReservePtes || !request.gMiSystemPartitionInformation) {
        return false;
    }

    DWORD BytesReturned = 0;
    if (!DeviceIoControl(gAcpiHandle, IOCTL_INIT_OFFSETS, &request, sizeof(request), &request, sizeof(request), &BytesReturned, NULL)) {
        return false;
    }



    return true;
}


