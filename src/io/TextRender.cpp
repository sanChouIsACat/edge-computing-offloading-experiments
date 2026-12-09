#include "io/TextRender.hpp"

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

namespace offline
{

std::string renderTopology(const Topology& topology)
{
    std::ostringstream out;
    for (const auto& node : topology.nodes())
    {
        out << node.name << "[内存：" << node.memory << "G，CPU核心数量：" << node.compute << "，运营成本："
            << node.cost << "元/秒]\n";
    }
    for (const auto& link : topology.links())
    {
        out << topology.node(link.from).name << " -> " << topology.node(link.to).name << '\n';
    }
    return out.str();
}

std::string renderGraph(const OperatorGraph& graph)
{
    std::vector<OperatorId> operators(graph.operators().begin(), graph.operators().end());
    std::ranges::sort(operators);

    std::ostringstream out;
    for (const auto id : operators)
    {
        const auto demand = graph.demandOf(id);
        out << "node_" << id << "{需求内存：" << demand.memory << "G，需求核心：" << demand.compute << "}\n";
    }
    for (const auto& edge : graph.edges())
    {
        out << "node_" << edge.producer << " -> node_" << edge.consumer << '\n';
    }
    return out.str();
}

std::string renderPlacement(const OperatorGraph& graph, const Topology& topology, const Placement& placement)
{
    std::vector<OperatorId> operators(graph.operators().begin(), graph.operators().end());
    std::ranges::sort(operators);

    std::ostringstream out;
    for (const auto id : operators)
    {
        out << "node_" << id << " -> " << topology.node(placement.at(id)).name << '\n';
    }
    return out.str();
}

}
