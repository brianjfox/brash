#pragma once
#include <string>

namespace NewShell {

struct Prompt {
    // Expand PS1/PS2 escapes per bash: \a \d \e \h \H \j \l \n \r \s \t \T \@ \A \u \v \V \w \W \\ \# \! \$ and \[ \]
    static std::string expand(const std::string& ps, int cmd_num);
};

}


