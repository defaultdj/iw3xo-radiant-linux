#include "iw3xo/effects.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <locale>
#include <set>
#include <sstream>
#include <string_view>

namespace iw3xo::effects {
namespace {

Value token_value(const text::Token& token) {
    Value value;
    value.kind = Value::Kind::Token;
    value.token_kind = token.kind;
    value.token = token.text;
    value.line = token.line;
    value.column = token.column;
    return value;
}

class Parser {
public:
    Parser(const std::string& source, std::string source_name)
        : tokens_(text::Lexer(source, source_name).tokenize()),
          source_name_(std::move(source_name)) {}

    Document parse_document() {
        Document document;
        if (current().kind != text::TokenKind::Word ||
            !text::iequals(current().text, "iwfx")) {
            fail("effect must start with 'iwfx'");
        }
        ++index_;

        if (current().kind != text::TokenKind::Word) {
            fail("iwfx header requires a numeric version");
        }
        document.version_line = current().line;
        document.version = parse_version(current());
        ++index_;
        if (current().kind == text::TokenKind::Semicolon) {
            ++index_;
        }

        while (current().kind != text::TokenKind::End) {
            if (current().kind != text::TokenKind::LeftBrace) {
                fail("expected '{' to start an effect element");
            }
            document.elements.push_back(parse_element());
        }
        return document;
    }

private:
    const text::Token& current() const { return tokens_[index_]; }

    [[noreturn]] void fail(const std::string& message) const {
        throw text::ParseError(source_name_, current().line, current().column, message);
    }

    int parse_version(const text::Token& token) const {
        int version = 0;
        const char* begin = token.text.data();
        const char* end = begin + token.text.size();
        const auto result = std::from_chars(begin, end, version);
        if (result.ec != std::errc() || result.ptr != end) {
            throw text::ParseError(source_name_, token.line, token.column,
                                   "invalid iwfx version '" + token.text + "'");
        }
        return version;
    }

    Element parse_element() {
        const text::Token opening = current();
        ++index_;
        Element element;
        element.line = opening.line;
        element.column = opening.column;

        while (current().kind != text::TokenKind::RightBrace) {
            if (current().kind == text::TokenKind::End) {
                throw text::ParseError(source_name_, opening.line, opening.column,
                                       "unterminated effect element");
            }
            if (current().kind == text::TokenKind::Semicolon) {
                ++index_;
                continue;
            }
            element.statements.push_back(parse_statement());
        }
        ++index_;
        if (current().kind == text::TokenKind::Semicolon) {
            ++index_;
        }
        return element;
    }

    Statement parse_statement() {
        if (current().kind != text::TokenKind::Word) {
            fail("expected an effect field name");
        }
        Statement statement;
        statement.key = current().text;
        statement.line = current().line;
        statement.column = current().column;
        ++index_;

        while (current().kind != text::TokenKind::Semicolon) {
            switch (current().kind) {
            case text::TokenKind::Word:
            case text::TokenKind::String:
                statement.values.push_back(token_value(current()));
                ++index_;
                break;
            case text::TokenKind::LeftBrace:
                statement.values.push_back(parse_group());
                break;
            case text::TokenKind::RightBrace:
                fail("expected ';' after effect field '" + statement.key + "'");
            case text::TokenKind::End:
                fail("unterminated effect field '" + statement.key + "'");
            case text::TokenKind::Semicolon:
                break;
            }
        }
        ++index_;
        return statement;
    }

    Value parse_group() {
        const text::Token opening = current();
        ++index_;
        Value group;
        group.kind = Value::Kind::Group;
        group.line = opening.line;
        group.column = opening.column;

        while (current().kind != text::TokenKind::RightBrace) {
            switch (current().kind) {
            case text::TokenKind::Word:
            case text::TokenKind::String:
                group.values.push_back(token_value(current()));
                ++index_;
                break;
            case text::TokenKind::LeftBrace:
                group.values.push_back(parse_group());
                break;
            case text::TokenKind::Semicolon:
                ++index_;
                break;
            case text::TokenKind::End:
                throw text::ParseError(source_name_, opening.line, opening.column,
                                       "unterminated effect group");
            case text::TokenKind::RightBrace:
                break;
            }
        }
        ++index_;
        return group;
    }

