#include "shell.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include "executor.hpp"
#include "builtins.hpp"
#include "expansion.hpp"
#include "util.hpp"
#include "ast.hpp"
#include "prompt.hpp"
#include "jobs.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <iostream>
#include <string>
#include <vector>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>

extern "C" {
#include <readline/readline.h>
#include <readline/history.h>
}

namespace NewShell {

int last_status_global = 0;
static pid_t g_last_bang = -1;
pid_t get_last_bang() { return g_last_bang; }
void set_last_bang(pid_t p) { g_last_bang = p; }

static Shell* g_shell_self = nullptr;
static int eval_cb(const std::string& path) {
    if (!g_shell_self) return 1;
    return g_shell_self->eval_file(path);
}
static int eval_string_cb(const std::string& line) {
    if (!g_shell_self) return 1;
    int last = 0;
    size_t start = 0;
    while (start <= line.size()) {
        size_t end = line.find('\n', start);
        std::string segment = (end == std::string::npos) ? line.substr(start) : line.substr(start, end - start);
        if (!segment.empty()) {
            std::string l2 = segment;
            l2 = Expansion::arithmetic(l2);
            l2 = Expansion::command_subst(l2);
            Lexer lexer(l2);
            auto tokens = lexer.tokenize();
            Parser parser(tokens);
            auto node = parser.parse();
            if (node) {
                Executor exec(*g_shell_self);
                last = exec.execute(*node);
            }
        }
        if (end == std::string::npos) break; else start = end + 1;
    }
    return last;
}

static bool starts_function_def(const std::string& s, std::string& fname, size_t& brace_pos) {
    // Support: function name() { ... }, name() { ... }, function name { ... }, with arbitrary spaces
    fname.clear(); brace_pos = std::string::npos;
    size_t i = 0; while (i < s.size() && isspace((unsigned char)s[i])) i++;
    auto parse_name = [&](size_t& k, std::string& out)->bool{
        size_t j = k; while (j < s.size() && (isalnum((unsigned char)s[j]) || s[j]=='_')) j++;
        if (j == k) return false; out = s.substr(k, j-k); k = j; return true;
    };
    if (s.compare(i, 8, "function") == 0 && (i+8==s.size() || isspace((unsigned char)s[i+8]))) {
        i += 8; while (i < s.size() && isspace((unsigned char)s[i])) i++;
        if (!parse_name(i, fname)) return false;
        while (i < s.size() && isspace((unsigned char)s[i])) i++;
        if (i+1 < s.size() && s[i]=='(' && s[i+1]==')') { i += 2; while (i < s.size() && isspace((unsigned char)s[i])) i++; }
        brace_pos = s.find('{', i);
        return brace_pos != std::string::npos;
    }
    // name() { ... }
    size_t k = i; std::string nm;
    if (!parse_name(k, nm)) return false;
    size_t ksave = k; while (k < s.size() && isspace((unsigned char)s[k])) k++;
    if (k+1 < s.size() && s[k]=='(' && s[k+1]==')') { k+=2; while (k < s.size() && isspace((unsigned char)s[k])) k++; fname = nm; brace_pos = s.find('{', k); return brace_pos != std::string::npos; }
    // function name { ... } (no parens)
    // handled above in function branch; here reject
    return false;
}

static bool collect_function_body_from(const std::string& src, size_t start_brace, std::string& body, bool interactive) {
    // Copy characters after '{' until matching '}' with proper depth, ignoring braces inside quotes
    size_t i = start_brace + 1; int depth = 1; bool in_squote=false, in_dquote=false, esc=false;
    std::string acc;
    auto pull_line = [&](std::string& line)->bool{
        if (interactive) {
            const char* ps2 = getenv("PS2"); std::string ps2exp = Prompt::expand(ps2 ? ps2 : "> ", 0);
            char* in = readline(ps2exp.c_str()); if (!in) return false; line.assign(in); free(in); return true;
        } else { return static_cast<bool>(std::getline(std::cin, line)); }
    };
    std::string cur = (i < src.size()) ? src.substr(i) : std::string();
    while (true) {
        for (size_t j = 0; j < cur.size(); ++j) {
            char c = cur[j];
            if (esc) { acc.push_back(c); esc=false; continue; }
            if (c == '\\') { esc = true; acc.push_back(c); continue; }
            if (!in_squote && c == '"') { in_dquote = !in_dquote; acc.push_back(c); continue; }
            if (!in_dquote && c == '\'') { in_squote = !in_squote; acc.push_back(c); continue; }
            if (!in_squote && !in_dquote) {
                if (c == '{') depth++;
                else if (c == '}') { depth--; if (depth == 0) { body = acc; return true; } }
            }
            acc.push_back(c);
        }
        acc.push_back('\n');
        cur.clear();
        if (!pull_line(cur)) break;
    }
    return false;
}
static void collect_heredocs_interactive(NewShell::Ast& ast) {
    auto protect_for_heredoc = [](std::string s) {
        std::string o; o.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                char n = s[i+1];
                if (n == '$') { o.push_back('\x01'); ++i; continue; }
                if (n == '`') { o.push_back('\x02'); ++i; continue; }
                if (n == '\\') { o.push_back('\\'); ++i; continue; }
            }
            o.push_back(s[i]);
        }
        return o;
    };
    auto restore_after_heredoc = [](std::string s) {
        for (size_t i = 0; i < s.size(); ++i) {
            if ((unsigned char)s[i] == 0x01) s[i] = '$';
            else if ((unsigned char)s[i] == 0x02) s[i] = '`';
        }
        return s;
    };
    for (auto& ln : ast.lists) {
        for (auto& cmd : ln.pipeline.commands) {
            for (auto& r : cmd.redirs) {
                if (!r.heredoc_delim.empty() && r.heredoc_body.empty()) {
                    const char* ps2 = getenv("PS2");
                    std::string ps2exp = Prompt::expand(ps2 ? ps2 : "> ", 0);
                    std::string body;
                    while (true) {
                        char* in = readline(ps2exp.c_str());
                        if (!in) break;
                        std::string line(in);
                        free(in);
                        if (line == r.heredoc_delim) break;
                        if (r.heredoc_strip_tabs) {
                            size_t k = 0; while (k < line.size() && line[k] == '\t') k++;
                            line.erase(0, k);
                        }
                        body += line;
                        body.push_back('\n');
                    }
                    if (!r.heredoc_no_expand) {
                        body = protect_for_heredoc(body);
                        body = Expansion::arithmetic(body);
                        body = Expansion::command_subst(body);
                        body = Expansion::variables(body, last_status_global);
                        body = restore_after_heredoc(body);
                    }
                    r.heredoc_body = body;
                }
            }
        }
    }
}

