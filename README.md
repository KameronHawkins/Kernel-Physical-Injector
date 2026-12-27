# Kernel Physical Injector

A Windows kernel mode and user mode DLL injection project I did whilst looking at Windows memory management, virtual address translation and alternative execution methods.

The primary objective of this project was to get a better understanding of how Windows manages memory internally and how various methods of memory allocation and code execution impact the behavior of a process.

This project also gave me a lot more experience in reverse engineering, kernel debugging and working with the undocumented Windows internals.

> [!WARNING]
This is an experimental project which depends on undocumented Windows internals and can cause BSODs. It was developed and tested in a controlled environment in vmware using Windows 24H2.

## Table of Contents

- [Background](#background)
- [Project Overview](#project-overview)
- [Memory Allocation](#memory-allocation)
- [Physical Memory Access](#physical-memory-access)
- [Kernel Callback Table](#kernel-callback-table)
- [Code Caves](#code-caves)
- [Development Challenges](#development-challenges)
- [Testing Environment](#testing-environment)
- [Known Limitations](#known-limitations)
- [What I Learned](#what-i-learned)
- [Acknowledgments](#acknowledgments)

## Background

I wanted to find a stealthy method of allocating memory, and executing the DLL from the memory region allocated. I was doing a bit of reversing using IDA when I stumbled across MiReservePtes, and this can allocate the physical memory we need, but we have to manually build the page table from scratch. Using more undocumented functions such as 

```MiGetVirtualAddressMappedByPte, MiMakeValidPte, and MiGetPage```. 

This was a stealthy method at the time, I wrote this in 2024. Once I found out that this worked well and didn't cause much stability issues I moved onto finding a stealthy way of executing the DLL that was mapped to this memory. 

```Kernel Callback Table (KCT)``` is a great candidate for modifying a callback function pointer to point to shellcode.
I even went a step further to make it stealthier by searching the process for a RWX memory region and looking for a codecave that was big enough to host our shellcode for us. (The less footprints the better right?!?) Once the shellcode was in place I invoked the shellcode by calling ```SendMessage``` to the process window, and that's right! The KCT function pointer was executed going straight to our DllMain.



## Project Overview

The project is made up of two main parts.

### Kernel Mode

The kernel mode component deals with the low level bits and pieces of the project, specifically memory management, address translation and communication with the user mode application hooking a popular drivers dispatch handler and then making that memory point to inside of the driver so the dispatch routine always pointed inside the driver.

### User Mode

The user mode app deals with the DLL, parses the PE format and coordinates all the various bits of the project. Also, as stated above it uses the ```KernelCallbackTable``` to gain execution inside the process.

### Areas of Research

- Windows kernel internals
- Physical and virtual memory management
- Page Table Entries (PTEs)
- Virtual-to-physical address translation
- Kernel-mode and user-mode communication
- Portable Executable (PE) structures
- Kernel Callback Table (KCT)
- Memory permissions and allocation lifetime
- Kernel debugging and crash analysis

## Memory Allocation / Access

I spent a fair bit of time looking at the internal memory management routines (particularly MiReservePtes) and working out what a Page Table Entry actually does in the Windows virtual memory system.

Once the memory pages are set, we then set the ```Supervisor``` bit to 1 to allow access to any process we choose. (Our usermode application and notepad.exe).


## Physical Memory Access

The driver uses physical memory mappings to read / write to a process. Translating Virtual to Physical and Physical to Virtual. 


## Kernel Callback Table

The Kernel Callback Table (commonly known as the KCT) was another area that I looked at during the course of this project.

I was interested in how Windows deals with callbacks between kernel mode and user mode, especially in the context of graphical apps.

Part of my original research was looking at the visibility and stealth characteristics of various execution methods. The best method I found was to hook the ```__fnCOPYDATA``` pointer and then sending a message to the process window like so

```
WCHAR msg[] = L"No";
cds.dwData = 1;
cds.cbData = lstrlenW(msg) * sizeof(WCHAR);
cds.lpData = msg;
SendMessageA(hwnd, WM_COPYDATA, (WPARAM)hwnd, (LPARAM)&cds);
```

## Code Caves

As stated above I am abusing the fact that a process will have an preexisting RWX region of memory for us to use, so I send a request to the driver requesting all RWX pages and then once we get the virtual addresses we scan them for 00 bytes big enough to host our shellcode.

## Development Challenges

### Unexpected Page Faults

One of the more frustrating bugs we came across during development was the following bug check.

`PAGE_FAULT_IN_NONPAGED_AREA (0x00000050)`

The faulting address seemed to be in the memory region associated with the DLL allocation.

I spent a fair bit of time debugging this and looking at the relationship between the memory mappings and the cached address translations. So to update the cache addresses we can flush the cache to tell windows to update it's cache so the new mappings are seen and can be accessed. ```KeInvalidateAllCaches();
KeFlushEntireTb();```

Whilst later changes did improve the behaviour in my test environment we weren't able to definitively establish the original root cause of all the faults.

### Memory Management Crashes

During the repeated allocation testing we also came across another bug check.

`MEMORY_MANAGEMENT (0x0000001A)`

This led me to go back and look again at how memory was being managed across the lifetime of the target process.

It was clear that allocation was only one piece of the puzzle. Resource ownership, cleanup and the lifetime of the memory mappings were just as important.

### Undocumented Windows Internals

Working with the undocumented Windows functions presented their own set of problems.

A large amount of the dev work was spent looking at the internal routines, interpreting the disassembly and working out what the various structures were as they're not at all covered in the Microsoft driver documentation.

Even the smallest differences between Windows builds can have an effect on the behaviour of these internal components.

## Testing Environment

| Component | Details |
|-----------|---------|
| Operating System | Windows 24H2 |
| Architecture | x64 |
| Processor | Intel Core i7-9700K |
| Development Language | C / C++ and Assembly |
| Development Environment | Visual Studio |
| Reverse Engineering | IDA |
| Kernel Debugging | WinDbg / KDNET |
| Testing Environment | Virtual Machine |
| Test Application | Notepad |
| Test DLL | Hello World DLL |

The test DLL just displayed a message box when its entry point was called. That was a pretty simple way of seeing whether it had in fact executed or not.

## Known Limitations

- Hasn't been extensively tested across different Windows builds.
- A number of components are reliant on undocumented Windows internals.
- Need to look at memory allocation and memory cleanup further.
- No guarantee of compatibility with all applications.
- This is not for an anti-cheat bypass, this is just for education research.

## What I Learned

This was easily one of the more interesting projects I've worked on in the Windows internals area.

I knew the basics of virtual memory and page tables before we even started on this project. It was the process of actually building it that drove me to go right into the nitty gritty of how they're implemented in the OS.

I've had practical experience in a number of areas.

- Reading and interpreting kernel disassembly.
- Understanding Windows memory management structures.
- Investigating page faults and memory-related bug checks.
- Working with kernel debugging tools.
- Understanding the relationship between virtual and physical memory.
- Analyzing PE files and executable image layouts.
- Troubleshooting issues involving undocumented operating system behavior.

Looking back, some of the most valuable experience came from debugging the crashes I encountered along the way.

There's a considerable difference between understanding how something works in theory and having to figure out why it just caused your entire operating system to crash.

## Acknowledgments

This project benefited from publicly available research, Microsoft documentation, open-source projects, and contributions from the Windows internals and reverse engineering communities.

All third-party libraries and components belong to their respective authors.

## Disclaimer

This repository documents my personal research into Windows internals and operating system behavior.

The project is experimental and is intended for educational purposes and authorized research within controlled environments.

I do not recommend running experimental kernel-mode software on a production system.