    std::vector<text::Token> tokens_;
    std::string source_name_;
    std::size_t index_ = 0;
};

enum class FieldKind {
    Name,
    String,
    Flags,
    Integer,
    Float,
    IntegerRange,
    FloatRange,
    Vector3,
    Graph,
    Trail,
    Visual,
    Light,
};

struct FieldSpec {
    std::string_view name;
    FieldKind kind;
    int argument = 0;
    float minimum = 0.0F;
    float maximum = 0.0F;
};

constexpr std::array<FieldSpec, 69> field_specs{{
    {"name", FieldKind::Name},
    {"editorFlags", FieldKind::Flags},
    {"flags", FieldKind::Flags},
    {"spawnRange", FieldKind::FloatRange},
    {"fadeInRange", FieldKind::FloatRange},
    {"fadeOutRange", FieldKind::FloatRange},
    {"spawnFrustumCullRadius", FieldKind::Float},
    {"spawnLooping", FieldKind::IntegerRange},
    {"spawnOneShot", FieldKind::IntegerRange},
    {"spawnDelayMsec", FieldKind::IntegerRange},
    {"lifeSpanMsec", FieldKind::IntegerRange},
    {"spawnOrgX", FieldKind::FloatRange},
    {"spawnOrgY", FieldKind::FloatRange},
    {"spawnOrgZ", FieldKind::FloatRange},
    {"spawnOffsetRadius", FieldKind::FloatRange},
    {"spawnOffsetHeight", FieldKind::FloatRange},
    {"spawnAnglePitch", FieldKind::FloatRange},
    {"spawnAngleYaw", FieldKind::FloatRange},
    {"spawnAngleRoll", FieldKind::FloatRange},
    {"angleVelPitch", FieldKind::FloatRange},
    {"angleVelYaw", FieldKind::FloatRange},
    {"angleVelRoll", FieldKind::FloatRange},
    {"initialRot", FieldKind::FloatRange},
    {"gravity", FieldKind::FloatRange},
    {"elasticity", FieldKind::FloatRange},
    {"atlasBehavior", FieldKind::Flags},
    {"atlasIndex", FieldKind::Integer},
    {"atlasFps", FieldKind::Integer},
    {"atlasLoopCount", FieldKind::Integer},
    {"atlasColIndexBits", FieldKind::Integer},
    {"atlasRowIndexBits", FieldKind::Integer},
    {"atlasEntryCount", FieldKind::Integer},
    {"velGraph0X", FieldKind::Graph, 1, -0.5F, 0.5F},
    {"velGraph0Y", FieldKind::Graph, 1, -0.5F, 0.5F},
    {"velGraph0Z", FieldKind::Graph, 1, -0.5F, 0.5F},
    {"velGraph1X", FieldKind::Graph, 1, -0.5F, 0.5F},
    {"velGraph1Y", FieldKind::Graph, 1, -0.5F, 0.5F},
    {"velGraph1Z", FieldKind::Graph, 1, -0.5F, 0.5F},
    {"rotGraph", FieldKind::Graph, 1, -0.5F, 0.5F},
    {"sizeGraph0", FieldKind::Graph, 1, 0.0F, 1.0F},
    {"sizeGraph1", FieldKind::Graph, 1, 0.0F, 1.0F},
    {"scaleGraph", FieldKind::Graph, 1, 0.0F, 1.0F},
    {"colorGraph", FieldKind::Graph, 3, 0.0F, 1.0F},
    {"alphaGraph", FieldKind::Graph, 1, 0.0F, 1.0F},
    {"lightingFrac", FieldKind::Float},
    {"collOffset", FieldKind::Vector3},
    {"collRadius", FieldKind::Float},
    {"fxOnImpact", FieldKind::String},
    {"fxOnDeath", FieldKind::String},
    {"sortOrder", FieldKind::Integer},
    {"emission", FieldKind::String},
    {"emitDist", FieldKind::FloatRange},
    {"emitDistVariance", FieldKind::FloatRange},
    {"trailRepeatTime", FieldKind::Float},
    {"trailSplitDist", FieldKind::Integer},
    {"trailScrollTime", FieldKind::Float},
    {"trailRepeatDist", FieldKind::Integer},
    {"trailDef", FieldKind::Trail},
    {"billboardSprite", FieldKind::Visual},
    {"orientedSprite", FieldKind::Visual},
    {"cloud", FieldKind::Visual},
    {"tail", FieldKind::Visual},
    {"trail", FieldKind::Visual},
    {"decal", FieldKind::Visual, 16},
    {"model", FieldKind::Visual},
    {"light", FieldKind::Light},
    {"spotLight", FieldKind::Light},
    {"runner", FieldKind::Visual},
    {"sound", FieldKind::Visual},
}};

struct FlagSpec {
    std::string_view name;
    int type;
};

constexpr std::array<FlagSpec, 41> flag_specs{{
    {"looping", 0}, {"useRandColor", 0}, {"useRandAlpha", 0},
    {"useRandSize0", 0}, {"useRandSize1", 0}, {"useRandScale", 0},
    {"useRandRotDelta", 0}, {"modColorByAlpha", 0}, {"useRandVel0", 0},
    {"useRandVel1", 0}, {"useBackCompatVel", 0}, {"absVel0", 0},
    {"absVel1", 0}, {"playOnTouch", 0}, {"playOnDeath", 0},
    {"playOnRun", 0}, {"boundingSphere", 0}, {"useItemClip", 0},
    {"disabled", 0},
    {"spawnRelative", 1}, {"spawnFrustumCull", 1}, {"runnerUsesRandRot", 1},
    {"spawnOffsetNone", 1}, {"spawnOffsetSphere", 1}, {"spawnOffsetCylinder", 1},
    {"runRelToWorld", 1}, {"runRelToSpawn", 1}, {"runRelToEffect", 1},
    {"runRelToOffset", 1}, {"useCollision", 1}, {"dieOnTouch", 1},
    {"drawPastFog", 1}, {"drawWithViewModel", 1}, {"blocksSight", 1},
    {"modelUsesPhysics", 1}, {"nonUniformScale", 1},
    {"startFixed", 2}, {"startRandom", 2}, {"startIndexed", 2},
    {"playOverLife", 2}, {"loopOnlyNTimes", 2},
}};

const FieldSpec* find_field(std::string_view name) {
    const auto found = std::find_if(field_specs.begin(), field_specs.end(),
                                    [&](const FieldSpec& spec) { return spec.name == name; });
    return found == field_specs.end() ? nullptr : &*found;
}

bool is_token(const Value& value) {
    return value.kind == Value::Kind::Token &&
           (value.token_kind == text::TokenKind::Word ||
            value.token_kind == text::TokenKind::String);
}

bool parse_integer(const Value& value, int& result) {
    if (!is_token(value)) {
        return false;
    }
    std::string_view input(value.token);
    if (!input.empty() && input.front() == '+') {
        input.remove_prefix(1);
    }
    if (input.empty()) {
        return false;
    }
    const char* begin = input.data();
    const char* end = begin + input.size();
    const auto parsed = std::from_chars(begin, end, result);
    return parsed.ec == std::errc() && parsed.ptr == end;
}

bool parse_float(const Value& value, float& result) {
    if (!is_token(value)) {
        return false;
    }
    std::string_view input(value.token);
    if (!input.empty() && input.front() == '+') {
        input.remove_prefix(1);
    }
    if (input.empty()) {
        return false;
    }
    const char* begin = input.data();
    const char* end = begin + input.size();
    const auto parsed = std::from_chars(begin, end, result, std::chars_format::general);
    return parsed.ec == std::errc() && parsed.ptr == end && std::isfinite(result);
}

class Validator {
public:
    explicit Validator(std::vector<Diagnostic>& diagnostics) : diagnostics_(diagnostics) {}

