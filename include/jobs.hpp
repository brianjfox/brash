#pragma once

#include <vector>
#include <string>
#include <sys/types.h>

namespace NewShell {
namespace Jobs {

struct Job {
    int id;
    pid_t pgid;
    std::vector<pid_t> pids;
    std::string command;
    bool stopped;
    bool done;
    int status;
};

void init();
int jobs_count();
void add_process(pid_t pid, pid_t pgid, const std::string& cmd, bool background, bool first_in_pipeline);
void set_foreground(pid_t pgid);
void restore_terminal();
void note_child_status(pid_t pid, int status);
int wait_foreground(pid_t pgid);
void list_jobs();
int fg(int job_id);
int bg(int job_id);
int last_job_id();
void reap(bool notify);
void notify_pending();

}
}


