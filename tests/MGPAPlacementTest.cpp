#include "TestFramework.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "algorithms/mgpa/MGPAPlacement.hpp"
#include "core/Placement.hpp"

using namespace offline;

namespace
{

constexpr OperatorId sourceId = 1;
constexpr OperatorId projectionId = 2;
constexpr OperatorId sinkId = 3;
constexpr OperatorId secondProjectionId = 4;

constexpr NodeId stableA = 1;
constexpr NodeId temporaryB = 2;
constexpr NodeId stableC = 3;
constexpr NodeId stableD = 4;
constexpr NodeId stableX = 5;
constexpr NodeId stableY = 6;
constexpr NodeId stableZ = 7;

NodeSpec stable(NodeId id, Cost cost = 1.0, Resource compute = 10, Resource memory = 1024)
{
    return NodeSpec{.id = id, .name = "stable-" + std::to_string(id), .kind = NodeKind::STABLE, .compute = compute, .memory = memory, .cost = cost};
}

NodeSpec temporary(NodeId id, Cost cost = 0.1, Resource compute = 10, Resource memory = 1024)
{
    return NodeSpec{
        .id = id, .name = "temporary-" + std::to_string(id), .kind = NodeKind::TEMPORARY, .compute = compute, .memory = memory, .cost = cost};
}

void link(Topology& topology, NodeId from, NodeId to)
{
    topology.addLink(from, to);
}

PlacementInput makeInput(
    OperatorGraph graph, Topology topology, Weight beta = 0.5, Weight hopDecay = 0.5, PaymentConfig payment = PaymentConfig{})
{
    return PlacementInput{std::move(graph), std::move(topology), beta, hopDecay, payment};
}

Placement placeOnly(const PlacementInput& input)
{
    return placeMGPA(input).placement;
}

std::size_t operatorsOn(const Placement& placement, NodeId host)
{
    std::size_t count = 0;
    for (const auto& [id, assigned] : placement)
    {
        static_cast<void>(id);
        if (assigned == host)
        {
            ++count;
        }
    }
    return count;
}

OperatorGraph chain(NodeId sourceHost, NodeId sinkHost, Demand demand = Demand{.compute = 1, .memory = 0})
{
    OperatorGraph graph;
    graph.addOperator(sourceId, demand);
    graph.addOperator(projectionId, demand);
    graph.addOperator(sinkId, demand);
    graph.addEdge(sourceId, projectionId);
    graph.addEdge(projectionId, sinkId);
    graph.pin(sourceId, sourceHost);
    graph.pin(sinkId, sinkHost);
    return graph;
}

OperatorGraph twoParallelProjections(
    NodeId sourceHost,
    NodeId sinkHost,
    Demand demand = Demand{.compute = 1, .memory = 0},
    Demand sourceDemand = Demand{.compute = 1, .memory = 0},
    Demand sinkDemand = Demand{.compute = 1, .memory = 0})
{
    OperatorGraph graph;
    graph.addOperator(sourceId, sourceDemand);
    graph.addOperator(projectionId, demand);
    graph.addOperator(secondProjectionId, demand);
    graph.addOperator(sinkId, sinkDemand);
    graph.addEdge(sourceId, projectionId);
    graph.addEdge(projectionId, sinkId);
    graph.addEdge(sourceId, secondProjectionId);
    graph.addEdge(secondProjectionId, sinkId);
    graph.pin(sourceId, sourceHost);
    graph.pin(sinkId, sinkHost);
    return graph;
}

OperatorGraph twoProjectionsWithDemands(NodeId sourceHost, NodeId sinkHost, Demand first, Demand second)
{
    OperatorGraph graph;
    graph.addOperator(sourceId, Demand{.compute = 1, .memory = 0});
    graph.addOperator(projectionId, first);
    graph.addOperator(secondProjectionId, second);
    graph.addOperator(sinkId, Demand{.compute = 1, .memory = 0});
    graph.addEdge(sourceId, projectionId);
    graph.addEdge(projectionId, sinkId);
    graph.addEdge(sourceId, secondProjectionId);
    graph.addEdge(secondProjectionId, sinkId);
    graph.pin(sourceId, sourceHost);
    graph.pin(sinkId, sinkHost);
    return graph;
}

OperatorGraph twoOperatorChain(NodeId sourceHost, NodeId sinkHost, Demand demand = Demand{.compute = 1, .memory = 0})
{
    OperatorGraph graph;
    graph.addOperator(sourceId, demand);
    graph.addOperator(projectionId, demand);
    graph.addOperator(secondProjectionId, demand);
    graph.addOperator(sinkId, demand);
    graph.addEdge(sourceId, projectionId);
    graph.addEdge(projectionId, secondProjectionId);
    graph.addEdge(secondProjectionId, sinkId);
    graph.pin(sourceId, sourceHost);
    graph.pin(sinkId, sinkHost);
    return graph;
}

Topology threeNodeTopology()
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB));
    topology.addNode(stable(stableC));
    link(topology, stableA, temporaryB);
    link(topology, temporaryB, stableC);
    link(topology, stableA, stableC);
    return topology;
}

