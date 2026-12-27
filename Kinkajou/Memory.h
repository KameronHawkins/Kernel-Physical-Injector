#pragma once
#include "ntapi.h"
#include <ntddk.h>
#include "ia32.h"

//https://ntdiff.github.io/
#define WINDOWS_1803 17134
#define WINDOWS_1809 17763
#define WINDOWS_1903 18362
#define WINDOWS_1909 18363
#define WINDOWS_2004 19041
#define WINDOWS_20H2 19569
#define WINDOWS_21H1 20180
#define WINDOWS_24H2 26100

#define RELATIVE_ADDR(addr, size) ((PVOID)((PBYTE)(addr) + *(PINT)((PBYTE)(addr) + ((size) - (INT)sizeof(INT))) + (size)))
#define RELATIVE_ADDR_CUSTOM(addr, offset, size) \
    ((PVOID)((PUCHAR)(addr) + *(PLONG)((PUCHAR)(addr) + (offset)) + (size)))

typedef _MMPTE* (__fastcall* MiReservePtes_t)(uintptr_t gSystemPteInfo, unsigned int PageCount);
typedef UINT32(__fastcall* MiGetPage_t)(__int64 MiSystemPartition, __int32 PageColor, __int64 Unknown);
typedef _MMPTE* (__fastcall* MiMakeValidPte_t)(_MMPTE* Pte, uintptr_t unknown, ULONG ProtectionMask);
typedef __int64(__fastcall* KeFlushSingleTb_t)(unsigned __int64 a1, unsigned int a2, unsigned int a3);
typedef char(__fastcall* MiReleasePtes_t)(uintptr_t SystemPteInfo, _MMPTE* Pte, unsigned int PageCount);
extern MiReservePtes_t MiReservePtes;
extern MiGetPage_t MiGetPage;
extern MiMakeValidPte_t MiMakeValidPte;
extern MiReleasePtes_t MiReleasePtes;
extern uintptr_t gMiSystemPteInformation;
extern uintptr_t gMiSystemPartition;
extern KeFlushSingleTb_t KeFlushSingleTb;
extern _MMPTE* gDllPte;
extern unsigned int gDllPageCount;

typedef struct _MDL_INFORMATION {
	MDL* mdl;
	uintptr_t va;
}MDL_INFORMATION, * PMDL_INFORMATION;

struct PAGE_INFORMATION
{
	PML4E_64* PML4E;
	PDPTE_64* PDPTE;
	PDE_64* PDE;
	PTE_64* PTE;
};


namespace Memory {

	namespace Physical {
		ULONG GetDirTableOffset();

		ULONG_PTR GetProcessCR3(PEPROCESS Process);

		PHYSICAL_ADDRESS TranslateVirtualToPhysical(uintptr_t VirtualAddress, uintptr_t cr3);

		NTSTATUS ReadPhysicalAddress(PVOID TargetAddress, PVOID lpBuffer, SIZE_T Size, SIZE_T* BytesRead);

		NTSTATUS ReadProcessMemoryPhysical(HANDLE ProcessID, PVOID Address, PVOID AllocatedBuffer, SIZE_T Size, SIZE_T* ReadBytes);

		NTSTATUS WritePhysicalAddress(PVOID TargetAddress, PVOID Buffer, SIZE_T Size, SIZE_T* BytesWritten);

		NTSTATUS WriteProcessMemoryPhysical(HANDLE ProcessID, PVOID AddressToWrite, PVOID SourceAddress, SIZE_T Size, SIZE_T* BytesWritten);

		PAGE_INFORMATION GetAllPages(PVOID VirtualAddress, CR3 Cr3);

		NTSTATUS GetPTE(PVOID Address, PTE_64** pOutPTE);

		PTE_64* GetPteForAddress(void* Address);

		uintptr_t AllocateIndependentPages(SIZE_T NumberOfBytes, ULONG Node);

		NTSTATUS FreePteMemory(_MMPTE* PTE, unsigned int PageCount);

	};

	namespace Process {
		HANDLE GetProcessIDByName(WCHAR* ProcessName);

		NTSTATUS AllocateAndExposeMemory(HANDLE TargetProcessID, SIZE_T DllSize, PVOID* AddressAllocation, HANDLE LocalProcessID);

		NTSTATUS FindRwxRegions(HANDLE ProcessID, PVOID* Regions, SIZE_T* RegionSizes);
	};


	namespace Kernel {
		PIMAGE_SECTION_HEADER GetDiscardableSectionHeader(PDRIVER_OBJECT DriverObject);

		PVOID GetDiscardableSectionAddress(PDRIVER_OBJECT DriverObject, PIMAGE_SECTION_HEADER SectionHeader);

		uintptr_t GetKernelModule(const char* name);

		BOOLEAN CheckMask(PCHAR Base, PCHAR Pattern, PCHAR Mask);

		PVOID FindPattern(PCHAR Base, unsigned long Length, PCHAR Pattern, PCHAR Mask);

		PVOID FindPatternImage(PCHAR Base, PCHAR Pattern, PCHAR Mask);

	};


};