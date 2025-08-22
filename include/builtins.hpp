#pragma once
#include "ast.hpp"
#include <optional>

namespace NewShell {

struct Builtins {
    static std::optional<int> maybe_run(const CommandNode& cmd);
    static int bi_jobs();
    static int bi_fg();
    static void register_background(pid_t pid);
    static pid_t last_background_pid();
    static int jobs_count();
    using EvalCallback = int(*)(const std::string&);
    static void register_eval(EvalCallback cb);
    using EvalStringCallback = int(*)(const std::string&);
    static void register_eval_string(EvalStringCallback cb);
    // Traps
    static int bi_trap(const std::vector<std::string>& argv);
    static void set_trap(int sig, const std::string& cmd);
    static void run_exit_trap();
    static void poll_and_run_traps();
    // Functions (single-line)
    static void set_function(const std::string& name, const std::string& body);
    static bool has_function(const std::string& name);
    static int run_function(const std::string& name, const std::vector<std::string>& args);
    // Aliases
    static void set_alias(const std::string& name, const std::string& value);
    static bool get_alias(const std::string& name, std::string& value, bool& expand_next);
    static bool remove_alias(const std::string& name);
};

}


