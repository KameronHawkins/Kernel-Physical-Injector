#pragma once
#include <ntddk.h>

typedef unsigned long       DWORD;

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
}WRITE_PHYSICAL, *PWRITE_PHYSICAL;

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
} CHECK_RUNNING_CMD, * PCHECK_RUNNING_CMD;

typedef struct _INITALIZE_OFFSETS {
    uintptr_t gMiSystemPteInformation;
    uintptr_t gMiSystemPartitionInformation;
    uintptr_t pMiReservePtes;
    uintptr_t pMiGetPage;
    uintptr_t pKeFlushSingleTb;
    uintptr_t pMiMakeValidPte;
    uintptr_t pMiReleasePtes;
}INIT_OFFSETS, * PINIT_OFFSETS;
