#include "image.hpp"
#include <exception>
#include <iostream>

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "Usage: lift6502 [binary]\n";
        return 1;
    }

    try {
        const Image image = Image::from_file(argv[1], 0x8000);
        std::cout << "Loaded " << image.data().size() << " bytes\n";
    } catch (const std::exception& e) {
        std::cerr << "lift6502: " << e.what() << '\n';
        return 1;
    }

    return 0;
}
