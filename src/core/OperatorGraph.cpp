#include "core/OperatorGraph.hpp"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <queue>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace offline
{

void OperatorGraph::addOperator(OperatorId id, Demand demand)
{
    if (prepared)
    {
        throw std::logic_error("OperatorGraph::addOperator() called after finalize()");
    }
    if (id == INVALID_OPERATOR)
    {
        throw std::invalid_argument("operator has no id");
    }
    if (index.contains(id))
    {
        throw std::invalid_argument("duplicate operator id " + std::to_string(id));
    }
    index.emplace(id, operatorIds.size());
    operatorIds.push_back(id);
    demands.push_back(demand);
}

void OperatorGraph::addEdge(OperatorId producer, OperatorId consumer)
{
    if (prepared)
    {
        throw std::logic_error("OperatorGraph::addEdge() called after finalize()");
    }
    if (!index.contains(producer) || !index.contains(consumer))
    {
        throw std::invalid_argument("edge references an unknown operator");
    }
    if (producer == consumer)
    {
        throw std::invalid_argument("operator graph must not contain a self edge");
    }
    edgeList.push_back(Edge{.producer = producer, .consumer = consumer});
}

void OperatorGraph::pin(OperatorId id, NodeId host)
{
    if (prepared)
    {
        throw std::logic_error("OperatorGraph::pin() called after finalize()");
    }
    if (!index.contains(id))
    {
        throw std::invalid_argument("pin references an unknown operator");
    }
    pinned.insert_or_assign(id, host);
}

void OperatorGraph::repin(OperatorId id, NodeId host)
{
    if (!index.contains(id))
    {
        throw std::invalid_argument("repin references an unknown operator");
    }
    pinned.insert_or_assign(id, host);
}

void OperatorGraph::finalize()
{
    if (prepared)
    {
        return;
    }

    consumers.clear();
    producers.clear();
    for (const auto id : operatorIds)
    {
        consumers.emplace(id, std::vector<OperatorId>{});
        producers.emplace(id, std::vector<OperatorId>{});
    }

    for (const auto& edge : edgeList)
    {
        consumers[edge.producer].push_back(edge.consumer);
        producers[edge.consumer].push_back(edge.producer);
    }
    for (auto& [id, list] : consumers)
    {
        std::ranges::sort(list);
        list.erase(std::ranges::unique(list).begin(), list.end());
    }
    for (auto& [id, list] : producers)
    {
        std::ranges::sort(list);
        list.erase(std::ranges::unique(list).begin(), list.end());
    }

    /// Deduplicate the edge list for rendering while keeping a deterministic order.
    std::ranges::sort(
        edgeList,
        [](const Edge& lhs, const Edge& rhs)
        {
            return lhs.producer != rhs.producer ? lhs.producer < rhs.producer : lhs.consumer < rhs.consumer;
        });
    edgeList.erase(
        std::ranges::unique(
            edgeList,
            [](const Edge& lhs, const Edge& rhs) { return lhs.producer == rhs.producer && lhs.consumer == rhs.consumer; })
            .begin(),
        edgeList.end());

    /// Kahn from producers to consumers, then reverse: sink-first order. A min-heap keyed by operator id makes
    /// the order independent of insertion order.
    std::unordered_map<OperatorId, std::size_t> remainingProducers;
    remainingProducers.reserve(operatorIds.size());
    for (const auto id : operatorIds)
    {
        remainingProducers.emplace(id, producers.at(id).size());
    }

    auto greater = [](OperatorId lhs, OperatorId rhs) { return lhs > rhs; };
    std::priority_queue<OperatorId, std::vector<OperatorId>, decltype(greater)> ready(greater);
    for (const auto id : operatorIds)
    {
        if (remainingProducers.at(id) == 0)
        {
            ready.push(id);
        }
    }

    reverseTopo.clear();
    reverseTopo.reserve(operatorIds.size());
    while (!ready.empty())
    {
        const auto id = ready.top();
        ready.pop();
        reverseTopo.push_back(id);
        for (const auto consumer : consumers.at(id))
        {
            auto& remaining = remainingProducers.at(consumer);
            if (--remaining == 0)
            {
                ready.push(consumer);
            }
        }
    }
    if (reverseTopo.size() != operatorIds.size())
    {
        throw std::invalid_argument("operator graph contains a cycle");
    }
    std::ranges::reverse(reverseTopo);

    prepared = true;
}

bool OperatorGraph::contains(OperatorId id) const
{
    return index.contains(id);
}

const Demand& OperatorGraph::demandOf(OperatorId id) const
{
    const auto it = index.find(id);
    if (it == index.end())
    {
        throw std::out_of_range("unknown operator id " + std::to_string(id));
    }
    return demands[it->second];
}

std::span<const OperatorId> OperatorGraph::consumersOf(OperatorId id) const
{
    const auto it = consumers.find(id);
    if (it == consumers.end())
    {
        return {};
    }
    return it->second;
}

std::span<const OperatorId> OperatorGraph::producersOf(OperatorId id) const
{
    const auto it = producers.find(id);
    if (it == producers.end())
    {
        return {};
    }
    return it->second;
}

bool OperatorGraph::isPinned(OperatorId id) const
{
    return pinned.contains(id);
}

std::optional<NodeId> OperatorGraph::pinnedHostOf(OperatorId id) const
{
    const auto it = pinned.find(id);
    if (it == pinned.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::span<const OperatorId> OperatorGraph::reverseTopologicalOrder() const
{
    return reverseTopo;
}

}
