#pragma once
#include <string>
#include <vector>

namespace NewShell {

class Shell {
public:
    int run(int argc, char** argv);
    int last_status() const { return last_status_; }
    int eval_file(const std::string& path);
    // Positional parameters
    void set_positional_params(const std::vector<std::string>& args);
    const std::vector<std::string>& get_positional_params() const;
    const std::string& arg0() const { return arg0_; }
    void set_arg0(const std::string& a) { arg0_ = a; }
private:
    int last_status_ = 0;
    void init_readline();
    void load_history();
    void save_history();
    std::vector<std::string> positional_params_;
    std::string arg0_;
};

Shell* current_shell();
// Background pid helpers for $!
pid_t get_last_bang();
void set_last_bang(pid_t p);

}


