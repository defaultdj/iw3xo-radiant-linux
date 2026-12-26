#pragma once

#include "iw3xo/text.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace iw3xo::effects {

struct Value {
    enum class Kind { Token, Group };

    Kind kind = Kind::Token;
    text::TokenKind token_kind = text::TokenKind::Word;
    std::string token;
    std::vector<Value> values;
    std::size_t line = 1;
    std::size_t column = 1;
};

struct Statement {
    std::string key;
    std::vector<Value> values;
    std::size_t line = 1;
    std::size_t column = 1;
};

struct Element {
    std::vector<Statement> statements;
    std::size_t line = 1;
    std::size_t column = 1;
};

struct Document {
    int version = 0;
    std::size_t version_line = 1;
    std::vector<Element> elements;
};

struct Diagnostic {
    std::size_t line = 1;
    std::size_t column = 1;
    std::string message;
    bool warning = false;
};

[[nodiscard]] Document parse(const std::string& source,
                             const std::string& source_name = "<memory>");
[[nodiscard]] std::vector<Diagnostic> validate(const Document& document);
[[nodiscard]] std::string normalize(const Document& document);

} // namespace iw3xo::effects
