#include <iostream>

#include "Driver.h"
#include "Util.h"
#include <map>
#include <filesystem>

BYTE RemoteCallDllMain[92] =
{
	0x48, 0x83, 0xEC, 0x38, 0x48, 0xB8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x48, 0x89, 0x44, 0x24, 0x20, 0x48, 0x8B, 0x44, 0x24,
	0x20, 0x83, 0x38, 0x00, 0x75, 0x39, 0x48, 0x8B, 0x44, 0x24, 0x20, 0xC7, 0x00, 0x01, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x44, 0x24, 0x20, 0x48,
	0x8B, 0x40, 0x08, 0x48, 0x89, 0x44, 0x24, 0x28, 0x45, 0x33, 0xC0, 0xBA, 0x01, 0x00, 0x00, 0x00, 0x48, 0x8B, 0x44, 0x24, 0x20, 0x48, 0x8B,
	0x48, 0x10, 0xFF, 0x54, 0x24, 0x28, 0x48, 0x8B, 0x44, 0x24, 0x20, 0xC7, 0x00, 0x02, 0x00, 0x00, 0x00, 0x48, 0x83, 0xC4, 0x38, 0xC3, 0xCC
}; DWORD shell_data_offset = 0x6;

typedef struct _MAIN_STRUCT
{
	INT Status;
	uintptr_t FnDllMain;
	HINSTANCE DllBase;
} MAIN_STRUCT, * PMAIN_STRUCT;

struct EnumWindowsData {
	DWORD processId;
	HWND hwnd;
	DWORD threadID;
};

PVOID GetRemoteModuleBase(PVOID PebBase, const wchar_t* targetModuleName)
{
	PEB64 peb{};
	if (!Driver::ReadPhysicalMemory(PebBase, &peb, sizeof(peb)))
		return nullptr;

	PEB_LDR_DATA ldr{};
	if (!Driver::ReadPhysicalMemory((PVOID)peb.Ldr, &ldr, sizeof(ldr)))
		return nullptr;

	PVOID listHead = ldr.InLoadOrderModuleList.Flink;
	PVOID currentEntry = listHead;
	while (currentEntry)
	{
		LDR_DATA_TABLE_ENTRY entry{};
		if (!Driver::ReadPhysicalMemory(currentEntry, &entry, sizeof(entry)))
			break;

		wchar_t moduleName[260]{};
		if (!Driver::ReadPhysicalMemory(entry.BaseDllName.Buffer, moduleName, entry.BaseDllName.Length))
			break;

		if (_wcsicmp(moduleName, targetModuleName) == 0) {
			return entry.DllBase;
		}

		// End of list
		if (entry.InLoadOrderLinks.Flink == listHead || entry.InLoadOrderLinks.Flink == nullptr)
			break;

		currentEntry = entry.InLoadOrderLinks.Flink;
	}

	return nullptr;
}