static void collect_heredocs_noninteractive(NewShell::Ast& ast) {
    auto protect_for_heredoc = [](std::string s) {
        std::string o; o.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '\\' && i + 1 < s.size()) {
                char n = s[i+1];
                if (n == '$') { o.push_back('\x01'); ++i; continue; }
                if (n == '`') { o.push_back('\x02'); ++i; continue; }
                if (n == '\\') { o.push_back('\\'); ++i; continue; }
            }
            o.push_back(s[i]);
        }
        return o;
    };
    auto restore_after_heredoc = [](std::string s) {
        for (size_t i = 0; i < s.size(); ++i) {
            if ((unsigned char)s[i] == 0x01) s[i] = '$';
            else if ((unsigned char)s[i] == 0x02) s[i] = '`';
        }
        return s;
    };
    for (auto& ln : ast.lists) {
        for (auto& cmd : ln.pipeline.commands) {
            for (auto& r : cmd.redirs) {
                if (!r.heredoc_delim.empty() && r.heredoc_body.empty()) {
                    std::string body, line;
                    while (std::getline(std::cin, line)) {
                        if (line == r.heredoc_delim) break;
                        if (r.heredoc_strip_tabs) {
                            size_t k = 0; while (k < line.size() && line[k] == '\t') k++;
                            line.erase(0, k);
                        }
                        body += line;
                        body.push_back('\n');
                    }
                    if (!r.heredoc_no_expand) {
                        body = protect_for_heredoc(body);
                        body = Expansion::arithmetic(body);
                        body = Expansion::command_subst(body);
                        body = Expansion::variables(body, last_status_global);
                        body = restore_after_heredoc(body);
                    }
                    r.heredoc_body = body;
                }
            }
        }
    }
}

