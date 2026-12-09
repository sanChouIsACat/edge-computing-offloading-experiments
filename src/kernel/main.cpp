#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "algorithms/ilp/IlpPlacement.hpp"
#include "algorithms/baselines/Baselines.hpp"
#include "algorithms/mgpa/MGPAPlacement.hpp"
#include "core/Evaluation.hpp"
#include "core/Legality.hpp"
#include "kernel/InstanceIO.hpp"

using namespace offline;

namespace
{

struct Options
{
    std::filesystem::path instance;
    std::filesystem::path output;
    std::string algorithm;
    std::optional<double> timeLimit;
    std::optional<double> mipGap;
    bool list{false};
};

Options parseOptions(int argc, char** argv)
{
    Options options;
    for (int index = 1; index < argc; ++index)
    {
        const std::string argument = argv[index];
        if (argument == "--help" || argument == "-h")
        {
            options.list = true;
            continue;
        }
        if (argument == "--list")
        {
            options.list = true;
            continue;
        }
        if (index + 1 >= argc)
        {
            throw std::invalid_argument("missing value for " + argument);
        }
        const std::string value = argv[++index];
        if (argument == "--instance")
        {
            options.instance = value;
        }
        else if (argument == "--out")
        {
            options.output = value;
        }
        else if (argument == "--algo")
        {
            options.algorithm = value;
        }
        else if (argument == "--time-limit")
        {
            options.timeLimit = std::stod(value);
        }
        else if (argument == "--mip-gap")
        {
            options.mipGap = std::stod(value);
        }
        else
        {
            throw std::invalid_argument("unknown option " + argument);
        }
    }
    return options;
}

std::string lowerCase(std::string value)
{
    for (auto& character : value)
    {
        character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
    }
    return value;
}

std::optional<std::string> canonicalAlgorithm(const std::string& raw)
{
    const auto key = lowerCase(raw);
    if (key == "mgpa")
    {
        return "MGPA";
    }
    if (key == "ilp")
    {
        return "ILP";
    }
    if (key == "rtr-w" || key == "rtrw" || key == "veith")
    {
        return "RTR-W";
    }
    if (key == "mst-greedy" || key == "mst_greedy" || key == "mst" || key == "lambert")
    {
        return "MST-Greedy";
    }
    if (key == "soo")
    {
        return "SOO";
    }
    if (key == "nemo-gen" || key == "nemo_gen" || key == "nemo")
    {
        return "NEMO-GEN";
    }
    if (key == "cesp")
    {
        return "CESP";
    }
    return std::nullopt;
}

void printUsage(std::ostream& out)
{
    out << "usage: kernel --instance DIR --algo NAME --out DIR [--time-limit S] [--mip-gap G]\n"
        << "       kernel --list\n"
        << "algorithms: MGPA ILP RTR-W MST-Greedy SOO NEMO-GEN CESP\n";
}

void finishPlacement(const PlacementInput& input, KernelOutput& output)
{
    output.costUpperBound = costUpperBound(input);
    output.localityUpperBound = localityUpperBound(input);
    if (output.placement.size() == 0)
    {
        return;
    }
    const auto legality = checkPlacement(input, output.placement);
    if (!legality.legal)
    {
        output.status = "invalid: " + legality.reason;
        return;
    }
    output.hasPlacement = true;
    output.score = placementScore(input, output.placement);
    output.normalizedScore = normalizedPlacementScore(input, output.placement);
    output.averageHops = averageHopDistance(input, output.placement);
    for (const auto& payment : output.payments.payments())
    {
        output.paymentTotal += payment.total;
    }
}

}

int main(int argc, char** argv)
{
    try
    {
        auto options = parseOptions(argc, argv);
        if (options.list || options.algorithm.empty())
        {
            printUsage(std::cout);
            return options.algorithm.empty() && !options.list ? 1 : 0;
        }
        const auto canonical = canonicalAlgorithm(options.algorithm);
        if (!canonical.has_value())
        {
            throw std::invalid_argument("unknown algorithm '" + options.algorithm + "'");
        }
        options.algorithm = *canonical;
        if (options.instance.empty() || options.output.empty())
        {
            throw std::invalid_argument("--instance and --out are required");
        }

        auto kernelInput = readKernelInput(options.instance);
        const auto& input = kernelInput.input;
        KernelOutput output;
        output.algorithm = options.algorithm;

        const auto start = std::chrono::steady_clock::now();
        try
        {
            if (options.algorithm == "MGPA")
            {
                auto result = placeMGPA(input);
                output.placement = std::move(result.placement);
                output.payments = std::move(result.payments);
                output.status = "ok";
            }
            else if (options.algorithm == "ILP")
            {
                IlpOptions ilpOptions;
                ilpOptions.timeLimitSeconds = options.timeLimit.value_or(kernelInput.ilpTimeLimitSeconds);
                ilpOptions.mipGap = options.mipGap.value_or(kernelInput.ilpMipGap);
                auto result = solveIlp(input, ilpOptions);
                output.status = result.status;
                output.nativeMetrics.emplace("optimal", result.optimal ? 1.0 : 0.0);
                if (result.feasible)
                {
                    output.placement = std::move(result.placement.placement);
                }
            }
            else if (options.algorithm == "RTR-W" || options.algorithm == "MST-Greedy" || options.algorithm == "SOO"
                     || options.algorithm == "NEMO-GEN" || options.algorithm == "CESP")
            {
                BaselineOutput baseline;
                if (options.algorithm == "RTR-W")
                {
                    baseline = placeRtrW(input);
                }
                else if (options.algorithm == "MST-Greedy")
                {
                    baseline = placeMstGreedy(input);
                }
                else if (options.algorithm == "SOO")
                {
                    baseline = placeSoo(input);
                }
                else if (options.algorithm == "NEMO-GEN")
                {
                    baseline = placeNemoGen(input);
                }
                else
                {
                    baseline = placeCesp(input);
                }
                output.placement = std::move(baseline.placement);
                output.status = baseline.status;
                output.nativeMetrics = std::move(baseline.metrics);
            }
            else
            {
                throw std::invalid_argument("algorithm '" + options.algorithm + "' is not implemented in this kernel build");
            }
        }
        catch (const std::exception& exception)
        {
            output.status = std::string("NA: ") + exception.what();
        }
        const auto end = std::chrono::steady_clock::now();
        output.timeMs =
            std::chrono::duration<double, std::milli>(end - start).count();

        finishPlacement(input, output);
        writeKernelOutput(options.output, output);
        return 0;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "kernel error: " << exception.what() << '\n';
        return 1;
    }
}
