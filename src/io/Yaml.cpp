#include "io/Yaml.hpp"

#include <cctype>
#include <cstddef>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace offline
{
namespace
{

struct Line
{
    std::size_t indent{0};
    std::string content;
    std::size_t number{0};
};

std::string trim(std::string_view value)
{
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin])))
    {
        ++begin;
    }
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1])))
    {
        --end;
    }
    return std::string(value.substr(begin, end - begin));
}

std::string stripComment(std::string_view line)
{
    char quote = '\0';
    for (std::size_t index = 0; index < line.size(); ++index)
    {
        const char character = line[index];
        if (quote != '\0')
        {
            if (character == '\\' && quote == '"')
            {
                ++index;
                continue;
            }
            if (character == quote)
            {
                quote = '\0';
            }
            continue;
        }
        if (character == '"' || character == '\'')
        {
            quote = character;
            continue;
        }
        if (character == '#' && (index == 0 || std::isspace(static_cast<unsigned char>(line[index - 1]))))
        {
            return std::string(line.substr(0, index));
        }
    }
    return std::string(line);
}

bool isSequenceItem(const std::string& content)
{
    return content == "-" || (content.size() > 1 && content[0] == '-' && std::isspace(static_cast<unsigned char>(content[1])));
}

std::size_t findEntryColon(std::string_view text)
{
    char quote = '\0';
    int depth = 0;
    for (std::size_t index = 0; index < text.size(); ++index)
    {
        const char character = text[index];
        if (quote != '\0')
        {
            if (character == '\\' && quote == '"')
            {
                ++index;
                continue;
            }
            if (character == quote)
            {
                quote = '\0';
            }
            continue;
        }
        if (character == '"' || character == '\'')
        {
            quote = character;
            continue;
        }
        if (character == '{' || character == '[')
        {
            ++depth;
            continue;
        }
        if (character == '}' || character == ']')
        {
            --depth;
            continue;
        }
        if (character == ':' && depth == 0 && (index + 1 == text.size() || std::isspace(static_cast<unsigned char>(text[index + 1]))))
        {
            return index;
        }
    }
    return std::string_view::npos;
}

bool looksLikeMapEntry(const std::string& text)
{
    return findEntryColon(text) != std::string_view::npos;
}

std::vector<std::string> splitTopLevel(const std::string& text, char delimiter)
{
    std::vector<std::string> parts;
    char quote = '\0';
    int depth = 0;
    std::size_t begin = 0;
    for (std::size_t index = 0; index < text.size(); ++index)
    {
        const char character = text[index];
        if (quote != '\0')
        {
            if (character == '\\' && quote == '"')
            {
                ++index;
                continue;
            }
            if (character == quote)
            {
                quote = '\0';
            }
            continue;
        }
        if (character == '"' || character == '\'')
        {
            quote = character;
            continue;
        }
        if (character == '{' || character == '[')
        {
            ++depth;
            continue;
        }
        if (character == '}' || character == ']')
        {
            --depth;
            continue;
        }
        if (character == delimiter && depth == 0)
        {
            parts.push_back(text.substr(begin, index - begin));
            begin = index + 1;
        }
    }
    parts.push_back(text.substr(begin));
    return parts;
}

std::string unquote(const std::string& text)
{
    if (text.size() < 2)
    {
        return text;
    }
    const char first = text.front();
    const char last = text.back();
    if (first != last || (first != '"' && first != '\''))
    {
        return text;
    }
    std::string result;
    result.reserve(text.size() - 2);
    for (std::size_t index = 1; index + 1 < text.size(); ++index)
    {
        const char character = text[index];
        if (first == '"' && character == '\\' && index + 2 < text.size())
        {
            const char escaped = text[index + 1];
            if (escaped == '"' || escaped == '\\' || escaped == 'n' || escaped == 't')
            {
                result.push_back(escaped == 'n' ? '\n' : (escaped == 't' ? '\t' : escaped));
                ++index;
                continue;
            }
        }
        if (first == '\'' && character == '\'' && index + 2 < text.size() && text[index + 1] == '\'')
        {
            result.push_back('\'');
            ++index;
            continue;
        }
        result.push_back(character);
    }
    return result;
}

}