void Shell::init_readline() {
    rl_readline_name = const_cast<char*>("new-shell");
}

void Shell::load_history() {
    const char* hf = getenv("HISTFILE");
    std::string histfile = hf ? hf : std::string(getenv("HOME") ? getenv("HOME") : ".") + "/.new-shell_history";
    read_history(histfile.c_str());
}

void Shell::save_history() {
    const char* hf = getenv("HISTFILE");
    std::string histfile = hf ? hf : std::string(getenv("HOME") ? getenv("HOME") : ".") + "/.new-shell_history";
    write_history(histfile.c_str());
}

int Shell::run(int argc, char** argv) {
    (void)argc;
    (void)argv;
    bool interactive = isatty(STDIN_FILENO);
    g_shell_self = this;
    if (argv && argv[0]) set_arg0(argv[0]);
    if (interactive) {
        init_readline();
        load_history();
        Jobs::init();
        Builtins::register_eval(eval_cb);
        Builtins::register_eval_string(eval_string_cb);
        g_shell_self = this;
        int cmd_num = 1;
        while (true) {
            const char* ps = getenv("PS1");
            std::string expanded = Prompt::expand(ps ? ps : "$ ", cmd_num);
            char* in = readline(expanded.c_str());
            if (!in) break;
            std::string line(in);
            free(in);
            Jobs::reap(true);
            // Detect function definition
            std::string fname; size_t bpos;
            if (starts_function_def(line, fname, bpos)) {
                std::string body;
                if (collect_function_body_from(line, bpos, body, true)) {
                    Builtins::set_function(fname, body);
                    cmd_num++;
                    continue;
                }
            }
            if (line.empty()) continue;
            add_history(line.c_str());
            // Pre-tokenization expansions: arithmetic and command substitution
            line = Expansion::arithmetic(line);
            line = Expansion::command_subst(line);
            Lexer lexer(line);
            auto tokens = lexer.tokenize();
            Parser parser(tokens);
            auto node = parser.parse();
            if (!node) continue;
            collect_heredocs_interactive(*node);

            Executor exec(*this);
            int status = exec.execute(*node);
            last_status_ = status;
            last_status_global = status;
            cmd_num++;
        }
        save_history();
    } else {
        std::string line;
        while (std::getline(std::cin, line)) {
            std::string fname; size_t bpos;
            if (starts_function_def(line, fname, bpos)) {
                std::string body;
                if (collect_function_body_from(line, bpos, body, false)) {
                    Builtins::set_function(fname, body);
                    continue;
                }
            }
            if (line.empty()) continue;
            line = Expansion::arithmetic(line);
            line = Expansion::command_subst(line);
            Lexer lexer(line);
            auto tokens = lexer.tokenize();
            Parser parser(tokens);
            auto node = parser.parse();
            if (!node) continue;
            collect_heredocs_noninteractive(*node);
            Executor exec(*this);
            int status = exec.execute(*node);
            last_status_ = status;
            last_status_global = status;
        }
    }
    return last_status_;
}

int Shell::eval_file(const std::string& path) {
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return 1;
    std::string line;
    char buf[4096];
    while (fgets(buf, sizeof(buf), f)) {
        line.assign(buf);
        if (line.empty()) continue;
        line = Expansion::arithmetic(line);
        line = Expansion::command_subst(line);
        Lexer lexer(line);
        auto tokens = lexer.tokenize();
        Parser parser(tokens);
        auto node = parser.parse();
        if (!node) continue;
        Executor exec(*this);
        int status = exec.execute(*node);
        last_status_ = status;
        last_status_global = status;
    }
    fclose(f);
    return last_status_;
}

void Shell::set_positional_params(const std::vector<std::string>& args) { positional_params_ = args; }
const std::vector<std::string>& Shell::get_positional_params() const { return positional_params_; }

Shell* current_shell() { return g_shell_self; }
}


