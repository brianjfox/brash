#pragma once
#include <string>
#include <vector>

namespace NewShell {

struct Util {
    static std::vector<std::string> expand_words(const std::vector<std::string>& in);
};

}


