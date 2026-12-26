#include "iw3xo/text.hpp"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace iw3xo::text {
namespace {

std::string format_error(const std::string& source_name, std::size_t line,
                         std::size_t column, const std::string& message) {
    return source_name + ":" + std::to_string(line) + ":" +
           std::to_string(column) + ": " + message;
}

bool is_comment_start(std::string_view source, std::size_t offset) {
    if (offset + 1 >= source.size() || source[offset] != '/') {
        return false;
    }
    return source[offset + 1] == '/' || source[offset + 1] == '*';
}

void throw_system_error(const std::string& operation, int error) {
    throw std::runtime_error(operation + ": " + std::strerror(error));
}

} // namespace

ParseError::ParseError(std::string source_name, std::size_t line,
                       std::size_t column, const std::string& message)
    : std::runtime_error(format_error(source_name, line, column, message)),
      source_name_(std::move(source_name)), line_(line), column_(column) {}

Lexer::Lexer(std::string_view source, std::string source_name)
    : source_(source), source_name_(std::move(source_name)) {}

void Lexer::advance() {
    if (offset_ >= source_.size()) {
        return;
    }
    if (source_[offset_++] == '\n') {
        ++line_;
        column_ = 1;
    } else {
        ++column_;
    }
}

ParseError Lexer::error(const std::string& message) const {
    return ParseError(source_name_, line_, column_, message);
}

void Lexer::skip_space_and_comments() {
    while (offset_ < source_.size()) {
        const unsigned char current = static_cast<unsigned char>(source_[offset_]);
        if (std::isspace(current)) {
            advance();
            continue;
        }

        if (offset_ + 1 < source_.size() && source_[offset_] == '/' &&
            source_[offset_ + 1] == '/') {
            advance();
            advance();
            while (offset_ < source_.size() && source_[offset_] != '\n') {
                advance();
            }
            continue;
        }

        if (offset_ + 1 < source_.size() && source_[offset_] == '/' &&
            source_[offset_ + 1] == '*') {
            const auto comment_line = line_;
            const auto comment_column = column_;
            advance();
            advance();
            bool closed = false;
            while (offset_ < source_.size()) {
                if (offset_ + 1 < source_.size() && source_[offset_] == '*' &&
                    source_[offset_ + 1] == '/') {
                    advance();
                    advance();
                    closed = true;
                    break;
                }
                advance();
            }
            if (!closed) {
                throw ParseError(source_name_, comment_line, comment_column,
                                 "unterminated block comment");
            }
            continue;
        }

        break;
    }
}

Token Lexer::punctuation(TokenKind kind) {
    Token token;
    token.kind = kind;
    token.text = source_.substr(offset_, 1);
    token.begin = offset_;
    token.line = line_;
    token.column = column_;
    advance();
    token.end = offset_;
    return token;
}

Token Lexer::read_string() {
    Token token;
    token.kind = TokenKind::String;
    token.begin = offset_;
    token.line = line_;
    token.column = column_;
    advance(); // opening quote

    while (offset_ < source_.size()) {
        const char current = source_[offset_];
        if (current == '"') {
            advance();
            token.end = offset_;
            return token;
        }

        if (current == '\\') {
            const auto escape_line = line_;
            const auto escape_column = column_;
            advance();
            if (offset_ >= source_.size()) {
                throw ParseError(source_name_, escape_line, escape_column,
                                 "unterminated escape sequence in string");
            }

            const char escaped = source_[offset_];
            switch (escaped) {
            case '\\':
            case '"':
                token.text.push_back(escaped);
                advance();
                break;
            case 'n':
                token.text.push_back('\n');
                advance();
                break;
            case 'r':
                token.text.push_back('\r');
                advance();
                break;
            case 't':
                token.text.push_back('\t');
                advance();
                break;
            default:
                // Preserve unknown Quake escapes instead of silently dropping
                // the backslash (for example, a literal Windows path).
                token.text.push_back('\\');
                token.text.push_back(escaped);
                advance();
                advance();
                break;
            }
            continue;
        }

        token.text.push_back(current);
        advance();
    }

    throw ParseError(source_name_, token.line, token.column,
                     "unterminated quoted string");
}

