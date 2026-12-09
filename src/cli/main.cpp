#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string>

#include "experiments/BaselineExperiment.hpp"
#include "experiments/LatencyExperiment.hpp"
#include "experiments/GapExperiment.hpp"
#include "io/ConfigLoader.hpp"

using namespace offline;

namespace
{

struct Options
{
    std::string command;
    std::map<std::string, std::string> values;
};

Options parseOptions(int argc, char** argv)
{
    Options options;
    for (int index = 1; index < argc; ++index)
    {
        const std::string argument = argv[index];
        if (argument == "--help" || argument == "-h")
        {
            options.command = "help";
            return options;
        }
        if (argument.rfind("--", 0) == 0)
        {
            std::string key;
            std::string value;
            const auto equals = argument.find('=');
            if (equals != std::string::npos)
            {
                key = argument.substr(2, equals - 2);
                value = argument.substr(equals + 1);
            }
            else
            {
                key = argument.substr(2);
                if (index + 1 >= argc)
                {
                    throw std::invalid_argument("missing value for --" + key);
                }
                value = argv[++index];
            }
            if (key.empty())
            {
                throw std::invalid_argument("empty option name");
            }
            options.values[key] = value;
            continue;
        }
        if (options.command.empty())
        {
            options.command = argument;
            continue;
        }
        throw std::invalid_argument("unexpected positional argument: " + argument);
    }
    return options;
}

std::string getString(const Options& options, const std::string& key, const std::string& fallback)
{
    const auto it = options.values.find(key);
    return it == options.values.end() ? fallback : it->second;
}

std::uint32_t getU32(const Options& options, const std::string& key, std::uint32_t fallback)
{
    const auto it = options.values.find(key);
    if (it == options.values.end())
    {
        return fallback;
    }
    std::size_t position = 0;
    const auto value = std::stoull(it->second, &position);
    if (position != it->second.size() || value > UINT32_MAX)
    {
        throw std::invalid_argument("option --" + key + " is not a valid uint32: " + it->second);
    }
    return static_cast<std::uint32_t>(value);
}

bool getBool(const Options& options, const std::string& key, bool fallback)
{
    const auto it = options.values.find(key);
    if (it == options.values.end())
    {
        return fallback;
    }
    if (it->second == "true" || it->second == "1" || it->second == "yes")
    {
        return true;
    }
    if (it->second == "false" || it->second == "0" || it->second == "no")
    {
        return false;
    }
    throw std::invalid_argument("option --" + key + " is not a boolean: " + it->second);
}

void printUsage(std::ostream& out)
{
    out << "usage:\n"
        << "  offline_exp baseline --run-name NAME [--template-dir DIR] [--output-dir DIR]\n"
        << "                       [--baseline.c-start N] [--baseline.c-end N] [--baseline.c-step N]\n"
        << "  offline_exp latency  --run-name NAME [--template-dir DIR] [--output-dir DIR]\n"
        << "                       [--latency.c-start N] [--latency.c-end N]\n"
        << "                       [--latency.node-start N] [--latency.node-end N]\n"
        << "                       [--latency.samples N] [--latency.debug true|false]\n"
        << "  offline_exp gap      --run-name NAME [--template-dir DIR] [--output-dir DIR]\n"
        << "                       [--gap.c-start N] [--gap.c-end N] [--gap.node-start N] [--gap.node-end N]\n"
        << "                       [--gap.samples N] [--gap.debug true|false]\n"
        << "\n"
        << "defaults: --run-name run, --template-dir template, --output-dir output.\n"
        << "Templates: <template-dir>/topology.yaml, <template-dir>/specs.yaml and\n"
        << "           <template-dir>/baseline_graph.yaml, latency_graph.yaml or gap_graph.yaml.\n";
}

void checkKnownOptions(const Options& options)
{
    static const std::string known[] = {
        "run-name",
        "template-dir",
        "output-dir",
        "baseline.c-start",
        "baseline.c-end",
        "baseline.c-step",
        "latency.c-start",
        "latency.c-end",
        "latency.node-start",
        "latency.node-end",
        "latency.samples",
        "latency.debug",
        "gap.c-start",
        "gap.c-end",
        "gap.node-start",
        "gap.node-end",
        "gap.samples",
        "gap.debug",
    };
    for (const auto& [key, value] : options.values)
    {
        static_cast<void>(value);
        if (std::find(std::begin(known), std::end(known), key) == std::end(known))
        {
            throw std::invalid_argument("unknown option --" + key);
        }
    }
}

}

