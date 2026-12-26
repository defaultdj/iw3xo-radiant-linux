#include "iw3xo/entities.hpp"

#include "iw3xo/text.hpp"

#include <algorithm>
#include <charconv>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace iw3xo::entities {
namespace {

int parse_map_version(const text::Token& token, const std::string& source_name) {
    int version = 0;
    const char* begin = token.text.data();
    const char* end = begin + token.text.size();
    const auto result = std::from_chars(begin, end, version);
    if (result.ec != std::errc() || result.ptr != end) {
        throw text::ParseError(source_name, token.line, token.column,
                               "invalid iwmap version '" + token.text + "'");
    }
    return version;
}

std::vector<float> parse_vector(const std::string& value, std::size_t dimensions) {
    std::istringstream input(value);
    input.imbue(std::locale::classic());
    std::vector<float> result(dimensions, 0.0F);
    for (float& component : result) {
        if (!(input >> component)) {
            return std::vector<float>(dimensions, 0.0F);
        }
    }
    return result;
}

} // namespace

namespace {

// Binary assets (.bsp, .iwi, .xmodel, .ff) contain long NUL-padded fields, and
// the lexer used to walk them as text: a real .xmodel failed with a misleading
// "unterminated quoted string" instead of saying the file is not an iwmap.
void require_text(std::string_view source, const std::string& source_name) {
    if (source.find('\0') != std::string_view::npos) {
        throw text::ParseError(source_name, 1, 1,
                               "file contains binary data (NUL bytes), not an iwmap");
    }
}

// Layer declarations occur only between the iwmap header and the first entity.
// Keep their source range so a future map writer can preserve or update them
// without reformatting the rest of the file.
void parse_layer_header(const std::vector<text::Token>& tokens, std::size_t& index,
                        Document& document) {
    while (index < tokens.size() && tokens[index].kind != text::TokenKind::LeftBrace &&
           tokens[index].kind != text::TokenKind::End) {
        if (tokens[index].kind == text::TokenKind::String && index + 1 < tokens.size() &&
            tokens[index + 1].kind == text::TokenKind::Word &&
            text::iequals(tokens[index + 1].text, "flags")) {
            const text::Token& name = tokens[index];
            const text::Token& flags = tokens[index + 1];
            Layer layer;
            layer.name = name.text;
            layer.source_begin = name.begin;
            layer.source_end = flags.end;
            layer.line = name.line;
            layer.column = name.column;

            const std::size_t value_index = index + 2;
            if (value_index < tokens.size() &&
                tokens[value_index].line == flags.line &&
                (tokens[value_index].kind == text::TokenKind::Word ||
                 tokens[value_index].kind == text::TokenKind::String)) {
                layer.flags = tokens[value_index].text;
                layer.source_end = tokens[value_index].end;
                index = value_index + 1;
            } else {
                index = value_index;
            }
            document.layers.push_back(std::move(layer));
            continue;
        }
        ++index;
    }
}

} // namespace

Document parse(const std::string& source, const std::string& source_name) {
    require_text(source, source_name);
    const auto tokens = text::Lexer(source, source_name).tokenize();
    Document document;
    std::size_t index = 0;

    if (tokens[0].kind == text::TokenKind::Word &&
        text::iequals(tokens[0].text, "iwmap")) {
        if (tokens[1].kind != text::TokenKind::Word) {
            throw text::ParseError(source_name, tokens[0].line, tokens[0].column,
                                   "iwmap header requires a numeric version");
        }
        document.has_map_header = true;
        document.version = parse_map_version(tokens[1], source_name);
        index = 2;
        parse_layer_header(tokens, index, document);
    }

    while (tokens[index].kind != text::TokenKind::End) {
        if (tokens[index].kind == text::TokenKind::RightBrace) {
            throw text::ParseError(source_name, tokens[index].line, tokens[index].column,
                                   "unexpected '}' outside an entity");
        }
        if (tokens[index].kind != text::TokenKind::LeftBrace) {
            // iwmap global properties and comments are outside entity blocks.
            ++index;
            continue;
        }

        const text::Token opening = tokens[index++];
        Entity entity;
        entity.source_begin = opening.begin;
        std::size_t depth = 1;
        std::size_t first_nested_brace = std::string::npos;

        while (true) {
            const text::Token& token = tokens[index];
            if (token.kind == text::TokenKind::End) {
                throw text::ParseError(source_name, opening.line, opening.column,
                                       "unterminated entity block");
            }

            if (token.kind == text::TokenKind::LeftBrace) {
                if (depth == 1) {
                    ++entity.brush_count;
                    if (first_nested_brace == std::string::npos) {
                        first_nested_brace = token.begin;
                    }
                }
                ++depth;
                ++index;
                continue;
            }

            if (token.kind == text::TokenKind::RightBrace) {
                --depth;
                ++index;
                if (depth == 0) {
                    entity.source_end = token.end;
                    entity.insertion_offset = first_nested_brace == std::string::npos
                                                  ? token.begin
                                                  : first_nested_brace;
                    document.entities.push_back(std::move(entity));
                    break;
                }
                continue;
            }

            if (depth == 1 && token.kind == text::TokenKind::String &&
                tokens[index + 1].kind == text::TokenKind::String) {
                const text::Token& key = token;
                const text::Token& value = tokens[index + 1];
                entity.properties.push_back(Property{
                    key.text, value.text, key.begin, key.end, value.begin, value.end});
                index += 2;
                continue;
            }

            ++index;
        }
    }

    return document;
}