Token Lexer::read_word() {
    Token token;
    token.kind = TokenKind::Word;
    token.begin = offset_;
    token.line = line_;
    token.column = column_;

    while (offset_ < source_.size()) {
        const unsigned char current = static_cast<unsigned char>(source_[offset_]);
        if (std::isspace(current) || source_[offset_] == '{' ||
            source_[offset_] == '}' || source_[offset_] == ';' ||
            source_[offset_] == '"' || is_comment_start(source_, offset_)) {
            break;
        }
        token.text.push_back(source_[offset_]);
        advance();
    }

    if (token.text.empty()) {
        throw error("unexpected character '" + std::string(1, source_[offset_]) + "'");
    }
    token.end = offset_;
    return token;
}

std::vector<Token> Lexer::tokenize() {
    // A UTF-8 byte order mark is common in maps saved by Windows editors. Skip
    // it so that the 'iwmap' header is still recognised and its version is
    // validated instead of being silently treated as a comment or a word.
    if (offset_ == 0 && source_.size() >= 3 &&
        static_cast<unsigned char>(source_[0]) == 0xEF &&
        static_cast<unsigned char>(source_[1]) == 0xBB &&
        static_cast<unsigned char>(source_[2]) == 0xBF) {
        offset_ = 3;
        column_ = 1;
    }

    std::vector<Token> tokens;
    while (true) {
        skip_space_and_comments();
        if (offset_ >= source_.size()) {
            Token end;
            end.kind = TokenKind::End;
            end.begin = offset_;
            end.end = offset_;
            end.line = line_;
            end.column = column_;
            tokens.push_back(std::move(end));
            return tokens;
        }

        switch (source_[offset_]) {
        case '{':
            tokens.push_back(punctuation(TokenKind::LeftBrace));
            break;
        case '}':
            tokens.push_back(punctuation(TokenKind::RightBrace));
            break;
        case ';':
            tokens.push_back(punctuation(TokenKind::Semicolon));
            break;
        case '"':
            tokens.push_back(read_string());
            break;
        default:
            tokens.push_back(read_word());
            break;
        }
    }
}

std::string read_file(const std::string& path) {
    // Reject directories and special files up front: opening a directory with
    // ifstream "succeeds" on Linux and yields empty contents, which used to make
    // 'entities validate DIR' report success, while FIFOs or /dev/zero could
    // block or exhaust memory.
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0) {
        throw std::runtime_error("cannot open '" + path + "' for reading: " +
                                 std::strerror(errno));
    }
    if (!S_ISREG(info.st_mode)) {
        throw std::runtime_error("cannot open '" + path +
                                 "' for reading: not a regular file");
    }

    std::ifstream input(path, std::ios::binary);
    if (!input) {
        throw std::runtime_error("cannot open '" + path + "' for reading");
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    if (input.bad()) {
        throw std::runtime_error("failed while reading '" + path + "'");
    }
    return buffer.str();
}