Topology twoStableTopology()
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(stable(stableC));
    link(topology, stableA, stableC);
    return topology;
}

class RecordingObserver final : public PlacementPhaseObserver
{
public:
    void onPhase(const PhaseReport& report) override
    {
        phases.push_back(report.phase);
        reruns.push_back(report.reruns);
    }

    std::vector<PlacementPhase> phases;
    std::vector<std::uint32_t> reruns;
};

}

/// With beta = 1 the only objective is locality. The projection goes to the sink's node.
TEST_CASE(BaselinePlacesProjectionOnSinkNode)
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(stable(stableC));
    topology.addNode(stable(stableD));
    link(topology, stableA, stableC);
    link(topology, stableA, stableD);

    const auto placement = placeOnly(makeInput(chain(stableA, stableC), std::move(topology), Weight{1.0}));

    CHECK_TRUE(placement.nodeOf(projectionId).has_value());
    CHECK_EQ(placement.at(projectionId), stableC);
}

/// The temporary node is cheaper than both stable nodes, and both links exist, so MGPA claims the projection.
TEST_CASE(MGPAClaimsCheaperTemporaryNode)
{
    const auto placement = placeOnly(makeInput(chain(stableA, stableC), threeNodeTopology()));

    CHECK_TRUE(placement.nodeOf(projectionId).has_value());
    CHECK_EQ(placement.at(projectionId), temporaryB);
}

/// The algorithm reports baseline, knapsack and payment phases; only payment reruns the allocation.
TEST_CASE(ReportsPhaseTimingsToTheObserver)
{
    RecordingObserver observer;
    const auto input = makeInput(chain(stableA, stableC), threeNodeTopology());
    const auto result = placeMGPA(input, &observer);

    CHECK_EQ(observer.phases.size(), 3U);
    CHECK_EQ(observer.phases[0], PlacementPhase::BASELINE);
    CHECK_EQ(observer.phases[1], PlacementPhase::KNAPSACK);
    CHECK_EQ(observer.phases[2], PlacementPhase::PAYMENT);
    CHECK_EQ(observer.reruns[0], 0U);
    CHECK_EQ(observer.reruns[1], 0U);
    CHECK_EQ(observer.reruns[2], 9U);
    CHECK_EQ(result.placement.size(), 3U);
}

/// The payment records the reported bid and the claimed operators.
TEST_CASE(PaymentRemembersClaimedOperatorsAndBid)
{
    const auto result = placeMGPA(makeInput(chain(stableA, stableC), threeNodeTopology()));

    CHECK_EQ(result.payments.size(), 1U);
    const auto& payment = result.payments.payments().front();
    CHECK_EQ(payment.worker, temporaryB);
    CHECK_NEAR(payment.alphaReported, 0.1, 1e-12);
    CHECK_EQ(payment.claimedOperators.size(), 1U);
    CHECK_EQ(payment.claimedOperators.front(), projectionId);
    CHECK_EQ(payment.allocatedCompute, 1U);
}

TEST_CASE(PlacementCoversEveryOperator)
{
    const auto placement = placeOnly(makeInput(chain(stableA, stableC), threeNodeTopology()));

    CHECK_EQ(placement.size(), 3U);
    CHECK_TRUE(placement.contains(sourceId));
    CHECK_TRUE(placement.contains(projectionId));
    CHECK_TRUE(placement.contains(sinkId));
}

