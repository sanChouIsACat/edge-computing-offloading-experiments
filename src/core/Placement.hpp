#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/OperatorGraph.hpp"
#include "core/Topology.hpp"
#include "core/Types.hpp"

namespace offline
{

class PlacementFailure : public std::runtime_error
{
public:
    explicit PlacementFailure(const std::string& message) : std::runtime_error(message) { }
};

/// The payment of one temporary node after placement.
struct NodePayment
{
    NodeId worker{INVALID_NODE};
    /// Total critical-value payment t_i.
    Score total{0.0};
    /// Per-compute-unit reward r_i = t_i / X_i.
    Score unit{0.0};
    /// X_i = sum of F_o over the claimed operators.
    Resource allocatedCompute{0};
    /// The bid the node reported; the payment is based on it.
    Cost alphaReported{0.0};
    /// The operators this node claimed, sorted by operator id.
    std::vector<OperatorId> claimedOperators;
    /// Time the critical-value integral took for this node.
    std::uint64_t paymentNs{0};
};

/// The per-temporary-node payments produced by one placement run.
class PaymentLedger
{
public:
    void record(NodePayment payment) { paymentList.push_back(std::move(payment)); }

    [[nodiscard]] std::span<const NodePayment> payments() const { return paymentList; }
    [[nodiscard]] bool empty() const { return paymentList.empty(); }
    [[nodiscard]] std::size_t size() const { return paymentList.size(); }

private:
    std::vector<NodePayment> paymentList;
};

/// The paper's P: O -> N. Throws on an unknown operator or an unassigned access.
class Placement
{
public:
    void assign(OperatorId id, NodeId host) { assignments.insert_or_assign(id, host); }

    void remove(OperatorId id) { assignments.erase(id); }

    [[nodiscard]] bool contains(OperatorId id) const { return assignments.contains(id); }

    [[nodiscard]] NodeId at(OperatorId id) const
    {
        const auto it = assignments.find(id);
        if (it == assignments.end())
        {
            throw std::out_of_range("operator " + std::to_string(id) + " has no placement");
        }
        return it->second;
    }

    [[nodiscard]] std::optional<NodeId> nodeOf(OperatorId id) const
    {
        const auto it = assignments.find(id);
        if (it == assignments.end())
        {
            return std::nullopt;
        }
        return it->second;
    }

    [[nodiscard]] std::size_t size() const { return assignments.size(); }

    [[nodiscard]] auto begin() const { return assignments.begin(); }

    [[nodiscard]] auto end() const { return assignments.end(); }

private:
    std::unordered_map<OperatorId, NodeId> assignments;
};

/// The complete output of one placement run: the mapping and the critical-value payments.
struct PlacementResult
{
    Placement placement;
    PaymentLedger payments;
};

/// Phase labels for the latency experiment (baseline / knapsack / payment).
enum class PlacementPhase : std::uint8_t
{
    BASELINE,
    KNAPSACK,
    PAYMENT
};

struct PhaseReport
{
    PlacementPhase phase{PlacementPhase::BASELINE};
    std::uint64_t durationNs{0};
    /// Number of allocation reruns of the payment integral; zero for the other phases.
    std::uint32_t reruns{0};
};

/// Receives one report per phase. The algorithm does not know about metrics or files.
class PlacementPhaseObserver
{
public:
    virtual ~PlacementPhaseObserver() = default;
    virtual void onPhase(const PhaseReport& report) = 0;
};

/// The complete, algorithm-independent input. The graph carries per-operator demand, so the input no longer
/// needs a uniform OperatorDemand.
class PlacementInput
{
public:
    PlacementInput(
        OperatorGraph operators, Topology nodes, Weight beta, Weight hopDecay, PaymentConfig payment = PaymentConfig{})
        : operators(std::move(operators)), nodes(std::move(nodes)), beta(beta), hopDecay(hopDecay), payment(payment)
    {
        this->operators.finalize();
        this->nodes.finalize();
        Cost maximumCost = 0.0;
        for (const auto& node : this->nodes.nodes())
        {
            maximumCost = std::max(maximumCost, node.cost);
        }
        for (const auto id : this->operators.operators())
        {
            costBound += static_cast<double>(this->operators.demandOf(id).compute) * maximumCost;
        }
        localityBound = static_cast<double>(this->operators.edges().size());
    }

    OperatorGraph operators;
    Topology nodes;
    /// beta in the normalized W: locality weight beta and compute-cost weight (1 - beta).
    Weight beta{0.5};
    /// gamma in gamma^d(n, n'): 1 means no decay, values below 1 prefer fewer hops.
    Weight hopDecay{0.5};
    PaymentConfig payment;
    /// C_max = sum_o F_o(o) * max_n c_n. Ignores capacity/pins/reachability; a normalization bound.
    double costBound{0.0};
    /// L_max = |E|; each downstream edge contributes at most 1 to the locality sum.
    double localityBound{0.0};
};

}
