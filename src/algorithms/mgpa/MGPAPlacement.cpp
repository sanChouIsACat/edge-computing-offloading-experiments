#include "algorithms/mgpa/MGPAPlacement.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace offline
{
namespace
{

/// Mutable per-node state during a run: the static limits plus the current usage. Capacities are absolute, so
/// a zero compute or memory limit means the node cannot host a positive demand on that dimension.
struct NodeState
{
    NodeKind kind{NodeKind::STABLE};
    Cost cost{0.0};
    Resource maxCompute{0};
    Resource maxMemory{0};
    Resource usedCompute{0};
    Resource usedMemory{0};
};

/// One atomic placement unit: either the singleton {o} or the whole preimage P^{-1}(n_j) of a stable node that is
/// topologically equivalent to the temporary node. A unit is claimed or rejected as a whole.
using PlacementUnit = std::vector<OperatorId>;

/// A positive-delta unit candidate for one temporary node.
struct ScoredUnit
{
    Score score{0.0};
    Resource compute{0};
    Resource memory{0};
    PlacementUnit operators;
};

bool fits(const NodeState& node, const Demand& demand)
{
    if (node.usedCompute > node.maxCompute || demand.compute > node.maxCompute - node.usedCompute)
    {
        return false;
    }
    if (node.usedMemory > node.maxMemory || demand.memory > node.maxMemory - node.usedMemory)
    {
        return false;
    }
    return true;
}

void reserve(NodeState& node, const Demand& demand)
{
    node.usedCompute += demand.compute;
    node.usedMemory += demand.memory;
}

void release(NodeState& node, const Demand& demand)
{
    if (node.usedCompute < demand.compute || node.usedMemory < demand.memory)
    {
        throw PlacementFailure("MGPA released more capacity than was reserved");
    }
    node.usedCompute -= demand.compute;
    node.usedMemory -= demand.memory;
}

std::uint64_t nowNs()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

/// The paper's two-phase placement, operating only on PlacementInput.
class PlacementProblem
{
public:
    explicit PlacementProblem(const PlacementInput& input, PlacementPhaseObserver* observer) : input(input), observer(observer)
    {
        for (const auto& node : input.nodes.nodes())
        {
            nodePos.emplace(node.id, baseStates.size());
            baseStates.push_back(
                NodeState{
                    .kind = node.kind,
                    .cost = node.cost,
                    .maxCompute = node.compute,
                    .maxMemory = node.memory,
                    .usedCompute = 0,
                    .usedMemory = 0});
        }
        const auto orderSpan = input.operators.reverseTopologicalOrder();
        order.assign(orderSpan.begin(), orderSpan.end());
    }

    [[nodiscard]] PlacementResult solve() const
    {
        auto runState = baseStates;
        Placement placement;
        PaymentLedger payments;

        const auto baselineStart = nowNs();
        if (!placeBaseline(0, placement, runState))
        {
            throw PlacementFailure("MGPA baseline could not place all operators on the stable nodes");
        }
        report(PlacementPhase::BASELINE, nowNs() - baselineStart, 0);

        runMGPA(placement, runState, payments);
        validate(placement, runState);
        return PlacementResult{std::move(placement), std::move(payments)};
    }

private:
    const PlacementInput& input;
    PlacementPhaseObserver* observer;
    std::vector<NodeState> baseStates;
    std::unordered_map<NodeId, std::size_t> nodePos;
    std::vector<OperatorId> order;

    void report(PlacementPhase phase, std::uint64_t durationNs, std::uint32_t reruns) const
    {
        if (observer != nullptr)
        {
            observer->onPhase(PhaseReport{.phase = phase, .durationNs = durationNs, .reruns = reruns});
        }
    }

    [[nodiscard]] bool hasNode(NodeId id) const { return nodePos.contains(id); }

    [[nodiscard]] const NodeState& baseNode(NodeId id) const { return baseStates[nodePos.at(id)]; }

    [[nodiscard]] NodeState& runNode(std::vector<NodeState>& runState, NodeId id) const
    {
        return runState.at(nodePos.at(id));
    }

    /// gamma^d(n, n'): 1 on the same node, 0 when n' is unreachable from n, and gamma^d otherwise.
    [[nodiscard]] Weight localityWeight(NodeId from, NodeId to) const
    {
        if (from == to)
        {
            return Weight{1.0};
        }
        const auto distance = input.nodes.hopDistance(from, to);
        if (!distance.has_value())
        {
            return Weight{0.0};
        }
        return Weight{std::pow(input.hopDecay, static_cast<double>(*distance))};
    }

    /// W(o, n) = beta * sum_{n'} gamma^d(n,n') / (k_{o,n'} + 1) - (1 - beta) * F_o(o) * c_n.
    [[nodiscard]] Score evaluateWithCost(OperatorId id, NodeId node, Cost nodeCost, const Placement& placement) const
    {
        std::map<NodeId, std::size_t> consumersPerNode;
        for (const auto consumer : input.operators.consumersOf(id))
        {
            ++consumersPerNode[placement.at(consumer)];
        }
        double locality = 0.0;
        for (const auto& [target, count] : consumersPerNode)
        {
            locality += localityWeight(node, target) / static_cast<double>(count + 1);
        }
        const auto demand = input.operators.demandOf(id);
        return input.beta * locality
            - (1.0 - input.beta) * static_cast<double>(demand.compute) * nodeCost;
    }

    [[nodiscard]] Score evaluate(OperatorId id, NodeId node, const Placement& placement) const
    {
        return evaluateWithCost(id, node, baseNode(node).cost, placement);
    }

    /// Baseline feasibility for the already-placed side: every consumer of id must be on node or reachable from it.
    [[nodiscard]] bool connects(OperatorId id, NodeId node, const Placement& placement) const
    {
        for (const auto consumer : input.operators.consumersOf(id))
        {
            const auto consumerNode = placement.nodeOf(consumer);
            if (!consumerNode.has_value())
            {
                continue;
            }
            if (*consumerNode != node && !input.nodes.hasPath(node, *consumerNode))
            {
                return false;
            }
        }
        return true;
    }

    /// Paper Alg. 1: reverse topological greedy placement on STABLE nodes with complete backtracking.
    bool placeBaseline(std::size_t index, Placement& placement, std::vector<NodeState>& runState) const
    {
        if (index == order.size())
        {
            return true;
        }
        const auto id = order[index];
        const auto demand = input.operators.demandOf(id);

        if (const auto pinnedHost = input.operators.pinnedHostOf(id); pinnedHost.has_value())
        {
            if (!hasNode(*pinnedHost))
            {
                return false;
            }
            auto& state = runNode(runState, *pinnedHost);
            if (!fits(state, demand) || !connects(id, *pinnedHost, placement))
            {
                return false;
            }
            placement.assign(id, *pinnedHost);
            reserve(state, demand);
            if (placeBaseline(index + 1, placement, runState))
            {
                return true;
            }
            release(state, demand);
            placement.remove(id);
            return false;
        }

        std::vector<NodeId> candidates;
        for (const auto& node : input.nodes.nodes())
        {
            if (node.kind != NodeKind::STABLE)
            {
                continue;
            }
            if (!fits(runNode(runState, node.id), demand) || !connects(id, node.id, placement))
            {
                continue;
            }
            candidates.push_back(node.id);
        }
        std::ranges::sort(
            candidates,
            [&](NodeId lhs, NodeId rhs)
            {
                const auto lhsValue = evaluate(id, lhs, placement);
                const auto rhsValue = evaluate(id, rhs, placement);
                if (lhsValue != rhsValue)
                {
                    return lhsValue > rhsValue;
                }
                return lhs < rhs;
            });

        for (const auto host : candidates)
        {
            placement.assign(id, host);
            auto& state = runNode(runState, host);
            reserve(state, demand);
            if (placeBaseline(index + 1, placement, runState))
            {
                return true;
            }
            release(state, demand);
            placement.remove(id);
        }
        return false;
    }

    /// After moving the whole unit to node, every edge that leaves the unit must still satisfy reachability.
    [[nodiscard]] bool eligibleAsUnit(const PlacementUnit& unit, NodeId node, const Placement& placement) const
    {
        std::unordered_set<OperatorId> members(unit.begin(), unit.end());
        for (const auto id : unit)
        {
            for (const auto producer : input.operators.producersOf(id))
            {
                if (members.contains(producer))
                {
                    continue;
                }
                const auto producerNode = placement.at(producer);
                if (producerNode != node && !input.nodes.hasPath(producerNode, node))
                {
                    return false;
                }
            }
            for (const auto consumer : input.operators.consumersOf(id))
            {
                if (members.contains(consumer))
                {
                    continue;
                }
                const auto consumerNode = placement.at(consumer);
                if (consumerNode != node && !input.nodes.hasPath(node, consumerNode))
                {
                    return false;
                }
            }
        }
        return true;
    }

    /// Paper Def. 3.2: the atomic units a temporary node may claim. A bundle is the whole preimage of a stable
    /// node that is topologically equivalent to the temporary node; it is offered only if it contains no pinned
    /// operator and stays connected as a whole.
    [[nodiscard]] std::vector<PlacementUnit> eligibleUnits(NodeId temporaryHost, const Placement& placement) const
    {
        std::vector<PlacementUnit> units;
        std::unordered_set<OperatorId> grouped;

        for (const auto& node : input.nodes.nodes())
        {
            if (node.kind != NodeKind::STABLE || !input.nodes.topologicallyEquivalent(temporaryHost, node.id))
            {
                continue;
            }
            PlacementUnit bundle;
            bool containsPinned = false;
            for (const auto id : order)
            {
                if (placement.at(id) != node.id)
                {
                    continue;
                }
                if (input.operators.isPinned(id))
                {
                    containsPinned = true;
                    break;
                }
                bundle.push_back(id);
            }
            if (containsPinned || bundle.empty())
            {
                continue;
            }
            std::ranges::sort(bundle);
            if (!eligibleAsUnit(bundle, temporaryHost, placement))
            {
                continue;
            }
            for (const auto id : bundle)
            {
                grouped.insert(id);
            }
            units.push_back(std::move(bundle));
        }

        for (const auto id : order)
        {
            if (grouped.contains(id) || input.operators.isPinned(id))
            {
                continue;
            }
            const auto current = placement.at(id);
            if (baseNode(current).kind == NodeKind::TEMPORARY)
            {
                continue;
            }
            PlacementUnit singleton{id};
            if (eligibleAsUnit(singleton, temporaryHost, placement))
            {
                units.push_back(std::move(singleton));
            }
        }

        std::ranges::sort(
            units,
            [](const PlacementUnit& lhs, const PlacementUnit& rhs) { return lhs.front() < rhs.front(); });
        return units;
    }

    [[nodiscard]] Resource allocatedCompute(const std::vector<OperatorId>& selected) const
    {
        Resource total = 0;
        for (const auto id : selected)
        {
            total += input.operators.demandOf(id).compute;
        }
        return total;
    }

    /// Paper Def. 3.3: Delta(unit, temporary) = sum W(o, temporary) - W(o, current), evaluated against the
    /// placement passed in (the placement before the temporary node's move).
    [[nodiscard]] Score
    migrationDelta(const PlacementUnit& unit, NodeId temporaryHost, Cost temporaryCost, const Placement& placement) const
    {
        Score delta = 0.0;
        for (const auto id : unit)
        {
            const auto current = placement.at(id);
            delta += evaluateWithCost(id, temporaryHost, temporaryCost, placement)
                - evaluateWithCost(id, current, baseNode(current).cost, placement);
        }
        return delta;
    }

    /// Exact 2D 0/1 knapsack over the atomic units. The unit's (F, M) weight is the sum of its operators'
    /// demands; the capacity is the temporary node's remaining (F, M). Equal total value prefers the
    /// lexicographically smallest (F, M) usage, which is deterministic and leaves room for later nodes.
    [[nodiscard]] std::vector<OperatorId> allocate(NodeId temporaryHost, Cost temporaryCost, const Placement& placement) const
    {
        const auto& base = baseNode(temporaryHost);
        const auto remainingCompute = base.maxCompute > base.usedCompute ? base.maxCompute - base.usedCompute : 0;
        const auto remainingMemory = base.maxMemory > base.usedMemory ? base.maxMemory - base.usedMemory : 0;

        std::vector<ScoredUnit> candidates;
        for (auto& unit : eligibleUnits(temporaryHost, placement))
        {
            const auto delta = migrationDelta(unit, temporaryHost, temporaryCost, placement);
            if (delta <= 0.0)
            {
                continue;
            }
            ScoredUnit candidate{.score = delta, .compute = 0, .memory = 0, .operators = std::move(unit)};
            for (const auto id : candidate.operators)
            {
                const auto demand = input.operators.demandOf(id);
                candidate.compute += demand.compute;
                candidate.memory += demand.memory;
            }
            candidates.push_back(std::move(candidate));
        }
        if (candidates.empty())
        {
            return {};
        }

        Resource totalCompute = 0;
        Resource totalMemory = 0;
        for (const auto& candidate : candidates)
        {
            totalCompute += candidate.compute;
            totalMemory += candidate.memory;
        }
        const auto capCompute = std::min(remainingCompute, totalCompute);
        const auto capMemory = std::min(remainingMemory, totalMemory);
        const auto stride = static_cast<std::size_t>(capMemory) + 1;
        const auto stateCount = (static_cast<std::size_t>(capCompute) + 1) * stride;

        constexpr auto unreachable = -std::numeric_limits<double>::infinity();
        std::vector<double> best(stateCount, unreachable);
        std::vector<std::uint8_t> take(candidates.size() * stateCount, 0);
        best[0] = 0.0;

        for (std::size_t unit = 0; unit < candidates.size(); ++unit)
        {
            const auto weightCompute = static_cast<std::size_t>(candidates[unit].compute);
            const auto weightMemory = static_cast<std::size_t>(candidates[unit].memory);
            if (weightCompute > capCompute || weightMemory > capMemory)
            {
                continue;
            }
            for (std::size_t compute = static_cast<std::size_t>(capCompute) + 1; compute-- > weightCompute;)
            {
                for (std::size_t memory = static_cast<std::size_t>(capMemory) + 1; memory-- > weightMemory;)
                {
                    const auto previous = best[(compute - weightCompute) * stride + (memory - weightMemory)];
                    if (previous == unreachable)
                    {
                        continue;
                    }
                    const auto index = compute * stride + memory;
                    const auto value = previous + candidates[unit].score;
                    if (value > best[index])
                    {
                        best[index] = value;
                        take[unit * stateCount + index] = 1;
                    }
                }
            }
        }

        Score bestValue = 0.0;
        std::size_t bestCompute = 0;
        std::size_t bestMemory = 0;
        for (std::size_t compute = 0; compute <= capCompute; ++compute)
        {
            for (std::size_t memory = 0; memory <= capMemory; ++memory)
            {
                const auto value = best[compute * stride + memory];
                if (value == unreachable)
                {
                    continue;
                }
                if (value > bestValue + 1e-12)
                {
                    bestValue = value;
                    bestCompute = compute;
                    bestMemory = memory;
                }
                else if (std::abs(value - bestValue) <= 1e-12
                         && (compute < bestCompute || (compute == bestCompute && memory < bestMemory)))
                {
                    bestCompute = compute;
                    bestMemory = memory;
                }
            }
        }
        if (bestValue <= 1e-12)
        {
            return {};
        }

        std::vector<OperatorId> selected;
        auto compute = bestCompute;
        auto memory = bestMemory;
        for (std::size_t unit = candidates.size(); unit-- > 0;)
        {
            const auto index = compute * stride + memory;
            if (take[unit * stateCount + index] == 0)
            {
                continue;
            }
            selected.insert(selected.end(), candidates[unit].operators.begin(), candidates[unit].operators.end());
            compute -= static_cast<std::size_t>(candidates[unit].compute);
            memory -= static_cast<std::size_t>(candidates[unit].memory);
        }
        std::ranges::sort(selected);
        return selected;
    }

    /// Critical-value payment for one temporary node:
    ///   t = alphaHat * X(alphaHat) + sum_{s > alphaHat} X(s) * bidStep, r = t / X(alphaHat).
    /// X(s) is recomputed against the placement before the node's move. Earlier temporary nodes do not depend on
    /// this node's bid and later nodes cannot steal its claimed operators, so this matches Alg. 2's "rerun the
    /// main loop for every s" without actually rerunning the other temporary nodes.
    std::uint32_t recordPayment(
        PaymentLedger& payments, NodeId host, const Placement& placementBefore, const std::vector<OperatorId>& selected) const
    {
        const auto alphaHat = baseNode(host).cost;
        const auto start = nowNs();
        const auto allocated = allocatedCompute(selected);
        Score total = alphaHat * static_cast<double>(allocated);
        std::uint32_t reruns = 0;
        const auto step = input.payment.bidStep;
        if (step > 0.0)
        {
            const auto firstBid = static_cast<std::uint64_t>(std::floor(alphaHat / step)) + 1;
            const auto lastBid = static_cast<std::uint64_t>(std::floor(input.payment.alphaBar / step + 1e-12));
            for (auto index = firstBid; index <= lastBid; ++index)
            {
                const auto bid = static_cast<Cost>(index) * step;
                const auto allocation = allocate(host, bid, placementBefore);
                total += step * static_cast<double>(allocatedCompute(allocation));
                ++reruns;
            }
        }
        const auto unit = allocated > 0 ? total / static_cast<double>(allocated) : 0.0;
        payments.record(
            NodePayment{
                .worker = host,
                .total = total,
                .unit = unit,
                .allocatedCompute = allocated,
                .alphaReported = alphaHat,
                .claimedOperators = selected,
                .paymentNs = nowNs() - start});
        return reruns;
    }

    /// Paper Alg. 2: visit temporary nodes in ascending id order, claim units, then compute their payments.
    void runMGPA(Placement& placement, std::vector<NodeState>& runState, PaymentLedger& payments) const
    {
        std::vector<NodeId> temporaryHosts;
        for (const auto& node : input.nodes.nodes())
        {
            if (node.kind == NodeKind::TEMPORARY)
            {
                temporaryHosts.push_back(node.id);
            }
        }
        std::ranges::sort(temporaryHosts);

        std::uint64_t claimNs = 0;
        std::uint64_t paymentNs = 0;
        std::uint32_t reruns = 0;
        for (const auto host : temporaryHosts)
        {
            const auto placementBefore = placement;
            const auto claimStart = nowNs();
            const auto selected = allocate(host, baseNode(host).cost, placement);
            for (const auto id : selected)
            {
                const auto current = placement.at(id);
                const auto demand = input.operators.demandOf(id);
                release(runNode(runState, current), demand);
                placement.assign(id, host);
                reserve(runNode(runState, host), demand);
            }
            claimNs += nowNs() - claimStart;

            const auto paymentStart = nowNs();
            reruns += recordPayment(payments, host, placementBefore, selected);
            paymentNs += nowNs() - paymentStart;
        }
        report(PlacementPhase::KNAPSACK, claimNs, 0);
        report(PlacementPhase::PAYMENT, paymentNs, reruns);
    }

    /// Final safety net: complete placement, reachability of every edge, and no capacity violation.
    void validate(const Placement& placement, const std::vector<NodeState>& runState) const
    {
        if (placement.size() != order.size())
        {
            throw PlacementFailure("MGPA placement does not cover every operator");
        }
        for (const auto id : order)
        {
            const auto node = placement.nodeOf(id);
            if (!node.has_value())
            {
                throw PlacementFailure("MGPA placement is missing operator " + std::to_string(id));
            }
            if (const auto pinned = input.operators.pinnedHostOf(id); pinned.has_value() && *pinned != *node)
            {
                throw PlacementFailure("MGPA moved a pinned operator");
            }
            for (const auto consumer : input.operators.consumersOf(id))
            {
                const auto consumerNode = placement.at(consumer);
                if (*node != consumerNode && !input.nodes.hasPath(*node, consumerNode))
                {
                    throw PlacementFailure("MGPA placement violates reachability");
                }
            }
        }
        for (const auto& node : input.nodes.nodes())
        {
            const auto& state = baseStates[nodePos.at(node.id)];
            const auto& used = runState[nodePos.at(node.id)];
            if (used.usedCompute > state.maxCompute || used.usedMemory > state.maxMemory)
            {
                throw PlacementFailure("MGPA placement exceeds the capacity of node " + std::to_string(node.id));
            }
        }
    }
};

}

PlacementResult placeMGPA(const PlacementInput& input, PlacementPhaseObserver* observer)
{
    return PlacementProblem(input, observer).solve();
}

}
