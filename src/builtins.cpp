#include "builtins.hpp"

#include <unistd.h>
#include <cstdlib>
#include <iostream>
#include <vector>
#include <limits.h>
#include <cstring>
#include "options.hpp"
#include "shell.hpp"
#include <unordered_map>
#include <sys/stat.h>
#include <unistd.h>
#include "jobs.hpp"

namespace NewShell {

static std::vector<pid_t> bg_pids;
static Builtins::EvalCallback g_eval_cb = nullptr;
static Builtins::EvalStringCallback g_eval_string_cb = nullptr;
static std::unordered_map<std::string, std::string> g_aliases;
static std::unordered_map<std::string, bool> g_alias_trailspace;
static std::unordered_map<std::string, std::string> g_functions;

static int bi_cd(const std::vector<std::string>& argv) {
    const char* path = nullptr;
    if (argv.size() > 1) {
        if (argv[1] == "-") {
            path = getenv("OLDPWD");
            if (path) std::cout << path << std::endl;
        } else {
            path = argv[1].c_str();
        }
    } else {
        path = getenv("HOME");
    }
    if (!path) return 1;
    char old[PATH_MAX];
    if (!getcwd(old, sizeof(old))) old[0] = 0;
    if (chdir(path) != 0) return 1;
    if (old[0]) setenv("OLDPWD", old, 1);
    char now[PATH_MAX];
    if (getcwd(now, sizeof(now))) setenv("PWD", now, 1);
    return 0;
}

static int bi_exit(const std::vector<std::string>& argv) {
    int code = 0;
    if (argv.size() > 1) code = std::atoi(argv[1].c_str());
    std::exit(code);
}

static void utf8_encode_append(uint32_t cp, std::string& out) {
    if (cp <= 0x7F) out.push_back(static_cast<char>(cp));
    else if (cp <= 0x7FF) {
        out.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        out.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

static std::string echo_unescape(const std::string& s, bool interpret, bool& saw_c) {
    if (!interpret) return s;
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        if (c != '\\') { out.push_back(c); continue; }
        if (i + 1 >= s.size()) { out.push_back('\\'); break; }
        char n = s[++i];
        switch (n) {
            case 'a': out.push_back('\a'); break;
            case 'b': out.push_back('\b'); break;
            case 'c': saw_c = true; return out; // suppress further output
            case 'e': case 'E': out.push_back('\x1B'); break;
            case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break;
            case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'v': out.push_back('\v'); break;
            case '\\': out.push_back('\\'); break;
            case '0': {
                // up to 3 octal digits including this '0'
                int digits = 1; uint32_t val = 0; size_t j = i; j--; // step back to the '0'
                j = i; // actually start at current position (after '0')
                // include '0' as first digit already implied
                val = 0;
                // consume up to 3 octal digits (including the one after 0)
                int consumed = 0;
                while (j < s.size() && consumed < 3 && s[j] >= '0' && s[j] <= '7') {
                    val = (val << 3) + (s[j] - '0');
                    j++; consumed++;
                }
                i += consumed;
                out.push_back(static_cast<char>(val & 0xFF));
                break;
            }
            case 'x': {
                // one or two hex digits
                uint32_t val = 0; int consumed = 0;
                while (i + 1 < s.size() && consumed < 2) {
                    char h = s[i+1]; int v;
                    if (h >= '0' && h <= '9') v = h - '0';
                    else if (h >= 'a' && h <= 'f') v = 10 + (h - 'a');
                    else if (h >= 'A' && h <= 'F') v = 10 + (h - 'A');
                    else break;
                    val = (val << 4) + (uint32_t)v; consumed++; i++;
                }
                out.push_back(static_cast<char>(val & 0xFF));
                break;
            }
            case 'u': case 'U': {
                int maxd = (n == 'u') ? 4 : 8;
                uint32_t val = 0; int consumed = 0;
                while (i + 1 < s.size() && consumed < maxd) {
                    char h = s[i+1]; int v;
                    if (h >= '0' && h <= '9') v = h - '0';
                    else if (h >= 'a' && h <= 'f') v = 10 + (h - 'a');
                    else if (h >= 'A' && h <= 'F') v = 10 + (h - 'A');
                    else break;
                    val = (val << 4) + (uint32_t)v; consumed++; i++;
                }
                utf8_encode_append(val, out);
                break;
            }
            default:
                out.push_back('\\');
                out.push_back(n);
                break;
        }
    }
    return out;
}

static int bi_echo(const std::vector<std::string>& argv) {
    bool opt_n = false;
    bool opt_e = false;
    bool opt_E = false;
    size_t i = 1;
    for (; i < argv.size(); ++i) {
        const std::string& a = argv[i];
        if (a.size() >= 2 && a[0] == '-') {
            bool ok = true;
            for (size_t k = 1; k < a.size(); ++k) {
                char ch = a[k];
                if (ch == 'n') opt_n = true;
                else if (ch == 'e') { opt_e = true; opt_E = false; }
                else if (ch == 'E') { opt_E = true; opt_e = false; }
                else { ok = false; break; }
            }
            if (ok) continue; // treat as option
        }
        break; // first non-option arg
    }
    bool interpret = opt_e && !opt_E;
    bool saw_c = false;
    for (size_t j = i; j < argv.size(); ++j) {
        if (j > i) std::cout << ' ';
        std::string s = echo_unescape(argv[j], interpret, saw_c);
        std::cout << s;
        if (saw_c) break;
    }
    if (!opt_n && !saw_c) std::cout << std::endl;
    return 0;
}

static int bi_pwd(const std::vector<std::string>&) {
    char buf[PATH_MAX];
    if (getcwd(buf, sizeof(buf))) {
        std::cout << buf << std::endl;
        return 0;
    }
    return 1;
}

static int bi_export(const std::vector<std::string>& argv) {
    if (argv.size() == 1) {
        // Not listing env for brevity
        return 0;
    }
    for (size_t i = 1; i < argv.size(); ++i) {
        auto& a = argv[i];
        auto pos = a.find('=');
        if (pos != std::string::npos) {
            std::string k = a.substr(0, pos);
            std::string v = a.substr(pos + 1);
            setenv(k.c_str(), v.c_str(), 1);
        } else {
            const char* v = getenv(a.c_str());
            if (v) setenv(a.c_str(), v, 1);
        }
    }
    return 0;
}

static int bi_unset(const std::vector<std::string>& argv) {
    for (size_t i = 1; i < argv.size(); ++i) unsetenv(argv[i].c_str());
    return 0;
}

static int bi_set(const std::vector<std::string>& argv) {
    for (size_t i = 1; i < argv.size(); ++i) {
        const std::string& a = argv[i];
        if (a == "-e") Options::set_errexit(true);
        else if (a == "+e") Options::set_errexit(false);
        else if (a == "-u") Options::set_nounset(true);
        else if (a == "+u") Options::set_nounset(false);
        else if (a == "-o") {
            if (i + 1 < argv.size() && argv[i+1] == "pipefail") { Options::set_pipefail(true); i++; }
        } else if (a == "+o") {
            if (i + 1 < argv.size() && argv[i+1] == "pipefail") { Options::set_pipefail(false); i++; }
        } else if (a == "--") {
            std::vector<std::string> rest;
            for (size_t j = i + 1; j < argv.size(); ++j) rest.push_back(argv[j]);
            if (auto sh = NewShell::current_shell()) sh->set_positional_params(rest);
            break;
        }
    }
    return 0;
}

static int bi_shift(const std::vector<std::string>& argv) {
    size_t n = 1;
    if (argv.size() > 1) n = std::strtoul(argv[1].c_str(), nullptr, 10);
    auto sh = NewShell::current_shell(); if (!sh) return 1;
    auto pp = sh->get_positional_params();
    if (n > pp.size()) { pp.clear(); }
    else { pp.erase(pp.begin(), pp.begin() + n); }
    sh->set_positional_params(pp);
    return 0;
}

std::optional<int> Builtins::maybe_run(const CommandNode& cmd) {
    if (cmd.argv.empty()) return std::nullopt;
    const auto& name = cmd.argv[0];
    if (name == "cd") return bi_cd(cmd.argv);
    if (name == "exit") return bi_exit(cmd.argv);
    if (name == "echo") return bi_echo(cmd.argv);
    if (name == "pwd") return bi_pwd(cmd.argv);
    if (name == "export") return bi_export(cmd.argv);
    if (name == "unset") return bi_unset(cmd.argv);
    if (name == "set") return bi_set(cmd.argv);
    if (name == "shift") return bi_shift(cmd.argv);
    if (name == "alias") {
        if (cmd.argv.size() == 1) {
            // print all
            for (auto& kv : g_aliases) {
                std::cout << "alias " << kv.first << "='" << kv.second << "'" << std::endl;
            }
            return 0;
        }
        size_t i = 1;
        if (cmd.argv[1] == "-p") {
            for (auto& kv : g_aliases) {
                std::cout << "alias " << kv.first << "='" << kv.second << "'" << std::endl;
            }
            return 0;
        }
        for (; i < cmd.argv.size(); ++i) {
            auto& a = cmd.argv[i];
            auto pos = a.find('=');
            if (pos != std::string::npos) {
                set_alias(a.substr(0, pos), a.substr(pos+1));
            } else {
                // print single alias
                std::string v; bool exn=false;
                if (get_alias(a, v, exn)) {
                    std::cout << "alias " << a << "='" << v << "'" << std::endl;
                } else return 1;
            }
        }
        return 0;
    }
    if (name == "unalias") {
        for (size_t i = 1; i < cmd.argv.size(); ++i) remove_alias(cmd.argv[i]);
        return 0;
    }
    if (name == "function" && cmd.argv.size() >= 3) {
        // usage: function name body-as-single-token
        set_function(cmd.argv[1], cmd.argv[2]);
        return 0;
    }
    if (name == "test" || name == "[") {
        // Simple test implementation
        std::vector<std::string> a = cmd.argv;
        if (name == "[" && !a.empty()) {
            if (a.back() != "]") return 2; // missing ]
            a.pop_back();
        }
        // Remove command name
        if (!a.empty()) a.erase(a.begin());
        auto file_exists = [](const std::string& p){ struct stat st{}; return stat(p.c_str(), &st) == 0; };
        auto file_is = [](const std::string& p, mode_t type){ struct stat st{}; if (stat(p.c_str(), &st) != 0) return false; return (st.st_mode & S_IFMT) == type; };
        auto file_size_gt_zero = [](const std::string& p){ struct stat st{}; return stat(p.c_str(), &st) == 0 && st.st_size > 0; };
        auto access_ok = [](const std::string& p, int mode){ return access(p.c_str(), mode) == 0; };
        auto to_long = [](const std::string& s, long& v){ char* e=nullptr; v=strtol(s.c_str(), &e, 10); return e && *e=='\0'; };
        int n = (int)a.size();
        bool result = false;
        if (n == 0) return 1;
        if (n == 1) { result = !a[0].empty(); }
        else if (n == 2) {
            const std::string& op = a[0];
            const std::string& arg = a[1];
            if (op == "-z") result = arg.empty();
            else if (op == "-n") result = !arg.empty();
            else if (op == "-e") result = file_exists(arg);
            else if (op == "-f") result = file_is(arg, S_IFREG);
            else if (op == "-d") result = file_is(arg, S_IFDIR);
            else if (op == "-s") result = file_size_gt_zero(arg);
            else if (op == "-r") result = access_ok(arg, R_OK);
            else if (op == "-w") result = access_ok(arg, W_OK);
            else if (op == "-x") result = access_ok(arg, X_OK);
            else result = !op.empty();
        } else if (n == 3) {
            const std::string& left = a[0];
            const std::string& op = a[1];
            const std::string& right = a[2];
            if (op == "=") result = (left == right);
            else if (op == "!=") result = (left != right);
            else if (op.size() == 3 && op[0] == '-' && (op[1]=='e' || op[1]=='n' || op[1]=='l' || op[1]=='g')) {
                long l=0, r=0; if (!to_long(left,l) || !to_long(right,r)) result=false; else {
                    if (op == "-eq") result = (l == r);
                    else if (op == "-ne") result = (l != r);
                    else if (op == "-lt") result = (l < r);
                    else if (op == "-le") result = (l <= r);
                    else if (op == "-gt") result = (l > r);
                    else if (op == "-ge") result = (l >= r);
                }
            } else result = false;
        } else {
            // Minimal: do not implement complex -a/-o/() precedence now
            result = false;
        }
        return result ? 0 : 1;
    }
    if (name == "jobs") { NewShell::Jobs::list_jobs(); return 0; }
    if (name == "fg") {
        int id = -1;
        if (cmd.argv.size() > 1) {
            std::string a = cmd.argv[1];
            if (!a.empty() && a[0] == '%') a.erase(0,1);
            id = std::strtol(a.c_str(), nullptr, 10);
        }
        return NewShell::Jobs::fg(id);
    }
    if (name == "bg") {
        int id = -1;
        if (cmd.argv.size() > 1) {
            std::string a = cmd.argv[1];
            if (!a.empty() && a[0] == '%') a.erase(0,1);
            id = std::strtol(a.c_str(), nullptr, 10);
        }
        return NewShell::Jobs::bg(id);
    }
    if (name == "true") return 0;
    if (name == "false") return 1;
    if (name == "." || name == "source") {
        if (cmd.argv.size() < 2 || g_eval_cb == nullptr) return 1;
        return g_eval_cb(cmd.argv[1]);
    }
    if (name == "wait") {
        int st = 0; pid_t p = -1;
        if (cmd.argv.size() > 1) p = (pid_t)std::strtol(cmd.argv[1].c_str(), nullptr, 10);
        else p = last_background_pid();
        if (p > 0) {
            if (waitpid(p, &st, 0) < 0) return 127;
            if (WIFEXITED(st)) return WEXITSTATUS(st);
            return 128 + WTERMSIG(st);
        }
        return 0;
    }
    if (name == "trap") {
        if (cmd.argv.size() < 3) return 2;
        std::string trap_cmd = cmd.argv[1];
        int sig = std::strtol(cmd.argv[2].c_str(), nullptr, 10);
        if (sig == 0) {
            if (g_eval_string_cb) g_eval_string_cb(trap_cmd);
            return 0;
        }
        // simple: only support EXIT(0) via direct run at shell exit and SIGINT poll
        if (sig == SIGINT) {
            signal(SIGINT, [](int){ /* handled in poll */ });
        }
        // store for poll
        setenv("_NS_TRAP_INT", trap_cmd.c_str(), 1);
        return 0;
    }
    return std::nullopt;
}

int Builtins::bi_jobs() {
    for (pid_t p : bg_pids) {
        std::cout << "[bg] pid " << p << std::endl;
    }
    return 0;
}

int Builtins::bi_fg() {
    if (bg_pids.empty()) return 1;
    pid_t p = bg_pids.back();
    bg_pids.pop_back();
    int st = 0;
    waitpid(p, &st, 0);
    if (WIFEXITED(st)) return WEXITSTATUS(st);
    return 128 + WTERMSIG(st);
}

void Builtins::register_background(pid_t pid) {
    bg_pids.push_back(pid);
}

void Builtins::register_eval(EvalCallback cb) { g_eval_cb = cb; }
void Builtins::register_eval_string(EvalStringCallback cb) { g_eval_string_cb = cb; }

void Builtins::set_alias(const std::string& name, const std::string& value) {
    std::string v = value;
    bool trail = false;
    if (!v.empty() && v.back() == ' ') { trail = true; v.pop_back(); }
    g_aliases[name] = v;
    g_alias_trailspace[name] = trail;
}
bool Builtins::get_alias(const std::string& name, std::string& value, bool& expand_next) {
    auto it = g_aliases.find(name); if (it == g_aliases.end()) return false; value = it->second; expand_next = g_alias_trailspace[name]; return true;
}
bool Builtins::remove_alias(const std::string& name) { return g_aliases.erase(name) > 0; }

pid_t Builtins::last_background_pid() { return bg_pids.empty() ? -1 : bg_pids.back(); }
int Builtins::jobs_count() { return (int)bg_pids.size(); }

void Builtins::set_function(const std::string& name, const std::string& body) { g_functions[name] = body; }
bool Builtins::has_function(const std::string& name) { return g_functions.find(name) != g_functions.end(); }
int Builtins::run_function(const std::string& name, const std::vector<std::string>&) {
    auto it = g_functions.find(name); if (it == g_functions.end()) return 127;
    return g_eval_string_cb ? g_eval_string_cb(it->second) : 127;
}

}


