#include <iostream>

int main(int argc, char* argv[]) {
    // argc = argument count, argv = argument values (array of C-strings)
    // argv[0] is always the program name itself.
    std::cout << "Tracker skeleton starting..." << std::endl;
    std::cout << "Arguments received: " << (argc - 1) << std::endl;

    for (int i = 1; i < argc; i++) {
        std::cout << "  argv[" << i << "] = " << argv[i] << std::endl;
    }

    return 0;
}