    void run(const Document& document) {
        if (document.version != 1 && document.version != 2) {
            error(document.version_line, 1,
                  "unsupported iwfx version " + std::to_string(document.version) +
                      " (supported versions: 1 and 2)");
        }
        if (document.elements.size() > 32) {
            error(document.version_line, 1, "an effect cannot contain more than 32 elements");
        }
        for (const Element& element : document.elements) {
            validate_element(element);
        }
    }

private:
    void error(std::size_t line, std::size_t column, const std::string& message) {
        diagnostics_.push_back(Diagnostic{line, column, message, false});
    }

    void warning(std::size_t line, std::size_t column, const std::string& message) {
        diagnostics_.push_back(Diagnostic{line, column, message, true});
    }

    bool count(const Statement& statement, std::size_t expected) {
        if (statement.values.size() == expected) {
            return true;
        }
        error(statement.line, statement.column,
              "field '" + statement.key + "' expects " + std::to_string(expected) +
                  " value(s), got " + std::to_string(statement.values.size()));
        return false;
    }

    void numeric(const Value& value, bool integer, const std::string& field) {
        int integer_value = 0;
        float float_value = 0.0F;
        const bool valid = integer ? parse_integer(value, integer_value)
                                   : parse_float(value, float_value);
        if (!valid) {
            error(value.line, value.column,
                  "field '" + field + "' contains a non-" +
                      (integer ? "integer" : "numeric") + " value '" + value.token + "'");
        }
    }

