#pragma once
#include <string>
#include <vector>

namespace NewShell {

struct Expansion {
    static std::string tilde(const std::string& s);
    static std::string variables(const std::string& s, int last_status);
    static std::vector<std::string> glob(const std::string& s);
    static std::string command_subst(const std::string& s);
    static std::string arithmetic(const std::string& s);
};

}


