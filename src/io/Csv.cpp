#include "io/Csv.hpp"

#include <fstream>
#include <stdexcept>
#include <string>

namespace offline
{
namespace
{

std::string escape(const std::string& value)
{
    if (value.find_first_of(",\"\n\r") == std::string::npos)
    {
        return value;
    }
    std::string result = "\"";
    for (const char character : value)
    {
        if (character == '"')
        {
            result += "\"\"";
        }
        else
        {
            result += character;
        }
    }
    result += '"';
    return result;
}

}

void writeCsv(const std::filesystem::path& path, const std::vector<std::vector<std::string>>& rows)
{
    if (!path.parent_path().empty())
    {
        std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream file(path);
    if (!file)
    {
        throw std::runtime_error("cannot write CSV file: " + path.string());
    }
    for (const auto& row : rows)
    {
        for (std::size_t index = 0; index < row.size(); ++index)
        {
            if (index != 0)
            {
                file << ',';
            }
            file << escape(row[index]);
        }
        file << '\n';
    }
}

}
