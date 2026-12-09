#include <chrono>
#include <cstddef>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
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

void printUsage(std::ostream& out)
{
    out << "usage: kernel --instance DIR --algo NAME --out DIR [--time-limit S] [--mip-gap G]\n"
        << "       kernel --list\n"
        << "algorithms: mgpa ilp b1 b2 b3 b4 b5\n";
}

void finishPlacement(const PlacementInput& input, KernelOutput& output)
{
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
        const auto options = parseOptions(argc, argv);
        if (options.list || options.algorithm.empty())
        {
            printUsage(std::cout);
            return options.algorithm.empty() && !options.list ? 1 : 0;
        }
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
            if (options.algorithm == "mgpa")
            {
                auto result = placeMGPA(input);
                output.placement = std::move(result.placement);
                output.payments = std::move(result.payments);
                output.status = "ok";
            }
            else if (options.algorithm == "ilp")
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
            else if (options.algorithm == "b1" || options.algorithm == "b2" || options.algorithm == "b3"
                     || options.algorithm == "b4" || options.algorithm == "b5")
            {
                BaselineOutput baseline;
                if (options.algorithm == "b1")
                {
                    baseline = placeB1(input);
                }
                else if (options.algorithm == "b2")
                {
                    baseline = placeB2(input);
                }
                else if (options.algorithm == "b3")
                {
                    baseline = placeB3(input);
                }
                else if (options.algorithm == "b4")
                {
                    baseline = placeB4(input);
                }
                else
                {
                    baseline = placeB5(input);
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
