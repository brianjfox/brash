#include "shell.hpp"

int main(int argc, char** argv) {
    NewShell::Shell shell;
    return shell.run(argc, argv);
}