void write_file_atomic(const std::string& path, std::string_view contents) {
    namespace fs = std::filesystem;
    fs::path destination(path);

    // Write through symlinks. rename() would otherwise replace the link with a
    // regular file and leave the real map untouched, so editing a symlinked map
    // silently "succeeded" without changing the target.
    std::error_code link_error;
    if (fs::is_symlink(fs::symlink_status(destination, link_error))) {
        std::error_code resolve_error;
        const fs::path resolved = fs::weakly_canonical(destination, resolve_error);
        if (!resolve_error && !resolved.empty()) {
            destination = resolved;
        }
    }

    std::error_code error;
    const fs::path parent = destination.has_parent_path()
                                ? destination.parent_path()
                                : fs::path(".");
    fs::create_directories(parent, error);
    if (error) {
        throw std::runtime_error("cannot create directory '" + parent.string() +
                                 "': " + error.message());
    }

    mode_t mode = 0644;
    struct stat destination_stat {};
    if (::stat(destination.c_str(), &destination_stat) == 0) {
        mode = destination_stat.st_mode & 07777;
    }

    static unsigned long counter = 0;
    fs::path temporary;
    int descriptor = -1;
    for (int attempt = 0; attempt < 100; ++attempt) {
        temporary = parent / ("." + destination.filename().string() + ".tmp." +
                              std::to_string(::getpid()) + "." +
                              std::to_string(++counter));
        descriptor = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                            0600);
        if (descriptor >= 0) {
            break;
        }
        if (errno != EEXIST) {
            throw_system_error("cannot create temporary file for '" + path + "'", errno);
        }
    }
    if (descriptor < 0) {
        throw std::runtime_error("cannot allocate a unique temporary file for '" + path + "'");
    }

    const auto fail = [&](const std::string& operation, int error_number) {
        const int saved_error = error_number;
        ::close(descriptor);
        ::unlink(temporary.c_str());
        throw_system_error(operation + " '" + path + "'", saved_error);
    };

    std::size_t written = 0;
    while (written < contents.size()) {
        const ssize_t result = ::write(descriptor, contents.data() + written,
                                       contents.size() - written);
        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            fail("cannot write", errno);
        }
        if (result == 0) {
            fail("cannot write", EIO);
        }
        written += static_cast<std::size_t>(result);
    }

    if (::fchmod(descriptor, mode) != 0) {
        fail("cannot set permissions on", errno);
    }
    if (::fsync(descriptor) != 0) {
        fail("cannot flush", errno);
    }
    if (::close(descriptor) != 0) {
        descriptor = -1;
        ::unlink(temporary.c_str());
        throw_system_error("cannot close '" + path + "'", errno);
    }
    descriptor = -1;

    if (::rename(temporary.c_str(), destination.c_str()) != 0) {
        const int saved_error = errno;
        ::unlink(temporary.c_str());
        throw_system_error("cannot replace '" + path + "'", saved_error);
    }
}

bool starts_with(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() &&
           value.substr(0, prefix.size()) == prefix;
}

bool ends_with(std::string_view value, std::string_view suffix) {
    return value.size() >= suffix.size() &&
           value.substr(value.size() - suffix.size()) == suffix;
}

bool iequals(std::string_view left, std::string_view right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(), [](char a, char b) {
               return std::tolower(static_cast<unsigned char>(a)) ==
                      std::tolower(static_cast<unsigned char>(b));
           });
}

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](char character) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    });
    return value;
}

void replace_all(std::string& value, std::string_view needle,
                 std::string_view replacement) {
    if (needle.empty()) {
        return;
    }
    std::size_t position = 0;
    while ((position = value.find(needle, position)) != std::string::npos) {
        value.replace(position, needle.size(), replacement);
        position += replacement.size();
    }
}

std::string quote(const std::string& value) {
    std::string result;
    result.reserve(value.size() + 2);
    result.push_back('"');
    for (const char character : value) {
        switch (character) {
        case '\\':
            result += "\\\\";
            break;
        case '"':
            result += "\\\"";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            result.push_back(character);
            break;
        }
    }
    result.push_back('"');
    return result;
}

std::string json_escape(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    constexpr char hex[] = "0123456789abcdef";
    for (const unsigned char character : value) {
        switch (character) {
        case '"':
            result += "\\\"";
            break;
        case '\\':
            result += "\\\\";
            break;
        case '\b':
            result += "\\b";
            break;
        case '\f':
            result += "\\f";
            break;
        case '\n':
            result += "\\n";
            break;
        case '\r':
            result += "\\r";
            break;
        case '\t':
            result += "\\t";
            break;
        default:
            if (character < 0x20) {
                result += "\\u00";
                result.push_back(hex[(character >> 4) & 0x0f]);
                result.push_back(hex[character & 0x0f]);
            } else {
                result.push_back(static_cast<char>(character));
            }
            break;
        }
    }
    return result;
}

} // namespace iw3xo::text
