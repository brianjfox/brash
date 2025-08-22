#include "jobs.hpp"
#include <unistd.h>
#include <sys/wait.h>
#include <signal.h>
#include <termios.h>
#include <cstdio>

namespace NewShell { namespace Jobs {

static std::vector<Job> jobs;
static int next_id = 1;
static int tty = -1;
static pid_t shell_pgid = 0;
static struct termios shell_tmodes{};
static volatile sig_atomic_t sigchld_flag = 0;

void init() {
    tty = STDIN_FILENO;
    shell_pgid = getpgrp();
    tcgetattr(tty, &shell_tmodes);
    signal(SIGTTOU, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTSTP, SIG_DFL);
    signal(SIGCHLD, [](int){ sigchld_flag = 1; });
}

int jobs_count() { return (int)jobs.size(); }

static Job* find_by_pgid(pid_t pgid) {
    for (auto& j : jobs) if (j.pgid == pgid) return &j; return nullptr;
}

void add_process(pid_t pid, pid_t pgid, const std::string& cmd, bool background, bool first) {
    if (first) {
        Job j; j.id = next_id++; j.pgid = pgid; j.command = cmd; j.stopped=false; j.done=false; j.status=0; j.pids.clear();
        jobs.push_back(j);
    }
    Job* job = find_by_pgid(pgid);
    if (job) job->pids.push_back(pid);
    if (!background) set_foreground(pgid);
}

void set_foreground(pid_t pgid) {
    if (tty >= 0) tcsetpgrp(tty, pgid);
}

void restore_terminal() {
    if (tty >= 0) tcsetpgrp(tty, shell_pgid);
    tcsetattr(tty, TCSADRAIN, &shell_tmodes);
}

void note_child_status(pid_t pid, int status) {
    for (auto& j : jobs) {
        for (auto p : j.pids) {
            if (p == pid) { j.status = status; if (WIFSTOPPED(status)) j.stopped = true; if (WIFEXITED(status)||WIFSIGNALED(status)) j.done = true; return; }
        }
    }
}

int wait_foreground(pid_t pgid) {
    int status = 0; pid_t pid;
    while ((pid = waitpid(-pgid, &status, WUNTRACED)) > 0) {
        note_child_status(pid, status);
        if (WIFSTOPPED(status)) break;
    }
    restore_terminal();
    return status;
}

void list_jobs() {
    for (auto& j : jobs) {
        const char* state = j.done ? "Done" : (j.stopped ? "Stopped" : "Running");
        printf("[%d] %s	%s\n", j.id, state, j.command.c_str());
    }
}

static Job* find_by_id(int id) {
    for (auto& j: jobs) if (j.id == id) return &j; return nullptr;
}

int last_job_id() { return jobs.empty() ? -1 : jobs.back().id; }

int fg(int job_id) {
    if (job_id < 0) job_id = last_job_id();
    Job* j = find_by_id(job_id); if (!j) return 1;
    kill(-j->pgid, SIGCONT);
    set_foreground(j->pgid);
    int st = wait_foreground(j->pgid);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
}

int bg(int job_id) {
    if (job_id < 0) job_id = last_job_id();
    Job* j = find_by_id(job_id); if (!j) return 1;
    kill(-j->pgid, SIGCONT);
    return 0;
}

void reap(bool notify) {
    int status = 0; pid_t pid;
    while ((pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED)) > 0) {
        note_child_status(pid, status);
    }
    if (notify) notify_pending();
}

void notify_pending() {
    for (auto it = jobs.begin(); it != jobs.end(); ) {
        Job& j = *it;
        if (j.done) {
            printf("[%d] Done	%s\n", j.id, j.command.c_str());
            it = jobs.erase(it);
        } else if (j.stopped) {
            printf("[%d] Stopped	%s\n", j.id, j.command.c_str());
            ++it;
        } else {
            ++it;
        }
    }
}

}}


