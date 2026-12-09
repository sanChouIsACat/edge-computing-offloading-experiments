#include "experiments/GapExperiment.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "algorithms/mgpa/MGPAPlacement.hpp"
#include "core/Evaluation.hpp"
#include "io/Csv.hpp"
#include "io/Heatmap.hpp"
#include "io/TextRender.hpp"

namespace offline
{
namespace
{

std::uint64_t nowNs()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

double toMs(std::uint64_t nanoseconds)
{
    return static_cast<double>(nanoseconds) / 1e6;
}

std::string formatDouble(double value)
{
    std::ostringstream out;
    out << std::fixed << std::setprecision(6) << value;
    return out.str();
}

void writeText(const std::filesystem::path& path, const std::string& text)
{
    if (!path.parent_path().empty())
    {
        std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream file(path);
    if (!file)
    {
        throw std::runtime_error("cannot write file: " + path.string());
    }
    file << text;
}

std::vector<std::uint32_t> sampleValues(std::uint32_t start, std::uint32_t end, std::uint32_t count)
{
    if (start > end)
    {
        throw std::invalid_argument("gap: sample range start must not exceed end");
    }
    if (count == 0)
    {
        throw std::invalid_argument("gap: samples must be positive");
    }
    if (count == 1)
    {
        return {start};
    }
    std::vector<std::uint32_t> values;
    for (std::uint32_t index = 0; index < count; ++index)
    {
        const double ratio = static_cast<double>(index) / static_cast<double>(count - 1);
        const auto value = static_cast<std::uint32_t>(
            std::llround(static_cast<double>(start) + (static_cast<double>(end) - static_cast<double>(start)) * ratio));
        if (values.empty() || values.back() != value)
        {
            values.push_back(value);
        }
    }
    return values;
}

struct TopologyEntry
{
    std::uint32_t stations{0};
    TopologyInstance instance;
};

struct GraphEntry
{
    std::uint32_t nodes{0};
    std::optional<OperatorGraph> graph;
    std::string failure;
};

double gapValue(double ilpScore, double mgpaScore)
{
    if (std::abs(ilpScore) > 1e-9)
    {
        return (ilpScore - mgpaScore) / std::abs(ilpScore);
    }
    return ilpScore - mgpaScore;
}

}

GapExperimentResult runGapExperiment(const GapExperimentConfig& config, const std::filesystem::path& outputRoot)
{
    if (config.samples == 0)
    {
        throw std::invalid_argument("gap: samples must be positive");
    }
    if (config.graph.sources == 0 || config.stationsStart < config.graph.sources)
    {
        throw std::invalid_argument("gap: stationsStart must be at least graph.sources");
    }
    if (config.nodeStart < config.graph.sources + 2)
    {
        throw std::invalid_argument("gap: nodeStart must be at least graph.sources + 2");
    }
    if (config.graph.repeats != 1)
    {
        throw std::invalid_argument("gap: graph.repeats is not supported for the ILP experiment (use 1)");
    }

    const auto experimentDir = outputRoot / "gap";
    std::filesystem::create_directories(experimentDir);

    const auto stationsValues = sampleValues(config.stationsStart, config.stationsEnd, config.samples);
    const auto nodeValues = sampleValues(config.nodeStart, config.nodeEnd, config.samples);

    std::vector<TopologyEntry> topologies;
    topologies.reserve(stationsValues.size());
    for (const auto stations : stationsValues)
    {
        TopologyConfig topologyConfig = config.topology;
        topologyConfig.stations = stations;
        topologyConfig.sinkCloud = config.graph.sinkCloud;
        topologies.push_back(TopologyEntry{.stations = stations, .instance = generateTopology(topologyConfig, config.specs)});
    }

    std::vector<GraphEntry> graphs;
    graphs.reserve(nodeValues.size());
    for (const auto nodes : nodeValues)
    {
        GraphEntry entry{.nodes = nodes, .graph = std::nullopt, .failure = {}};
        GraphConfig graphConfig = config.graph;
        graphConfig.nodes = nodes;
        graphConfig.seed = config.graph.seed + nodes;
        try
        {
            auto instance = generateGraph(
                graphConfig, topologies.front().instance.topology, topologies.front().instance.layout, config.specs);
            entry.graph = std::move(instance.graph);
        }
        catch (const std::exception& exception)
        {
            entry.failure = std::string("NA: ") + exception.what();
        }
        graphs.push_back(std::move(entry));
    }

    std::vector<GapCell> cells;
    std::vector<std::vector<std::optional<double>>> ilpValues(
        graphs.size(), std::vector<std::optional<double>>(topologies.size(), std::nullopt));
    std::vector<std::vector<std::optional<double>>> mgpaValues(
        graphs.size(), std::vector<std::optional<double>>(topologies.size(), std::nullopt));
    std::vector<std::vector<std::optional<double>>> gapValues(
        graphs.size(), std::vector<std::optional<double>>(topologies.size(), std::nullopt));

    for (std::size_t column = 0; column < topologies.size(); ++column)
    {
        const auto& topology = topologies[column].instance;
        for (std::size_t row = 0; row < graphs.size(); ++row)
        {
            GapCell cell;
            cell.stations = topologies[column].stations;
            cell.nodes = graphs[row].nodes;

            std::string graphText;
            std::string mgpaPlacementText;
            std::string ilpPlacementText;
            std::string failure = graphs[row].failure;

            if (graphs[row].graph.has_value())
            {
                auto repinned =
                    repinGraph(*graphs[row].graph, topology.layout, config.graph.sources, config.graph.sinkCloud);
                graphText = renderGraph(repinned);
                PlacementInput input{
                    std::move(repinned),
                    topology.topology,
                    config.placement.beta,
                    config.placement.hopDecay,
                    config.placement.payment()};

                const auto mgpaStart = nowNs();
                try
                {
                    auto mgpa = placeMGPA(input);
                    cell.mgpaMs = toMs(nowNs() - mgpaStart);
                    cell.mgpaScore = placementScore(input, mgpa.placement);
                    mgpaPlacementText = renderPlacement(input.operators, input.nodes, mgpa.placement);
                }
                catch (const std::exception& exception)
                {
                    failure = std::string("NA: mgpa ") + exception.what();
                }

                const auto ilpStart = nowNs();
                try
                {
                    auto ilp = solveIlp(input, config.ilp);
                    cell.ilpMs = toMs(nowNs() - ilpStart);
                    if (!ilp.optimal || !ilp.feasible)
                    {
                        failure = std::string("NA: ilp ") + ilp.status;
                    }
                    else
                    {
                        cell.ilpScore = placementScore(input, ilp.placement.placement);
                        ilpPlacementText = renderPlacement(input.operators, input.nodes, ilp.placement.placement);
                    }
                }
                catch (const std::exception& exception)
                {
                    cell.ilpMs = toMs(nowNs() - ilpStart);
                    failure = std::string("NA: ilp ") + exception.what();
                }
            }

            if (failure.empty())
            {
                cell.ok = true;
                cell.status = "ok";
                cell.gap = gapValue(cell.ilpScore, cell.mgpaScore);
                ilpValues[row][column] = cell.ilpScore;
                mgpaValues[row][column] = cell.mgpaScore;
                gapValues[row][column] = cell.gap;
            }
            else
            {
                cell.ok = false;
                cell.status = failure;
            }

            if (config.debug)
            {
                const auto cellDir = experimentDir
                    / ("stations_" + std::to_string(cell.stations) + "_nodes_" + std::to_string(cell.nodes));
                std::filesystem::create_directories(cellDir);
                writeText(cellDir / "topology.txt", renderTopology(topology.topology));
                if (!graphText.empty())
                {
                    writeText(cellDir / "graph.txt", graphText);
                }
                if (!mgpaPlacementText.empty())
                {
                    writeText(cellDir / "mgpa" / "placement.txt", mgpaPlacementText);
                }
                if (!ilpPlacementText.empty())
                {
                    writeText(cellDir / "ilp" / "placement.txt", ilpPlacementText);
                }
                std::vector<std::vector<std::string>> rows{
                    {"algorithm", "stations", "nodes", "score", "time_ms", "status"}};
                rows.push_back(
                    {"MGPA",
                     std::to_string(cell.stations),
                     std::to_string(cell.nodes),
                     cell.ok ? formatDouble(cell.mgpaScore) : "NA",
                     cell.ok ? formatDouble(cell.mgpaMs) : "NA",
                     cell.status});
                rows.push_back(
                    {"ILP",
                     std::to_string(cell.stations),
                     std::to_string(cell.nodes),
                     cell.ok ? formatDouble(cell.ilpScore) : "NA",
                     cell.ok ? formatDouble(cell.ilpMs) : "NA",
                     cell.status});
                writeCsv(cellDir / "metrics.csv", rows);
            }

            cells.push_back(cell);
        }
    }

    const auto rangeOf = [](const std::vector<std::vector<std::optional<double>>>& values)
    {
        double minimum = 0.0;
        double maximum = 0.0;
        bool hasValue = false;
        for (const auto& row : values)
        {
            for (const auto& value : row)
            {
                if (value.has_value())
                {
                    minimum = hasValue ? std::min(minimum, *value) : *value;
                    maximum = hasValue ? std::max(maximum, *value) : *value;
                    hasValue = true;
                }
            }
        }
        if (!hasValue)
        {
            minimum = 0.0;
            maximum = 1.0;
        }
        return std::pair<double, double>{minimum, maximum};
    };

    std::vector<std::string> stationLabels;
    stationLabels.reserve(stationsValues.size());
    for (const auto stations : stationsValues)
    {
        stationLabels.push_back(std::to_string(stations));
    }
    std::vector<std::string> nodeLabels;
    nodeLabels.reserve(nodeValues.size());
    for (const auto nodes : nodeValues)
    {
        nodeLabels.push_back(std::to_string(nodes));
    }

    const auto ilpRange = rangeOf(ilpValues);
    const auto mgpaRange = rangeOf(mgpaValues);
    const auto gapRange = rangeOf(gapValues);
    writeHeatmap(experimentDir / "ILP.svg", "ILP optimal score", stationLabels, nodeLabels, ilpValues, ilpRange.first, ilpRange.second);
    writeHeatmap(experimentDir / "MGPA.svg", "MGPA score", stationLabels, nodeLabels, mgpaValues, mgpaRange.first, mgpaRange.second);
    writeHeatmap(experimentDir / "gap.svg", "GAP vs ILP", stationLabels, nodeLabels, gapValues, gapRange.first, gapRange.second);

    std::vector<std::vector<std::string>> table{
        {"stations", "nodes", "ilp_score", "mgpa_score", "gap", "ilp_ms", "mgpa_ms", "status"}};
    for (const auto& cell : cells)
    {
        table.push_back(
            {std::to_string(cell.stations),
             std::to_string(cell.nodes),
             cell.ok ? formatDouble(cell.ilpScore) : "NA",
             cell.ok ? formatDouble(cell.mgpaScore) : "NA",
             cell.ok ? formatDouble(cell.gap) : "NA",
             cell.ok ? formatDouble(cell.ilpMs) : "NA",
             cell.ok ? formatDouble(cell.mgpaMs) : "NA",
             cell.status});
    }
    writeCsv(experimentDir / "gap.csv", table);

    return GapExperimentResult{.cells = std::move(cells), .experimentDir = experimentDir};
}

}
