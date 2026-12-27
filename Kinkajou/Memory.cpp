#include "Memory.h"
#include <intrin.h>
#include <minwindef.h>




static const UINT64 PMASK = 0xFFFFFFFFFFF000;

#define size_align(Size) ((Size + 0xFFF) & 0xFFFFFFFFFFFFF000)
MiReservePtes_t MiReservePtes = NULL;
MiGetPage_t MiGetPage = NULL;
KeFlushSingleTb_t KeFlushSingleTb = NULL;
uintptr_t gMiSystemPteInformation = NULL;
uintptr_t gMiSystemPartition = NULL;
MiMakeValidPte_t MiMakeValidPte = NULL;
MiReleasePtes_t MiReleasePtes = NULL;
_MMPTE* gDllPte = nullptr;
unsigned int gDllPageCount = -1;

#define BYTES_TO_PAGES(bytes) (((bytes) + PAGE_SIZE - 1) >> PAGE_SHIFT)
#define to_lower_c(Char) ((Char >= (char*)'A' && Char <= (char*)'Z') ? (Char + 32) : Char)


namespace crt
{
	template <typename t>
	__forceinline int strlen(t str) {
		if (!str)
		{
			return 0;
		}

		t buffer = str;

		while (*buffer)
		{
			*buffer++;
		}

		return (int)(buffer - str);
	}

	bool strcmp(const char* src, const char* dst)
	{
		if (!src || !dst)
		{
			return true;
		}

		const auto src_sz = crt::strlen(src);
		const auto dst_sz = crt::strlen(dst);

		if (src_sz != dst_sz)
		{
			return true;
		}

		for (int i = 0; i < src_sz; i++)
		{
			if (src[i] != dst[i])
			{
				return true;
			}
		}

		return false;
	}
}

PVOID GetSystemInformation(SYSTEM_INFORMATION_CLASS information_class)
{
	unsigned long size = 32;
	char buffer[32];

	ZwQuerySystemInformation(information_class, buffer, size, &size);

	void* info = ExAllocatePoolZero(NonPagedPool, size, 7265746172);

	if (!info)
		return nullptr;

	if (!NT_SUCCESS(ZwQuerySystemInformation(information_class, info, size, &size)))
	{
		ExFreePool(info);
		return nullptr;
	}

	return info;
}

ULONG Memory::Physical::GetDirTableOffset() {
	RTL_OSVERSIONINFOW ver = { 0 };
	RtlGetVersion(&ver);

	switch (ver.dwBuildNumber)
	{
	case WINDOWS_1803:
		return 0x0278;
		break;
	case WINDOWS_1809:
		return 0x0278;
		break;
	case WINDOWS_1903:
		return 0x0280;
		break;
	case WINDOWS_1909:
		return 0x0280;
		break;
	case WINDOWS_2004:
		return 0x0388;
		break;
	case WINDOWS_20H2:
		return 0x0388;
		break;
	case WINDOWS_21H1:
		return 0x0388;
		break;
	case WINDOWS_24H2:
		return 0x158;
	default:
		return 0x0388;
	}

}

ULONG_PTR Memory::Physical::GetProcessCR3(PEPROCESS Process) {
	ULONG_PTR ProcDirBase = *(PULONG_PTR)((PUCHAR)Process + 0x28); //dirbase x64, 32bit is 0x18

	if (ProcDirBase == NULL) {
		ULONG UserDirOffset = GetDirTableOffset();
		ULONG_PTR ProcessDirBase = *(PULONG_PTR)((PUCHAR)Process + UserDirOffset);
		return ProcessDirBase;
	}
	return ProcDirBase;

}

