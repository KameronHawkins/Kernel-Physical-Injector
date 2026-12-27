#include <iostream>
#include <Windows.h>


// Defined in 'inject.cpp' file.
extern bool InjectDll();


HANDLE gEventHandle = INVALID_HANDLE_VALUE;



int main() {
    InjectDll();


    std::cout << "Done.\n";
    return 0;
}