PVOID FindCodeCaveInRegion(PVOID BaseAddress, SIZE_T RegionSize, SIZE_T CaveSize) {
	PVOID Buffer = VirtualAlloc(NULL, RegionSize, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
	if (!Buffer) {
		return nullptr;
	}
	memset(Buffer, 0, RegionSize);

	if (!Driver::ReadPhysicalMemory(BaseAddress, Buffer, RegionSize)) {
		VirtualFree(Buffer, 0, MEM_RELEASE);
		return nullptr;
	}

	PBYTE CurrentAddress = reinterpret_cast<PBYTE>(Buffer);
	PBYTE EndAddress = CurrentAddress + RegionSize - CaveSize;

	while (CurrentAddress <= EndAddress) {
		bool isCave = true;

		for (SIZE_T i = 0; i < CaveSize; i++) {
			if (CurrentAddress[i] != 0x00 && CurrentAddress[i] != 0x90 && CurrentAddress[i] != 0xCC) {  // Check for NOP or NULL or CC
				isCave = false;
				break;
			}
		}

		if (isCave) {
			PVOID CodeCaveAddress = (PVOID)((ULONG_PTR)BaseAddress + (CurrentAddress - reinterpret_cast<PBYTE>(Buffer)));
			VirtualFree(Buffer, 0, MEM_RELEASE);
			return CodeCaveAddress;
		}

		CurrentAddress++;
	}

	VirtualFree(Buffer, 0, MEM_RELEASE);
	return nullptr;

}

void CustomWriteMemory(PVOID Dst, PVOID Src, SIZE_T Size) {
	memcpy(Dst, Src, Size);
}

BOOL CALLBACK EnumWindowsCallback(HWND hWnd, LPARAM lParam) {
	EnumWindowsData* data = reinterpret_cast<EnumWindowsData*>(lParam);
	DWORD windowProcessId = 0;
	data->threadID = GetWindowThreadProcessId(hWnd, &windowProcessId);

	if (windowProcessId == data->processId) {
		data->hwnd = hWnd;
		return FALSE; 
	}
	return TRUE; 
}

HWND GetHwndFromProcessId(DWORD processId, DWORD* ThreadID) {
	EnumWindowsData data = { processId, nullptr };
	EnumWindows(EnumWindowsCallback, reinterpret_cast<LPARAM>(&data));
	*ThreadID = data.threadID; 
	return data.hwnd;
}

PVOID rva_va(uintptr_t rva, PIMAGE_NT_HEADERS nt_head, PVOID local_image)
{
	PIMAGE_SECTION_HEADER p_first_sect = IMAGE_FIRST_SECTION(nt_head);
	for (PIMAGE_SECTION_HEADER p_section = p_first_sect; p_section < p_first_sect + nt_head->FileHeader.NumberOfSections; p_section++)
		if (rva >= p_section->VirtualAddress && rva < p_section->VirtualAddress + p_section->Misc.VirtualSize)
			return (PUCHAR)local_image + p_section->PointerToRawData + (rva - p_section->VirtualAddress);

	return NULL;
}

uintptr_t resolve_func_addr(LPCSTR modname, LPCSTR modfunc)
{
	HMODULE h_module = LoadLibraryExA(modname, NULL, DONT_RESOLVE_DLL_REFERENCES);
	uintptr_t func_offset = (uintptr_t)GetProcAddress(h_module, modfunc);
	func_offset -= (uintptr_t)h_module;
	FreeLibrary(h_module);

	return func_offset;
}

BOOL relocate_image(PVOID p_remote_img, PVOID p_local_img, PIMAGE_NT_HEADERS nt_head)
{
	struct reloc_entry
	{
		ULONG to_rva;
		ULONG size;
		struct
		{
			WORD offset : 12;
			WORD type : 4;
		} item[1];
	};

	uintptr_t delta_offset = (uintptr_t)p_remote_img - nt_head->OptionalHeader.ImageBase;
	if (!delta_offset) return true; else if (!(nt_head->OptionalHeader.DllCharacteristics & IMAGE_DLLCHARACTERISTICS_DYNAMIC_BASE)) return false;
	reloc_entry* reloc_ent = (reloc_entry*)rva_va(nt_head->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].VirtualAddress, nt_head, p_local_img);
	uintptr_t reloc_end = (uintptr_t)reloc_ent + nt_head->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_BASERELOC].Size;

	if (reloc_ent == nullptr)
		return true;

	while ((uintptr_t)reloc_ent < reloc_end && reloc_ent->size)
	{
		DWORD records_count = (reloc_ent->size - 8) >> 1;
		for (DWORD i = 0; i < records_count; i++)
		{
			WORD fix_type = (reloc_ent->item[i].type);
			WORD shift_delta = (reloc_ent->item[i].offset) % 4096;

			if (fix_type == IMAGE_REL_BASED_ABSOLUTE)
				continue;

			if (fix_type == IMAGE_REL_BASED_HIGHLOW || fix_type == IMAGE_REL_BASED_DIR64)
			{
				uintptr_t fix_va = (uintptr_t)rva_va(reloc_ent->to_rva, nt_head, p_local_img);

				if (!fix_va)
					fix_va = (uintptr_t)p_local_img;

				*(uintptr_t*)(fix_va + shift_delta) += delta_offset;
			}
		}

		reloc_ent = (reloc_entry*)((LPBYTE)reloc_ent + reloc_ent->size);
	} return true;
}

BOOL resolve_import(PVOID p_local_img, PIMAGE_NT_HEADERS nt_head)
{
	PIMAGE_IMPORT_DESCRIPTOR import_desc = (PIMAGE_IMPORT_DESCRIPTOR)rva_va(nt_head->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress, nt_head, p_local_img);
	if (!nt_head->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress || !nt_head->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size) return true;

	LPSTR module_name = NULL;
	while ((module_name = (LPSTR)rva_va(import_desc->Name, nt_head, p_local_img)))
	{
		uintptr_t base_image;
		base_image = (uintptr_t)LoadLibraryA(module_name);

		if (!base_image)
			return false;

		PIMAGE_THUNK_DATA ih_data = (PIMAGE_THUNK_DATA)rva_va(import_desc->FirstThunk, nt_head, p_local_img);
		while (ih_data->u1.AddressOfData)
		{
			if (ih_data->u1.Ordinal & IMAGE_ORDINAL_FLAG)
				ih_data->u1.Function = base_image + resolve_func_addr(module_name, (LPCSTR)(ih_data->u1.Ordinal & 0xFFFF));
			else
			{
				IMAGE_IMPORT_BY_NAME* ibn = (PIMAGE_IMPORT_BY_NAME)rva_va(ih_data->u1.AddressOfData, nt_head, p_local_img);
				ih_data->u1.Function = base_image + resolve_func_addr(module_name, (LPCSTR)ibn->Name);

			} ih_data++;
		} import_desc++;
	} return true;
}

