#include "core/Evaluation.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <stdexcept>
#include <vector>

namespace offline
{

Weight localityWeight(const Topology& topology, NodeId from, NodeId to, Weight hopDecay)
{
    if (from == to)
    {
        return Weight{1.0};
    }
    const auto distance = topology.hopDistance(from, to);
    if (!distance.has_value())
    {
        return Weight{0.0};
    }
    return Weight{std::pow(hopDecay, static_cast<double>(*distance))};
}

Score operatorScore(
    const PlacementInput& input, OperatorId id, NodeId node, Cost nodeCost, const Placement& placement)
{
    std::map<NodeId, std::size_t> consumersPerNode;
    for (const auto consumer : input.operators.consumersOf(id))
    {
        ++consumersPerNode[placement.at(consumer)];
    }
    double locality = 0.0;
    for (const auto& [target, count] : consumersPerNode)
    {
        locality += localityWeight(input.nodes, node, target, input.hopDecay) / static_cast<double>(count + 1);
    }
    const auto demand = input.operators.demandOf(id);
    return input.beta * locality - (1.0 - input.beta) * static_cast<double>(demand.compute) * nodeCost;
}

Score placementScore(const PlacementInput& input, const Placement& placement)
{
    std::vector<OperatorId> operators(input.operators.operators().begin(), input.operators.operators().end());
    std::ranges::sort(operators);

    Score total = 0.0;
    for (const auto id : operators)
    {
        const auto node = placement.at(id);
        total += operatorScore(input, id, node, input.nodes.node(node).cost, placement);
    }
    return total;
}

double costUpperBound(const PlacementInput& input)
{
    Cost maximumCost = 0.0;
    for (const auto& node : input.nodes.nodes())
    {
        maximumCost = std::max(maximumCost, node.cost);
    }
    double total = 0.0;
    for (const auto id : input.operators.operators())
    {
        total += static_cast<double>(input.operators.demandOf(id).compute) * maximumCost;
    }
    return total;
}

double localityUpperBound(const PlacementInput& input)
{
    return static_cast<double>(input.operators.edges().size());
}

double normalizedPlacementScore(const PlacementInput& input, const Placement& placement)
{
    const auto maximumCost = costUpperBound(input);
    const auto maximumLocality = localityUpperBound(input);
    const auto minimum = -(1.0 - input.beta) * maximumCost;
    const auto maximum = input.beta * maximumLocality;
    const auto width = maximum - minimum;
    if (width <= 0.0)
    {
        return 0.5;
    }
    return std::clamp((placementScore(input, placement) - minimum) / width, 0.0, 1.0);
}

double averageHopDistance(const PlacementInput& input, const Placement& placement)
{
    if (input.operators.edges().empty())
    {
        return 0.0;
    }
    double total = 0.0;
    for (const auto& edge : input.operators.edges())
    {
        const auto from = placement.at(edge.producer);
        const auto to = placement.at(edge.consumer);
        if (from == to)
        {
            continue;
        }
        const auto distance = input.nodes.hopDistance(from, to);
        if (!distance.has_value())
        {
            throw std::invalid_argument("placement makes an operator edge unreachable");
        }
        total += static_cast<double>(*distance);
    }
    return total / static_cast<double>(input.operators.edges().size());
}

}
