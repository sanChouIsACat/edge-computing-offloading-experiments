#include "io/Heatmap.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>

namespace offline
{
namespace
{

std::string escapeXml(const std::string& value)
{
    std::string result;
    result.reserve(value.size());
    for (const char character : value)
    {
        switch (character)
        {
        case '&':
            result += "&amp;";
            break;
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        case '"':
            result += "&quot;";
            break;
        default:
            result += character;
        }
    }
    return result;
}

std::string colour(double value, double minimum, double maximum)
{
    const double denominator = maximum - minimum;
    double ratio = denominator == 0.0 ? 0.0 : (value - minimum) / denominator;
    ratio = std::clamp(ratio, 0.0, 1.0);
    const int red = static_cast<int>(232.0 + (26.0 - 232.0) * ratio);
    const int green = static_cast<int>(240.0 + (61.0 - 240.0) * ratio);
    const int blue = static_cast<int>(254.0 + (124.0 - 254.0) * ratio);
    std::ostringstream out;
    out << '#' << std::hex << std::setfill('0') << std::setw(2) << red << std::setw(2) << green << std::setw(2) << blue;
    return out.str();
}

std::string formatTick(double value)
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << value;
    return out.str();
}

}

void writeHeatmap(
    const std::filesystem::path& path,
    const std::string& title,
    const std::vector<std::string>& xLabels,
    const std::vector<std::string>& yLabels,
    const std::vector<std::vector<std::optional<double>>>& cells,
    double minimum,
    double maximum)
{
    if (xLabels.empty() || yLabels.empty())
    {
        throw std::invalid_argument("heatmap needs at least one row and one column");
    }
    if (cells.size() != yLabels.size())
    {
        throw std::invalid_argument("heatmap row count does not match y labels");
    }
    for (const auto& row : cells)
    {
        if (row.size() != xLabels.size())
        {
            throw std::invalid_argument("heatmap column count does not match x labels");
        }
    }
    if (maximum <= minimum)
    {
        maximum = minimum + 1.0;
    }
    if (!path.parent_path().empty())
    {
        std::filesystem::create_directories(path.parent_path());
    }

    constexpr double cellWidth = 52.0;
    constexpr double cellHeight = 34.0;
    constexpr double left = 80.0;
    constexpr double top = 56.0;
    constexpr double right = 30.0;
    constexpr double bottom = 92.0;
    const double width = left + cellWidth * static_cast<double>(xLabels.size()) + right;
    const double height = top + cellHeight * static_cast<double>(yLabels.size()) + bottom;

    std::ofstream file(path);
    if (!file)
    {
        throw std::runtime_error("cannot write SVG file: " + path.string());
    }
    file << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    file << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << width << "\" height=\"" << height
         << "\" viewBox=\"0 0 " << width << ' ' << height << "\">\n";
    file << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n";
    file << "<text x=\"" << width / 2.0 << "\" y=\"26\" text-anchor=\"middle\" font-family=\"sans-serif\" "
         << "font-size=\"16\">" << escapeXml(title) << "</text>\n";

    for (std::size_t row = 0; row < yLabels.size(); ++row)
    {
        const double y = top + cellHeight * static_cast<double>(row);
        file << "<text x=\"" << left - 8.0 << "\" y=\"" << y + cellHeight / 2.0 + 4.0
             << "\" text-anchor=\"end\" font-family=\"sans-serif\" font-size=\"11\">"
             << escapeXml(yLabels[row]) << "</text>\n";
        for (std::size_t column = 0; column < xLabels.size(); ++column)
        {
            const double x = left + cellWidth * static_cast<double>(column);
            const auto& value = cells[row][column];
            if (value.has_value())
            {
                file << "<rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << cellWidth << "\" height=\""
                     << cellHeight << "\" fill=\"" << colour(*value, minimum, maximum) << "\" stroke=\"white\" "
                     << "stroke-width=\"1\"/>\n";
            }
            else
            {
                file << "<rect x=\"" << x << "\" y=\"" << y << "\" width=\"" << cellWidth << "\" height=\""
                     << cellHeight << "\" fill=\"#cccccc\" stroke=\"white\" stroke-width=\"1\"/>\n";
                file << "<text x=\"" << x + cellWidth / 2.0 << "\" y=\"" << y + cellHeight / 2.0 + 4.0
                     << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"10\">NA</text>\n";
            }
        }
    }

    for (std::size_t column = 0; column < xLabels.size(); ++column)
    {
        const double x = left + cellWidth * static_cast<double>(column) + cellWidth / 2.0;
        file << "<text x=\"" << x << "\" y=\"" << top - 10.0 << "\" text-anchor=\"middle\" "
             << "font-family=\"sans-serif\" font-size=\"11\">" << escapeXml(xLabels[column]) << "</text>\n";
    }
    file << "<text x=\"" << left + cellWidth * static_cast<double>(xLabels.size()) / 2.0 << "\" y=\""
         << top + cellHeight * static_cast<double>(yLabels.size()) + 28.0 << "\" text-anchor=\"middle\" "
         << "font-family=\"sans-serif\" font-size=\"12\">stations</text>\n";
    file << "<text x=\"18\" y=\"" << top + cellHeight * static_cast<double>(yLabels.size()) / 2.0
         << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"12\" transform=\"rotate(-90 18 "
         << top + cellHeight * static_cast<double>(yLabels.size()) / 2.0 << ")\">graph nodes</text>\n";

    /// Colour legend.
    const double legendX = left;
    const double legendY = height - 34.0;
    constexpr int steps = 24;
    constexpr double legendWidth = 180.0;
    for (int step = 0; step < steps; ++step)
    {
        const double ratio = (static_cast<double>(step) + 0.5) / static_cast<double>(steps);
        const double value = minimum + (maximum - minimum) * ratio;
        file << "<rect x=\"" << legendX + legendWidth * static_cast<double>(step) / steps << "\" y=\"" << legendY
             << "\" width=\"" << legendWidth / steps + 0.5 << "\" height=\"10\" fill=\""
             << colour(value, minimum, maximum) << "\"/>\n";
    }
    file << "<text x=\"" << legendX << "\" y=\"" << legendY - 4.0 << "\" font-family=\"sans-serif\" "
         << "font-size=\"10\">" << formatTick(minimum) << "</text>\n";
    file << "<text x=\"" << legendX + legendWidth << "\" y=\"" << legendY - 4.0
         << "\" text-anchor=\"end\" font-family=\"sans-serif\" font-size=\"10\">" << formatTick(maximum)
         << "</text>\n";
    file << "<text x=\"" << legendX + legendWidth + 10.0 << "\" y=\"" << legendY + 9.0
         << "\" font-family=\"sans-serif\" font-size=\"10\">ms</text>\n";
    file << "</svg>\n";
}

}