const Property* find_property(const Entity& entity, const std::string& key) {
    const auto found = std::find_if(entity.properties.rbegin(), entity.properties.rend(),
                                    [&](const Property& property) {
                                        return text::iequals(property.key, key);
                                    });
    return found == entity.properties.rend() ? nullptr : &*found;
}

std::string property(const Entity& entity, const std::string& key) {
    const Property* found = find_property(entity, key);
    return found == nullptr ? std::string() : found->value;
}

std::string extract(const std::string& source, const Document& document) {
    std::string result;
    for (const Entity& entity : document.entities) {
        result.append(source, entity.source_begin, entity.source_end - entity.source_begin);
        if (!result.empty() && result.back() != '\n') {
            result.push_back('\n');
        }
    }
    return result;
}

std::string set_property(const std::string& source, const Document& document,
                         std::size_t entity_index, const std::string& key,
                         const std::string& value) {
    if (entity_index >= document.entities.size()) {
        throw std::out_of_range("entity index " + std::to_string(entity_index) +
                                " is out of range");
    }
    if (key.empty()) {
        throw std::invalid_argument("entity property key cannot be empty");
    }
    if (key.find('\0') != std::string::npos || value.find('\0') != std::string::npos) {
        throw std::invalid_argument("entity property keys and values cannot contain NUL");
    }

    const Entity& entity = document.entities[entity_index];
    std::size_t property_index = entity.properties.size();
    for (std::size_t index = entity.properties.size(); index > 0; --index) {
        if (text::iequals(entity.properties[index - 1].key, key)) {
            property_index = index - 1;
            break;
        }
    }

    std::string result = source;
    if (property_index != entity.properties.size()) {
        const Property& property = entity.properties[property_index];
        result.replace(property.value_begin, property.value_end - property.value_begin,
                       text::quote(value));
    } else {
        std::size_t insertion_offset = entity.insertion_offset;
        std::size_t line_begin = 0;
        if (insertion_offset > 0) {
            const std::size_t previous_newline = source.rfind('\n', insertion_offset - 1);
            line_begin = previous_newline == std::string::npos ? 0 : previous_newline + 1;
        }
        const bool only_indentation =
            std::all_of(source.begin() + static_cast<std::ptrdiff_t>(line_begin),
                        source.begin() + static_cast<std::ptrdiff_t>(insertion_offset),
                        [](char character) { return character == ' ' || character == '\t' || character == '\r'; });

        // Keep the file's line ending style: inserting a bare LF into a CRLF map
        // produces mixed endings that every Windows tool then rewrites.
        const std::string eol = source.find("\r\n") != std::string::npos ? "\r\n" : "\n";

        std::string prefix;
        if (only_indentation) {
            insertion_offset = line_begin;
        } else if (insertion_offset > 0 && source[insertion_offset - 1] != '\n') {
            prefix = eol;
        }

        std::string insertion = prefix + "\t" + text::quote(key) + " " +
                                text::quote(value) + eol;
        result.insert(insertion_offset, insertion);
    }

    // Never write a malformed map, even if a caller supplied unusual source
    // formatting or an index into a stale document.
    static_cast<void>(parse(result));
    return result;
}

std::vector<ScriptModel> script_models(const Document& document, bool include_dynamic,
                                       bool include_prefabs) {
    std::vector<ScriptModel> result;
    result.reserve(32);

    for (std::size_t index = 0; index < document.entities.size(); ++index) {
        const Entity& entity = document.entities[index];
        const std::string classname = text::lowercase(property(entity, "classname"));
        const bool dynamic = classname == "dyn_model";
        const bool prefab = classname == "misc_prefab";
        if ((classname.find("script_model") == std::string::npos &&
             !(include_dynamic && dynamic) && !(include_prefabs && prefab)) ||
            find_property(entity, "script_exploder") != nullptr ||
            find_property(entity, "script_gameobjectname") != nullptr) {
            continue;
        }

        const Property* model = find_property(entity, "model");
        if (model == nullptr || model->value.empty() || model->value.front() == '*') {
            continue;
        }

        ScriptModel script_model;
        script_model.entity_index = index;
        script_model.classname = property(entity, "classname");
        script_model.model = model->value;
        script_model.dynamic = dynamic;
        script_model.prefab = prefab;

        const auto origin = parse_vector(property(entity, "origin"), 3);
        const auto angles = parse_vector(property(entity, "angles"), 3);
        std::copy_n(origin.begin(), 3, script_model.origin);
        std::copy_n(angles.begin(), 3, script_model.angles);
        result.push_back(std::move(script_model));
    }

    return result;
}

bool looks_like_map(const Document& document) {
    if (document.has_map_header) {
        return true;
    }
    for (const Entity& entity : document.entities) {
        if (find_property(entity, "classname") != nullptr ||
            find_property(entity, "def") != nullptr) {
            return true;
        }
    }
    return false;
}

} // namespace iw3xo::entities