/// Sources and sinks stay pinned even when the temporary node is free.
TEST_CASE(MGPAKeepsSourcesAndSinksPinned)
{
    const auto placement = placeOnly(makeInput(chain(stableA, stableC), threeNodeTopology()));

    CHECK_EQ(placement.at(sourceId), stableA);
    CHECK_EQ(placement.at(sinkId), stableC);
}

/// A temporary node with F = 1 can claim only one of the two eligible projections (each F = 1).
TEST_CASE(MGPARespectsComputeCapacity)
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB, 0.1, 1, 1024));
    topology.addNode(stable(stableC));
    link(topology, stableA, temporaryB);
    link(topology, temporaryB, stableC);
    link(topology, stableA, stableC);

    const auto placement = placeOnly(makeInput(twoParallelProjections(stableA, stableC), std::move(topology)));

    CHECK_EQ(operatorsOn(placement, temporaryB), 1U);
}

/// A temporary node with M = 1 and a memory demand of 1 can claim only one projection.
TEST_CASE(MGPARespectsMemoryCapacity)
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB, 0.1, 10, 1));
    topology.addNode(stable(stableC));
    link(topology, stableA, temporaryB);
    link(topology, temporaryB, stableC);
    link(topology, stableA, stableC);

    const auto demand = Demand{.compute = 1, .memory = 1};
    const auto placement = placeOnly(makeInput(twoParallelProjections(stableA, stableC, demand), std::move(topology)));

    CHECK_EQ(operatorsOn(placement, temporaryB), 1U);
}

/// Memory is a real dimension of the baseline: with room for one projection per stable node, the two
/// projections must split across the two nodes.
TEST_CASE(BaselineRespectsMemoryCapacity)
{
    Topology topology;
    topology.addNode(stable(stableA, 1.0, 10, 2));
    topology.addNode(stable(stableC, 1.0, 10, 2));
    link(topology, stableA, stableC);

    const auto demand = Demand{.compute = 1, .memory = 1};
    const auto placement = placeOnly(makeInput(twoParallelProjections(stableA, stableC, demand, demand, demand), std::move(topology)));

    CHECK_NE(placement.at(projectionId), placement.at(secondProjectionId));
    CHECK_EQ(operatorsOn(placement, stableA), 2U); /// source + one projection
    CHECK_EQ(operatorsOn(placement, stableC), 2U); /// sink + one projection
}

/// The baseline fails when memory is the binding constraint: source and sink already fill the only node.
TEST_CASE(BaselineFailsWhenMemoryCannotHoldAllOperators)
{
    Topology topology;
    topology.addNode(stable(stableA, 1.0, 10, 2));
    const auto demand = Demand{.compute = 1, .memory = 1};

    CHECK_THROWS_AS(
        placeOnly(makeInput(twoParallelProjections(stableA, stableA, demand, demand, demand), std::move(topology))), PlacementFailure);
}

/// The claim and the critical-value payment both use X(alphaHat) = 1 when memory binds.
TEST_CASE(MGPAMemoryCapacityLimitsClaimAndPayment)
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB, 0.1, 10, 1));
    topology.addNode(stable(stableC));
    link(topology, stableA, temporaryB);
    link(topology, temporaryB, stableC);
    link(topology, stableA, stableC);

    const auto demand = Demand{.compute = 1, .memory = 1};
    const auto result = placeMGPA(makeInput(twoParallelProjections(stableA, stableC, demand), std::move(topology)));

    CHECK_EQ(operatorsOn(result.placement, temporaryB), 1U);
    CHECK_EQ(result.payments.size(), 1U);
    const auto& payment = result.payments.payments().front();
    CHECK_EQ(payment.allocatedCompute, 1U);
    CHECK_NEAR(payment.total, 0.7, 1e-9);
}

/// The temporary node is more expensive, so the negative delta keeps the projection on a stable node.
TEST_CASE(MGPADoesNotMoveToMoreExpensiveTemporaryNode)
{
    Topology topology;
    topology.addNode(stable(stableA, 0.1));
    topology.addNode(temporary(temporaryB, 10.0));
    topology.addNode(stable(stableC, 0.1));
    link(topology, stableA, temporaryB);
    link(topology, temporaryB, stableC);
    link(topology, stableA, stableC);

    const auto placement = placeOnly(makeInput(chain(stableA, stableC), std::move(topology)));

    CHECK_NE(placement.at(projectionId), temporaryB);
}

