#include "expansion.hpp"

#include <glob.h>
#include <pwd.h>
#include <unistd.h>
#include <cstdlib>
#include <string>
#include <vector>
#include <sstream>
#include <cstdio>
#include "shell.hpp"

namespace NewShell {

std::string Expansion::tilde(const std::string& s) {
    if (s.rfind("~", 0) == 0) {
        if (s.size() == 1 || s[1] == '/') {
            const char* home = getenv("HOME");
            if (!home) {
                struct passwd* pw = getpwuid(getuid());
                if (pw) home = pw->pw_dir;
            }
            if (home) return std::string(home) + s.substr(1);
        }
    }
    return s;
}

std::string Expansion::variables(const std::string& s, int last_status) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '$') { out.push_back(s[i]); continue; }
        // Special: $?, $$, $PPID, $PWD, $OLDPWD
        if (i + 1 < s.size()) {
            if (s[i+1] == '?') { out += std::to_string(last_status); i++; continue; }
            if (s[i+1] == '$') { out += std::to_string(getpid()); i++; continue; }
            if (s[i+1] == '!') { extern pid_t get_last_bang(); out += std::to_string(get_last_bang()); i++; continue; }
        }
        // $ followed by single digit or # or * or @
        if (i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i+1]))) {
            int idx = s[i+1] - '0';
            auto sh = NewShell::current_shell();
            if (sh) {
                if (idx == 0) out += sh->arg0();
                else {
                    const auto& pp = sh->get_positional_params();
                    if (idx >= 1 && static_cast<size_t>(idx) <= pp.size()) out += pp[idx - 1];
                }
            }
            i++;
            continue;
        }
        if (i + 1 < s.size() && s[i+1] == '#') {
            auto sh = NewShell::current_shell();
            if (sh) out += std::to_string(sh->get_positional_params().size());
            i++;
            continue;
        }
        if (i + 1 < s.size() && (s[i+1] == '@' || s[i+1] == '*')) {
            auto sh = NewShell::current_shell();
            if (sh) {
                const auto& pp = sh->get_positional_params();
                for (size_t k = 0; k < pp.size(); ++k) {
                    if (k) out.push_back(' ');
                    out += pp[k];
                }
            }
            i++;
            continue;
        }
        // ${...}
        if (i + 1 < s.size() && s[i+1] == '{') {
            size_t j = i + 2;
            while (j < s.size() && s[j] != '}') j++;
            if (j >= s.size()) { out.push_back('$'); continue; }
            std::string body = s.substr(i + 2, j - (i + 2));
            // Support VAR and VAR:-(alt), :+(alt), :?(msg), and #{len}; also numeric positional params
            std::string name = body;
            std::string alt;
            bool has_alt = false;
            size_t pos = body.find(":-");
            if (pos != std::string::npos) { name = body.substr(0, pos); alt = body.substr(pos + 2); has_alt = true; }
            size_t pos_plus = body.find(":+");
            bool plus = false; if (pos_plus != std::string::npos) { name = body.substr(0, pos_plus); alt = body.substr(pos_plus + 2); has_alt = true; plus = true; }
            size_t pos_q = body.find(":?");
            bool q = false; if (pos_q != std::string::npos) { name = body.substr(0, pos_q); alt = body.substr(pos_q + 2); has_alt = true; q = true; }
            const char* v = nullptr;
            if (name.size() == 1 && std::isdigit(static_cast<unsigned char>(name[0]))) {
                int idx = name[0] - '0';
                auto sh = NewShell::current_shell();
                static thread_local std::string tmp;
                if (sh) {
                    if (idx == 0) { tmp = sh->arg0(); v = tmp.c_str(); }
                    else {
                        const auto& pp = sh->get_positional_params();
                        if (idx >= 1 && static_cast<size_t>(idx) <= pp.size()) { tmp = pp[idx-1]; v = tmp.c_str(); }
                    }
                }
            } else if (name == "PPID") {
                static thread_local std::string ppid; ppid = std::to_string(getppid()); v = ppid.c_str();
            } else if (name == "PWD" || name == "OLDPWD") {
                v = getenv(name.c_str());
            } else {
                v = getenv(name.c_str());
            }
            if (name.size() > 1 && name[0] == '#') {
                std::string vn = name.substr(1);
                const char* vv = getenv(vn.c_str());
                out += std::to_string(vv ? strlen(vv) : 0);
            } else if (q) {
                if (!v || !*v) {
                    // In bash, this causes an error and aborts; here we append message
                    out += alt;
                } else out += v;
            } else if (plus) {
                if (v && *v) out += alt; else out += "";
            } else if (v && *v) out += v; else if (has_alt) out += alt;
            i = j;
            continue;
        }
        // $NAME
        size_t j = i + 1;
        std::string name;
        while (j < s.size() && (std::isalnum(static_cast<unsigned char>(s[j])) || s[j] == '_')) { name.push_back(s[j]); ++j; }
        if (!name.empty()) {
            const char* v = nullptr;
            if (name == "PPID") {
                static thread_local std::string ppid; ppid = std::to_string(getppid()); v = ppid.c_str();
            } else if (name == "PWD" || name == "OLDPWD") {
                v = getenv(name.c_str());
            } else {
                v = getenv(name.c_str());
            }
            if (v) out += v;
            i = j - 1;
        } else {
            out.push_back('$');
        }
    }
    return out;
}

