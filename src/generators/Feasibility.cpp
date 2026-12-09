#include "generators/Feasibility.hpp"

#include <algorithm>
#include <cstddef>
#include <unordered_map>
#include <utility>
#include <vector>

namespace offline
{
namespace
{

struct Remaining
{
    Resource compute{0};
    Resource memory{0};
};

struct Item
{
    OperatorId id{INVALID_OPERATOR};
    Demand demand;
};

}

bool stableFirstFitFeasible(const Topology& topology, const OperatorGraph& graph)
{
    std::unordered_map<NodeId, Remaining> remaining;
    remaining.reserve(topology.nodes().size());
    for (const auto& node : topology.nodes())
    {
        remaining.emplace(node.id, Remaining{.compute = node.compute, .memory = node.memory});
    }

    std::vector<Item> pending;
    pending.reserve(graph.operators().size());

    for (const auto id : graph.operators())
    {
        const auto demand = graph.demandOf(id);
        if (const auto pinned = graph.pinnedHostOf(id); pinned.has_value())
        {
            const auto it = remaining.find(*pinned);
            if (it == remaining.end() || it->second.compute < demand.compute || it->second.memory < demand.memory)
            {
                return false;
            }
            it->second.compute -= demand.compute;
            it->second.memory -= demand.memory;
        }
        else
        {
            pending.push_back(Item{.id = id, .demand = demand});
        }
    }

    std::ranges::sort(
        pending,
        [](const Item& lhs, const Item& rhs)
        {
            if (lhs.demand.compute != rhs.demand.compute)
            {
                return lhs.demand.compute > rhs.demand.compute;
            }
            if (lhs.demand.memory != rhs.demand.memory)
            {
                return lhs.demand.memory > rhs.demand.memory;
            }
            return lhs.id < rhs.id;
        });

    for (const auto& item : pending)
    {
        bool placed = false;
        for (const auto& node : topology.nodes())
        {
            if (node.kind != NodeKind::STABLE)
            {
                continue;
            }
            auto& capacity = remaining.at(node.id);
            if (capacity.compute >= item.demand.compute && capacity.memory >= item.demand.memory)
            {
                capacity.compute -= item.demand.compute;
                capacity.memory -= item.demand.memory;
                placed = true;
                break;
            }
        }
        if (!placed)
        {
            return false;
        }
    }
    return true;
}

}