/// The baseline itself must respect the stable nodes' compute capacity.
TEST_CASE(BaselineRespectsComputeCapacity)
{
    Topology topology;
    topology.addNode(stable(stableA, 1.0, 2, 1024));
    topology.addNode(stable(stableC, 1.0, 2, 1024));
    link(topology, stableA, stableC);

    const auto placement = placeOnly(makeInput(twoParallelProjections(stableA, stableC), std::move(topology)));

    CHECK_NE(placement.at(projectionId), placement.at(secondProjectionId));
}

/// The temporary node has no path to the sink, so the projection is not eligible.
TEST_CASE(MGPARequiresReachability)
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB, 0.0));
    topology.addNode(stable(stableC));
    link(topology, stableA, temporaryB);
    link(topology, stableA, stableC);

    const auto placement = placeOnly(makeInput(chain(stableA, stableC), std::move(topology)));

    CHECK_NE(placement.at(projectionId), temporaryB);
}

/// The only stable placement for the projection is the source's node, and it reaches the sink only through
/// stable-x (two hops). The baseline must accept L+ instead of requiring a direct link.
TEST_CASE(BaselineAllowsMultiHopReachability)
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(stable(stableX, 1.0, 0, 1024));
    topology.addNode(stable(stableC, 1.0, 1, 1024));
    link(topology, stableA, stableX);
    link(topology, stableX, stableC);

    const auto placement = placeOnly(makeInput(chain(stableA, stableC), std::move(topology), Weight{1.0}));

    CHECK_EQ(placement.at(projectionId), stableA);
}

/// Two reachable stable nodes compete for the projection: stable-x is one hop from the sink, stable-y is two.
TEST_CASE(BaselinePrefersFewerHops)
{
    Topology topology;
    topology.addNode(stable(stableA, 1.0, 1, 1024));
    topology.addNode(stable(stableX));
    topology.addNode(stable(stableY));
    topology.addNode(stable(stableZ, 1.0, 0, 1024));
    topology.addNode(stable(stableC, 1.0, 1, 1024));
    link(topology, stableA, stableX);
    link(topology, stableX, stableC);
    link(topology, stableA, stableY);
    link(topology, stableY, stableZ);
    link(topology, stableZ, stableC);

    const auto placement = placeOnly(makeInput(chain(stableA, stableC), std::move(topology), Weight{1.0}));

    CHECK_EQ(placement.at(projectionId), stableX);
}

/// With gamma = 1 hop count no longer matters; the tie is broken by the smaller node id.
TEST_CASE(GammaOneTreatsReachableNodesEqually)
{
    constexpr NodeId sourceHost = 1;
    constexpr NodeId farHost = 2;
    constexpr NodeId middleHost = 3;
    constexpr NodeId closeHost = 4;
    constexpr NodeId sinkHost = 5;

    Topology topology;
    topology.addNode(stable(sourceHost, 1.0, 1, 1024));
    topology.addNode(stable(farHost));
    topology.addNode(stable(middleHost, 1.0, 0, 1024));
    topology.addNode(stable(closeHost));
    topology.addNode(stable(sinkHost, 1.0, 1, 1024));
    link(topology, sourceHost, farHost);
    link(topology, farHost, middleHost);
    link(topology, middleHost, sinkHost);
    link(topology, sourceHost, closeHost);
    link(topology, closeHost, sinkHost);

    const auto placement = placeOnly(
        makeInput(chain(sourceHost, sinkHost), std::move(topology), Weight{1.0}, Weight{1.0}));

    CHECK_EQ(placement.at(projectionId), farHost);
}

/// The temporary node is only reachable from the source through stable-x (two hops), but it reaches the sink
/// directly. With L+ it is eligible and the cheap cost makes the move worthwhile.
TEST_CASE(MGPAClaimsTemporaryNodeReachableThroughMultiHop)
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(stable(stableX));
    topology.addNode(temporary(temporaryB));
    topology.addNode(stable(stableC));
    link(topology, stableA, stableX);
    link(topology, stableX, temporaryB);
    link(topology, temporaryB, stableC);

    const auto placement = placeOnly(makeInput(chain(stableA, stableC), std::move(topology)));

    CHECK_EQ(placement.at(projectionId), temporaryB);
}

