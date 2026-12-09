#include "TestFramework.hpp"

#include <stdexcept>
#include <utility>

#include "TestHelpers.hpp"
#include "algorithms/mgpa/MGPAPlacement.hpp"
#include "core/Evaluation.hpp"
#include "core/Placement.hpp"

using namespace offline;

namespace
{

constexpr NodeId stableA = 1;
constexpr NodeId temporaryB = 2;
constexpr NodeId stableC = 3;

Topology twoNodeTopology()
{
    Topology topology;
    topology.addNode(test_helpers::stableNode(stableA));
    topology.addNode(test_helpers::stableNode(stableC));
    test_helpers::link(topology, stableA, stableC);
    return topology;
}

}

TEST_CASE(EvaluationComputesCostOnlyScore)
{
    Topology topology;
    topology.addNode(test_helpers::stableNode(stableA, 0.1));
    topology.addNode(test_helpers::stableNode(stableC, 10.0));
    test_helpers::link(topology, stableA, stableC);

    const auto input = test_helpers::makeInput(test_helpers::chain(stableA, stableC), std::move(topology), Weight{0.0});

    Placement onSink;
    onSink.assign(1, stableA);
    onSink.assign(2, stableC);
    onSink.assign(3, stableC);
    CHECK_NEAR(placementScore(input, onSink), -20.1, 1e-9);

    Placement onSource;
    onSource.assign(1, stableA);
    onSource.assign(2, stableA);
    onSource.assign(3, stableC);
    CHECK_NEAR(placementScore(input, onSource), -10.2, 1e-9);
}

TEST_CASE(EvaluationComputesLocalityWeight)
{
    Topology topology;
    topology.addNode(test_helpers::stableNode(stableA));
    topology.addNode(test_helpers::stableNode(5));
    topology.addNode(test_helpers::stableNode(stableC));
    test_helpers::link(topology, stableA, 5);
    test_helpers::link(topology, 5, stableC);
    topology.finalize();

    CHECK_NEAR(localityWeight(topology, stableA, stableA, 0.5), 1.0, 1e-12);
    CHECK_NEAR(localityWeight(topology, stableA, 5, 0.5), 0.5, 1e-12);
    CHECK_NEAR(localityWeight(topology, stableA, stableC, 0.5), 0.25, 1e-12);
    CHECK_NEAR(localityWeight(topology, stableC, stableA, 0.5), 0.0, 1e-12);
}

TEST_CASE(AverageHopDistanceCountsColocatedEdgesAsZero)
{
    const auto input = test_helpers::makeInput(test_helpers::chain(stableA, stableC), twoNodeTopology());

    Placement placement;
    placement.assign(1, stableA);
    placement.assign(2, stableC);
    placement.assign(3, stableC);
    CHECK_NEAR(averageHopDistance(input, placement), 0.5, 1e-12);
}

TEST_CASE(PlacementScoreThrowsWhenAnOperatorIsUnplaced)
{
    const auto input = test_helpers::makeInput(test_helpers::chain(stableA, stableC), twoNodeTopology());

    Placement placement;
    placement.assign(1, stableA);
    placement.assign(2, stableC);
    CHECK_THROWS_AS(placementScore(input, placement), std::out_of_range);
}

TEST_CASE(PlacementScoreUsesPerOperatorDemand)
{
    OperatorGraph graph;
    graph.addOperator(1, Demand{.compute = 1, .memory = 0});
    graph.addOperator(2, Demand{.compute = 2, .memory = 0});
    graph.addOperator(3, Demand{.compute = 1, .memory = 0});
    graph.addEdge(1, 2);
    graph.addEdge(2, 3);
    graph.pin(1, stableA);
    graph.pin(3, stableC);

    const auto input = test_helpers::makeInput(std::move(graph), twoNodeTopology(), Weight{0.0});
    Placement placement;
    placement.assign(1, stableA);
    placement.assign(2, stableC);
    placement.assign(3, stableC);
    CHECK_NEAR(placementScore(input, placement), -4.0, 1e-9);
}

TEST_CASE(MGPAOutputScoresAtLeastTheInitialPlacement)
{
    Topology topology;
    topology.addNode(test_helpers::stableNode(stableA));
    topology.addNode(test_helpers::temporaryNode(temporaryB));
    topology.addNode(test_helpers::stableNode(stableC));
    test_helpers::link(topology, stableA, temporaryB);
    test_helpers::link(topology, temporaryB, stableC);
    test_helpers::link(topology, stableA, stableC);

    const auto input = test_helpers::makeInput(test_helpers::chain(stableA, stableC), std::move(topology));
    const auto result = placeMGPA(input);

    Placement stableOnly;
    stableOnly.assign(1, stableA);
    stableOnly.assign(2, stableC);
    stableOnly.assign(3, stableC);

    CHECK_TRUE(placementScore(input, result.placement) > placementScore(input, stableOnly));
    CHECK_EQ(result.placement.at(2), temporaryB);
}

TEST_CASE(AverageHopDistanceThrowsWhenAnEdgeIsUnreachable)
{
    Topology topology;
    topology.addNode(test_helpers::stableNode(stableA));
    topology.addNode(test_helpers::stableNode(stableC));

    const auto input = test_helpers::makeInput(test_helpers::chain(stableA, stableC), std::move(topology));
    Placement placement;
    placement.assign(1, stableA);
    placement.assign(2, stableC);
    placement.assign(3, stableC);
    CHECK_THROWS_AS(averageHopDistance(input, placement), std::invalid_argument);
}

TEST_CASE(NormalizedScoreUsesNaturalBounds)
{
    Topology topology;
    topology.addNode(test_helpers::stableNode(stableA, 0.1));
    topology.addNode(test_helpers::stableNode(stableC, 1.0));
    test_helpers::link(topology, stableA, stableC);

    const auto input = test_helpers::makeInput(test_helpers::chain(stableA, stableC), std::move(topology));
    Placement placement;
    placement.assign(1, stableA);
    placement.assign(2, stableC);
    placement.assign(3, stableC);

    CHECK_NEAR(costUpperBound(input), 3.0, 1e-9);
    CHECK_NEAR(localityUpperBound(input), 2.0, 1e-9);
    const auto normalized = normalizedPlacementScore(input, placement);
    CHECK_TRUE(normalized >= 0.0);
    CHECK_TRUE(normalized <= 1.0);
}