PHYSICAL_ADDRESS Memory::Physical::TranslateVirtualToPhysical(uintptr_t virtualAddress, uintptr_t cr3) {
	uintptr_t directoryTableBase = cr3 & ~0xF;  // Mask off flags in CR3

	UINT64 pageOffset = virtualAddress & (PAGE_SIZE - 1);  // The offset within the page
	UINT64 pteIndex = (virtualAddress >> 12) & 0x1FF;     // Page Table Entry index
	UINT64 ptIndex = (virtualAddress >> 21) & 0x1FF;      // Page Directory index
	UINT64 pdIndex = (virtualAddress >> 30) & 0x1FF;      // Page Directory Pointer index
	UINT64 pdpeIndex = (virtualAddress >> 39) & 0x1FF;    // PML4E index

	SIZE_T bytesRead;
	UINT64 pdpe = 0;

	ReadPhysicalAddress((PVOID)(directoryTableBase + 8 * pdpeIndex), &pdpe, sizeof(pdpe), &bytesRead);
	if (!(pdpe & 1)) {
		return PHYSICAL_ADDRESS{};
	}

	pdpe &= PMASK;  // Mask off flags to get the address
	UINT64 pde = 0;

	ReadPhysicalAddress((PVOID)(pdpe + 8 * pdIndex), &pde, sizeof(pde), &bytesRead);
	if (!(pde & 1)) {
		return PHYSICAL_ADDRESS{};
	}



	if (pde & 0x80) {  // If it's a large page
		PHYSICAL_ADDRESS physAddr{};
		physAddr.QuadPart = (pde & PMASK) + (virtualAddress & ~((1ULL << 30) - 1));
		return physAddr;
	}

	pde &= PMASK;  // Mask off flags to get the address
	UINT64 pteAddr = 0;

	ReadPhysicalAddress((PVOID)(pde + 8 * ptIndex), &pteAddr, sizeof(pteAddr), &bytesRead);
	if (!(pteAddr & 1)) {
		return PHYSICAL_ADDRESS{};
	}

	if (pteAddr & 0x80) {  // If it's a large page
		PHYSICAL_ADDRESS physAddr{};
		physAddr.QuadPart = (pteAddr & PMASK) + (virtualAddress & ~((1ULL << 21) - 1));
		return physAddr;
	}

	pteAddr &= PMASK;  // Mask off flags to get the address


	ReadPhysicalAddress((PVOID)(pteAddr + 8 * pteIndex), &virtualAddress, sizeof(virtualAddress), &bytesRead);
	virtualAddress &= PMASK;  // Mask off flags to get the address


	if (!virtualAddress) {
		return PHYSICAL_ADDRESS{};
	}

	PHYSICAL_ADDRESS physAddr{};
	physAddr.QuadPart = virtualAddress + pageOffset;

	return physAddr;
}

NTSTATUS Memory::Physical::ReadPhysicalAddress(PVOID TargetAddress, PVOID lpBuffer, SIZE_T Size, SIZE_T* BytesRead) {
	MM_COPY_ADDRESS AddrToRead = { 0 };
	AddrToRead.PhysicalAddress.QuadPart = (LONGLONG)TargetAddress;
	return MmCopyMemory(lpBuffer, AddrToRead, Size, MM_COPY_MEMORY_PHYSICAL, BytesRead);
}

NTSTATUS Memory::Physical::ReadProcessMemoryPhysical(HANDLE ProcessID, PVOID Address, PVOID AllocatedBuffer, SIZE_T Size, SIZE_T* ReadBytes) {
	if (ProcessID == 0)
		return STATUS_UNSUCCESSFUL;

	PEPROCESS Process = NULL;
	PsLookupProcessByProcessId(ProcessID, &Process);

	if (!Process)
		return STATUS_UNSUCCESSFUL;


	ULONG_PTR process_dirbase = GetProcessCR3(Process);


	SIZE_T CurOffset = 0;
	SIZE_T TotalSize = Size;

	while (TotalSize) {

		PHYSICAL_ADDRESS CurPhysAddr = TranslateVirtualToPhysical((ULONG64)Address + CurOffset, process_dirbase);
		if (!CurPhysAddr.QuadPart) {
			return STATUS_UNSUCCESSFUL;
		}


		ULONG64 ReadSize = min(PAGE_SIZE - (CurPhysAddr.QuadPart & 0xFFF), TotalSize);

		SIZE_T BytesRead = 0;
		NTSTATUS readstatus = ReadPhysicalAddress((void*)CurPhysAddr.QuadPart, (PVOID)((ULONG64)AllocatedBuffer + CurOffset), ReadSize, &BytesRead);

		if (readstatus != STATUS_SUCCESS) {
			break;
		}

		TotalSize -= BytesRead;
		CurOffset += BytesRead;


		if (BytesRead == 0) {
			break;
		}
	}

	*ReadBytes = CurOffset;

	return STATUS_SUCCESS;
}

