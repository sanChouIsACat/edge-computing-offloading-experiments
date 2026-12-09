#include "algorithms/ilp/IlpPlacement.hpp"

#include "Highs.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/Evaluation.hpp"
#include "core/Legality.hpp"

namespace offline
{
namespace
{

struct Column
{
    double cost{0.0};
    double lower{0.0};
    double upper{0.0};
    bool integer{false};
};

struct Row
{
    double lower{0.0};
    double upper{0.0};
    std::vector<std::pair<HighsInt, double>> coefficients;
};

std::vector<OperatorId> sortedOperators(const PlacementInput& input)
{
    std::vector<OperatorId> operators(input.operators.operators().begin(), input.operators.operators().end());
    std::ranges::sort(operators);
    return operators;
}

std::vector<NodeId> sortedNodes(const PlacementInput& input)
{
    std::vector<NodeId> nodes;
    nodes.reserve(input.nodes.nodes().size());
    for (const auto& node : input.nodes.nodes())
    {
        nodes.push_back(node.id);
    }
    std::ranges::sort(nodes);
    return nodes;
}

}

IlpResult solveIlp(const PlacementInput& input, const IlpOptions& options)
{
    const auto operators = sortedOperators(input);
    const auto nodes = sortedNodes(input);
    const auto operatorCount = operators.size();
    const auto nodeCount = nodes.size();
    if (operatorCount == 0 || nodeCount == 0)
    {
        throw std::invalid_argument("ILP needs at least one operator and one node");
    }

    std::unordered_map<OperatorId, std::size_t> operatorPosition;
    for (std::size_t index = 0; index < operatorCount; ++index)
    {
        operatorPosition.emplace(operators[index], index);
    }
    std::unordered_map<NodeId, std::size_t> nodePosition;
    for (std::size_t index = 0; index < nodeCount; ++index)
    {
        nodePosition.emplace(nodes[index], index);
    }

    std::vector<Column> columns;
    std::vector<Row> rows;

    const auto addColumn = [&](double cost, double lower, double upper, bool integer) -> HighsInt
    {
        columns.push_back(Column{.cost = cost, .lower = lower, .upper = upper, .integer = integer});
        return static_cast<HighsInt>(columns.size() - 1);
    };
    const auto addRow = [&](double lower, double upper, std::vector<std::pair<HighsInt, double>> coefficients)
    {
        rows.push_back(Row{.lower = lower, .upper = upper, .coefficients = std::move(coefficients)});
    };

    /// x[o][n] and the cost part of W.
    std::vector<std::vector<HighsInt>> x(operatorCount, std::vector<HighsInt>(nodeCount, -1));
    for (std::size_t o = 0; o < operatorCount; ++o)
    {
        const auto demand = input.operators.demandOf(operators[o]);
        for (std::size_t n = 0; n < nodeCount; ++n)
        {
            const auto cost = input.costBound > 0.0
                ? -(1.0 - input.beta) * static_cast<double>(demand.compute) * input.nodes.node(nodes[n]).cost
                    / input.costBound
                : 0.0;
            x[o][n] = addColumn(cost, 0.0, 1.0, true);
        }
    }

    /// v[o][n'], h[o][n'][k] and w[o][n'][k]. K is the number of consumers of o plus one.
    std::vector<std::vector<HighsInt>> v(operatorCount, std::vector<HighsInt>(nodeCount, -1));
    std::vector<std::vector<HighsInt>> h(operatorCount);
    std::vector<std::vector<HighsInt>> w(operatorCount);
    std::vector<std::size_t> kCount(operatorCount, 0);
    for (std::size_t o = 0; o < operatorCount; ++o)
    {
        const auto consumerCount = input.operators.consumersOf(operators[o]).size();
        if (consumerCount == 0)
        {
            continue;
        }
        kCount[o] = consumerCount + 1;
        h[o].assign(nodeCount * kCount[o], -1);
        w[o].assign(nodeCount * (kCount[o] - 1), -1);
        for (std::size_t n = 0; n < nodeCount; ++n)
        {
            v[o][n] = addColumn(0.0, 0.0, 1.0, false);
            for (std::size_t k = 0; k < kCount[o]; ++k)
            {
                h[o][n * kCount[o] + k] = addColumn(0.0, 0.0, 1.0, true);
            }
            for (std::size_t k = 1; k < kCount[o]; ++k)
            {
                const auto coefficient = input.localityBound > 0.0
                    ? input.beta / input.localityBound / static_cast<double>(k + 1)
                    : 0.0;
                w[o][n * (kCount[o] - 1) + (k - 1)] = addColumn(coefficient, 0.0, 1.0, false);
            }
        }
    }

    const auto infinity = kHighsInf;

    /// Completeness and pins.
    for (std::size_t o = 0; o < operatorCount; ++o)
    {
        std::vector<std::pair<HighsInt, double>> completeness;
        completeness.reserve(nodeCount);
        for (std::size_t n = 0; n < nodeCount; ++n)
        {
            completeness.emplace_back(x[o][n], 1.0);
        }
        addRow(1.0, 1.0, std::move(completeness));

        if (const auto pinned = input.operators.pinnedHostOf(operators[o]); pinned.has_value())
        {
            const auto position = nodePosition.find(*pinned);
            if (position == nodePosition.end())
            {
                throw std::invalid_argument("ILP pin references a node that is not in the topology");
            }
            addRow(1.0, 1.0, {{x[o][position->second], 1.0}});
        }
    }

    /// F/M capacity.
    for (std::size_t n = 0; n < nodeCount; ++n)
    {
        const auto& node = input.nodes.node(nodes[n]);
        std::vector<std::pair<HighsInt, double>> computeRow;
        std::vector<std::pair<HighsInt, double>> memoryRow;
        for (std::size_t o = 0; o < operatorCount; ++o)
        {
            const auto demand = input.operators.demandOf(operators[o]);
            if (demand.compute > 0)
            {
                computeRow.emplace_back(x[o][n], static_cast<double>(demand.compute));
            }
            if (demand.memory > 0)
            {
                memoryRow.emplace_back(x[o][n], static_cast<double>(demand.memory));
            }
        }
        if (!computeRow.empty())
        {
            addRow(-infinity, static_cast<double>(node.compute), std::move(computeRow));
        }
        if (!memoryRow.empty())
        {
            addRow(-infinity, static_cast<double>(node.memory), std::move(memoryRow));
        }
    }

    /// Reachability. The project's topology is strongly connected, so this block is normally empty; it is
    /// still generated for arbitrary directed topologies.
    bool fullyReachable = true;
    for (const auto from : nodes)
    {
        for (const auto to : nodes)
        {
            if (from != to && !input.nodes.hasPath(from, to))
            {
                fullyReachable = false;
                break;
            }
        }
        if (!fullyReachable)
        {
            break;
        }
    }
    if (!fullyReachable)
    {
        for (const auto& edge : input.operators.edges())
        {
            const auto producer = operatorPosition.at(edge.producer);
            const auto consumer = operatorPosition.at(edge.consumer);
            for (std::size_t nFrom = 0; nFrom < nodeCount; ++nFrom)
            {
                for (std::size_t nTo = 0; nTo < nodeCount; ++nTo)
                {
                    if (nodes[nFrom] == nodes[nTo] || input.nodes.hasPath(nodes[nFrom], nodes[nTo]))
                    {
                        continue;
                    }
                    addRow(-infinity, 1.0, {{x[producer][nFrom], 1.0}, {x[consumer][nTo], 1.0}});
                }
            }
        }
    }

    /// Locality linearisation.
    for (std::size_t o = 0; o < operatorCount; ++o)
    {
        if (kCount[o] == 0)
        {
            continue;
        }
        const auto consumers = input.operators.consumersOf(operators[o]);
        for (std::size_t n = 0; n < nodeCount; ++n)
        {
            std::vector<std::pair<HighsInt, double>> vRow{{v[o][n], 1.0}};
            for (std::size_t from = 0; from < nodeCount; ++from)
            {
                const auto weight = localityWeight(input.nodes, nodes[from], nodes[n], input.hopDecay);
                if (weight > 0.0)
                {
                    vRow.emplace_back(x[o][from], -weight);
                }
            }
            addRow(0.0, 0.0, std::move(vRow));

            std::vector<std::pair<HighsInt, double>> hSum;
            for (std::size_t k = 0; k < kCount[o]; ++k)
            {
                hSum.emplace_back(h[o][n * kCount[o] + k], 1.0);
            }
            addRow(1.0, 1.0, std::move(hSum));

            std::vector<std::pair<HighsInt, double>> hCount;
            for (std::size_t k = 1; k < kCount[o]; ++k)
            {
                hCount.emplace_back(h[o][n * kCount[o] + k], static_cast<double>(k));
            }
            for (const auto consumer : consumers)
            {
                hCount.emplace_back(x[operatorPosition.at(consumer)][n], -1.0);
            }
            addRow(0.0, 0.0, std::move(hCount));

            for (std::size_t k = 1; k < kCount[o]; ++k)
            {
                const auto wColumn = w[o][n * (kCount[o] - 1) + (k - 1)];
                const auto hColumn = h[o][n * kCount[o] + k];
                addRow(-infinity, 0.0, {{wColumn, 1.0}, {v[o][n], -1.0}});
                addRow(-infinity, 0.0, {{wColumn, 1.0}, {hColumn, -1.0}});
                addRow(-1.0, infinity, {{wColumn, 1.0}, {v[o][n], -1.0}, {hColumn, -1.0}});
            }
        }
    }

    Highs highs;
    highs.setOptionValue("output_flag", options.verbose);
    highs.setOptionValue("time_limit", options.timeLimitSeconds);
    highs.setOptionValue("mip_rel_gap", options.mipGap);

    std::vector<double> lower(columns.size());
    std::vector<double> upper(columns.size());
    std::vector<double> costs(columns.size());
    std::vector<HighsVarType> integrality(columns.size());
    for (std::size_t index = 0; index < columns.size(); ++index)
    {
        lower[index] = columns[index].lower;
        upper[index] = columns[index].upper;
        costs[index] = columns[index].cost;
        integrality[index] = columns[index].integer ? HighsVarType::kInteger : HighsVarType::kContinuous;
    }
    highs.addVars(static_cast<HighsInt>(columns.size()), lower.data(), upper.data());
    highs.changeColsCost(0, static_cast<HighsInt>(columns.size() - 1), costs.data());
    highs.changeColsIntegrality(0, static_cast<HighsInt>(columns.size() - 1), integrality.data());
    highs.changeObjectiveSense(ObjSense::kMaximize);

    std::vector<double> rowLower(rows.size());
    std::vector<double> rowUpper(rows.size());
    std::vector<HighsInt> starts(rows.size() + 1, 0);
    std::vector<HighsInt> indices;
    std::vector<double> values;
    for (std::size_t row = 0; row < rows.size(); ++row)
    {
        rowLower[row] = rows[row].lower;
        rowUpper[row] = rows[row].upper;
        starts[row] = static_cast<HighsInt>(indices.size());
        for (const auto& [column, value] : rows[row].coefficients)
        {
            indices.push_back(column);
            values.push_back(value);
        }
    }
    starts[rows.size()] = static_cast<HighsInt>(indices.size());
    highs.addRows(
        static_cast<HighsInt>(rows.size()),
        rowLower.data(),
        rowUpper.data(),
        static_cast<HighsInt>(indices.size()),
        starts.data(),
        indices.data(),
        values.data());

    const auto runStatus = highs.run();
    IlpResult result;
    if (runStatus == HighsStatus::kError)
    {
        result.status = "solver_error";
        return result;
    }

    const auto modelStatus = highs.getModelStatus();
    result.optimal = modelStatus == HighsModelStatus::kOptimal;
    if (modelStatus == HighsModelStatus::kInfeasible)
    {
        result.status = "infeasible";
        return result;
    }
    if (!result.optimal && modelStatus != HighsModelStatus::kTimeLimit
        && modelStatus != HighsModelStatus::kObjectiveBound && modelStatus != HighsModelStatus::kObjectiveTarget)
    {
        result.status = "not_optimal(status=" + std::to_string(static_cast<int>(modelStatus)) + ")";
        return result;
    }

    const auto& solution = highs.getSolution();
    if (solution.col_value.size() != columns.size())
    {
        result.status = "no_solution";
        return result;
    }

    Placement placement;
    for (std::size_t o = 0; o < operatorCount; ++o)
    {
        std::size_t chosen = nodeCount;
        for (std::size_t n = 0; n < nodeCount; ++n)
        {
            if (solution.col_value[x[o][n]] > 0.5)
            {
                if (chosen != nodeCount)
                {
                    result.status = "fractional_or_multiple_assignment";
                    return result;
                }
                chosen = n;
            }
        }
        if (chosen == nodeCount)
        {
            result.status = "incomplete_solution";
            return result;
        }
        placement.assign(operators[o], nodes[chosen]);
    }

    const auto legality = checkPlacement(input, placement);
    if (!legality.legal)
    {
        result.status = "invalid_solution: " + legality.reason;
        return result;
    }
    result.feasible = true;
    result.objective = highs.getInfo().objective_function_value;
    const auto scored = placementScore(input, placement);
    const auto scale = std::max(1.0, std::abs(result.objective));
    if (std::abs(scored - result.objective) > 1e-4 * scale)
    {
        result.optimal = false;
        result.status = "objective_mismatch";
        result.placement = PlacementResult{.placement = std::move(placement), .payments = PaymentLedger{}};
        return result;
    }

    result.placement = PlacementResult{.placement = std::move(placement), .payments = PaymentLedger{}};
    result.status = result.optimal ? "optimal" : "time_limit";
    return result;
}

}