/// The baseline puts both connected operators on stable-a. The temporary node is a topological twin of
/// stable-a, so it claims the whole P^{-1}(stable-a) bundle atomically.
TEST_CASE(MGPAMovesTopologicallyEquivalentStableNodeAsWhole)
{
    Topology topology;
    topology.addNode(stable(stableX, 1.0, 1, 1024));
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB));
    topology.addNode(stable(stableC, 1.0, 1, 1024));
    link(topology, stableX, stableA);
    link(topology, stableA, stableC);
    link(topology, stableX, temporaryB);
    link(topology, temporaryB, stableC);

    const auto result = placeMGPA(makeInput(twoOperatorChain(stableX, stableC), std::move(topology), Weight{0.1}));

    CHECK_EQ(result.placement.at(projectionId), temporaryB);
    CHECK_EQ(result.placement.at(secondProjectionId), temporaryB);
    CHECK_EQ(operatorsOn(result.placement, stableA), 0U);
}

/// The bundle is atomic: with room for only one operator the whole two-operator preimage is rejected.
TEST_CASE(MGPADoesNotPartiallyMoveAtomicBundle)
{
    Topology topology;
    topology.addNode(stable(stableX, 1.0, 1, 1024));
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB, 0.1, 1, 1024));
    topology.addNode(stable(stableC, 1.0, 1, 1024));
    link(topology, stableX, stableA);
    link(topology, stableA, stableC);
    link(topology, stableX, temporaryB);
    link(topology, temporaryB, stableC);

    const auto result = placeMGPA(makeInput(twoOperatorChain(stableX, stableC), std::move(topology), Weight{0.1}));

    CHECK_EQ(result.placement.at(projectionId), stableA);
    CHECK_EQ(result.placement.at(secondProjectionId), stableA);
    CHECK_EQ(operatorsOn(result.placement, temporaryB), 0U);
}

/// A bundle is paid like any other allocation: X is the sum of F_o over both operators.
TEST_CASE(PaymentForBundleUsesAllocatedOperators)
{
    Topology topology;
    topology.addNode(stable(stableX, 1.0, 1, 1024));
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB));
    topology.addNode(stable(stableC, 1.0, 1, 1024));
    link(topology, stableX, stableA);
    link(topology, stableA, stableC);
    link(topology, stableX, temporaryB);
    link(topology, temporaryB, stableC);

    const auto result = placeMGPA(makeInput(twoOperatorChain(stableX, stableC), std::move(topology), Weight{0.1}));

    CHECK_EQ(result.payments.size(), 1U);
    const auto& payment = result.payments.payments().front();
    CHECK_EQ(payment.worker, temporaryB);
    CHECK_EQ(payment.allocatedCompute, 2U);
    CHECK_EQ(payment.claimedOperators.size(), 2U);
    CHECK_NEAR(payment.total, 1.8, 1e-9);
    CHECK_NEAR(payment.unit, 0.9, 1e-9);
}

/// beta = 1 only cares about locality, beta = 0 only cares about cost.
TEST_CASE(BetaSwitchesBetweenLocalityAndCost)
{
    Topology localityTopology;
    localityTopology.addNode(stable(stableA, 0.1));
    localityTopology.addNode(stable(stableC, 10.0));
    localityTopology.addNode(stable(stableD, 1.0));
    link(localityTopology, stableA, stableC);
    link(localityTopology, stableA, stableD);
    const auto localityPlacement = placeOnly(makeInput(chain(stableA, stableC), std::move(localityTopology), Weight{1.0}));
    CHECK_EQ(localityPlacement.at(projectionId), stableC);

    Topology costTopology;
    costTopology.addNode(stable(stableA, 0.1));
    costTopology.addNode(stable(stableC, 10.0));
    costTopology.addNode(stable(stableD, 1.0));
    link(costTopology, stableA, stableC);
    link(costTopology, stableA, stableD);
    const auto costPlacement = placeOnly(makeInput(chain(stableA, stableC), std::move(costTopology), Weight{0.0}));
    CHECK_EQ(costPlacement.at(projectionId), stableA);
}