NTSTATUS Memory::Physical::WritePhysicalAddress(PVOID TargetAddress, PVOID Buffer, SIZE_T Size, SIZE_T* BytesWritten) {
	if (!TargetAddress)
		return STATUS_UNSUCCESSFUL;

	PHYSICAL_ADDRESS AddrToWrite = { 0 };
	AddrToWrite.QuadPart = (LONGLONG)TargetAddress;

	PVOID pmapped_mem = MmMapIoSpaceEx(AddrToWrite, Size, PAGE_READWRITE);

	if (!pmapped_mem)
		return STATUS_UNSUCCESSFUL;

	memcpy(pmapped_mem, Buffer, Size);

	*BytesWritten = Size;
	MmUnmapIoSpace(pmapped_mem, Size);
	return STATUS_SUCCESS;
}

NTSTATUS Memory::Physical::WriteProcessMemoryPhysical(HANDLE ProcessID, PVOID AddressToWrite, PVOID SourceAddress, SIZE_T Size, SIZE_T* BytesWritten) {
	if (ProcessID == 0)
		return STATUS_UNSUCCESSFUL;

	PEPROCESS Process = NULL;
	PsLookupProcessByProcessId(ProcessID, &Process);

	if (!Process)
		return STATUS_UNSUCCESSFUL;

	ULONG_PTR process_dirbase = GetProcessCR3(Process);
	if (!process_dirbase)
		return STATUS_UNSUCCESSFUL;


	SIZE_T CurOffset = 0;
	SIZE_T TotalSize = Size;

	while (TotalSize)
	{
		PHYSICAL_ADDRESS CurPhysAddr = TranslateVirtualToPhysical((ULONG64)AddressToWrite + CurOffset, process_dirbase);
		if (!CurPhysAddr.QuadPart)
		{
			return STATUS_UNSUCCESSFUL;
		}
		ULONG64 WriteSize = min(PAGE_SIZE - (CurPhysAddr.QuadPart & 0xFFF), TotalSize);
		SIZE_T BytesWritten = 0;


		auto writeStatus = WritePhysicalAddress((void*)CurPhysAddr.QuadPart, (PVOID)((ULONG64)SourceAddress + CurOffset), WriteSize, &BytesWritten);

		if (writeStatus != STATUS_SUCCESS) {
			break;
		}


		if (BytesWritten == 0)
			break;


		TotalSize -= BytesWritten;
		CurOffset += BytesWritten;
	}

	*BytesWritten = CurOffset;
	return STATUS_SUCCESS;

}

PAGE_INFORMATION Memory::Physical::GetAllPages(PVOID VirtualAddress, CR3 Cr3) {
	ADDRESS_TRANSLATION_HELPER helper;
	UINT32 level;
	PML4E_64* pml4, * pml4e;
	PDPTE_64* pdpt, * pdpte;
	PDE_64* pd, * pde;
	PTE_64* pt, * pte;

	PAGE_INFORMATION info;

	helper.AsUInt64 = (uintptr_t)VirtualAddress;

	PHYSICAL_ADDRESS pa;

	pa.QuadPart = Cr3.AddressOfPageDirectory << PAGE_SHIFT;

	pml4 = (PML4E_64*)MmGetVirtualForPhysical(pa);

	pml4e = &pml4[helper.AsIndex.Pml4];

	info.PML4E = pml4e;

	if (pml4e->Present == FALSE)
	{
		info.PTE = nullptr;
		info.PDE = nullptr;
		info.PDPTE = nullptr;

		goto end;
	}

	pa.QuadPart = pml4e->PageFrameNumber << PAGE_SHIFT;

	pdpt = (PDPTE_64*)MmGetVirtualForPhysical(pa);

	pdpte = &pdpt[helper.AsIndex.Pdpt];

	info.PDPTE = pdpte;

	if ((pdpte->Present == FALSE) || (pdpte->LargePage != FALSE))
	{
		info.PTE = nullptr;
		info.PDE = nullptr;

		goto end;
	}

	pa.QuadPart = pdpte->PageFrameNumber << PAGE_SHIFT;

	pd = (PDE_64*)MmGetVirtualForPhysical(pa);

	pde = &pd[helper.AsIndex.Pd];

	info.PDE = pde;

	if ((pde->Present == FALSE) || (pde->LargePage != FALSE))
	{
		info.PTE = nullptr;

		goto end;
	}

	pa.QuadPart = pde->PageFrameNumber << PAGE_SHIFT;

	pt = (PTE_64*)MmGetVirtualForPhysical(pa);

	pte = &pt[helper.AsIndex.Pt];

	info.PTE = pte;

	return info;

end:
	return info;
}

