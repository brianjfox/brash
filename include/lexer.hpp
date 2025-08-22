#pragma once
#include <string>
#include <vector>

namespace NewShell {

enum class TokenKind {
    Word,
    Pipe,
    AndIf,
    OrIf,
    Semi,
    Amp,
    IONumber,
    RedirectIn,
    RedirectOut,
    RedirectAppend,
    RedirectDupOut,
    RedirectDupIn,
    HereString,
    HereDoc,
    HereDocStrip,
    Eof,
};

struct Token {
    TokenKind kind;
    std::string text;
    bool quoted = false;
};

class Lexer {
public:
    explicit Lexer(const std::string& input);
    std::vector<Token> tokenize();
private:
    const std::string input_;
};

}


