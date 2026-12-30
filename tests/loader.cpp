// Synthetic host. No game files or PhysFS exports. A Shelf diagnostic proves
// that the optional loader found our DLL and the DLL ran its startup check.
#include <windows.h>
#include <fstream>
#include <string>
#include <iostream>
int main() {
    if (!LoadLibraryW(L".\\version.dll"))
        return 1;
    for (int i = 0; i < 200; ++i) {
        std::ifstream log("plugins/shelf.log");
        std::string line;
        while (std::getline(log, line))
            if (line.find("unsupported PhysFS exports") != std::string::npos) {
                std::cout << "PASS isolated loader and plugin startup guard\n";
                return 0;
            }
        Sleep(50);
    }
    return 2;
}