NTSTATUS Memory::Physical::GetPTE(PVOID Address, PTE_64** pOutPTE) {
	CR3 HostCR3{};
	HostCR3.Flags = __readcr3();
	ADDRESS_TRANSLATION_HELPER Helper;
	UINT32 level;
	PT_ENTRY_64* finalEntry;
	PML4E_64* pml4;
	PML4E_64* pml4e;
	PDPTE_64* pdpt;
	PDPTE_64* pdpte;
	PDE_64* pd;
	PDE_64* pde;
	PTE_64* pt;
	PTE_64* pte;

	Helper.AsUInt64 = (UINT64)Address;

	PHYSICAL_ADDRESS    addr;

	addr.QuadPart = HostCR3.AddressOfPageDirectory << PAGE_SHIFT;

	pml4 = (PML4E_64*)MmGetVirtualForPhysical(addr);

	pml4e = &pml4[Helper.AsIndex.Pml4];

	if (pml4e->Present == FALSE)
	{
		finalEntry = (PT_ENTRY_64*)pml4e;
		goto Exit;
	}

	addr.QuadPart = pml4e->PageFrameNumber << PAGE_SHIFT;

	pdpt = (PDPTE_64*)MmGetVirtualForPhysical(addr);

	pdpte = &pdpt[Helper.AsIndex.Pdpt];

	if ((pdpte->Present == FALSE) || (pdpte->LargePage != FALSE))
	{
		finalEntry = (PT_ENTRY_64*)pdpte;
		goto Exit;
	}

	addr.QuadPart = pdpte->PageFrameNumber << PAGE_SHIFT;

	pd = (PDE_64*)MmGetVirtualForPhysical(addr);

	pde = &pd[Helper.AsIndex.Pd];

	if ((pde->Present == FALSE) || (pde->LargePage != FALSE))
	{
		finalEntry = (PT_ENTRY_64*)pde;
		goto Exit;
	}

	addr.QuadPart = pde->PageFrameNumber << PAGE_SHIFT;

	pt = (PTE_64*)MmGetVirtualForPhysical(addr);

	pte = &pt[Helper.AsIndex.Pt];
	*pOutPTE = pte;


Exit:
	return FALSE;
}

PTE_64* Memory::Physical::GetPteForAddress(void* Address) {
	PTE_64* Pte = nullptr;
	GetPTE(Address, &Pte);
	return Pte;
}

