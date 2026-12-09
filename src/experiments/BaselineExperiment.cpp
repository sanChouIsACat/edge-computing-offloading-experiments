#include "experiments/BaselineExperiment.hpp"

#include <algorithm>
#include <chrono>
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
#include "io/Svg.hpp"
#include "io/TextRender.hpp"

namespace offline
{
namespace
{

const std::vector<std::string> metricColumns = {
    "repeat",
    "algorithm",
    "stations",
    "score",
    "avg_hops",
    "time_ms",
    "baseline_ms",
    "knapsack_ms",
    "payment_ms",
    "payment_reruns",
    "payment_total",
    "status"};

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

struct PhaseRecorder final : PlacementPhaseObserver
{
    std::uint64_t baselineNs{0};
    std::uint64_t knapsackNs{0};
    std::uint64_t paymentNs{0};
    std::uint32_t reruns{0};

    void onPhase(const PhaseReport& report) override
    {
        switch (report.phase)
        {
        case PlacementPhase::BASELINE:
            baselineNs += report.durationNs;
            break;
        case PlacementPhase::KNAPSACK:
            knapsackNs += report.durationNs;
            break;
        case PlacementPhase::PAYMENT:
            paymentNs += report.durationNs;
            reruns = report.reruns;
            break;
        }
    }
};

struct RepeatResult
{
    bool ok{false};
    std::string status;
    double score{0.0};
    double averageHops{0.0};
    double timeMs{0.0};
    double baselineMs{0.0};
    double knapsackMs{0.0};
    double paymentMs{0.0};
    double paymentTotal{0.0};
    std::uint32_t paymentReruns{0};
    std::string placementText;
};

std::vector<std::string> metricRow(const std::string& repeat, const RepeatResult& result, std::uint32_t stations)
{
    if (!result.ok)
    {
        return {repeat,
                "MGPA",
                std::to_string(stations),
                "NA",
                "NA",
                "NA",
                "NA",
                "NA",
                "NA",
                "NA",
                "NA",
                result.status};
    }
    return {repeat,
            "MGPA",
            std::to_string(stations),
            formatDouble(result.score),
            formatDouble(result.averageHops),
            formatDouble(result.timeMs),
            formatDouble(result.baselineMs),
            formatDouble(result.knapsackMs),
            formatDouble(result.paymentMs),
            std::to_string(result.paymentReruns),
            formatDouble(result.paymentTotal),
            result.status};
}

}

BaselineExperimentResult runBaselineExperiment(
    const BaselineExperimentConfig& config, const std::filesystem::path& outputRoot)
{
    if (config.stationsStart == 0 || config.stationsEnd < config.stationsStart || config.stationsStep == 0)
    {
        throw std::invalid_argument("baseline: invalid stations range/step");
    }
    if (config.graph.sources == 0 || config.stationsStart < config.graph.sources)
    {
        throw std::invalid_argument("baseline: stationsStart must be at least graph.sources");
    }
    if (config.graph.repeats == 0)
    {
        throw std::invalid_argument("baseline: graph.repeats must be positive");
    }

    const auto experimentDir = outputRoot / "baseline";
    std::filesystem::create_directories(experimentDir);

    /// The execution graph is generated once at the smallest C and re-pinned for every topology, so its
    /// structure and demands stay fixed while only the source/sink node ids follow the topology.
    TopologyConfig firstTopologyConfig = config.topology;
    firstTopologyConfig.stations = config.stationsStart;
    firstTopologyConfig.sinkCloud = config.graph.sinkCloud;
    const auto firstTopology = generateTopology(firstTopologyConfig, config.specs);

    std::vector<OperatorGraph> baseGraphs;
    baseGraphs.reserve(config.graph.repeats);
    for (std::uint32_t repeat = 0; repeat < config.graph.repeats; ++repeat)
    {
        GraphConfig graphConfig = config.graph;
        graphConfig.seed = config.graph.seed + repeat;
        auto instance = generateGraph(graphConfig, firstTopology.topology, firstTopology.layout, config.specs);
        baseGraphs.push_back(std::move(instance.graph));
    }
    for (std::size_t repeat = 0; repeat < baseGraphs.size(); ++repeat)
    {
        const auto name = repeat == 0 ? std::string("graph.txt") : "graph_r" + std::to_string(repeat) + ".txt";
        writeText(experimentDir / name, renderGraph(baseGraphs[repeat]));
    }

    std::vector<BaselineSample> samples;
    for (std::uint64_t stationsValue = config.stationsStart; stationsValue <= config.stationsEnd;
         stationsValue += config.stationsStep)
    {
        const auto stations = static_cast<std::uint32_t>(stationsValue);
        TopologyConfig topologyConfig = config.topology;
        topologyConfig.stations = stations;
        topologyConfig.sinkCloud = config.graph.sinkCloud;
        const auto topology = generateTopology(topologyConfig, config.specs);

        const auto sampleDir = experimentDir / ("stations_" + std::to_string(stations));
        std::filesystem::create_directories(sampleDir);
        writeText(sampleDir / "topology.txt", renderTopology(topology.topology));

        std::vector<RepeatResult> repeatResults;
        repeatResults.reserve(baseGraphs.size());
        for (std::size_t repeat = 0; repeat < baseGraphs.size(); ++repeat)
        {
            RepeatResult result;
            auto repinned = repinGraph(baseGraphs[repeat], topology.layout, config.graph.sources, config.graph.sinkCloud);
            PlacementInput input{
                std::move(repinned),
                topology.topology,
                config.placement.beta,
                config.placement.hopDecay,
                config.placement.payment()};

            PhaseRecorder recorder;
            const auto start = nowNs();
            try
            {
                auto placed = placeMGPA(input, &recorder);
                const auto end = nowNs();
                result.timeMs = toMs(end - start);
                result.score = placementScore(input, placed.placement);
                result.averageHops = averageHopDistance(input, placed.placement);
                result.baselineMs = toMs(recorder.baselineNs);
                result.knapsackMs = toMs(recorder.knapsackNs);
                result.paymentMs = toMs(recorder.paymentNs);
                result.paymentReruns = recorder.reruns;
                for (const auto& payment : placed.payments.payments())
                {
                    result.paymentTotal += payment.total;
                }
                result.placementText = renderPlacement(input.operators, input.nodes, placed.placement);
                result.ok = true;
                result.status = "ok";
            }
            catch (const std::exception& exception)
            {
                result.timeMs = toMs(nowNs() - start);
                result.ok = false;
                result.status = std::string("NA: ") + exception.what();
            }

            const auto outputDir = baseGraphs.size() == 1
                ? sampleDir / "mgpa"
                : sampleDir / "mgpa" / ("repeat_" + std::to_string(repeat));
            std::filesystem::create_directories(outputDir);
            if (result.ok)
            {
                writeText(outputDir / "placement.txt", result.placementText);
            }
            writeCsv(outputDir / "metrics.csv", {metricColumns, metricRow(std::to_string(repeat), result, stations)});
            repeatResults.push_back(std::move(result));
        }

        BaselineSample sample;
        sample.stations = stations;
        std::size_t successCount = 0;
        for (const auto& result : repeatResults)
        {
            if (!result.ok)
            {
                continue;
            }
            ++successCount;
            sample.score += result.score;
            sample.averageHops += result.averageHops;
            sample.timeMs += result.timeMs;
            sample.baselineMs += result.baselineMs;
            sample.knapsackMs += result.knapsackMs;
            sample.paymentMs += result.paymentMs;
            sample.paymentTotal += result.paymentTotal;
        }
        if (successCount > 0)
        {
            const auto divisor = static_cast<double>(successCount);
            sample.ok = true;
            sample.score /= divisor;
            sample.averageHops /= divisor;
            sample.timeMs /= divisor;
            sample.baselineMs /= divisor;
            sample.knapsackMs /= divisor;
            sample.paymentMs /= divisor;
            sample.paymentTotal /= divisor;
            sample.status = successCount == repeatResults.size() ? "ok" : "partial";
        }
        else
        {
            sample.ok = false;
            sample.status = "NA";
        }

        std::vector<std::vector<std::string>> metricRows{metricColumns};
        for (std::size_t repeat = 0; repeat < repeatResults.size(); ++repeat)
        {
            metricRows.push_back(metricRow(std::to_string(repeat), repeatResults[repeat], stations));
        }
        if (repeatResults.size() > 1)
        {
            std::vector<std::string> meanRow{"mean", "MGPA", std::to_string(stations)};
            if (sample.ok)
            {
                meanRow.push_back(formatDouble(sample.score));
                meanRow.push_back(formatDouble(sample.averageHops));
                meanRow.push_back(formatDouble(sample.timeMs));
                meanRow.push_back(formatDouble(sample.baselineMs));
                meanRow.push_back(formatDouble(sample.knapsackMs));
                meanRow.push_back(formatDouble(sample.paymentMs));
                meanRow.push_back("NA");
                meanRow.push_back(formatDouble(sample.paymentTotal));
                meanRow.push_back(sample.status);
            }
            else
            {
                for (int index = 0; index < 8; ++index)
                {
                    meanRow.push_back("NA");
                }
                meanRow.push_back(sample.status);
            }
            metricRows.push_back(std::move(meanRow));
        }
        writeCsv(sampleDir / "mgpa" / "metrics.csv", metricRows);

        writeBarChart(
            experimentDir / (std::to_string(stations) + ".svg"),
            "stations=" + std::to_string(stations),
            {BarEntry{.label = "MGPA", .value = sample.ok ? std::optional<double>{sample.score} : std::nullopt}});
        samples.push_back(sample);
    }

    std::vector<std::vector<std::string>> summary{{"algorithm", "stations", "score", "time_ms", "status"}};
    for (const auto& sample : samples)
    {
        summary.push_back(
            {"MGPA",
             std::to_string(sample.stations),
             sample.ok ? formatDouble(sample.score) : "NA",
             sample.ok ? formatDouble(sample.timeMs) : "NA",
             sample.status});
    }
    writeCsv(experimentDir / "scores.csv", summary);

    return BaselineExperimentResult{.samples = std::move(samples), .experimentDir = experimentDir};
}

}
