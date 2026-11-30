#include "Engivix/Core/EpakFormat.h"
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: AssetPacker <InputDirectory> <OutputFile.pak>\n";
        return 1;
    }

    auto res = Engivix::BuildEpakV2Archive(argv[1], argv[2], true, true);
    if (!res.Success) {
        std::cerr << "Error: " << res.ErrorMessage << "\n";
        return 1;
    }

    std::cout << "Successfully packed " << res.FileCount << " files ("
              << res.RawBytes << " -> " << res.PackedBytes << " bytes) into " << argv[2] << "\n";
    return 0;
}
