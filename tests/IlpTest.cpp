#include "TestFramework.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

#include "TestHelpers.hpp"
#include "algorithms/ilp/IlpPlacement.hpp"
#include "algorithms/mgpa/MGPAPlacement.hpp"
#include "core/Evaluation.hpp"
#include "core/Legality.hpp"

using namespace offline;

namespace
{

constexpr NodeId stableA = 1;
constexpr NodeId temporaryB = 2;
constexpr NodeId stableC = 3;

Topology threeNodeTopology()
{
    Topology topology;
    topology.addNode(test_helpers::stableNode(stableA, 0.1));
    topology.addNode(test_helpers::temporaryNode(temporaryB, 0.1));
    topology.addNode(test_helpers::stableNode(stableC, 1.0));
    test_helpers::link(topology, stableA, temporaryB);
    test_helpers::link(topology, temporaryB, stableC);
    test_helpers::link(topology, stableA, stableC);
    return topology;
}

double bruteForceBest(const PlacementInput& input)
{
    std::vector<OperatorId> operators(input.operators.operators().begin(), input.operators.operators().end());
    std::ranges::sort(operators);
    std::vector<NodeId> nodes;
    for (const auto& node : input.nodes.nodes())
    {
        nodes.push_back(node.id);
    }

    Placement placement;
    double best = -std::numeric_limits<double>::infinity();
    const auto search = [&](const auto& self, std::size_t index) -> void
    {
        if (index == operators.size())
        {
            if (checkPlacement(input, placement).legal)
            {
                best = std::max(best, placementScore(input, placement));
            }
            return;
        }
        const auto id = operators[index];
        for (const auto node : nodes)
        {
            if (const auto pinned = input.operators.pinnedHostOf(id); pinned.has_value() && *pinned != node)
            {
                continue;
            }
            placement.assign(id, node);
            self(self, index + 1);
            placement.remove(id);
        }
    };
    search(search, 0);
    return best;
}

}

TEST_CASE(IlpMatchesBruteForceOnSmallInstance)
{
    const auto input = test_helpers::makeInput(test_helpers::chain(stableA, stableC), threeNodeTopology());
    const auto brute = bruteForceBest(input);
    const auto result = solveIlp(input, IlpOptions{.timeLimitSeconds = 10.0});

    CHECK_TRUE(result.optimal);
    CHECK_TRUE(result.feasible);
    const auto score = placementScore(input, result.placement.placement);
    CHECK_NEAR(score, brute, 1e-6);
}

TEST_CASE(IlpIsAtLeastMgpa)
{
    OperatorGraph graph;
    graph.addOperator(1, Demand{.compute = 1, .memory = 0});
    graph.addOperator(2, Demand{.compute = 1, .memory = 0});
    graph.addOperator(4, Demand{.compute = 1, .memory = 0});
    graph.addOperator(3, Demand{.compute = 1, .memory = 0});
    graph.addEdge(1, 2);
    graph.addEdge(2, 3);
    graph.addEdge(1, 4);
    graph.addEdge(4, 3);
    graph.pin(1, stableA);
    graph.pin(3, stableC);

    const auto input = test_helpers::makeInput(std::move(graph), threeNodeTopology());
    const auto mgpa = placeMGPA(input);
    const auto mgpaScore = placementScore(input, mgpa.placement);
    const auto ilp = solveIlp(input, IlpOptions{.timeLimitSeconds = 10.0});

    CHECK_TRUE(ilp.optimal);
    CHECK_TRUE(ilp.feasible);
    const auto ilpScore = placementScore(input, ilp.placement.placement);
    CHECK_TRUE(ilpScore >= mgpaScore - 1e-6);
}

TEST_CASE(IlpReportsInfeasibleWhenCapacityIsZero)
{
    Topology topology;
    topology.addNode(test_helpers::stableNode(stableA, 1.0, 0, 0));
    topology.addNode(test_helpers::stableNode(stableC, 1.0, 0, 0));
    test_helpers::link(topology, stableA, stableC);
    const auto input = test_helpers::makeInput(test_helpers::chain(stableA, stableC), std::move(topology));

    const auto result = solveIlp(input, IlpOptions{.timeLimitSeconds = 10.0});
    CHECK_TRUE(!result.optimal);
    CHECK_TRUE(!result.feasible);
}