#define PTE_BASE 0xFFFFF68000000000U
#define MiGetVirtualAddressMappedByPte(PteAddress) (PVOID)((LONG_PTR)(((LONG_PTR)(PteAddress) - (ULONG_PTR)(PTE_BASE)) << 25L) >> 16)
#define PFN_TO_PAGE(pfn) (pfn << PAGE_SHIFT)
uintptr_t Memory::Physical::AllocateIndependentPages(SIZE_T NumberOfBytes, ULONG Node) {
	if (!MiReservePtes || !MiGetPage || !KeFlushSingleTb || !gMiSystemPteInformation || !gMiSystemPartition || !MiReleasePtes) {
		return uintptr_t();
	}

	int PageCount = BYTES_TO_PAGES(NumberOfBytes);

	gDllPageCount = PageCount;

	_MMPTE* PTE = MiReservePtes(gMiSystemPteInformation, PageCount);

	gDllPte = PTE;

	if (!PTE) {
		return uintptr_t();
	}

	uintptr_t VirtualAddress = (uintptr_t)MiGetVirtualAddressMappedByPte(PTE);
	_MMPTE* new_pte = MiMakeValidPte(PTE, 0, 0xA0000004); // PTE*, frame, protection mask (4 is READWRITE)

	for (size_t i = 0; i < PageCount; i++) {
		NewTry:
		auto PFN = MiGetPage(gMiSystemPartition, 0ull, 8ull);
		if (PFN == -1) goto NewTry;
		ULONG64 PfnSize = 0x1000; PfnSize = PfnSize >> 12;
		PTE_64* RealPTE = (PTE_64*)PTE;
		RealPTE->Present = 1;
		RealPTE->Supervisor = 1;
		RealPTE->Write = 1;
		RealPTE->Write1 = 1;
		RealPTE->ExecuteDisable = 0;
		RealPTE->PageFrameNumber = PFN;
		++PTE;
	}

	RtlZeroMemory((PVOID)VirtualAddress, NumberOfBytes);
	return VirtualAddress;
}

NTSTATUS Memory::Physical::FreePteMemory(_MMPTE* PTE, unsigned int PageCount) {
	if (!MiReleasePtes || PageCount == -1)
		return STATUS_UNSUCCESSFUL;

	MiReleasePtes(gMiSystemPteInformation, PTE, PageCount);
	return STATUS_SUCCESS;
}

HANDLE Memory::Process::GetProcessIDByName(WCHAR* ProcessName) {
	UNICODE_STRING uProcessName{ 0 };

	if (ProcessName == NULL || wcslen(ProcessName) == 0) {
		return NULL;
	}

	RtlInitUnicodeString(&uProcessName, ProcessName);

	ULONG Size = 0;
	NTSTATUS Status = ZwQuerySystemInformation(SystemProcessInformation, NULL, 0, &Size);

	if (Status != STATUS_INFO_LENGTH_MISMATCH)
		return NULL;

	PSYSTEM_PROCESS_INFORMATION SysProcInfoPool = (PSYSTEM_PROCESS_INFORMATION)ExAllocatePool(NonPagedPool, Size);
	if (!SysProcInfoPool)
		return NULL;

	Status = ZwQuerySystemInformation(SystemProcessInformation, SysProcInfoPool, Size, NULL);
	if (!NT_SUCCESS(Status)) {
		ExFreePool(SysProcInfoPool);
		return NULL;
	}

	PSYSTEM_PROCESS_INFORMATION SysProcInfo = SysProcInfoPool;
	while (SysProcInfo) {
		if (!RtlCompareUnicodeString(&uProcessName, &SysProcInfo->ImageName, TRUE)) {
			HANDLE ProcessID = SysProcInfo->UniqueProcessId;
			ExFreePool(SysProcInfoPool);
			return ProcessID;
		}

		if (SysProcInfo->NextEntryOffset == 0)
			break;

		SysProcInfo = (PSYSTEM_PROCESS_INFORMATION)((char*)SysProcInfo + SysProcInfo->NextEntryOffset);
	}

	ExFreePool(SysProcInfoPool);
	return NULL;
}

