#pragma once

#include <Windows.h>
#include <iostream>
#include <stdint.h>
#include "skCrypt.h"

#define IOCTL_ALLOCATE_AND_EXPOSE			CTL_CODE(FILE_DEVICE_UNKNOWN, 0x693, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define IOCTL_GET_PROCESS_ID				CTL_CODE(FILE_DEVICE_UNKNOWN, 0x694, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define IOCTL_ALLOC_MEMORY  				CTL_CODE(FILE_DEVICE_UNKNOWN, 0x695, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define IOCTL_READ_PHYSICAL_MEMORY			CTL_CODE(FILE_DEVICE_UNKNOWN, 0x696, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define IOCTL_WRITE_PHYSICAL_MEMORY			CTL_CODE(FILE_DEVICE_UNKNOWN, 0x697, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define IOCTL_FREE_MEMORY			        CTL_CODE(FILE_DEVICE_UNKNOWN, 0x698, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define IOCTL_GET_PEB					    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x699, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define IOCTL_FIND_CODE_CAVE			    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x700, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define IOCTL_CHECK_IF_RUNNING			    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x701, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)
#define IOCTL_INIT_OFFSETS				    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x702, METHOD_BUFFERED, FILE_SPECIAL_ACCESS)


typedef struct _READ_PHYSICAL {
    DWORD ProcessID;
    PVOID AddressToRead;
    SIZE_T Size;
    PVOID Buffer;
}READ_PHYSICAL, * PREAD_PHYSICAL;

typedef struct _WRITE_PHYSICAL {
    DWORD ProcessID;
    PVOID AddressToWrite;
    PVOID SourceAddress;
    SIZE_T Size;
}WRITE_PHYSICAL, * PWRITE_PHYSICAL;

typedef struct _GET_PROCESS_ID {
    WCHAR ProcessName[260];
    HANDLE ProcessID;
}GET_PROCESS_ID, * PGET_PROCESS_ID;

typedef struct _ALLOC_AND_EXPOSE {
    DWORD TargetProcessID;
    PVOID OutAllocation;
    SIZE_T DllSize;
    DWORD LocalProcessID;
}ALLOCATE_AND_EXPOSE, * PALLOCATE_AND_EXPOSE;

inline HANDLE gAcpiHandle;
inline DWORD gProcessId;

typedef struct _REQUEST_ALLOC
{
    SIZE_T RegionSize;
    ULONG Protect;
    DWORD ProcessId;
} REQUEST_ALLOC, *PREQUEST_ALLOC;

typedef struct _REQUEST_FREE
{
    PVOID BaseAddress;
    DWORD ProcessId;
} REQUEST_FREE, *PREQUEST_FREE;

typedef struct _GET_PEB_CMD {
    ULONG pid;
    ULONG64 peb_address;
} GET_PEB_CMD, * PGET_PEB_CMD;

typedef struct _FIND_RWX_REGION {
    DWORD ProcessId;
    PVOID RWXRegions[10]; // Max 10 RWX regions, should be enough.
    SIZE_T RWXRegionSize[10];
}FIND_RWX_REGION, * PFIND_RWX_REGION;

typedef struct _CHECK_RUNNING_CMD {
    BOOLEAN IsRunning;
    PVOID MagicCode;
}CHECK_RUNNING_CMD, *PCHECK_RUNNING_CMD;

typedef struct _INITALIZE_OFFSETS {
    uintptr_t gMiSystemPteInformation;
    uintptr_t gMiSystemPartitionInformation;
    uintptr_t pMiReservePtes;
    uintptr_t pMiGetPage;
    uintptr_t pKeFlushSingleTb;
    uintptr_t pMiMakeValidPte;
    uintptr_t pMiReleasePtes;
}INIT_OFFSETS, *PINIT_OFFSETS;


extern uintptr_t gMiGetPageOffset;
extern uintptr_t gMiReservePtesOffset;
extern uintptr_t gMiSystemPteInfoOffset;
extern uintptr_t gMiSystemPartitionOffset;
extern uintptr_t gKeFlushSingleTbOffset;
extern uintptr_t gMiMakeValidPteOffset;
extern uintptr_t gMiReleasePtesOffset;
namespace Driver
{
    bool ReadPhysicalMemory(PVOID address, PVOID buffer, SIZE_T size);

    bool WritePhysicalMemory(PVOID address, PVOID buffer, SIZE_T Size);

    DWORD GetProcessIDByName(HANDLE DeviceHandle, const wchar_t* ProcessName);

    PVOID AllocateAndExpose(SIZE_T DllSize);

    PVOID AllocMemory(SIZE_T region_size, ULONG protect);

    bool FreeMemory(PVOID base_address);

	PVOID GetProcessPEB();

    bool FindRWXRegions(PVOID* RWXRegions, SIZE_T* RWXSizes);

    bool CheckIfRunning();

    bool InitKernelOffsets();
}