void write_sections(PVOID p_module_base, PVOID local_image, PIMAGE_NT_HEADERS nt_head)
{
	PIMAGE_SECTION_HEADER section = IMAGE_FIRST_SECTION(nt_head);
	for (WORD sec_cnt = 0; sec_cnt < nt_head->FileHeader.NumberOfSections; sec_cnt++, section++)
	{
		Sleep(10);
		CustomWriteMemory((PVOID)((uintptr_t)p_module_base + section->VirtualAddress), (PVOID)((uintptr_t)local_image + section->PointerToRawData), section->SizeOfRawData);
	}
}

void erase_discardable_sect(PVOID p_module_base, PIMAGE_NT_HEADERS nt_head)
{
	PIMAGE_SECTION_HEADER section = IMAGE_FIRST_SECTION(nt_head);
	for (WORD sec_cnt = 0; sec_cnt < nt_head->FileHeader.NumberOfSections; sec_cnt++, section++)
	{
		if (section->SizeOfRawData == 0)
			continue;

		if (section->Characteristics & IMAGE_SCN_MEM_DISCARDABLE)
		{
			PVOID zero_memory = VirtualAlloc(NULL, section->SizeOfRawData, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
			Driver::WritePhysicalMemory((PVOID)((uintptr_t)p_module_base + section->VirtualAddress), zero_memory, section->SizeOfRawData);
			VirtualFree(zero_memory, 0, MEM_RELEASE);
		}
	}
}

PVOID GetDllAllocation(BYTE* DllImage, SIZE_T DllImageSize) {
	PVOID DllBuffer = VirtualAlloc(NULL, DllImageSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (DllBuffer == NULL) {
		return NULL;
	}

	memcpy(DllBuffer, DllImage, DllImageSize);

	return DllBuffer;
}

PVOID GetDllFromFile(LPCSTR DllPath)
{
	HANDLE hDll = CreateFileA(DllPath, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (hDll == INVALID_HANDLE_VALUE) {
		return NULL;
	}

	DWORD DllFileSize = GetFileSize(hDll, NULL);
	PVOID DllBuffer = VirtualAlloc(NULL, DllFileSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);

	if (!ReadFile(hDll, DllBuffer, DllFileSize, NULL, FALSE)) {
		VirtualFree(DllBuffer, 0, MEM_RELEASE);
		goto Exit;
	}

Exit:
	CloseHandle(hDll);
	return DllBuffer;
}

bool CallDllMain(PVOID allocated_memory_base, DWORD address_of_entry_point) {

	// Attempt to find a code cave in existing RWX memory
	PVOID shellcode_base = nullptr;
	PVOID rwx_regions[10]{};
	SIZE_T rwx_sizes[10]{};

	Driver::FindRWXRegions(rwx_regions, rwx_sizes);

	for (int i = 0; i < 10; ++i) {
		if (!rwx_regions[i])
			continue;

		shellcode_base = FindCodeCaveInRegion(rwx_regions[i], rwx_sizes[i], sizeof(RemoteCallDllMain) + sizeof(MAIN_STRUCT));
		if (shellcode_base)
			break;
	}

	// If no cave found, allocate new memory
	if (!shellcode_base) {

		shellcode_base = Driver::AllocMemory(0x1000, PAGE_EXECUTE_READWRITE);
		if (!shellcode_base) {
			return false;
		}
	}

	// Prepare local buffer for shellcode + parameters
	const SIZE_T shellcode_size = sizeof(RemoteCallDllMain) + sizeof(MAIN_STRUCT);
	BYTE OrgBytes[shellcode_size]{};

	if (!Driver::ReadPhysicalMemory(shellcode_base, OrgBytes, shellcode_size)) {
		return false;
	}


	PVOID local_allocation = VirtualAlloc(nullptr, shellcode_size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!local_allocation) {
		return false;
	}

	memcpy(local_allocation, &RemoteCallDllMain, sizeof(RemoteCallDllMain));
	const uintptr_t shellcode_data_ptr = (uintptr_t)shellcode_base + sizeof(RemoteCallDllMain);
	*(uintptr_t*)((uintptr_t)local_allocation + shell_data_offset) = shellcode_data_ptr;
	auto remote_struct = (PMAIN_STRUCT)((uintptr_t)local_allocation + sizeof(RemoteCallDllMain));
	remote_struct->DllBase = (HINSTANCE)allocated_memory_base;
	remote_struct->FnDllMain = ((uintptr_t)allocated_memory_base + address_of_entry_point);

	Driver::WritePhysicalMemory(shellcode_base, local_allocation, shellcode_size);
	DWORD dThreadID = 0;
	HWND hwnd = GetHwndFromProcessId(gProcessId, &dThreadID);
	if (!hwnd) {
		return false;
	}

	PVOID peb_base = Driver::GetProcessPEB();
	if (!peb_base) {
		return false;
	}

	PEB64 peb{};
	if (!Driver::ReadPhysicalMemory(peb_base, &peb, sizeof(peb))) {
		return false;
	}

	if (!peb.ImageBaseAddress) {
		return false;
	}

	KERNELCALLBACKTABLE kct{};
	if (!Driver::ReadPhysicalMemory((PVOID)peb.KernelCallbackTable, &kct, sizeof(kct))) {
		return false;
	}

	if (!kct.__fnCOPYDATA) {
		return false;
	}
	kct.__fnCOPYDATA = (ULONG_PTR)shellcode_base;
	Driver::WritePhysicalMemory((PVOID)peb.KernelCallbackTable, &kct, sizeof(kct));

	// Trigger shellcode via WM_COPYDATA
	COPYDATASTRUCT cds{};
	WCHAR msg[] = L"No";
	cds.dwData = 1;
	cds.cbData = lstrlenW(msg) * sizeof(WCHAR);
	cds.lpData = msg;
	SendMessageA(hwnd, WM_COPYDATA, (WPARAM)hwnd, (LPARAM)&cds);
	Driver::WritePhysicalMemory((PVOID)((uintptr_t)peb_base + offsetof(PEB64, KernelCallbackTable)), &peb.KernelCallbackTable, sizeof(ULONG_PTR));

	// clear the code cave of traces
	Driver::WritePhysicalMemory(shellcode_base, OrgBytes, shellcode_size);
	return true;
}

bool InjectDll()
{
	PVOID dll_image = nullptr;

	// Check if mydll.dll exists in the current directory
	std::string dllPath = skCrypt("mydll.dll").decrypt();
	if (std::filesystem::exists(dllPath)) {
		// Load from file instead of raw buffer
		dll_image = GetDllFromFile(dllPath.c_str());
	}

	dllPath.clear(); // Clear the string to free memory
	if (!dll_image) {
		return false;
	}


	// Validate PE headers
	auto dos_header = (PIMAGE_DOS_HEADER)dll_image;
	auto nt_headers = (PIMAGE_NT_HEADERS)((uintptr_t)dll_image + dos_header->e_lfanew);
	if (!nt_headers || nt_headers->Signature != IMAGE_NT_SIGNATURE) {
		VirtualFree(dll_image, 0, MEM_RELEASE);
		return false;
	}

	DWORD entry_point_rva = nt_headers->OptionalHeader.AddressOfEntryPoint;
	if (!entry_point_rva) {
		VirtualFree(dll_image, 0, MEM_RELEASE);
		return false;
	}

	auto sProcName = skCrypt(L"notepad.exe");

	while (!gProcessId) {
		gProcessId = Driver::GetProcessIDByName(gAcpiHandle, sProcName);
		Sleep(100);
	}
	sProcName.clear();

	auto sWindowClass = skCrypt("Notepad");// windows class name for the window

	while (FindWindowA(sWindowClass, NULL)) {
		Sleep(100);
	}
	sWindowClass.clear();

	SIZE_T image_size = nt_headers->OptionalHeader.SizeOfImage;
	PVOID remote_image_base = Driver::AllocateAndExpose(image_size);

	if (!remote_image_base) {
		VirtualFree(dll_image, 0, MEM_RELEASE);
		return false;
	}


	if (!relocate_image(remote_image_base, dll_image, nt_headers)) {
		VirtualFree(dll_image, 0, MEM_RELEASE);
		return false;
	}
	if (!resolve_import(dll_image, nt_headers)) {
		VirtualFree(dll_image, 0, MEM_RELEASE);
		return false;
	}
	write_sections(remote_image_base, dll_image, nt_headers);

	uintptr_t dhcpcsvc = 0;
	uintptr_t hnetdll = 0;
	uintptr_t webiodll = 0;
	
	Sleep(9000);
	if (!CallDllMain(remote_image_base, entry_point_rva)) {
		VirtualFree(dll_image, 0, MEM_RELEASE);
		return false;
	}

	VirtualFree(dll_image, 0, MEM_RELEASE);
	return true;
}

