#include "experiments/LatencyExperiment.hpp"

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
        throw std::invalid_argument("latency: sample range start must not exceed end");
    }
    if (count == 0)
    {
        throw std::invalid_argument("latency: samples must be positive");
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

double median(std::vector<double> values)
{
    if (values.empty())
    {
        return 0.0;
    }
    std::ranges::sort(values);
    const auto middle = values.size() / 2;
    if (values.size() % 2 == 1)
    {
        return values[middle];
    }
    return (values[middle - 1] + values[middle]) / 2.0;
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

}

LatencyExperimentResult runLatencyExperiment(
    const LatencyExperimentConfig& config, const std::filesystem::path& outputRoot)
{
    if (config.samples == 0)
    {
        throw std::invalid_argument("latency: samples must be positive");
    }
    if (config.graph.sources == 0 || config.stationsStart < config.graph.sources)
    {
        throw std::invalid_argument("latency: stationsStart must be at least graph.sources");
    }
    if (config.nodeStart < config.graph.sources + 2)
    {
        throw std::invalid_argument("latency: nodeStart must be at least graph.sources + 2");
    }
    if (config.graph.repeats == 0)
    {
        throw std::invalid_argument("latency: graph.repeats must be positive");
    }

    const auto experimentDir = outputRoot / "latency";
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

    /// Each graph-node sample has one execution graph generated at the smallest C and re-pinned for every C.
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
            auto instance = generateGraph(graphConfig, topologies.front().instance.topology, topologies.front().instance.layout, config.specs);
            entry.graph = std::move(instance.graph);
        }
        catch (const std::exception& exception)
        {
            entry.failure = std::string("NA: ") + exception.what();
        }
        graphs.push_back(std::move(entry));
    }

    std::vector<LatencyCell> cells;
    std::vector<std::vector<std::optional<double>>> heatValues(
        graphs.size(), std::vector<std::optional<double>>(topologies.size(), std::nullopt));

    for (std::size_t column = 0; column < topologies.size(); ++column)
    {
        const auto& topology = topologies[column].instance;
        for (std::size_t row = 0; row < graphs.size(); ++row)
        {
            LatencyCell cell;
            cell.stations = topologies[column].stations;
            cell.nodes = graphs[row].nodes;

            std::string debugGraphText;
            std::string debugPlacementText;
            std::vector<double> times;
            std::vector<double> scores;
            std::string failure = graphs[row].failure;

            if (graphs[row].graph.has_value())
            {
                for (std::uint32_t repeat = 0; repeat < config.graph.repeats; ++repeat)
                {
                    auto repinned = repinGraph(
                        *graphs[row].graph, topology.layout, config.graph.sources, config.graph.sinkCloud);
                    const auto graphText = renderGraph(repinned);
                    if (repeat == 0)
                    {
                        debugGraphText = graphText;
                    }
                    PlacementInput input{
                        std::move(repinned),
                        topology.topology,
                        config.placement.beta,
                        config.placement.hopDecay,
                        config.placement.payment()};
                    const auto start = nowNs();
                    try
                    {
                        auto placed = placeMGPA(input);
                        const auto end = nowNs();
                        times.push_back(toMs(end - start));
                        scores.push_back(placementScore(input, placed.placement));
                        if (repeat == 0)
                        {
                            debugPlacementText = renderPlacement(input.operators, input.nodes, placed.placement);
                        }
                    }
                    catch (const std::exception& exception)
                    {
                        failure = std::string("NA: ") + exception.what();
                        break;
                    }
                }
            }

            if (failure.empty() && times.size() == config.graph.repeats)
            {
                double scoreTotal = 0.0;
                for (const auto score : scores)
                {
                    scoreTotal += score;
                }
                cell.ok = true;
                cell.status = "ok";
                cell.timeMs = median(times);
                cell.score = scoreTotal / static_cast<double>(scores.size());
                heatValues[row][column] = cell.timeMs;
            }
            else
            {
                cell.ok = false;
                cell.status = failure.empty() ? "NA" : failure;
            }

            if (config.debug)
            {
                const auto cellDir = experimentDir / ("stations_" + std::to_string(cell.stations) + "_nodes_" + std::to_string(cell.nodes));
                std::filesystem::create_directories(cellDir);
                writeText(cellDir / "topology.txt", renderTopology(topology.topology));
                if (!debugGraphText.empty())
                {
                    writeText(cellDir / "graph.txt", debugGraphText);
                }
                if (!debugPlacementText.empty())
                {
                    writeText(cellDir / "mgpa" / "placement.txt", debugPlacementText);
                }
                std::vector<std::vector<std::string>> rows{
                    {"repeat", "algorithm", "stations", "nodes", "time_ms", "score", "status"}};
                if (cell.ok)
                {
                    rows.push_back(
                        {"0", "MGPA", std::to_string(cell.stations), std::to_string(cell.nodes), formatDouble(cell.timeMs),
                         formatDouble(cell.score), cell.status});
                }
                else
                {
                    rows.push_back(
                        {"0", "MGPA", std::to_string(cell.stations), std::to_string(cell.nodes), "NA", "NA", cell.status});
                }
                writeCsv(cellDir / "mgpa" / "metrics.csv", rows);
            }

            cells.push_back(cell);
        }
    }

    double minimum = 0.0;
    double maximum = 0.0;
    bool hasValue = false;
    for (const auto& row : heatValues)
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

    writeHeatmap(
        experimentDir / "MGPA.svg",
        "MGPA placement time",
        stationLabels,
        nodeLabels,
        heatValues,
        minimum,
        maximum);

    std::vector<std::vector<std::string>> table{{"algorithm", "stations", "nodes", "time_ms", "score", "status"}};
    for (const auto& cell : cells)
    {
        table.push_back(
            {"MGPA",
             std::to_string(cell.stations),
             std::to_string(cell.nodes),
             cell.ok ? formatDouble(cell.timeMs) : "NA",
             cell.ok ? formatDouble(cell.score) : "NA",
             cell.status});
    }
    writeCsv(experimentDir / "times.csv", table);

    return LatencyExperimentResult{.cells = std::move(cells), .experimentDir = experimentDir};
}

}
