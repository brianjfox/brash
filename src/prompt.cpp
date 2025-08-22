#include "prompt.hpp"
#include "builtins.hpp"
#include <ctime>
#include <pwd.h>
#include <unistd.h>
#include <sys/utsname.h>
#include <limits.h>
#include <string>

namespace NewShell {

static std::string hostname_short() {
    char buf[256]; if (gethostname(buf, sizeof(buf)) == 0) {
        std::string h(buf); auto dot = h.find('.'); if (dot != std::string::npos) h = h.substr(0, dot); return h;
    }
    return "";
}
static std::string hostname_full() {
    char buf[256]; if (gethostname(buf, sizeof(buf)) == 0) return std::string(buf); return "";
}
static std::string tty_short() {
    const char* t = ttyname(STDIN_FILENO); if (!t) return "?"; std::string s(t); auto slash = s.find_last_of('/'); if (slash != std::string::npos) s = s.substr(slash+1); return s;
}
static std::string cwd_full() {
    char buf[PATH_MAX]; if (getcwd(buf, sizeof(buf))) return std::string(buf); return "";
}
static std::string cwd_base() {
    std::string f = cwd_full(); auto slash = f.find_last_of('/'); if (slash != std::string::npos) return f.substr(slash+1); return f;
}
static std::string username() {
    struct passwd* pw = getpwuid(getuid()); return pw ? std::string(pw->pw_name) : "";
}
static std::string shellname() { return "new-shell"; }

std::string Prompt::expand(const std::string& ps, int cmd_num) {
    std::string out; out.reserve(ps.size()*2);
    time_t now = time(nullptr);
    struct tm lt{}; localtime_r(&now, &lt);
    char tbuf[64];
    for (size_t i = 0; i < ps.size(); ++i) {
        if (ps[i] != '\\') { out.push_back(ps[i]); continue; }
        if (i + 1 >= ps.size()) { out.push_back('\\'); break; }
        char c = ps[++i];
        switch (c) {
            case 'a': out.push_back('\a'); break;
            case 'd': strftime(tbuf, sizeof(tbuf), "%a %b %d", &lt); out += tbuf; break;
            case 'e': out.push_back('\x1b'); break;
            case 'h': out += hostname_short(); break;
            case 'H': out += hostname_full(); break;
            case 'j': out += std::to_string(NewShell::Builtins::jobs_count()); break;
            case 'l': out += tty_short(); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 's': out += shellname(); break;
            case 't': strftime(tbuf, sizeof(tbuf), "%H:%M:%S", &lt); out += tbuf; break;
            case 'T': strftime(tbuf, sizeof(tbuf), "%I:%M:%S", &lt); out += tbuf; break;
            case '@': strftime(tbuf, sizeof(tbuf), "%I:%M %p", &lt); out += tbuf; break;
            case 'A': strftime(tbuf, sizeof(tbuf), "%H:%M", &lt); out += tbuf; break;
            case 'u': out += username(); break;
            case 'v': out += "0"; break; // version placeholder
            case 'V': out += "0.0"; break;
            case 'w': out += cwd_full(); break;
            case 'W': out += cwd_base(); break;
            case '\\': out.push_back('\\'); break;
            case '#': out += std::to_string(cmd_num); break;
            case '!': out += std::to_string(cmd_num); break;
            case '$': out.push_back(geteuid() == 0 ? '#' : '$'); break;
            case '[': /* nonprinting start - ignored here */ break;
            case ']': /* nonprinting end - ignored here */ break;
            default: out.push_back('\\'); out.push_back(c); break;
        }
    }
    return out;
}

}


