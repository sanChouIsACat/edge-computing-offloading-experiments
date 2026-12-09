#pragma once

#include <cctype>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace offline
{

/// A deliberately small YAML reader for the project's templates. It supports the subset we actually use:
///   - block maps with `key: value` and nesting by indentation;
///   - sequences of scalars or inline maps (`- 1`, `- {id: e1, cpu: 4}`);
///   - inline maps ({k: v, ...}) and inline lists ([a, b, ...]);
///   - `#` comments outside quotes, single/double quoted scalars.
/// It does not support anchors, multi-line scalars, block sequence maps with continuation lines, or merge keys.
class YamlNode
{
public:
    enum class Type
    {
        Null,
        Scalar,
        Map,
        Sequence
    };

    YamlNode() = default;

    [[nodiscard]] static YamlNode parseFile(const std::filesystem::path& path);
    [[nodiscard]] static YamlNode parse(std::string_view text);

    [[nodiscard]] Type type() const { return type_; }
    [[nodiscard]] bool isNull() const { return type_ == Type::Null; }
    [[nodiscard]] bool isScalar() const { return type_ == Type::Scalar; }
    [[nodiscard]] bool isMap() const { return type_ == Type::Map; }
    [[nodiscard]] bool isSequence() const { return type_ == Type::Sequence; }

    [[nodiscard]] const std::string& scalar() const;
    [[nodiscard]] const std::vector<std::pair<std::string, YamlNode>>& map() const;
    [[nodiscard]] const std::vector<YamlNode>& sequence() const;

    [[nodiscard]] bool contains(const std::string& key) const;
    /// Throws std::out_of_range when the key/index is absent or the node has the wrong type.
    [[nodiscard]] const YamlNode& at(const std::string& key) const;
    [[nodiscard]] const YamlNode& at(std::size_t index) const;
    [[nodiscard]] const YamlNode& operator[](const std::string& key) const { return at(key); }

    [[nodiscard]] std::vector<std::string> keys() const;
    [[nodiscard]] std::size_t size() const;

    template <typename T>
    [[nodiscard]] T as() const
    {
        if (type_ != Type::Scalar)
        {
            throw std::invalid_argument("YAML value is not a scalar");
        }
        if constexpr (std::is_same_v<T, std::string>)
        {
            return scalar_;
        }
        else if constexpr (std::is_same_v<T, bool>)
        {
            std::string value = scalar_;
            for (auto& character : value)
            {
                character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
            }
            if (value == "true" || value == "yes" || value == "on" || value == "1")
            {
                return true;
            }
            if (value == "false" || value == "no" || value == "off" || value == "0")
            {
                return false;
            }
            throw std::invalid_argument("YAML value is not a boolean: " + scalar_);
        }
        else if constexpr (std::is_floating_point_v<T>)
        {
            std::size_t position = 0;
            const double value = std::stod(scalar_, &position);
            if (position != scalar_.size())
            {
                throw std::invalid_argument("YAML value is not a number: " + scalar_);
            }
            return static_cast<T>(value);
        }
        else if constexpr (std::is_integral_v<T>)
        {
            std::size_t position = 0;
            const long long value = std::stoll(scalar_, &position);
            if (position != scalar_.size())
            {
                throw std::invalid_argument("YAML value is not an integer: " + scalar_);
            }
            if constexpr (std::is_unsigned_v<T>)
            {
                if (value < 0 || static_cast<unsigned long long>(value) > static_cast<unsigned long long>(std::numeric_limits<T>::max()))
                {
                    throw std::invalid_argument("YAML value is out of range: " + scalar_);
                }
            }
            else
            {
                if (value < static_cast<long long>(std::numeric_limits<T>::min())
                    || value > static_cast<long long>(std::numeric_limits<T>::max()))
                {
                    throw std::invalid_argument("YAML value is out of range: " + scalar_);
                }
            }
            return static_cast<T>(value);
        }
        else
        {
            static_assert(!sizeof(T), "unsupported YamlNode::as<T>() type");
        }
    }

private:
    Type type_{Type::Null};
    std::string scalar_;
    std::vector<std::pair<std::string, YamlNode>> map_;
    std::vector<YamlNode> sequence_;

    friend class YamlParser;
};

}