std::vector<std::string> Expansion::glob(const std::string& s) {
    glob_t g{};
    std::vector<std::string> out;
    if (::glob(s.c_str(), 0, nullptr, &g) == 0) {
        for (size_t i = 0; i < g.gl_pathc; ++i) out.emplace_back(g.gl_pathv[i]);
    } else {
        out.push_back(s);
    }
    ::globfree(&g);
    return out;
}

static std::string trim_trailing_newlines(const std::string& in) {
    size_t end = in.size();
    while (end > 0 && (in[end-1] == '\n' || in[end-1] == '\r')) --end;
    return in.substr(0, end);
}

std::string Expansion::command_subst(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '$' && i + 1 < s.size() && s[i+1] == '(') {
            int depth = 1; size_t j = i + 2;
            while (j < s.size() && depth > 0) {
                if (s[j] == '(') depth++; else if (s[j] == ')') depth--; j++;
            }
            std::string cmd = s.substr(i + 2, (j - (i + 2)) - 1);
            FILE* fp = popen(cmd.c_str(), "r");
            if (fp) {
                std::ostringstream oss;
                char buf[4096];
                size_t n;
                while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) oss.write(buf, n);
                pclose(fp);
                out += trim_trailing_newlines(oss.str());
            }
            i = j - 1;
            continue;
        } else if (s[i] == '`') {
            size_t j = i + 1;
            while (j < s.size() && s[j] != '`') j++;
            std::string cmd = s.substr(i + 1, j - (i + 1));
            FILE* fp = popen(cmd.c_str(), "r");
            if (fp) {
                std::ostringstream oss;
                char buf[4096];
                size_t n;
                while ((n = fread(buf, 1, sizeof(buf), fp)) > 0) oss.write(buf, n);
                pclose(fp);
                out += trim_trailing_newlines(oss.str());
            }
            i = j;
            continue;
        }
        out.push_back(s[i]);
    }
    return out;
}

static long eval_simple_expr(const std::string& e) {
    // Very minimal: support + - * / and spaces
    long result = 0; long term = 0; char op = '+'; size_t i = 0;
    auto flush = [&](long v){
        if (op == '+') result += v; else if (op == '-') result -= v; else if (op == '*') result *= v; else if (op == '/') result = v ? result / v : 0; };
    while (i < e.size()) {
        while (i < e.size() && isspace((unsigned char)e[i])) i++;
        long val = 0; bool have = false; int sign = 1;
        if (i < e.size() && (e[i] == '+' || e[i] == '-')) { sign = (e[i] == '-') ? -1 : 1; i++; }
        while (i < e.size() && isdigit((unsigned char)e[i])) { have = true; val = val*10 + (e[i]-'0'); i++; }
        if (have) {
            if (op == '*' || op == '/') {
                if (op == '*') term *= (sign*val); else term = (sign*val) ? term / (sign*val) : 0;
            } else {
                flush(term);
                term = sign*val;
            }
        }
        while (i < e.size() && isspace((unsigned char)e[i])) i++;
        if (i < e.size()) { op = e[i]; i++; }
    }
    flush(term);
    return result;
}

std::string Expansion::arithmetic(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '$' && i + 3 < s.size() && s[i+1] == '(' && s[i+2] == '(') {
            size_t j = i + 3;
            while (j + 1 < s.size()) {
                if (s[j] == ')' && s[j+1] == ')') break;
                j++;
            }
            if (j + 1 >= s.size()) { out.push_back(s[i]); continue; }
            std::string expr = s.substr(i + 3, j - (i + 3));
            long v = eval_simple_expr(expr);
            out += std::to_string(v);
            i = j + 1;
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

}


