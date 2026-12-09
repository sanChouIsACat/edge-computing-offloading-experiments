#include "core/Topology.hpp"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <limits>
#include <queue>
#include <stdexcept>
#include <string>

namespace offline
{

void Topology::addNode(NodeSpec node)
{
    if (prepared)
    {
        throw std::logic_error("Topology::addNode() called after finalize()");
    }
    if (node.id == INVALID_NODE)
    {
        throw std::invalid_argument("Topology node has no id");
    }
    if (index.contains(node.id))
    {
        throw std::invalid_argument("duplicate topology node id " + std::to_string(node.id));
    }
    index.emplace(node.id, nodeList.size());
    nodeList.push_back(std::move(node));
}

void Topology::addLink(NodeId from, NodeId to)
{
    if (prepared)
    {
        throw std::logic_error("Topology::addLink() called after finalize()");
    }
    linkList.push_back(Link{.from = from, .to = to});
}

void Topology::finalize()
{
    if (prepared)
    {
        return;
    }

    const auto count = nodeList.size();
    outNeighbours.assign(count, {});
    inNeighbours.assign(count, {});

    for (const auto& link : linkList)
    {
        const auto fromIt = index.find(link.from);
        const auto toIt = index.find(link.to);
        if (fromIt == index.end() || toIt == index.end())
        {
            throw std::invalid_argument("Topology link references an unknown node");
        }
        if (link.from == link.to)
        {
            throw std::invalid_argument("Topology must not contain a self loop");
        }
        outNeighbours[fromIt->second].push_back(link.to);
        inNeighbours[toIt->second].push_back(link.from);
    }

    for (auto& neighbours : outNeighbours)
    {
        std::ranges::sort(neighbours);
        neighbours.erase(std::ranges::unique(neighbours).begin(), neighbours.end());
    }
    for (auto& neighbours : inNeighbours)
    {
        std::ranges::sort(neighbours);
        neighbours.erase(std::ranges::unique(neighbours).begin(), neighbours.end());
    }

    dist.assign(count, std::vector<std::uint32_t>(count, UNREACHABLE));
    for (std::size_t source = 0; source < count; ++source)
    {
        auto& row = dist[source];
        row[source] = 0;
        std::queue<NodeId> queue;
        queue.push(nodeList[source].id);
        while (!queue.empty())
        {
            const auto current = queue.front();
            queue.pop();
            const auto currentIndex = index.at(current);
            for (const auto next : outNeighbours[currentIndex])
            {
                const auto nextIndex = index.at(next);
                if (row[nextIndex] == UNREACHABLE)
                {
                    row[nextIndex] = row[currentIndex] + 1;
                    queue.push(next);
                }
            }
        }
    }

    prepared = true;
}

bool Topology::contains(NodeId id) const
{
    return index.contains(id);
}

const NodeSpec& Topology::node(NodeId id) const
{
    const auto it = index.find(id);
    if (it == index.end())
    {
        throw std::out_of_range("unknown topology node id " + std::to_string(id));
    }
    return nodeList[it->second];
}

std::span<const NodeId> Topology::outgoing(NodeId id) const
{
    if (!prepared)
    {
        throw std::logic_error("Topology::outgoing() called before finalize()");
    }
    const auto it = index.find(id);
    if (it == index.end())
    {
        return {};
    }
    return outNeighbours[it->second];
}

std::span<const NodeId> Topology::incoming(NodeId id) const
{
    if (!prepared)
    {
        throw std::logic_error("Topology::incoming() called before finalize()");
    }
    const auto it = index.find(id);
    if (it == index.end())
    {
        return {};
    }
    return inNeighbours[it->second];
}

bool Topology::hasPath(NodeId from, NodeId to) const
{
    if (!prepared)
    {
        throw std::logic_error("Topology::hasPath() called before finalize()");
    }
    const auto fromIt = index.find(from);
    const auto toIt = index.find(to);
    if (fromIt == index.end() || toIt == index.end())
    {
        return false;
    }
    return dist[fromIt->second][toIt->second] != UNREACHABLE;
}

std::optional<std::uint32_t> Topology::hopDistance(NodeId from, NodeId to) const
{
    if (!prepared)
    {
        throw std::logic_error("Topology::hopDistance() called before finalize()");
    }
    const auto fromIt = index.find(from);
    const auto toIt = index.find(to);
    if (fromIt == index.end() || toIt == index.end())
    {
        return std::nullopt;
    }
    const auto value = dist[fromIt->second][toIt->second];
    if (value == UNREACHABLE)
    {
        return std::nullopt;
    }
    return value;
}

bool Topology::topologicallyEquivalent(NodeId lhs, NodeId rhs) const
{
    if (!prepared)
    {
        throw std::logic_error("Topology::topologicallyEquivalent() called before finalize()");
    }
    if (lhs == rhs)
    {
        return true;
    }
    const auto lhsIt = index.find(lhs);
    const auto rhsIt = index.find(rhs);
    if (lhsIt == index.end() || rhsIt == index.end())
    {
        return false;
    }
    return outNeighbours[lhsIt->second] == outNeighbours[rhsIt->second]
        && inNeighbours[lhsIt->second] == inNeighbours[rhsIt->second];
}

}
