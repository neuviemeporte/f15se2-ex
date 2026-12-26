#include "f15assets.h"

#include <SDL3/SDL_main.h> /* gives UTF-8 arguments on Windows */

#include <iostream>

int main(int argc, char *argv[]) {
    return f15assets::runCli(std::vector<std::string>(argv + 1, argv + argc), std::cout, std::cerr);
}