    void validate_flags(const Statement& statement) {
        const bool atlas = statement.key == "atlasBehavior";
        for (const Value& value : statement.values) {
            if (!is_token(value)) {
                error(value.line, value.column, "flag groups are not allowed in '" + statement.key + "'");
                continue;
            }
            const auto flag = std::find_if(flag_specs.begin(), flag_specs.end(),
                                           [&](const FlagSpec& spec) {
                                               return text::iequals(spec.name, value.token);
                                           });
            const bool allowed = flag != flag_specs.end() &&
                                 (atlas ? flag->type == 2 : flag->type != 2);
            if (!allowed) {
                error(value.line, value.column,
                      "unknown or misplaced flag '" + value.token + "' in '" + statement.key + "'");
            }
        }
    }

    void validate_curve(const Value& curve, const FieldSpec& spec,
                        const std::string& field) {
        std::vector<const Value*> values;
        for (const Value& value : curve.values) {
            if (value.kind == Value::Kind::Group) {
                error(value.line, value.column, "nested groups are not allowed in curve '" + field + "'");
            } else {
                values.push_back(&value);
            }
        }
        const std::size_t stride = static_cast<std::size_t>(spec.argument + 1);
        if (values.empty() || values.size() % stride != 0) {
            error(curve.line, curve.column,
                  "curve '" + field + "' has an incomplete key; expected " +
                      std::to_string(stride) + " values per key");
            return;
        }
        const std::size_t key_count = values.size() / stride;
        if (key_count < 2) {
            error(curve.line, curve.column, "curve '" + field + "' needs at least two keys");
            return;
        }

        std::vector<float> numbers;
        numbers.reserve(values.size());
        for (const Value* value : values) {
            float number = 0.0F;
            if (!parse_float(*value, number)) {
                error(value->line, value->column,
                      "curve '" + field + "' contains a non-numeric value");
                return;
            }
            numbers.push_back(number);
        }

        float previous_time = 0.0F;
        for (std::size_t key = 0; key < key_count; ++key) {
            const float time = numbers[key * stride];
            if ((key == 0 && time != 0.0F) || (key + 1 == key_count && time != 1.0F)) {
                error(curve.line, curve.column,
                      "curve '" + field + "' must start at time 0 and end at time 1");
            }
            if (key > 0 && time <= previous_time) {
                error(curve.line, curve.column,
                      "curve '" + field + "' key times must be strictly increasing");
            }
            previous_time = time;
            for (int dimension = 0; dimension < spec.argument; ++dimension) {
                const float number = numbers[key * stride + 1 + static_cast<std::size_t>(dimension)];
                if (number < spec.minimum || number > spec.maximum) {
                    warning(curve.line, curve.column,
                            "curve '" + field + "' value is outside [" +
                                std::to_string(spec.minimum) + ", " +
                                std::to_string(spec.maximum) +
                                "]; the game loader clamps it");
                }
            }
        }
    }

