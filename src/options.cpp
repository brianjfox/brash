#include "options.hpp"

namespace NewShell {

static bool g_errexit = false;
static bool g_nounset = false;
static bool g_pipefail = false;

void Options::set_errexit(bool e){ g_errexit = e; }
bool Options::errexit(){ return g_errexit; }
void Options::set_nounset(bool u){ g_nounset = u; }
bool Options::nounset(){ return g_nounset; }
void Options::set_pipefail(bool p){ g_pipefail = p; }
bool Options::pipefail(){ return g_pipefail; }

}


