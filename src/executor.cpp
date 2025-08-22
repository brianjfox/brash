#include "executor.hpp"
#include "shell.hpp"
#include "builtins.hpp"

#include <unistd.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <vector>
#include <string>
#include <cstring>
#include "util.hpp"
#include "options.hpp"
#include <cstdlib>
#include <optional>
#include <unordered_map>
#include "jobs.hpp"

namespace NewShell {

static void apply_redirs(const CommandNode& cmd) {
    for (const auto& r : cmd.redirs) {
        int fd = -1;
        int target_fd = r.fd;
        if (target_fd < 0) target_fd = (r.kind == Redir::Kind::In || r.kind == Redir::Kind::DupIn) ? STDIN_FILENO : STDOUT_FILENO;
        if (!r.heredoc_body.empty()) {
            int p[2];
            if (pipe(p) == 0) {
                std::string data = r.heredoc_body;
                write(p[1], data.data(), data.size());
                close(p[1]);
                dup2(p[0], target_fd);
                close(p[0]);
            }
        } else if (r.kind == Redir::Kind::In) {
            fd = open(r.target.c_str(), O_RDONLY);
            if (fd >= 0) { dup2(fd, target_fd); close(fd); }
        } else if (r.kind == Redir::Kind::Out) {
            fd = open(r.target.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
            if (fd >= 0) { dup2(fd, target_fd); close(fd); }
        } else if (r.kind == Redir::Kind::Append) {
            fd = open(r.target.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0666);
            if (fd >= 0) { dup2(fd, target_fd); close(fd); }
        } else if (r.kind == Redir::Kind::HereString) {
            int p[2];
            if (pipe(p) == 0) {
                std::string data = r.target;
                write(p[1], data.data(), data.size());
                close(p[1]);
                dup2(p[0], target_fd);
                close(p[0]);
            }
        } else if (r.kind == Redir::Kind::DupOut) {
            int to = std::atoi(r.target.c_str());
            if (to >= 0) dup2(to, target_fd);
        } else if (r.kind == Redir::Kind::DupIn) {
            int to = std::atoi(r.target.c_str());
            if (to >= 0) dup2(to, target_fd);
        }
    }
}

int Executor::execute(const Ast& ast) {
    auto run_pipeline = [&](const PipelineNode& pl) -> int {
        if (pl.commands.empty()) return 0;
        if (pl.commands.size() == 1) {
            auto cmd = pl.commands[0];
            if (cmd.argv.empty()) return 0;
            // alias expansion for first word (text substitution)
            bool expand_next = false;
            std::string aliasv;
            if (!cmd.argv.empty() && Builtins::get_alias(cmd.argv[0], aliasv, expand_next)) {
                std::vector<std::string> toks; std::string cur;
                for (char c : aliasv) { if (c == ' ') { if (!cur.empty()) { toks.push_back(cur); cur.clear(); } } else cur.push_back(c); }
                if (!cur.empty()) toks.push_back(cur);
                cmd.argv.erase(cmd.argv.begin());
                cmd.argv.insert(cmd.argv.begin(), toks.begin(), toks.end());
                // If trailing space in alias, we could re-check next word; omitted for now
            }
            // Run functions
            if (Builtins::has_function(cmd.argv[0])) {
                auto expanded = Util::expand_words(cmd.argv);
                std::vector<std::string> args(expanded.begin()+1, expanded.end());
                return Builtins::run_function(cmd.argv[0], args);
            }
            // Expand argv for builtins as well
            {
                CommandNode cmdx = cmd;
                cmdx.argv = Util::expand_words(cmd.argv);
                if (auto code = Builtins::maybe_run(cmdx); code.has_value()) return *code;
            }
            pid_t pid = fork();
            if (pid == 0) {
                signal(SIGINT, SIG_DFL);
                pid_t cpid = getpid();
                setpgid(0, cpid);
                if (!pl.background) Jobs::set_foreground(cpid);
                apply_redirs(cmd);
                std::vector<char*> argv;
                auto expanded = Util::expand_words(cmd.argv);
                for (const auto& s : expanded) argv.push_back(const_cast<char*>(s.c_str()));
                argv.push_back(nullptr);
                execvp(argv[0], argv.data());
                _exit(127);
            }
            if (pid < 0) return 127;
            setpgid(pid, pid);
            Jobs::add_process(pid, pid, cmd.argv[0], pl.background, true);
            if (pl.background) { Builtins::register_background(pid); set_last_bang(pid); return 0; }
            int status = Jobs::wait_foreground(pid);
            return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
        }
        size_t n = pl.commands.size();
        std::vector<int> pipes(2*(n-1), -1);
        for (size_t i = 0; i + 1 < n; ++i) pipe(&pipes[2*i]);
        std::vector<pid_t> pids;
        pid_t pgid = 0;
        for (size_t i = 0; i < n; ++i) {
            pid_t pid = fork();
            if (pid == 0) {
                signal(SIGINT, SIG_DFL);
                if (i > 0) dup2(pipes[2*(i-1)], STDIN_FILENO);
                if (i + 1 < n) dup2(pipes[2*i + 1], STDOUT_FILENO);
                for (size_t j = 0; j < 2*(n-1); ++j) close(pipes[j]);
                if (pgid == 0) pgid = getpid();
                setpgid(0, pgid);
                if (!pl.background && i == 0) Jobs::set_foreground(pgid);
                apply_redirs(pl.commands[i]);
                std::vector<char*> argv;
                auto expanded = Util::expand_words(pl.commands[i].argv);
                for (const auto& s : expanded) argv.push_back(const_cast<char*>(s.c_str()));
                argv.push_back(nullptr);
                execvp(argv[0], argv.data());
                _exit(127);
            }
            if (pgid == 0) pgid = pid; setpgid(pid, pgid);
            Jobs::add_process(pid, pgid, pl.commands[i].argv.empty()?"":pl.commands[i].argv[0], pl.background, i==0);
            pids.push_back(pid);
        }
        for (size_t j = 0; j < 2*(n-1); ++j) if (pipes[j] != -1) close(pipes[j]);
        if (pl.background) { for (pid_t p : pids) { Builtins::register_background(p); set_last_bang(p); } return 0; }
        int status = Jobs::wait_foreground(pgid);
        return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    };

    auto is_assignment = [](const std::string& s) -> bool {
        if (s.empty()) return false;
        if (!(std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_')) return false;
        size_t eq = s.find('=');
        if (eq == std::string::npos || eq == 0) return false;
        for (size_t i = 1; i < eq; ++i) {
            char c = s[i];
            if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) return false;
        }
        return true;
    };

    auto split_assignments = [&](const CommandNode& cmd, std::vector<std::string>& assigns, std::vector<std::string>& rest) {
        assigns.clear(); rest.clear();
        for (const auto& a : cmd.argv) {
            if (is_assignment(a)) assigns.push_back(a); else rest.push_back(a);
        }
    };

    // Evaluate list with connectors
    int last_status = 0;
    for (size_t idx = 0; idx < ast.lists.size(); ++idx) {
        const auto& ln = ast.lists[idx];
        if (idx > 0) {
            const auto& prev = ast.lists[idx-1];
            if (prev.next == Connector::AndIf && last_status != 0) continue;
            if (prev.next == Connector::OrIf && last_status == 0) continue;
        }
        // Wrap run_pipeline to handle VAR=VALUE prefix for simple commands and builtins
        if (ln.pipeline.commands.size() == 1) {
            const auto& cmd = ln.pipeline.commands[0];
            std::vector<std::string> assigns, rest;
            split_assignments(cmd, assigns, rest);
            if (!assigns.empty() && rest.empty()) {
                // Assignments only: set in current environment
                for (const auto& a : assigns) {
                    auto pos = a.find('=');
                    std::string k = a.substr(0, pos);
                    std::string v = a.substr(pos + 1);
                    setenv(k.c_str(), v.c_str(), 1);
                }
                last_status = 0;
                continue;
            }
            if (!assigns.empty() && !rest.empty()) {
                // Builtin path: run with temporary env
                // Save old env and apply assignments before expansion
                std::unordered_map<std::string, std::optional<std::string>> saved;
                for (const auto& a : assigns) {
                    auto pos = a.find('=');
                    std::string k = a.substr(0, pos);
                    const char* ov = getenv(k.c_str());
                    saved[k] = ov ? std::optional<std::string>(ov) : std::nullopt;
                    std::string v = a.substr(pos + 1);
                    setenv(k.c_str(), v.c_str(), 1);
                }
                CommandNode ctmp = cmd;
                ctmp.argv = Util::expand_words(rest);
                if (auto code = Builtins::maybe_run(ctmp); code.has_value()) {
                    // Save old env
                    int rc = *code;
                    // Restore env
                    for (auto& [k, v] : saved) {
                        if (v.has_value()) setenv(k.c_str(), v->c_str(), 1); else unsetenv(k.c_str());
                    }
                    last_status = rc;
                    continue;
                }
                // External: set in child only
                pid_t pid = fork();
                if (pid == 0) {
                    signal(SIGINT, SIG_DFL);
                    apply_redirs(cmd);
                    for (const auto& a : assigns) {
                        auto pos = a.find('=');
                        std::string k = a.substr(0, pos);
                        std::string v = a.substr(pos + 1);
                        setenv(k.c_str(), v.c_str(), 1);
                    }
                    std::vector<char*> argv;
                    auto expanded = Util::expand_words(rest);
                    for (const auto& s : expanded) argv.push_back(const_cast<char*>(s.c_str()));
                    argv.push_back(nullptr);
                    execvp(argv[0], argv.data());
                    _exit(127);
                }
                if (pid < 0) { last_status = 127; continue; }
                if (ln.pipeline.background) { last_status = 0; continue; }
                int status = 0; waitpid(pid, &status, 0);
                last_status = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
                continue;
            }
        }
        last_status = run_pipeline(ln.pipeline);
    }
    return last_status;
}

}