/// The result is deterministic and independent of the order in which the graph was built.
TEST_CASE(RepeatedRunsAndInsertionOrderDoNotChangeResult)
{
    const auto input = makeInput(chain(stableA, stableC), threeNodeTopology());
    const auto first = placeOnly(input);
    const auto second = placeOnly(input);
    CHECK_EQ(first.at(projectionId), second.at(projectionId));
    CHECK_EQ(first.at(sourceId), second.at(sourceId));
    CHECK_EQ(first.at(sinkId), second.at(sinkId));

    OperatorGraph reversed;
    reversed.addOperator(sinkId);
    reversed.addOperator(projectionId);
    reversed.addOperator(sourceId);
    reversed.addEdge(sourceId, projectionId);
    reversed.addEdge(projectionId, sinkId);
    reversed.pin(sourceId, stableA);
    reversed.pin(sinkId, stableC);
    const auto reversedPlacement = placeOnly(makeInput(std::move(reversed), threeNodeTopology()));
    CHECK_EQ(first.at(projectionId), reversedPlacement.at(projectionId));
}

/// One claimed operator: X = 1, alphaHat = 0.1, gamma = 0.5. The critical value follows the normalized W.
TEST_CASE(PaymentForOneClaimedOperator)
{
    const auto result = placeMGPA(makeInput(chain(stableA, stableC), threeNodeTopology()));

    CHECK_EQ(result.payments.size(), 1U);
    const auto& payment = result.payments.payments().front();
    CHECK_EQ(payment.worker, temporaryB);
    CHECK_EQ(payment.allocatedCompute, 1U);
    CHECK_NEAR(payment.total, 0.6, 1e-9);
    CHECK_NEAR(payment.unit, 0.6, 1e-9);
}

/// If the temporary node claims nothing, its payment is zero and the ledger still records it.
TEST_CASE(PaymentIsZeroWhenNothingIsClaimed)
{
    Topology topology;
    topology.addNode(stable(stableA, 0.1));
    topology.addNode(temporary(temporaryB, 10.0));
    topology.addNode(stable(stableC, 0.1));
    link(topology, stableA, temporaryB);
    link(topology, temporaryB, stableC);
    link(topology, stableA, stableC);

    const auto result = placeMGPA(makeInput(chain(stableA, stableC), std::move(topology)));

    CHECK_EQ(result.payments.size(), 1U);
    const auto& payment = result.payments.payments().front();
    CHECK_EQ(payment.allocatedCompute, 0U);
    CHECK_NEAR(payment.total, 0.0, 1e-9);
    CHECK_NEAR(payment.unit, 0.0, 1e-9);
}

/// Two claimed operators: X = 2, so t and r scale linearly with the allocation; r stays 0.7.
TEST_CASE(PaymentScalesWithAllocation)
{
    const auto result = placeMGPA(makeInput(twoParallelProjections(stableA, stableC), threeNodeTopology()));

    CHECK_EQ(result.payments.size(), 1U);
    const auto& payment = result.payments.payments().front();
    CHECK_EQ(payment.allocatedCompute, 2U);
    CHECK_NEAR(payment.total, 1.4, 1e-9);
    CHECK_NEAR(payment.unit, 0.7, 1e-9);
}

/// The bid grid is configurable: alphaBar = 0.5 and bidStep = 0.25 gives two bids above alphaHat = 0.1.
TEST_CASE(PaymentGridIsConfigurable)
{
    const auto result = placeMGPA(makeInput(
        chain(stableA, stableC),
        threeNodeTopology(),
        Weight{0.5},
        Weight{0.5},
        PaymentConfig{.alphaBar = 0.5, .bidStep = 0.25}));

    CHECK_EQ(result.payments.size(), 1U);
    const auto& payment = result.payments.payments().front();
    CHECK_EQ(payment.allocatedCompute, 1U);
    CHECK_NEAR(payment.total, 0.6, 1e-9);
    CHECK_NEAR(payment.unit, 0.6, 1e-9);
}

/// Stable nodes are not paid; without a temporary node the ledger is empty.
TEST_CASE(NoPaymentsWithoutTemporaryNodes)
{
    const auto result = placeMGPA(makeInput(chain(stableA, stableC), twoStableTopology()));

    CHECK_TRUE(result.payments.empty());
}

