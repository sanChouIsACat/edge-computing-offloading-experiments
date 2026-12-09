#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace offline
{

/// Writes a UTF-8 CSV with RFC4180-style quoting. Creates the parent directory when needed.
void writeCsv(const std::filesystem::path& path, const std::vector<std::vector<std::string>>& rows);

}