NTSTATUS Memory::Process::AllocateAndExposeMemory(HANDLE TargetProcessID, SIZE_T DllSize, PVOID* AddressAllocation, HANDLE LocalProcessID) {

	uintptr_t DllBase = Memory::Physical::AllocateIndependentPages(DllSize, -1);

	if (!DllBase) {
		*AddressAllocation = (PVOID)DllBase;
		return STATUS_UNSUCCESSFUL;
	}

	PEPROCESS targetProcess = nullptr;
	if (!NT_SUCCESS(PsLookupProcessByProcessId(TargetProcessID, &targetProcess)) || !targetProcess) {
		return STATUS_UNSUCCESSFUL;
	}

	KeAttachProcess(targetProcess);
	CR3 cr3{};
	cr3.Flags = __readcr3();
	for (uintptr_t addr = DllBase; addr < DllBase + DllSize; addr += PAGE_SIZE)
	{
		auto pageInfo = Memory::Physical::GetAllPages(reinterpret_cast<PVOID>(addr), cr3);
		if (pageInfo.PML4E) {
			pageInfo.PML4E->Supervisor = 1;
			pageInfo.PML4E->ExecuteDisable = 0;
		}

		if (pageInfo.PDPTE) { 
			pageInfo.PDPTE->ExecuteDisable = 0;
			pageInfo.PDPTE->Supervisor = 1; 
		}
		if (pageInfo.PDE) {
			pageInfo.PDE->ExecuteDisable = 0;
			pageInfo.PDE->Supervisor = 1;
		}
		if (pageInfo.PTE) {
			pageInfo.PTE->ExecuteDisable = 0;
			pageInfo.PTE->Supervisor = 1;
			pageInfo.PTE->Write = 1;
			pageInfo.PTE->Write1 = 1;
		}

		KeFlushSingleTb(addr, 0, 1);
	}
	KeInvalidateAllCaches();
	KeFlushEntireTb();
	KeDetachProcess();


	PEPROCESS LocalProcess;
	PsLookupProcessByProcessId(LocalProcessID, &LocalProcess);

	KeAttachProcess(LocalProcess);
	CR3 Localcr3{};
	Localcr3.Flags = __readcr3();
	for (uintptr_t addr = DllBase; addr < DllBase + DllSize; addr += PAGE_SIZE)
	{
		auto pageInfo = Memory::Physical::GetAllPages(reinterpret_cast<PVOID>(addr), Localcr3);
		if (pageInfo.PML4E) {
			pageInfo.PML4E->Supervisor = 1;
			pageInfo.PML4E->ExecuteDisable = 0;
		}

		if (pageInfo.PDPTE) {
			pageInfo.PDPTE->ExecuteDisable = 0;
			pageInfo.PDPTE->Supervisor = 1;
		}
		if (pageInfo.PDE) {
			pageInfo.PDE->ExecuteDisable = 0;
			pageInfo.PDE->Supervisor = 1;
		}
		if (pageInfo.PTE) {
			pageInfo.PTE->ExecuteDisable = 0;
			pageInfo.PTE->Supervisor = 1;
			pageInfo.PTE->Write = 1;
			pageInfo.PTE->Write1 = 1;
		}

		
		KeFlushSingleTb(addr, 0, 1);
	}
	KeInvalidateAllCaches();
	KeFlushEntireTb();
	KeDetachProcess();
	KeInvalidateAllCaches();
	KeFlushEntireTb();


	

	*AddressAllocation = (PVOID)DllBase;
	return STATUS_SUCCESS;
}

NTSTATUS Memory::Process::FindRwxRegions(HANDLE ProcessID, PVOID* Regions, SIZE_T* RegionSizes) {
	PEPROCESS Process = nullptr;
	PsLookupProcessByProcessId(ProcessID, &Process);
	if (!Process) {
		return STATUS_UNSUCCESSFUL;
	}

	KAPC_STATE State{ 0 };
	KeStackAttachProcess(Process, &State);

	PVOID BaseAddress{ NULL };
	MEMORY_BASIC_INFORMATION MemInfo{ 0 };
	PVOID CodeCaveAddress = nullptr;

	int RegionsFound = 0;
	while (NT_SUCCESS(ZwQueryVirtualMemory(NtCurrentProcess(), BaseAddress, MemoryBasicInformation, &MemInfo, sizeof(MemInfo), NULL))) {
		if (MemInfo.BaseAddress == NULL) {
			BaseAddress = (PVOID)((ULONG_PTR)MemInfo.BaseAddress + MemInfo.RegionSize);
			continue;
		}

		if ((MemInfo.Protect & PAGE_EXECUTE_READWRITE) == PAGE_EXECUTE_READWRITE) {
			if (RegionsFound >= 10) {
				break;
			}
			Regions[RegionsFound] = MemInfo.BaseAddress;
			RegionSizes[RegionsFound] = MemInfo.RegionSize;
			RegionsFound++;
		}

		BaseAddress = (PVOID)((ULONG_PTR)MemInfo.BaseAddress + MemInfo.RegionSize);
	}

	KeUnstackDetachProcess(&State);
	ObDereferenceObject(Process);

	return STATUS_SUCCESS;
}

