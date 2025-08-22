#pragma once
#include "lexer.hpp"
#include "ast.hpp"
#include <memory>
#include <vector>

namespace NewShell {

class Parser {
public:
    explicit Parser(const std::vector<Token>& tokens);
    std::unique_ptr<Ast> parse();
private:
    const std::vector<Token>& t_;
    size_t i_ = 0;
};

}