    void validate_graph(const Statement& statement, const FieldSpec& spec) {
        if (!count(statement, 2)) {
            return;
        }
        float scale = 0.0F;
        if (!parse_float(statement.values[0], scale)) {
            error(statement.values[0].line, statement.values[0].column,
                  "graph '" + statement.key + "' has an invalid scale");
        }
        if (statement.values[1].kind != Value::Kind::Group) {
            error(statement.line, statement.column,
                  "graph '" + statement.key + "' requires an outer curve group");
            return;
        }
        const auto& curves = statement.values[1].values;
        if (curves.size() != 2 || curves[0].kind != Value::Kind::Group ||
            curves[1].kind != Value::Kind::Group) {
            error(statement.line, statement.column,
                  "graph '" + statement.key + "' must contain exactly two curves");
            return;
        }
        validate_curve(curves[0], spec, statement.key);
        validate_curve(curves[1], spec, statement.key);
    }

    std::vector<const Value*> flat_values(const Value& group, const std::string& field) {
        std::vector<const Value*> result;
        for (const Value& value : group.values) {
            if (value.kind == Value::Kind::Group) {
                error(value.line, value.column, "unexpected nested group in '" + field + "'");
            } else {
                result.push_back(&value);
            }
        }
        return result;
    }

    void validate_trail(const Statement& statement) {
        if (!count(statement, 2) || statement.values[0].kind != Value::Kind::Group ||
            statement.values[1].kind != Value::Kind::Group) {
            error(statement.line, statement.column,
                  "trailDef requires vertex and index groups");
            return;
        }
        const auto vertices = flat_values(statement.values[0], statement.key);
        const auto indices = flat_values(statement.values[1], statement.key);
        if (vertices.size() % 3 != 0) {
            error(statement.values[0].line, statement.values[0].column,
                  "trailDef vertices must contain x, y and texture coordinate triples");
        }
        const std::size_t vertex_count = vertices.size() / 3;
        if (vertex_count > 64) {
            error(statement.values[0].line, statement.values[0].column,
                  "trailDef supports at most 64 vertices");
        }
        if (indices.size() > 128) {
            error(statement.values[1].line, statement.values[1].column,
                  "trailDef supports at most 128 indices");
        }
        for (const Value* value : vertices) {
            float number = 0.0F;
            if (!parse_float(*value, number)) {
                error(value->line, value->column, "trailDef contains a non-numeric vertex");
            }
        }
        for (const Value* value : indices) {
            int index = 0;
            if (!parse_integer(*value, index) || index < 0 || index > 65535) {
                error(value->line, value->column, "trailDef contains an invalid index");
            } else if (vertex_count > 0 && static_cast<std::size_t>(index) >= vertex_count) {
                error(value->line, value->column, "trailDef index is outside the vertex array");
            }
        }
    }

    void validate_visual(const Statement& statement, const FieldSpec& spec) {
        if (spec.kind == FieldKind::Light) {
            if (!statement.values.empty()) {
                error(statement.line, statement.column,
                      "light type '" + statement.key + "' does not take values");
            }
            return;
        }
        if (!count(statement, 1) || statement.values[0].kind != Value::Kind::Group) {
            error(statement.line, statement.column,
                  "visual type '" + statement.key + "' requires one asset group");
            return;
        }
        const auto& assets = statement.values[0].values;
        const std::size_t limit = spec.argument == 16 ? 16 : 32;
        if (assets.size() > limit) {
            error(statement.values[0].line, statement.values[0].column,
                  "visual type '" + statement.key + "' supports at most " +
                      std::to_string(limit) + " assets");
        }
        for (const Value& asset : assets) {
            if (!is_token(asset) || asset.token.empty()) {
                error(asset.line, asset.column,
                      "visual asset names must be non-empty strings");
            }
        }
    }

