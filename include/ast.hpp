#pragma once
#include <memory>
#include <string>
#include <vector>

namespace NewShell {

struct Redir {
    enum class Kind { In, Out, Append, DupOut, DupIn, HereString } kind;
    int fd = -1;
    std::string target;
    // For here-docs: delimiter and body
    std::string heredoc_delim;
    std::string heredoc_body;
    bool heredoc_strip_tabs = false;
    bool heredoc_no_expand = false;
};

struct CommandNode {
    std::vector<std::string> argv;
    std::vector<Redir> redirs;
};

struct PipelineNode {
    std::vector<CommandNode> commands;
    bool background = false;
};

enum class Connector { None, AndIf, OrIf, Seq, Amp };

struct ListNode {
    PipelineNode pipeline;
    Connector next = Connector::None;
};

struct Ast {
    std::vector<ListNode> lists;
};

}


