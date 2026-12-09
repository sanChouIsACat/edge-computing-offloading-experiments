#include "algorithms/baselines/Baselines.hpp"

#include "Highs.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace offline
{
namespace
{

/// Hardcoded defaults for parameters the shared MGPA input does not carry. They are deliberately concentrated
/// here so every adapted baseline documents (and can later tune) the same assumptions.
constexpr double kHopLatency = 1.0;
constexpr double kLinkBandwidth = 1.0;
constexpr double kFlowRate = 1.0;
constexpr double kInfinity = std::numeric_limits<double>::infinity();

enum class Role
{
    CLOUD,
    EDGE,
    CHARGER,
    CAR,
    OTHER
};

Role roleOf(const NodeSpec& node)
{
    const auto startsWith = [&](const char* prefix)
    {
        return node.name.rfind(prefix, 0) == 0;
    };
    if (startsWith("cloud_"))
    {
        return Role::CLOUD;
    }
    if (startsWith("edge_"))
    {
        return Role::EDGE;
    }
    if (startsWith("charger_"))
    {
        return Role::CHARGER;
    }
    if (startsWith("car_"))
    {
        return Role::CAR;
    }
    return node.kind == NodeKind::TEMPORARY ? Role::CAR : Role::OTHER;
}

struct NodeState
{
    NodeKind kind{NodeKind::STABLE};
    double cost{0.0};
    Resource maxCompute{0};
    Resource maxMemory{0};
    Resource usedCompute{0};
    Resource usedMemory{0};
};

bool fits(const NodeState& state, const Demand& demand)
{
    if (state.usedCompute > state.maxCompute || demand.compute > state.maxCompute - state.usedCompute)
    {
        return false;
    }
    if (state.usedMemory > state.maxMemory || demand.memory > state.maxMemory - state.usedMemory)
    {
        return false;
    }
    return true;
}

void reserve(NodeState& state, const Demand& demand)
{
    state.usedCompute += demand.compute;
    state.usedMemory += demand.memory;
}

std::unordered_map<NodeId, NodeState> initialStates(const PlacementInput& input)
{
    std::unordered_map<NodeId, NodeState> states;
    for (const auto& node : input.nodes.nodes())
    {
        states.emplace(
            node.id,
            NodeState{
                .kind = node.kind,
                .cost = node.cost,
                .maxCompute = node.compute,
                .maxMemory = node.memory,
                .usedCompute = 0,
                .usedMemory = 0});
    }
    return states;
}

std::vector<OperatorId> reverseOrder(const PlacementInput& input)
{
    const auto span = input.operators.reverseTopologicalOrder();
    return std::vector<OperatorId>(span.begin(), span.end());
}

std::vector<OperatorId> forwardOrder(const PlacementInput& input)
{
    auto order = reverseOrder(input);
    std::ranges::reverse(order);
    return order;
}

std::vector<NodeId> nodeIds(const PlacementInput& input)
{
    std::vector<NodeId> ids;
    for (const auto& node : input.nodes.nodes())
    {
        ids.push_back(node.id);
    }
    return ids;
}

double hopOrPenalty(const PlacementInput& input, NodeId from, NodeId to)
{
    if (from == to)
    {
        return 0.0;
    }
    const auto distance = input.nodes.hopDistance(from, to);
    return distance.has_value() ? static_cast<double>(*distance) : 1e6;
}

bool tryAssign(
    OperatorId operatorId,
    NodeId host,
    const PlacementInput& input,
    std::unordered_map<NodeId, NodeState>& states,
    Placement& placement)
{
    const auto demand = input.operators.demandOf(operatorId);
    if (!states.contains(host) || !fits(states.at(host), demand))
    {
        return false;
    }
    placement.assign(operatorId, host);
    reserve(states.at(host), demand);
    return true;
}

bool assignFirstFit(
    OperatorId operatorId,
    const std::vector<NodeId>& hosts,
    const PlacementInput& input,
    std::unordered_map<NodeId, NodeState>& states,
    Placement& placement)
{
    for (const auto host : hosts)
    {
        if (tryAssign(operatorId, host, input, states, placement))
        {
            return true;
        }
    }
    return false;
}

double computeMst(const PlacementInput& input, const Placement& placement)
{
    double mst = kLinkBandwidth;
    bool any = false;
    const auto ids = nodeIds(input);
    for (std::size_t left = 0; left < ids.size(); ++left)
    {
        for (std::size_t right = left + 1; right < ids.size(); ++right)
        {
            double crossing = 0.0;
            for (const auto& edge : input.operators.edges())
            {
                const auto producer = placement.at(edge.producer);
                const auto consumer = placement.at(edge.consumer);
                if ((producer == ids[left] && consumer == ids[right])
                    || (producer == ids[right] && consumer == ids[left]))
                {
                    crossing += kFlowRate;
                }
            }
            if (crossing > 0.0)
            {
                mst = std::min(mst, kLinkBandwidth / crossing);
                any = true;
            }
        }
    }
    return any ? mst : kLinkBandwidth;
}

}

BaselineOutput placeRtrW(const PlacementInput& input)
{
    BaselineOutput output;
    auto states = initialStates(input);
    Placement placement;
    double proxy = 0.0;

    for (const auto operatorId : reverseOrder(input))
    {
        const auto demand = input.operators.demandOf(operatorId);
        if (const auto pinned = input.operators.pinnedHostOf(operatorId); pinned.has_value())
        {
            if (!tryAssign(operatorId, *pinned, input, states, placement))
            {
                output.status = "NA: RTR-W pinned node has no capacity";
                return output;
            }
            continue;
        }

        std::optional<NodeId> best;
        double bestRt = kInfinity;
        for (const auto& node : input.nodes.nodes())
        {
            if (!fits(states.at(node.id), demand))
            {
                continue;
            }
            double rt = node.compute > 0 ? static_cast<double>(demand.compute) / static_cast<double>(node.compute) : kInfinity;
            for (const auto consumer : input.operators.consumersOf(operatorId))
            {
                const auto consumerHost = placement.nodeOf(consumer);
                if (consumerHost.has_value())
                {
                    rt += kHopLatency * hopOrPenalty(input, node.id, *consumerHost);
                }
            }
            if (rt < bestRt || (rt == bestRt && best.has_value() && node.id < *best))
            {
                bestRt = rt;
                best = node.id;
            }
        }
        if (!best.has_value())
        {
            output.status = "NA: RTR-W has no feasible node";
            return output;
        }
        tryAssign(operatorId, *best, input, states, placement);
        proxy += bestRt;
    }
    output.placement = std::move(placement);
    output.metrics.emplace("proxy_rt", proxy);
    return output;
}

BaselineOutput placeMstGreedy(const PlacementInput& input)
{
    BaselineOutput output;
    auto states = initialStates(input);
    Placement placement;

    for (const auto operatorId : forwardOrder(input))
    {
        const auto demand = input.operators.demandOf(operatorId);
        if (const auto pinned = input.operators.pinnedHostOf(operatorId); pinned.has_value())
        {
            if (!tryAssign(operatorId, *pinned, input, states, placement))
            {
                output.status = "NA: MST-Greedy pinned node has no capacity";
                return output;
            }
            continue;
        }

        std::optional<NodeId> best;
        double bestScore = -kInfinity;
        for (const auto& node : input.nodes.nodes())
        {
            const auto& state = states.at(node.id);
            if (!fits(state, demand))
            {
                continue;
            }
            const auto freeCompute = state.maxCompute - state.usedCompute;
            double distance = 0.0;
            for (const auto producer : input.operators.producersOf(operatorId))
            {
                const auto producerHost = placement.nodeOf(producer);
                if (producerHost.has_value())
                {
                    distance += hopOrPenalty(input, *producerHost, node.id);
                }
            }
            const auto score = static_cast<double>(freeCompute) / (1.0 + distance);
            if (score > bestScore || (score == bestScore && best.has_value() && node.id < *best))
            {
                bestScore = score;
                best = node.id;
            }
        }
        if (!best.has_value())
        {
            output.status = "NA: MST-Greedy has no feasible node";
            return output;
        }
        tryAssign(operatorId, *best, input, states, placement);
    }
    output.placement = std::move(placement);
    output.metrics.emplace("mst", computeMst(input, output.placement));
    return output;
}

BaselineOutput placeSoo(const PlacementInput& input)
{
    BaselineOutput output;
    auto states = initialStates(input);
    Placement placement;

    const auto ids = nodeIds(input);
    std::vector<NodeId> cloudHosts;
    std::vector<NodeId> fogHosts;
    for (const auto& node : input.nodes.nodes())
    {
        if (roleOf(node) == Role::CLOUD)
        {
            cloudHosts.push_back(node.id);
        }
        else
        {
            fogHosts.push_back(node.id);
        }
    }
    if (cloudHosts.empty())
    {
        cloudHosts = fogHosts;
    }

    /// Pins first (sources on chargers, sink on a cloud node).
    for (const auto operatorId : forwardOrder(input))
    {
        if (const auto pinned = input.operators.pinnedHostOf(operatorId); pinned.has_value())
        {
            if (!tryAssign(operatorId, *pinned, input, states, placement))
            {
                output.status = "NA: SOO pinned node has no capacity";
                return output;
            }
        }
    }

    std::vector<OperatorId> sources;
    for (const auto operatorId : input.operators.operators())
    {
        if (input.operators.producersOf(operatorId).empty() && !input.operators.isPinned(operatorId))
        {
            sources.push_back(operatorId);
        }
    }
    /// Sources are pinned in this experiment; include pinned no-producer operators as well.
    for (const auto operatorId : input.operators.operators())
    {
        if (input.operators.producersOf(operatorId).empty())
        {
            sources.push_back(operatorId);
        }
    }
    std::ranges::sort(sources);
    sources.erase(std::unique(sources.begin(), sources.end()), sources.end());

    double totalRu = 0.0;
    double totalCru = 0.0;
    double totalNru = 0.0;

    for (const auto source : sources)
    {
        if (input.operators.isPinned(source) == false)
        {
            /// The shared instance pins sources; an unpinned source is placed on a fog host first.
            if (!placement.contains(source))
            {
                if (!assignFirstFit(source, fogHosts, input, states, placement))
                {
                    output.status = "NA: SOO could not place a source";
                    return output;
                }
            }
        }

        std::unordered_set<OperatorId> reachable;
        std::queue<OperatorId> queue;
        queue.push(source);
        while (!queue.empty())
        {
            const auto current = queue.front();
            queue.pop();
            for (const auto consumer : input.operators.consumersOf(current))
            {
                if (consumer == source || input.operators.isPinned(consumer))
                {
                    continue;
                }
                if (reachable.insert(consumer).second)
                {
                    queue.push(consumer);
                }
            }
        }
        std::vector<OperatorId> ordered;
        for (const auto operatorId : forwardOrder(input))
        {
            if (reachable.contains(operatorId))
            {
                ordered.push_back(operatorId);
            }
        }

        /// The Fog host is the source's own host when it is a Fog node; otherwise the first Fog with capacity.
        std::optional<NodeId> fogHost = placement.nodeOf(source);
        if (!fogHost.has_value() || roleOf(input.nodes.node(*fogHost)) == Role::CLOUD)
        {
            fogHost.reset();
            for (const auto candidate : fogHosts)
            {
                fogHost = candidate;
                break;
            }
        }
        if (!fogHost.has_value())
        {
            output.status = "NA: SOO has no Fog node";
            return output;
        }

        double bestRu = kInfinity;
        std::size_t bestCut = 0;
        double bestCru = 0.0;
        double bestNru = 0.0;
        for (std::size_t cutSize = 0; cutSize <= ordered.size(); ++cutSize)
        {
            double prefixCompute = 0.0;
            double prefixMemory = 0.0;
            for (std::size_t index = 0; index < cutSize; ++index)
            {
                const auto demand = input.operators.demandOf(ordered[index]);
                prefixCompute += static_cast<double>(demand.compute);
                prefixMemory += static_cast<double>(demand.memory);
            }
            const auto& fogState = states.at(*fogHost);
            const auto freeCompute = fogState.maxCompute > fogState.usedCompute ? fogState.maxCompute - fogState.usedCompute : 0;
            const auto freeMemory = fogState.maxMemory > fogState.usedMemory ? fogState.maxMemory - fogState.usedMemory : 0;
            if (prefixCompute > static_cast<double>(freeCompute) || prefixMemory > static_cast<double>(freeMemory))
            {
                break;
            }
            const auto cru = fogState.maxCompute > 0 ? prefixCompute / static_cast<double>(fogState.maxCompute) : 0.0;
            std::unordered_set<OperatorId> prefix;
            for (std::size_t index = 0; index < cutSize; ++index)
            {
                prefix.insert(ordered[index]);
            }
            double cut = 0.0;
            for (const auto& edge : input.operators.edges())
            {
                const bool producerInside = edge.producer == source || prefix.contains(edge.producer);
                if (producerInside && !prefix.contains(edge.consumer) && edge.consumer != source)
                {
                    cut += kFlowRate;
                }
            }
            const auto nru = cut / kLinkBandwidth;
            const auto ru = cru + nru;
            if (ru < bestRu || (ru == bestRu && cutSize < bestCut))
            {
                bestRu = ru;
                bestCut = cutSize;
                bestCru = cru;
                bestNru = nru;
            }
        }

        for (std::size_t index = 0; index < bestCut; ++index)
        {
            const auto operatorId = ordered[index];
            if (placement.contains(operatorId))
            {
                continue;
            }
            if (!tryAssign(operatorId, *fogHost, input, states, placement))
            {
                break;
            }
        }
        totalRu += bestRu;
        totalCru += bestCru;
        totalNru += bestNru;
    }

    for (const auto operatorId : forwardOrder(input))
    {
        if (placement.contains(operatorId))
        {
            continue;
        }
        if (!assignFirstFit(operatorId, cloudHosts, input, states, placement))
        {
            if (!assignFirstFit(operatorId, fogHosts, input, states, placement))
            {
                output.status = "NA: SOO could not place all operators";
                return output;
            }
        }
    }

    output.placement = std::move(placement);
    output.metrics.emplace("ru", totalRu);
    output.metrics.emplace("cru", totalCru);
    output.metrics.emplace("nru", totalNru);
    return output;
}

BaselineOutput placeNemoGen(const PlacementInput& input)
{
    BaselineOutput output;
    auto states = initialStates(input);
    Placement placement;
    double totalHop = 0.0;

    for (const auto operatorId : forwardOrder(input))
    {
        const auto demand = input.operators.demandOf(operatorId);
        if (const auto pinned = input.operators.pinnedHostOf(operatorId); pinned.has_value())
        {
            if (!tryAssign(operatorId, *pinned, input, states, placement))
            {
                output.status = "NA: NEMO-GEN pinned node has no capacity";
                return output;
            }
            continue;
        }
        std::optional<NodeId> best;
        double bestScore = kInfinity;
        double bestHop = 0.0;
        for (const auto& node : input.nodes.nodes())
        {
            const auto& state = states.at(node.id);
            if (!fits(state, demand))
            {
                continue;
            }
            double distance = 0.0;
            for (const auto producer : input.operators.producersOf(operatorId))
            {
                const auto producerHost = placement.nodeOf(producer);
                if (producerHost.has_value())
                {
                    distance += hopOrPenalty(input, *producerHost, node.id);
                }
            }
            const auto freeCompute = state.maxCompute > state.usedCompute ? state.maxCompute - state.usedCompute : 0;
            const auto penalty = 1.0 + static_cast<double>(demand.compute) / static_cast<double>(std::max<Resource>(1, freeCompute));
            const auto score = distance * penalty;
            if (score < bestScore || (score == bestScore && best.has_value() && node.id < *best))
            {
                bestScore = score;
                bestHop = distance;
                best = node.id;
            }
        }
        if (!best.has_value())
        {
            output.status = "NA: NEMO-GEN has no feasible node";
            return output;
        }
        tryAssign(operatorId, *best, input, states, placement);
        totalHop += bestHop;
    }
    output.placement = std::move(placement);
    output.metrics.emplace("rho", 1.0);
    output.metrics.emplace("latency_proxy", totalHop);
    return output;
}

BaselineOutput placeCesp(const PlacementInput& input)
{
    BaselineOutput output;
    const auto operators = forwardOrder(input);
    const auto nodes = nodeIds(input);
    if (operators.empty() || nodes.empty())
    {
        output.status = "NA: CESP empty instance";
        return output;
    }

    NodeId sinkHost = INVALID_NODE;
    for (const auto operatorId : operators)
    {
        if (input.operators.pinnedHostOf(operatorId).has_value() && input.operators.consumersOf(operatorId).empty())
        {
            sinkHost = *input.operators.pinnedHostOf(operatorId);
            break;
        }
    }
    if (sinkHost == INVALID_NODE)
    {
        for (const auto& node : input.nodes.nodes())
        {
            if (roleOf(node) == Role::CLOUD)
            {
                sinkHost = node.id;
                break;
            }
        }
    }
    if (sinkHost == INVALID_NODE)
    {
        sinkHost = nodes.front();
    }

    std::unordered_map<NodeId, std::size_t> nodeIndex;
    for (std::size_t index = 0; index < nodes.size(); ++index)
    {
        nodeIndex.emplace(nodes[index], index);
    }

    const auto column = [&](std::size_t operatorPosition, std::size_t nodePosition)
    { return static_cast<HighsInt>(operatorPosition * nodes.size() + nodePosition); };

    const auto columnCount = static_cast<HighsInt>(operators.size() * nodes.size());
    std::vector<double> lower(columnCount, 0.0);
    std::vector<double> upper(columnCount, 1.0);
    std::vector<double> costs(columnCount, 0.0);
    std::vector<HighsVarType> integrality(columnCount, HighsVarType::kInteger);
    for (std::size_t operatorPosition = 0; operatorPosition < operators.size(); ++operatorPosition)
    {
        const auto demand = input.operators.demandOf(operators[operatorPosition]);
        for (std::size_t nodePosition = 0; nodePosition < nodes.size(); ++nodePosition)
        {
            const auto& node = input.nodes.node(nodes[nodePosition]);
            const auto latency = hopOrPenalty(input, node.id, sinkHost);
            const auto cost = (1.0 - input.beta) * static_cast<double>(demand.compute) * node.cost;
            const auto latencyTerm = input.beta * static_cast<double>(demand.compute) * kHopLatency * latency;
            costs[column(operatorPosition, nodePosition)] = cost + latencyTerm;
        }
    }

    std::vector<double> rowLower;
    std::vector<double> rowUpper;
    std::vector<HighsInt> starts;
    std::vector<HighsInt> indices;
    std::vector<double> values;
    const auto addRow = [&](double rowLow, double rowHigh, const std::vector<std::pair<HighsInt, double>>& coefficients)
    {
        starts.push_back(static_cast<HighsInt>(indices.size()));
        rowLower.push_back(rowLow);
        rowUpper.push_back(rowHigh);
        for (const auto& [columnIndex, value] : coefficients)
        {
            indices.push_back(columnIndex);
            values.push_back(value);
        }
    };

    for (std::size_t operatorPosition = 0; operatorPosition < operators.size(); ++operatorPosition)
    {
        std::vector<std::pair<HighsInt, double>> coefficients;
        for (std::size_t nodePosition = 0; nodePosition < nodes.size(); ++nodePosition)
        {
            coefficients.emplace_back(column(operatorPosition, nodePosition), 1.0);
        }
        addRow(1.0, 1.0, coefficients);
        if (const auto pinned = input.operators.pinnedHostOf(operators[operatorPosition]); pinned.has_value())
        {
            const auto position = nodeIndex.find(*pinned);
            if (position == nodeIndex.end())
            {
                output.status = "NA: CESP pin references an unknown node";
                return output;
            }
            addRow(1.0, 1.0, {{column(operatorPosition, position->second), 1.0}});
        }
    }
    for (std::size_t nodePosition = 0; nodePosition < nodes.size(); ++nodePosition)
    {
        const auto& node = input.nodes.node(nodes[nodePosition]);
        std::vector<std::pair<HighsInt, double>> computeRow;
        std::vector<std::pair<HighsInt, double>> memoryRow;
        for (std::size_t operatorPosition = 0; operatorPosition < operators.size(); ++operatorPosition)
        {
            const auto demand = input.operators.demandOf(operators[operatorPosition]);
            computeRow.emplace_back(column(operatorPosition, nodePosition), static_cast<double>(demand.compute));
            memoryRow.emplace_back(column(operatorPosition, nodePosition), static_cast<double>(demand.memory));
        }
        addRow(-kHighsInf, static_cast<double>(node.compute), computeRow);
        addRow(-kHighsInf, static_cast<double>(node.memory), memoryRow);
    }
    starts.push_back(static_cast<HighsInt>(indices.size()));

    Highs highs;
    highs.setOptionValue("output_flag", false);
    highs.setOptionValue("time_limit", 30.0);
    highs.addVars(columnCount, lower.data(), upper.data());
    highs.changeColsCost(0, columnCount - 1, costs.data());
    highs.changeColsIntegrality(0, columnCount - 1, integrality.data());
    highs.addRows(
        static_cast<HighsInt>(rowLower.size()),
        rowLower.data(),
        rowUpper.data(),
        static_cast<HighsInt>(indices.size()),
        starts.data(),
        indices.data(),
        values.data());
    highs.run();
    if (highs.getModelStatus() != HighsModelStatus::kOptimal)
    {
        output.status = "NA: CESP MILP not optimal";
        return output;
    }

    const auto& solution = highs.getSolution();
    Placement placement;
    for (std::size_t operatorPosition = 0; operatorPosition < operators.size(); ++operatorPosition)
    {
        std::optional<NodeId> chosen;
        for (std::size_t nodePosition = 0; nodePosition < nodes.size(); ++nodePosition)
        {
            if (solution.col_value[column(operatorPosition, nodePosition)] > 0.5)
            {
                if (chosen.has_value())
                {
                    output.status = "NA: CESP multiple assignments";
                    return output;
                }
                chosen = nodes[nodePosition];
            }
        }
        if (!chosen.has_value())
        {
            output.status = "NA: CESP incomplete solution";
            return output;
        }
        placement.assign(operators[operatorPosition], *chosen);
    }

    double chosenCost = 0.0;
    double chosenLatency = 0.0;
    for (const auto& [operatorId, host] : placement)
    {
        const auto demand = input.operators.demandOf(operatorId);
        const auto& node = input.nodes.node(host);
        chosenCost += (1.0 - input.beta) * static_cast<double>(demand.compute) * node.cost;
        chosenLatency += input.beta * static_cast<double>(demand.compute) * kHopLatency * hopOrPenalty(input, host, sinkHost);
    }
    output.placement = std::move(placement);
    output.metrics.emplace("cost_proxy", chosenCost);
    output.metrics.emplace("att_proxy", chosenLatency);
    output.metrics.emplace("objective", highs.getInfo().objective_function_value);
    return output;
}

}