    void validate_element(const Element& element) {
        std::set<std::string> seen;
        const Statement* visual = nullptr;
        bool has_name = false;

        for (const Statement& statement : element.statements) {
            const FieldSpec* spec = find_field(statement.key);
            if (spec == nullptr) {
                error(statement.line, statement.column,
                      "unknown effect field '" + statement.key + "'");
                continue;
            }
            if (!seen.insert(statement.key).second) {
                error(statement.line, statement.column,
                      "duplicate effect field '" + statement.key + "'");
            }

            switch (spec->kind) {
            case FieldKind::Name:
                has_name = true;
                if (count(statement, 1) &&
                    (!is_token(statement.values[0]) || statement.values[0].token.empty())) {
                    error(statement.values[0].line, statement.values[0].column,
                          "effect element name must be a non-empty string");
                }
                break;
            case FieldKind::String:
                if (count(statement, 1) && !is_token(statement.values[0])) {
                    error(statement.values[0].line, statement.values[0].column,
                          "field '" + statement.key + "' requires a string value");
                }
                break;
            case FieldKind::Flags:
                validate_flags(statement);
                break;
            case FieldKind::Integer:
                if (count(statement, 1)) numeric(statement.values[0], true, statement.key);
                break;
            case FieldKind::Float:
                if (count(statement, 1)) numeric(statement.values[0], false, statement.key);
                break;
            case FieldKind::IntegerRange:
                if (count(statement, 2)) {
                    numeric(statement.values[0], true, statement.key);
                    numeric(statement.values[1], true, statement.key);
                }
                break;
            case FieldKind::FloatRange:
                if (count(statement, 2)) {
                    numeric(statement.values[0], false, statement.key);
                    numeric(statement.values[1], false, statement.key);
                }
                break;
            case FieldKind::Vector3:
                if (count(statement, 3)) {
                    for (const Value& value : statement.values) numeric(value, false, statement.key);
                }
                break;
            case FieldKind::Graph:
                validate_graph(statement, *spec);
                break;
            case FieldKind::Trail:
                validate_trail(statement);
                break;
            case FieldKind::Visual:
            case FieldKind::Light:
                validate_visual(statement, *spec);
                if (visual != nullptr) {
                    error(statement.line, statement.column,
                          "an effect element cannot contain more than one visual type");
                } else {
                    visual = &statement;
                }
                break;
            }
        }

        if (!has_name) {
            error(element.line, element.column, "effect element is missing its name field");
        }
        if (visual == nullptr) {
            error(element.line, element.column, "effect element has no visual type");
        }
    }

    std::vector<Diagnostic>& diagnostics_;
};

void write_token(const Value& value, std::ostringstream& output) {
    if (value.token_kind == text::TokenKind::String) {
        output << text::quote(value.token);
    } else {
        output << value.token;
    }
}

void write_group(const Value& group, std::ostringstream& output, int level) {
    const std::string indentation(static_cast<std::size_t>(level) * 4, ' ');
    const std::string value_indentation(static_cast<std::size_t>(level + 1) * 4, ' ');
    output << indentation << "{\n";
    bool line_open = false;
    std::size_t previous_line = 0;

    for (const Value& value : group.values) {
        if (value.kind == Value::Kind::Group) {
            if (line_open) {
                output << '\n';
                line_open = false;
            }
            write_group(value, output, level + 1);
            output << '\n';
            continue;
        }
        if (!line_open) {
            output << value_indentation;
            line_open = true;
        } else if (previous_line != value.line) {
            output << '\n' << value_indentation;
        } else {
            output << ' ';
        }
        write_token(value, output);
        previous_line = value.line;
    }
    if (line_open) {
        output << '\n';
    }
    output << indentation << "}";
}

void write_statement(const Statement& statement, std::ostringstream& output) {
    output << "    " << statement.key;
    for (const Value& value : statement.values) {
        if (value.kind == Value::Kind::Group) {
            output << '\n';
            write_group(value, output, 1);
        } else {
            output << ' ';
            write_token(value, output);
        }
    }
    output << ";\n";
}

} // namespace

Document parse(const std::string& source, const std::string& source_name) {
    return Parser(source, source_name).parse_document();
}

std::vector<Diagnostic> validate(const Document& document) {
    std::vector<Diagnostic> diagnostics;
    Validator validator(diagnostics);
    validator.run(document);
    return diagnostics;
}

std::string normalize(const Document& document) {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << "iwfx " << document.version << "\n\n";
    for (std::size_t index = 0; index < document.elements.size(); ++index) {
        output << "{\n";
        for (const Statement& statement : document.elements[index].statements) {
            write_statement(statement, output);
        }
        output << "}\n";
        if (index + 1 != document.elements.size()) {
            output << '\n';
        }
    }
    return output.str();
}

} // namespace iw3xo::effects