PIMAGE_SECTION_HEADER Memory::Kernel::GetDiscardableSectionHeader(PDRIVER_OBJECT DriverObject) {
	const auto Headers = RtlImageNtHeader(DriverObject->DriverStart);
	const auto FirstSection = IMAGE_FIRST_SECTION(Headers);

	for (PIMAGE_SECTION_HEADER Section = FirstSection; Section < FirstSection + Headers->FileHeader.NumberOfSections; Section++) {
		if ((Section->Characteristics & IMAGE_SCN_MEM_DISCARDABLE) &&
			(Section->Misc.VirtualSize > 0) &&
			(Section->Misc.VirtualSize <= PAGE_SIZE)) {
			return Section;
		}
	}

	return nullptr;
}

PVOID Memory::Kernel::GetDiscardableSectionAddress(PDRIVER_OBJECT DriverObject, PIMAGE_SECTION_HEADER SectionHeader) {
	return reinterpret_cast<PVOID>(reinterpret_cast<uintptr_t>(DriverObject->DriverStart) + SectionHeader->VirtualAddress);
}

uintptr_t Memory::Kernel::GetKernelModule(const char* name) {
	const auto to_lower = [](char* string) -> const char*
		{
			for (char* pointer = string; *pointer != '\0'; ++pointer)
			{
				*pointer = (char)(short)tolower(*pointer);
			}

			return string;
		};

	const PRTL_PROCESS_MODULES info = (PRTL_PROCESS_MODULES)GetSystemInformation(SystemModuleInformation);

	if (!info)
		return NULL;

	for (size_t i = 0; i < info->NumberOfModules; ++i)
	{
		const auto& mod = info->Modules[i];



		if (crt::strcmp(to_lower_c((char*)mod.FullPathName + mod.OffsetToFileName), name) == 0)
		{

			const void* address = mod.ImageBase;
			ExFreePool(info);
			return (uintptr_t)address;
		}
	}

	ExFreePool(info);
	return NULL;
}

BOOLEAN Memory::Kernel::CheckMask(PCHAR Base, PCHAR Pattern, PCHAR Mask) {
	for (; *Mask; ++Base, ++Pattern, ++Mask) {
		if (*Mask == 'x' && *Base != *Pattern) {
			return FALSE;
		}
	}
	return TRUE;
}

PVOID Memory::Kernel::FindPattern(PCHAR Base, unsigned long Length, PCHAR Pattern, PCHAR Mask) {
	auto checkMask = [](PBYTE buffer, LPCSTR pattern, LPCSTR mask) -> BOOL
		{
			for (auto x = buffer; *mask; pattern++, mask++, x++) {
				auto addr = *(BYTE*)(pattern);
				if (addr != *x && *mask != '?')
					return FALSE;
			}

			return TRUE;
		};

	for (auto x = 0; x < Length - strlen(Mask); x++) {

		auto addr = (PBYTE)Base + x;
		if (checkMask(addr, Pattern, Mask))
			return addr;
	}

	return NULL;
}

PVOID Memory::Kernel::FindPatternImage(PCHAR Base, PCHAR Pattern, PCHAR Mask) {
	PVOID Match = 0;

	PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
	PIMAGE_SECTION_HEADER Sections = IMAGE_FIRST_SECTION(Headers);
	for (DWORD i = 0; i < Headers->FileHeader.NumberOfSections; ++i) {
		PIMAGE_SECTION_HEADER Section = &Sections[i];
		if (!memcmp(Section->Name, "PAGE", 4) || !memcmp(Section->Name, ".text", 5)) {
			Match = FindPattern(Base + Section->VirtualAddress, Section->Misc.VirtualSize, Pattern, Mask);
			if (Match) {
				break;
			}
		}
	}

	return Match;
}