class YamlParser
{
public:
    YamlNode parse(std::string_view text)
    {
        std::istringstream stream{std::string(text)};
        std::string raw;
        std::size_t number = 0;
        while (std::getline(stream, raw))
        {
            ++number;
            if (!raw.empty() && raw.back() == '\r')
            {
                raw.pop_back();
            }
            const auto withoutComment = stripComment(raw);
            const auto trimmedRight = trim(withoutComment);
            if (trimmedRight.empty())
            {
                continue;
            }
            std::size_t indent = 0;
            while (indent < withoutComment.size() && withoutComment[indent] == ' ')
            {
                ++indent;
            }
            if (indent < withoutComment.size() && withoutComment[indent] == '\t')
            {
                fail(number, "tabs are not supported for indentation");
            }
            if (indent == 0 && !lines.empty() && trimmedRight.front() == '-')
            {
                /// A top-level sequence is supported; nothing special to do.
            }
            lines.push_back(Line{.indent = indent, .content = trimmedRight, .number = number});
        }

        if (lines.empty())
        {
            return YamlNode{};
        }
        index = 0;
        auto root = parseBlock(lines.front().indent, lines.front().number);
        if (index != lines.size())
        {
            fail(lines[index].number, "unexpected content (check the indentation)");
        }
        return root;
    }

private:
    std::vector<Line> lines;
    std::size_t index{0};

    [[noreturn]] static void fail(std::size_t lineNumber, const std::string& message)
    {
        throw std::runtime_error("YAML line " + std::to_string(lineNumber) + ": " + message);
    }

    YamlNode parseBlock(std::size_t indent, std::size_t lineNumber)
    {
        if (index >= lines.size())
        {
            return YamlNode{};
        }
        if (lines[index].indent != indent)
        {
            fail(lineNumber, "unexpected indentation");
        }
        if (isSequenceItem(lines[index].content))
        {
            return parseSequence(indent);
        }
        return parseMap(indent);
    }

    YamlNode parseMap(std::size_t indent)
    {
        YamlNode node;
        node.type_ = YamlNode::Type::Map;
        while (index < lines.size() && lines[index].indent == indent)
        {
            if (isSequenceItem(lines[index].content))
            {
                fail(lines[index].number, "cannot mix sequence items and map entries at the same indentation");
            }
            const auto& line = lines[index];
            const auto colon = findEntryColon(line.content);
            if (colon == std::string_view::npos)
            {
                fail(line.number, "expected 'key: value'");
            }
            const auto key = trim(std::string_view(line.content).substr(0, colon));
            if (key.empty())
            {
                fail(line.number, "empty key");
            }
            if (node.contains(key))
            {
                fail(line.number, "duplicate key '" + key + "'");
            }
            const auto valueText = trim(std::string_view(line.content).substr(colon + 1));

            YamlNode value;
            if (valueText.empty())
            {
                ++index;
                if (index < lines.size() && lines[index].indent > indent)
                {
                    value = parseBlock(lines[index].indent, lines[index].number);
                }
            }
            else
            {
                value = parseValue(valueText, line.number);
                ++index;
            }
            node.map_.emplace_back(key, std::move(value));
        }
        return node;
    }

    YamlNode parseSequence(std::size_t indent)
    {
        YamlNode node;
        node.type_ = YamlNode::Type::Sequence;
        while (index < lines.size() && lines[index].indent == indent && isSequenceItem(lines[index].content))
        {
            const auto& line = lines[index];
            const auto rest = trim(std::string_view(line.content).substr(1));
            ++index;

            if (rest.empty())
            {
                if (index < lines.size() && lines[index].indent > indent)
                {
                    node.sequence_.push_back(parseBlock(lines[index].indent, lines[index].number));
                }
                else
                {
                    node.sequence_.push_back(YamlNode{});
                }
                continue;
            }

            if (rest.front() == '{' || rest.front() == '[')
            {
                node.sequence_.push_back(parseValue(rest, line.number));
                continue;
            }
            if (looksLikeMapEntry(rest))
            {
                /// Block sequence maps with continuation lines are not part of the supported subset; use an inline
                /// map such as `- {id: e1, cpu: 4}` instead.
                fail(line.number, "block map sequence items are not supported; use an inline map");
            }
            node.sequence_.push_back(parseValue(rest, line.number));
        }
        return node;
    }

    YamlNode parseValue(const std::string& text, std::size_t lineNumber)
    {
        if (text.empty())
        {
            return YamlNode{};
        }
        if (text.front() == '{')
        {
            return parseInlineMap(text, lineNumber);
        }
        if (text.front() == '[')
        {
            return parseInlineList(text, lineNumber);
        }
        if (text.front() == '|' || text.front() == '>')
        {
            fail(lineNumber, "multi-line scalars are not supported");
        }
        YamlNode node;
        node.type_ = YamlNode::Type::Scalar;
        node.scalar_ = unquote(text);
        return node;
    }

