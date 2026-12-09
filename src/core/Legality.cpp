#include "core/Legality.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <utility>

namespace offline
{

Legality checkPlacement(const PlacementInput& input, const Placement& placement)
{
    if (placement.size() != input.operators.operators().size())
    {
        return Legality{.legal = false, .reason = "placement does not cover every operator"};
    }

    for (const auto id : input.operators.operators())
    {
        const auto node = placement.nodeOf(id);
        if (!node.has_value())
        {
            return Legality{.legal = false, .reason = "operator " + std::to_string(id) + " is unplaced"};
        }
        if (!input.nodes.contains(*node))
        {
            return Legality{.legal = false, .reason = "operator " + std::to_string(id) + " uses an unknown node"};
        }
        if (const auto pinned = input.operators.pinnedHostOf(id); pinned.has_value() && *pinned != *node)
        {
            return Legality{.legal = false, .reason = "operator " + std::to_string(id) + " was moved away from its pin"};
        }
        for (const auto consumer : input.operators.consumersOf(id))
        {
            const auto consumerNode = placement.at(consumer);
            if (*node != consumerNode && !input.nodes.hasPath(*node, consumerNode))
            {
                return Legality{.legal = false, .reason = "operator edge is unreachable"};
            }
        }
    }

    std::unordered_map<NodeId, std::pair<Resource, Resource>> used;
    for (const auto id : input.operators.operators())
    {
        const auto node = placement.at(id);
        const auto demand = input.operators.demandOf(id);
        auto& [compute, memory] = used[node];
        compute += demand.compute;
        memory += demand.memory;
    }
    for (const auto& [node, usage] : used)
    {
        const auto& spec = input.nodes.node(node);
        if (usage.first > spec.compute || usage.second > spec.memory)
        {
            return Legality{.legal = false, .reason = "node " + std::to_string(node) + " exceeds its capacity"};
        }
    }
    return Legality{.legal = true, .reason = {}};
}

}
