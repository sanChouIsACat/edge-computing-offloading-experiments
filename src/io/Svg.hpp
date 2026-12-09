#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace offline
{

struct BarEntry
{
    std::string label;
    /// Empty means the placement failed / is not available; the bar is drawn grey with "NA".
    std::optional<double> value;
};

/// Writes a simple standalone SVG bar chart. The y-axis always includes zero; negative scores are drawn below it.
void writeBarChart(const std::filesystem::path& path, const std::string& title, const std::vector<BarEntry>& entries);

}