    YamlNode parseInlineMap(const std::string& text, std::size_t lineNumber)
    {
        if (text.size() < 2 || text.front() != '{' || text.back() != '}')
        {
            fail(lineNumber, "unterminated inline map");
        }
        YamlNode node;
        node.type_ = YamlNode::Type::Map;
        const auto body = trim(std::string_view(text).substr(1, text.size() - 2));
        if (body.empty())
        {
            return node;
        }
        for (const auto& rawPart : splitTopLevel(body, ','))
        {
            const auto part = trim(rawPart);
            if (part.empty())
            {
                continue;
            }
            const auto colon = findEntryColon(part);
            if (colon == std::string_view::npos)
            {
                fail(lineNumber, "inline map entry is missing ':'");
            }
            const auto key = trim(std::string_view(part).substr(0, colon));
            const auto valueText = trim(std::string_view(part).substr(colon + 1));
            if (key.empty())
            {
                fail(lineNumber, "inline map has an empty key");
            }
            if (node.contains(key))
            {
                fail(lineNumber, "duplicate inline map key '" + key + "'");
            }
            node.map_.emplace_back(key, parseValue(valueText, lineNumber));
        }
        return node;
    }

    YamlNode parseInlineList(const std::string& text, std::size_t lineNumber)
    {
        if (text.size() < 2 || text.front() != '[' || text.back() != ']')
        {
            fail(lineNumber, "unterminated inline list");
        }
        YamlNode node;
        node.type_ = YamlNode::Type::Sequence;
        const auto body = trim(std::string_view(text).substr(1, text.size() - 2));
        if (body.empty())
        {
            return node;
        }
        for (const auto& rawPart : splitTopLevel(body, ','))
        {
            const auto part = trim(rawPart);
            node.sequence_.push_back(parseValue(part, lineNumber));
        }
        return node;
    }
};

YamlNode YamlNode::parseFile(const std::filesystem::path& path)
{
    std::ifstream file(path);
    if (!file)
    {
        throw std::runtime_error("cannot open YAML file: " + path.string());
    }
    std::ostringstream buffer;
    buffer << file.rdbuf();
    return parse(buffer.str());
}

YamlNode YamlNode::parse(std::string_view text)
{
    return YamlParser{}.parse(text);
}

const std::string& YamlNode::scalar() const
{
    if (type_ != Type::Scalar)
    {
        throw std::invalid_argument("YAML value is not a scalar");
    }
    return scalar_;
}

const std::vector<std::pair<std::string, YamlNode>>& YamlNode::map() const
{
    if (type_ != Type::Map)
    {
        throw std::invalid_argument("YAML value is not a map");
    }
    return map_;
}

const std::vector<YamlNode>& YamlNode::sequence() const
{
    if (type_ != Type::Sequence)
    {
        throw std::invalid_argument("YAML value is not a sequence");
    }
    return sequence_;
}

bool YamlNode::contains(const std::string& key) const
{
    if (type_ != Type::Map)
    {
        return false;
    }
    for (const auto& [entryKey, entryValue] : map_)
    {
        static_cast<void>(entryValue);
        if (entryKey == key)
        {
            return true;
        }
    }
    return false;
}

const YamlNode& YamlNode::at(const std::string& key) const
{
    if (type_ != Type::Map)
    {
        throw std::out_of_range("YAML value is not a map (looking for '" + key + "')");
    }
    for (const auto& [entryKey, entryValue] : map_)
    {
        if (entryKey == key)
        {
            return entryValue;
        }
    }
    throw std::out_of_range("YAML map has no key '" + key + "'");
}

const YamlNode& YamlNode::at(std::size_t position) const
{
    if (type_ != Type::Sequence)
    {
        throw std::out_of_range("YAML value is not a sequence");
    }
    if (position >= sequence_.size())
    {
        throw std::out_of_range("YAML sequence index out of range");
    }
    return sequence_[position];
}

std::vector<std::string> YamlNode::keys() const
{
    if (type_ != Type::Map)
    {
        throw std::invalid_argument("YAML value is not a map");
    }
    std::vector<std::string> result;
    result.reserve(map_.size());
    for (const auto& [key, value] : map_)
    {
        static_cast<void>(value);
        result.push_back(key);
    }
    return result;
}

std::size_t YamlNode::size() const
{
    if (type_ == Type::Map)
    {
        return map_.size();
    }
    if (type_ == Type::Sequence)
    {
        return sequence_.size();
    }
    return 0;
}

}
