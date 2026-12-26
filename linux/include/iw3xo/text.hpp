#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace iw3xo::text {

class ParseError final : public std::runtime_error {
public:
    ParseError(std::string source_name, std::size_t line, std::size_t column,
               const std::string& message);

    [[nodiscard]] const std::string& source_name() const noexcept { return source_name_; }
    [[nodiscard]] std::size_t line() const noexcept { return line_; }
    [[nodiscard]] std::size_t column() const noexcept { return column_; }

private:
    std::string source_name_;
    std::size_t line_;
    std::size_t column_;
};

enum class TokenKind {
    Word,
    String,
    LeftBrace,
    RightBrace,
    Semicolon,
    End,
};

struct Token {
    TokenKind kind = TokenKind::End;
    std::string text;
    std::size_t begin = 0;
    std::size_t end = 0;
    std::size_t line = 1;
    std::size_t column = 1;
};

class Lexer {
public:
    Lexer(std::string_view source, std::string source_name = "<memory>");

    [[nodiscard]] std::vector<Token> tokenize();

private:
    void advance();
    void skip_space_and_comments();
    [[nodiscard]] Token read_string();
    [[nodiscard]] Token read_word();
    [[nodiscard]] Token punctuation(TokenKind kind);
    [[nodiscard]] ParseError error(const std::string& message) const;

    std::string_view source_;
    std::string source_name_;
    std::size_t offset_ = 0;
    std::size_t line_ = 1;
    std::size_t column_ = 1;
};

[[nodiscard]] std::string read_file(const std::string& path);
void write_file_atomic(const std::string& path, std::string_view contents);

[[nodiscard]] bool starts_with(std::string_view value, std::string_view prefix);
[[nodiscard]] bool ends_with(std::string_view value, std::string_view suffix);
[[nodiscard]] bool iequals(std::string_view left, std::string_view right);
[[nodiscard]] std::string lowercase(std::string value);
void replace_all(std::string& value, std::string_view needle, std::string_view replacement);

[[nodiscard]] std::string quote(const std::string& value);
[[nodiscard]] std::string json_escape(std::string_view value);

} // namespace iw3xo::text
