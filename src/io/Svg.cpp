#include "io/Svg.hpp"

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

std::string formatValue(double value)
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(3) << value;
    return out.str();
}

std::string formatTick(double value)
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(2) << value;
    return out.str();
}

}

void writeBarChart(const std::filesystem::path& path, const std::string& title, const std::vector<BarEntry>& entries)
{
    if (entries.empty())
    {
        throw std::invalid_argument("bar chart needs at least one entry");
    }
    if (!path.parent_path().empty())
    {
        std::filesystem::create_directories(path.parent_path());
    }

    double minimum = 0.0;
    double maximum = 0.0;
    bool hasValue = false;
    for (const auto& entry : entries)
    {
        if (entry.value.has_value())
        {
            minimum = std::min(minimum, *entry.value);
            maximum = std::max(maximum, *entry.value);
            hasValue = true;
        }
    }
    if (!hasValue)
    {
        minimum = -1.0;
        maximum = 1.0;
    }
    if (minimum == maximum)
    {
        minimum -= 1.0;
        maximum += 1.0;
    }

    constexpr double width = 560.0;
    constexpr double height = 360.0;
    constexpr double left = 80.0;
    constexpr double right = 30.0;
    constexpr double top = 50.0;
    constexpr double bottom = 70.0;
    const double plotWidth = width - left - right;
    const double plotHeight = height - top - bottom;

    const auto toY = [&](double value) { return top + (maximum - value) / (maximum - minimum) * plotHeight; };
    const double zeroY = toY(0.0);

    std::ofstream file(path);
    if (!file)
    {
        throw std::runtime_error("cannot write SVG file: " + path.string());
    }

    file << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    file << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << width << "\" height=\"" << height
         << "\" viewBox=\"0 0 " << width << ' ' << height << "\">\n";
    file << "<rect width=\"100%\" height=\"100%\" fill=\"white\"/>\n";
    file << "<text x=\"" << width / 2 << "\" y=\"26\" text-anchor=\"middle\" font-family=\"sans-serif\" "
         << "font-size=\"16\">" << escapeXml(title) << "</text>\n";

    /// y-axis grid and labels.
    for (int tick = 0; tick <= 4; ++tick)
    {
        const double value = minimum + (maximum - minimum) * static_cast<double>(tick) / 4.0;
        const double y = toY(value);
        file << "<line x1=\"" << left << "\" y1=\"" << y << "\" x2=\"" << left + plotWidth << "\" y2=\"" << y
             << "\" stroke=\"#e0e0e0\" stroke-width=\"1\"/>\n";
        file << "<text x=\"" << left - 8 << "\" y=\"" << y + 4 << "\" text-anchor=\"end\" "
             << "font-family=\"sans-serif\" font-size=\"11\">" << formatTick(value) << "</text>\n";
    }
    if (minimum < 0.0 && maximum > 0.0)
    {
        file << "<line x1=\"" << left << "\" y1=\"" << zeroY << "\" x2=\"" << left + plotWidth << "\" y2=\"" << zeroY
             << "\" stroke=\"#808080\" stroke-width=\"1\"/>\n";
    }

    const double slot = plotWidth / static_cast<double>(entries.size());
    const double barWidth = std::min(70.0, slot * 0.55);
    for (std::size_t index = 0; index < entries.size(); ++index)
    {
        const auto& entry = entries[index];
        const double x = left + slot * static_cast<double>(index) + (slot - barWidth) / 2.0;
        if (entry.value.has_value())
        {
            const double valueY = toY(*entry.value);
            const double barY = std::min(zeroY, valueY);
            const double barHeight = std::abs(zeroY - valueY);
            file << "<rect x=\"" << x << "\" y=\"" << barY << "\" width=\"" << barWidth << "\" height=\"" << barHeight
                 << "\" fill=\"#4a7bd0\"/>\n";
            const double labelY = *entry.value >= 0.0 ? barY - 6.0 : barY + barHeight + 16.0;
            file << "<text x=\"" << x + barWidth / 2.0 << "\" y=\"" << labelY << "\" text-anchor=\"middle\" "
                 << "font-family=\"sans-serif\" font-size=\"11\">" << formatValue(*entry.value) << "</text>\n";
        }
        else
        {
            file << "<rect x=\"" << x << "\" y=\"" << top << "\" width=\"" << barWidth << "\" height=\"" << plotHeight
                 << "\" fill=\"#d0d0d0\"/>\n";
            file << "<text x=\"" << x + barWidth / 2.0 << "\" y=\"" << top + plotHeight / 2.0
                 << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"12\">NA</text>\n";
        }
        file << "<text x=\"" << x + barWidth / 2.0 << "\" y=\"" << height - bottom + 24.0
             << "\" text-anchor=\"middle\" font-family=\"sans-serif\" font-size=\"12\">" << escapeXml(entry.label)
             << "</text>\n";
    }

    file << "<line x1=\"" << left << "\" y1=\"" << top << "\" x2=\"" << left << "\" y2=\"" << top + plotHeight
         << "\" stroke=\"#404040\" stroke-width=\"1\"/>\n";
    file << "<line x1=\"" << left << "\" y1=\"" << top + plotHeight << "\" x2=\"" << left + plotWidth << "\" y2=\""
         << top + plotHeight << "\" stroke=\"#404040\" stroke-width=\"1\"/>\n";
    file << "<text x=\"18\" y=\"" << top + plotHeight / 2.0 << "\" text-anchor=\"middle\" "
         << "font-family=\"sans-serif\" font-size=\"12\" transform=\"rotate(-90 18 " << top + plotHeight / 2.0
         << ")\">score</text>\n";
    file << "</svg>\n";
}

}
