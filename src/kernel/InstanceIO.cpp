#include "kernel/InstanceIO.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace offline
{
namespace
{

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

std::vector<std::string> splitCsv(const std::string& line)
{
    std::vector<std::string> fields;
    std::string field;
    bool quoted = false;
    for (std::size_t index = 0; index < line.size(); ++index)
    {
        const char character = line[index];
        if (character == '"')
        {
            if (quoted && index + 1 < line.size() && line[index + 1] == '"')
            {
                field.push_back('"');
                ++index;
            }
            else
            {
                quoted = !quoted;
            }
            continue;
        }
        if (character == ',' && !quoted)
        {
            fields.push_back(field);
            field.clear();
            continue;
        }
        field.push_back(character);
    }
    fields.push_back(field);
    for (auto& item : fields)
    {
        item = trim(item);
    }
    return fields;
}

using Row = std::unordered_map<std::string, std::string>;

std::vector<Row> readCsv(const std::filesystem::path& path)
{
    std::ifstream file(path);
    if (!file)
    {
        throw std::runtime_error("cannot open kernel input file: " + path.string());
    }
    std::string line;
    std::vector<std::string> header;
    std::vector<Row> rows;
    while (std::getline(file, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        if (line.empty() || line.front() == '#')
        {
            continue;
        }
        if (header.empty())
        {
            header = splitCsv(line);
            continue;
        }
        const auto fields = splitCsv(line);
        Row row;
        for (std::size_t index = 0; index < header.size(); ++index)
        {
            row.emplace(header[index], index < fields.size() ? fields[index] : std::string{});
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

std::unordered_map<std::string, std::string> readParams(const std::filesystem::path& path)
{
    std::ifstream file(path);
    if (!file)
    {
        throw std::runtime_error("cannot open kernel params file: " + path.string());
    }
    std::unordered_map<std::string, std::string> values;
    std::string line;
    while (std::getline(file, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        const auto comment = line.find('#');
        if (comment != std::string::npos)
        {
            line.erase(comment);
        }
        const auto equals = line.find('=');
        if (equals == std::string::npos)
        {
            continue;
        }
        values.insert_or_assign(trim(line.substr(0, equals)), trim(line.substr(equals + 1)));
    }
    return values;
}

const std::string& required(const Row& row, const std::string& key, const std::string& file)
{
    const auto it = row.find(key);
    if (it == row.end() || it->second.empty())
    {
        throw std::runtime_error(file + " is missing column '" + key + "'");
    }
    return it->second;
}

std::uint32_t parseU32(const std::string& value, const std::string& context)
{
    std::size_t position = 0;
    const auto parsed = std::stoull(value, &position);
    if (position != value.size() || parsed > UINT32_MAX)
    {
        throw std::runtime_error("invalid uint32 for " + context + ": " + value);
    }
    return static_cast<std::uint32_t>(parsed);
}

std::uint64_t parseU64(const std::string& value, const std::string& context)
{
    std::size_t position = 0;
    const auto parsed = std::stoull(value, &position);
    if (position != value.size())
    {
        throw std::runtime_error("invalid uint64 for " + context + ": " + value);
    }
    return parsed;
}

double parseDouble(const std::string& value, const std::string& context)
{
    std::size_t position = 0;
    const auto parsed = std::stod(value, &position);
    if (position != value.size())
    {
        throw std::runtime_error("invalid number for " + context + ": " + value);
    }
    return parsed;
}

NodeKind parseKind(std::string value)
{
    for (auto& character : value)
    {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    if (value == "stable")
    {
        return NodeKind::STABLE;
    }
    if (value == "temporary" || value == "temp")
    {
        return NodeKind::TEMPORARY;
    }
    throw std::runtime_error("unknown node kind: " + value);
}

std::string csvEscape(const std::string& value)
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

void writeCsv(const std::filesystem::path& path, const std::vector<std::vector<std::string>>& rows)
{
    if (!path.parent_path().empty())
    {
        std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream file(path);
    if (!file)
    {
        throw std::runtime_error("cannot write kernel output: " + path.string());
    }
    for (const auto& row : rows)
    {
        for (std::size_t index = 0; index < row.size(); ++index)
        {
            if (index != 0)
            {
                file << ',';
            }
            file << csvEscape(row[index]);
        }
        file << '\n';
    }
}

}

KernelInput readKernelInput(const std::filesystem::path& directory)
{
    Topology topology;
    for (const auto& row : readCsv(directory / "nodes.csv"))
    {
        NodeSpec node;
        node.id = parseU32(required(row, "id", "nodes.csv"), "nodes.csv id");
        node.name = required(row, "name", "nodes.csv");
        node.kind = parseKind(required(row, "kind", "nodes.csv"));
        node.compute = parseU64(required(row, "compute", "nodes.csv"), "nodes.csv compute");
        node.memory = parseU64(required(row, "memory", "nodes.csv"), "nodes.csv memory");
        node.cost = parseDouble(required(row, "cost", "nodes.csv"), "nodes.csv cost");
        topology.addNode(std::move(node));
    }
    for (const auto& row : readCsv(directory / "links.csv"))
    {
        topology.addLink(
            parseU32(required(row, "from", "links.csv"), "links.csv from"),
            parseU32(required(row, "to", "links.csv"), "links.csv to"));
    }

    OperatorGraph graph;
    for (const auto& row : readCsv(directory / "operators.csv"))
    {
        Demand demand;
        demand.compute = parseU64(required(row, "compute", "operators.csv"), "operators.csv compute");
        demand.memory = parseU64(required(row, "memory", "operators.csv"), "operators.csv memory");
        graph.addOperator(parseU32(required(row, "id", "operators.csv"), "operators.csv id"), demand);
    }
    for (const auto& row : readCsv(directory / "edges.csv"))
    {
        graph.addEdge(
            parseU32(required(row, "producer", "edges.csv"), "edges.csv producer"),
            parseU32(required(row, "consumer", "edges.csv"), "edges.csv consumer"));
    }
    for (const auto& row : readCsv(directory / "pins.csv"))
    {
        graph.pin(
            parseU32(required(row, "operator", "pins.csv"), "pins.csv operator"),
            parseU32(required(row, "node", "pins.csv"), "pins.csv node"));
    }

    const auto params = readParams(directory / "params.txt");
    const auto valueOrDefault = [&](const std::string& key, double fallback)
    {
        const auto it = params.find(key);
        return it == params.end() ? fallback : parseDouble(it->second, "params " + key);
    };
    const auto beta = valueOrDefault("beta", 0.5);
    const auto hopDecay = valueOrDefault("hop_decay", 0.5);
    const auto alphaBar = valueOrDefault("alpha_bar", 1.0);
    const auto bidStep = valueOrDefault("bid_step", 0.1);
    const auto ilpTimeLimit = valueOrDefault("ilp_time_limit_s", 30.0);
    const auto ilpMipGap = valueOrDefault("ilp_mip_gap", 0.0);

    return KernelInput{
        .input = PlacementInput{
            std::move(graph),
            std::move(topology),
            beta,
            hopDecay,
            PaymentConfig{.alphaBar = alphaBar, .bidStep = bidStep}},
        .ilpTimeLimitSeconds = ilpTimeLimit,
        .ilpMipGap = ilpMipGap};
}

void writeKernelOutput(const std::filesystem::path& directory, const KernelOutput& output)
{
    std::filesystem::create_directories(directory);

    std::vector<std::pair<OperatorId, NodeId>> placements;
    for (const auto& [operatorId, host] : output.placement)
    {
        placements.emplace_back(operatorId, host);
    }
    std::ranges::sort(placements);
    std::vector<std::vector<std::string>> placementRows{{"operator", "node"}};
    for (const auto& [operatorId, host] : placements)
    {
        placementRows.push_back({std::to_string(operatorId), std::to_string(host)});
    }
    writeCsv(directory / "placement.csv", placementRows);

    std::vector<std::vector<std::string>> paymentRows{
        {"worker", "total", "unit", "allocated_compute", "alpha", "claimed_operators"}};
    for (const auto& payment : output.payments.payments())
    {
        std::string claimed;
        for (std::size_t index = 0; index < payment.claimedOperators.size(); ++index)
        {
            if (index != 0)
            {
                claimed += ';';
            }
            claimed += std::to_string(payment.claimedOperators[index]);
        }
        std::ostringstream row;
        row << std::setprecision(12) << payment.worker << ',' << payment.total << ',' << payment.unit << ','
            << payment.allocatedCompute << ',' << payment.alphaReported << ',' << claimed;
        const auto fields = splitCsv(row.str());
        paymentRows.push_back(fields);
    }
    writeCsv(directory / "payments.csv", paymentRows);

    std::vector<std::vector<std::string>> metricRows{{"key", "value"}, {"algorithm", output.algorithm}, {"status", output.status}};
    std::ostringstream number;
    number << std::setprecision(12);
    if (output.hasPlacement)
    {
        number << output.score;
        metricRows.push_back({"score", number.str()});
        number.str("");
        number.clear();
        number << std::setprecision(12) << output.normalizedScore;
        metricRows.push_back({"normalized_score", number.str()});
        number.str("");
        number.clear();
        number << std::setprecision(12) << output.averageHops;
        metricRows.push_back({"avg_hops", number.str()});
    }
    else
    {
        metricRows.push_back({"score", "NA"});
        metricRows.push_back({"normalized_score", "NA"});
        metricRows.push_back({"avg_hops", "NA"});
    }
    number.str("");
    number.clear();
    number << std::setprecision(12) << output.costUpperBound;
    metricRows.push_back({"cost_max", number.str()});
    number.str("");
    number.clear();
    number << std::setprecision(12) << output.localityUpperBound;
    metricRows.push_back({"locality_max", number.str()});
    number.str("");
    number.clear();
    number << std::setprecision(12) << output.timeMs;
    metricRows.push_back({"time_ms", number.str()});
    number.str("");
    number.clear();
    number << std::setprecision(12) << output.paymentTotal;
    metricRows.push_back({"payment_total", number.str()});
    for (const auto& [key, value] : output.nativeMetrics)
    {
        number.str("");
        number.clear();
        number << std::setprecision(12) << value;
        metricRows.push_back({"native." + key, number.str()});
    }
    writeCsv(directory / "metrics.csv", metricRows);
}

}
