#include "lexer.hpp"

namespace NewShell {

Lexer::Lexer(const std::string& input) : input_(input) {}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> out;
    std::string cur;
    bool cur_had_quotes = false;
    for (size_t i = 0; i < input_.size(); ++i) {
        char c = input_[i];
        // handle quotes with simple escapes inside double quotes
        if (c == '"' || c == '\'') {
            char q = c;
            std::string qword;
            ++i;
            while (i < input_.size() && input_[i] != q) {
                if (q == '"' && input_[i] == '\\' && i + 1 < input_.size()) {
                    qword.push_back(input_[i+1]);
                    i += 2;
                    continue;
                }
                qword.push_back(input_[i]);
                ++i;
            }
            if (!cur.empty()) { cur += qword; cur_had_quotes = true; }
            else { Token t{TokenKind::Word, qword}; t.quoted = true; out.push_back(t); }
            continue;
        }
        // recognize logical OR before single pipe
        if (c == '|' && i + 1 < input_.size() && input_[i+1] == '|') {
            if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
            out.push_back({TokenKind::OrIf, "||"});
            ++i;
            continue;
        }
        if (c == ' ' || c == '\t') {
            if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
            continue;
        }
        if (c == '|' ) {
            if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
            out.push_back({TokenKind::Pipe, "|"});
            continue;
        }
        if (c == ';') {
            if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
            out.push_back({TokenKind::Semi, ";"});
            continue;
        }
        if (c == '&') {
            if (i + 1 < input_.size() && input_[i+1] == '&') {
                if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
                out.push_back({TokenKind::AndIf, "&&"});
                ++i;
            } else {
                if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
                out.push_back({TokenKind::Amp, "&"});
            }
            continue;
        }
        if (c == '>') {
            if (i + 1 < input_.size() && input_[i+1] == '>') {
                if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
                out.push_back({TokenKind::RedirectAppend, ">>"});
                ++i;
            } else if (i + 1 < input_.size() && input_[i+1] == '&') {
                if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
                out.push_back({TokenKind::RedirectDupOut, ">&"});
                ++i;
            } else {
                if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
                out.push_back({TokenKind::RedirectOut, ">"});
            }
            continue;
        }
        if (c == '<' && i + 2 < input_.size() && input_[i+1] == '<' && input_[i+2] == '<') {
            if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
            out.push_back({TokenKind::HereString, "<<<"});
            i += 2;
            continue;
        }
        if (c == '<' && i + 1 < input_.size() && input_[i+1] == '<') {
            if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
            if (i + 2 < input_.size() && input_[i+2] == '-') {
                out.push_back({TokenKind::HereDocStrip, "<<-"});
                i += 2;
            } else {
                out.push_back({TokenKind::HereDoc, "<<"});
                i += 1;
            }
            continue;
        }
        if (c == '<') {
            if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
            out.push_back({TokenKind::RedirectIn, "<"});
            continue;
        }
        if (c == '<' && i + 1 < input_.size() && input_[i+1] == '&') {
            if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
            out.push_back({TokenKind::RedirectDupIn, "<&"});
            ++i;
            continue;
        }
        // IO number: digits immediately followed by redirection
        if (std::isdigit(static_cast<unsigned char>(c))) {
            size_t j = i;
            while (j < input_.size() && std::isdigit(static_cast<unsigned char>(input_[j]))) j++;
            if (j < input_.size() && (input_[j] == '>' || input_[j] == '<')) {
                std::string num = input_.substr(i, j - i);
                if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); cur.clear(); cur_had_quotes = false; }
                out.push_back({TokenKind::IONumber, num});
                i = j - 1;
                continue;
            }
        }
        // backslash escape outside quotes
        if (c == '\\' && i + 1 < input_.size()) {
            cur.push_back(input_[i+1]);
            ++i;
            continue;
        }
        cur.push_back(c);
    }
    if (!cur.empty()) { Token t{TokenKind::Word, cur}; t.quoted = cur_had_quotes; out.push_back(t); }
    out.push_back({TokenKind::Eof, ""});
    return out;
}

}