/// Without capacity on the stable nodes the baseline cannot place the source/sink either.
TEST_CASE(ThrowsWhenBaselineHasNoCapacity)
{
    Topology topology;
    topology.addNode(stable(stableA, 1.0, 0, 0));
    topology.addNode(stable(stableC, 1.0, 0, 0));
    link(topology, stableA, stableC);

    CHECK_THROWS_AS(placeOnly(makeInput(chain(stableA, stableC), std::move(topology))), PlacementFailure);
}

/// Per-operator F_o: a node with F = 2 must pick the F = 2 operator over the F = 1 one, and X is 2.
TEST_CASE(MGPAUsesPerOperatorCompute)
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB, 0.1, 2, 1024));
    topology.addNode(stable(stableC));
    link(topology, stableA, temporaryB);
    link(topology, temporaryB, stableC);
    link(topology, stableA, stableC);

    const auto graph = twoProjectionsWithDemands(
        stableA, stableC, Demand{.compute = 1, .memory = 0}, Demand{.compute = 2, .memory = 0});
    const auto result = placeMGPA(makeInput(graph, std::move(topology)));

    CHECK_EQ(operatorsOn(result.placement, temporaryB), 1U);
    CHECK_EQ(result.placement.at(secondProjectionId), temporaryB);
    CHECK_EQ(result.payments.size(), 1U);
    CHECK_EQ(result.payments.payments().front().allocatedCompute, 2U);
    CHECK_NEAR(result.payments.payments().front().total, 1.6, 1e-9);
}

/// Per-operator M_o: a node with M = 2 can hold either the M = 1 or the M = 2 operator, not both; on a
/// tie in score the knapsack prefers the smaller memory footprint.
TEST_CASE(MGPAUsesPerOperatorMemory)
{
    Topology topology;
    topology.addNode(stable(stableA));
    topology.addNode(temporary(temporaryB, 0.1, 10, 2));
    topology.addNode(stable(stableC));
    link(topology, stableA, temporaryB);
    link(topology, temporaryB, stableC);
    link(topology, stableA, stableC);

    const auto graph = twoProjectionsWithDemands(
        stableA, stableC, Demand{.compute = 1, .memory = 1}, Demand{.compute = 1, .memory = 2});
    const auto result = placeMGPA(makeInput(graph, std::move(topology)));

    CHECK_EQ(operatorsOn(result.placement, temporaryB), 1U);
    CHECK_EQ(result.payments.size(), 1U);
    CHECK_EQ(result.payments.payments().front().claimedOperators.front(), projectionId);
}

/// Two pinned sources on different nodes feed one join. The join must go to a common downstream node.
TEST_CASE(JoinOfTwoPinnedSourcesOnDifferentNodesUsesACommonDownstreamNode)
{
    constexpr NodeId charger1 = 10;
    constexpr NodeId charger2 = 11;
    constexpr NodeId edge = 12;
    constexpr NodeId cloud = 13;

    Topology topology;
    topology.addNode(stable(charger1));
    topology.addNode(stable(charger2));
    topology.addNode(stable(edge));
    topology.addNode(stable(cloud));
    link(topology, charger1, edge);
    link(topology, charger2, edge);
    link(topology, edge, cloud);

    constexpr OperatorId source1 = 101;
    constexpr OperatorId source2 = 102;
    constexpr OperatorId join = 103;
    constexpr OperatorId sink = 104;

    OperatorGraph graph;
    for (const auto id : {source1, source2, join, sink})
    {
        graph.addOperator(id);
    }
    graph.addEdge(source1, join);
    graph.addEdge(source2, join);
    graph.addEdge(join, sink);
    graph.pin(source1, charger1);
    graph.pin(source2, charger2);
    graph.pin(sink, cloud);

    const auto placement = placeOnly(makeInput(graph, std::move(topology), Weight{1.0}));

    CHECK_EQ(placement.at(source1), charger1);
    CHECK_EQ(placement.at(source2), charger2);
    CHECK_EQ(placement.at(sink), cloud);
    CHECK_TRUE(placement.at(join) == edge || placement.at(join) == cloud);
}