int main(int argc, char** argv)
{
    try
    {
        const auto options = parseOptions(argc, argv);
        if (options.command.empty() || options.command == "help")
        {
            printUsage(std::cout);
            return options.command.empty() ? 1 : 0;
        }
        if (options.command != "baseline" && options.command != "latency" && options.command != "gap")
        {
            throw std::invalid_argument("unknown experiment '" + options.command + "' (expected baseline, latency or gap)");
        }
        checkKnownOptions(options);

        const auto runName = getString(options, "run-name", "run");
        const auto templateDir = std::filesystem::path(getString(options, "template-dir", "template"));
        const auto outputDir = std::filesystem::path(getString(options, "output-dir", "output"));

        if (options.command == "baseline")
        {
            auto templates = loadTemplates(
                templateDir / "topology.yaml", templateDir / "specs.yaml", templateDir / "baseline_graph.yaml");

            const auto stationsStart = getU32(options, "baseline.c-start", templates.topology.stations);
            const auto stationsEnd = getU32(options, "baseline.c-end", stationsStart);
            const auto stationsStep = getU32(options, "baseline.c-step", 1);

            BaselineExperimentConfig config{
                .topology = templates.topology,
                .specs = templates.specs,
                .graph = templates.graph,
                .placement = templates.placement,
                .stationsStart = stationsStart,
                .stationsEnd = stationsEnd,
                .stationsStep = stationsStep,
                .runName = runName};

            const auto result = runBaselineExperiment(config, outputDir / runName);
            std::cout << "baseline experiment written to " << result.experimentDir.string() << '\n';
            for (const auto& sample : result.samples)
            {
                std::cout << "  stations=" << sample.stations << " status=" << sample.status
                          << " score=" << (sample.ok ? std::to_string(sample.score) : "NA") << '\n';
            }
            return 0;
        }

        if (options.command == "gap")
        {
            const auto gapGraphPath = templateDir / "gap_graph.yaml";
            const auto gapRoot = YamlNode::parseFile(gapGraphPath);
            auto templates = loadTemplates(templateDir / "topology.yaml", templateDir / "specs.yaml", gapGraphPath);

            IlpOptions ilpOptions;
            if (gapRoot.contains("ilp_time_limit_s"))
            {
                ilpOptions.timeLimitSeconds = gapRoot.at("ilp_time_limit_s").as<double>();
            }
            if (gapRoot.contains("ilp_mip_gap"))
            {
                ilpOptions.mipGap = gapRoot.at("ilp_mip_gap").as<double>();
            }
            if (gapRoot.contains("ilp_verbose"))
            {
                ilpOptions.verbose = gapRoot.at("ilp_verbose").as<bool>();
            }

            const auto stationsStart = getU32(options, "gap.c-start", templates.topology.stations);
            const auto stationsEnd = getU32(options, "gap.c-end", stationsStart);
            const auto nodeStart = getU32(options, "gap.node-start", templates.graph.nodes);
            const auto nodeEnd = getU32(options, "gap.node-end", nodeStart);
            const auto samples = getU32(options, "gap.samples", 5);
            const auto debug = getBool(options, "gap.debug", false);

            GapExperimentConfig config{
                .topology = templates.topology,
                .specs = templates.specs,
                .graph = templates.graph,
                .placement = templates.placement,
                .ilp = ilpOptions,
                .stationsStart = stationsStart,
                .stationsEnd = stationsEnd,
                .nodeStart = nodeStart,
                .nodeEnd = nodeEnd,
                .samples = samples,
                .debug = debug,
                .runName = runName};

            const auto result = runGapExperiment(config, outputDir / runName);
            std::cout << "gap experiment written to " << result.experimentDir.string() << '\n';
            std::size_t okCount = 0;
            for (const auto& cell : result.cells)
            {
                if (cell.ok)
                {
                    ++okCount;
                }
            }
            std::cout << "  cells=" << result.cells.size() << " ok=" << okCount << '\n';
            return 0;
        }

        auto templates = loadTemplates(
            templateDir / "topology.yaml", templateDir / "specs.yaml", templateDir / "latency_graph.yaml");

        const auto stationsStart = getU32(options, "latency.c-start", templates.topology.stations);
        const auto stationsEnd = getU32(options, "latency.c-end", stationsStart);
        const auto nodeStart = getU32(options, "latency.node-start", templates.graph.nodes);
        const auto nodeEnd = getU32(options, "latency.node-end", nodeStart);
        const auto samples = getU32(options, "latency.samples", 5);
        const auto debug = getBool(options, "latency.debug", false);

        LatencyExperimentConfig config{
            .topology = templates.topology,
            .specs = templates.specs,
            .graph = templates.graph,
            .placement = templates.placement,
            .stationsStart = stationsStart,
            .stationsEnd = stationsEnd,
            .nodeStart = nodeStart,
            .nodeEnd = nodeEnd,
            .samples = samples,
            .debug = debug,
            .runName = runName};

        const auto result = runLatencyExperiment(config, outputDir / runName);
        std::cout << "latency experiment written to " << result.experimentDir.string() << '\n';
        std::size_t okCount = 0;
        for (const auto& cell : result.cells)
        {
            if (cell.ok)
            {
                ++okCount;
            }
        }
        std::cout << "  cells=" << result.cells.size() << " ok=" << okCount << '\n';
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "error: " << exception.what() << '\n';
        printUsage(std::cerr);
        return 1;
    }
}
