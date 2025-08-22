#pragma once

namespace NewShell {

struct Options {
    static void set_errexit(bool e);
    static bool errexit();
    static void set_nounset(bool u);
    static bool nounset();
    static void set_pipefail(bool p);
    static bool pipefail();
};

}


