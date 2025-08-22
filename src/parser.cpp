#include "parser.hpp"

namespace NewShell {

Parser::Parser(const std::vector<Token>& tokens) : t_(tokens) {}

std::unique_ptr<Ast> Parser::parse() {
    auto ast = std::make_unique<Ast>();
    PipelineNode pipeline;
    CommandNode current;
    auto flush_command = [&]() {
        if (!current.argv.empty()) {
            pipeline.commands.push_back(current);
            current = CommandNode{};
        }
    };
    auto flush_pipeline_to_list = [&](Connector conn) {
        flush_command();
        if (!pipeline.commands.empty()) {
            ListNode ln;
            ln.pipeline = pipeline;
            ln.next = conn;
            ast->lists.push_back(ln);
            pipeline = PipelineNode{};
        }
    };

    int pending_fd = -1;
    for (; i_ < t_.size(); ++i_) {
        const auto& tok = t_[i_];
        if (tok.kind == TokenKind::Eof) break;
        if (tok.kind == TokenKind::IONumber) { pending_fd = std::stoi(tok.text); continue; }
        if (tok.kind == TokenKind::Word) { current.argv.push_back(tok.text); continue; }
        if (tok.kind == TokenKind::RedirectIn || tok.kind == TokenKind::RedirectOut || tok.kind == TokenKind::RedirectAppend || tok.kind == TokenKind::RedirectDupOut || tok.kind == TokenKind::RedirectDupIn || tok.kind == TokenKind::HereString || tok.kind == TokenKind::HereDoc || tok.kind == TokenKind::HereDocStrip) {
            if (i_ + 1 < t_.size() && (t_[i_+1].kind == TokenKind::Word)) {
                Redir r;
                if (tok.kind == TokenKind::RedirectIn) r.kind = Redir::Kind::In; else if (tok.kind == TokenKind::RedirectOut) r.kind = Redir::Kind::Out; else if (tok.kind == TokenKind::RedirectAppend) r.kind = Redir::Kind::Append; else if (tok.kind == TokenKind::RedirectDupOut) r.kind = Redir::Kind::DupOut; else if (tok.kind == TokenKind::RedirectDupIn) r.kind = Redir::Kind::DupIn; else if (tok.kind == TokenKind::HereString) r.kind = Redir::Kind::HereString; else r.kind = Redir::Kind::In;
                r.fd = pending_fd;
                r.target = t_[i_+1].text;
                if (tok.kind == TokenKind::HereDoc || tok.kind == TokenKind::HereDocStrip) {
                    r.heredoc_delim = r.target;
                    r.heredoc_strip_tabs = (tok.kind == TokenKind::HereDocStrip);
                    r.heredoc_no_expand = t_[i_+1].quoted; // quoted delimiter => no expansion
                    // The body will be filled later by the REPL when collecting lines
                }
                current.redirs.push_back(r);
                ++i_;
                pending_fd = -1;
                continue;
            }
        }
        if (tok.kind == TokenKind::Pipe) { flush_command(); continue; }
        if (tok.kind == TokenKind::Amp) {
            // terminate current pipeline as background list element
            flush_pipeline_to_list(Connector::Amp);
            continue;
        }
        if (tok.kind == TokenKind::AndIf) { flush_pipeline_to_list(Connector::AndIf); continue; }
        if (tok.kind == TokenKind::OrIf) { flush_pipeline_to_list(Connector::OrIf); continue; }
        if (tok.kind == TokenKind::Semi) { flush_pipeline_to_list(Connector::Seq); continue; }
    }
    flush_pipeline_to_list(Connector::None);
    return ast;
}

}


