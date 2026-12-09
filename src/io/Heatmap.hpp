#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace offline
{

/// Writes a heatmap. `cells[y][x]` is the value of row y and column x; an empty value is drawn grey with "NA".
/// The colour scale is shared by the caller (min/max), so several algorithms can use the same scale.
void writeHeatmap(
    const std::filesystem::path& path,
    const std::string& title,
    const std::vector<std::string>& xLabels,
    const std::vector<std::string>& yLabels,
    const std::vector<std::vector<std::optional<double>>>& cells,
    double minimum,
    double maximum);

}
