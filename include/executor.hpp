#pragma once
#include "ast.hpp"
#include <sys/types.h>

namespace NewShell {

class Shell;

class Executor {
public:
    explicit Executor(Shell& shell) : shell_(shell) {}
    int execute(const Ast& ast);
private:
    Shell& shell_;
};

}


