#pragma once

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace offline
{

/// Node and operator identifiers. The core uses dense integer ids; names are only for rendering.
using NodeId = std::uint32_t;
using OperatorId = std::uint32_t;

/// F_n / M_n / F_o / M_o. The unit is shared by nodes and operators: compute is measured in cores and
/// memory in gibibytes. Capacities are absolute, so zero means "this node cannot host anything".
using Resource = std::uint64_t;

/// W, its delta, beta, gamma and alpha. Doubles are enough for the offline study.
using Score = double;
using Cost = double;
using Weight = double;

inline constexpr NodeId INVALID_NODE = std::numeric_limits<NodeId>::max();
inline constexpr OperatorId INVALID_OPERATOR = std::numeric_limits<OperatorId>::max();

/// A stable node is owned by the platform; a temporary node joins on demand and reports a cost.
enum class NodeKind : std::uint8_t
{
    STABLE,
    TEMPORARY
};

/// One operator's demand. Unlike the NES implementation this is per operator, as in paper.tex.
struct Demand
{
    Resource compute{0};
    Resource memory{0};

    friend constexpr bool operator==(const Demand&, const Demand&) = default;
};

/// One physical node. `cost` is the paper's c_n: alpha for a stable node and the reported alpha-hat for a
/// temporary node.
struct NodeSpec
{
    NodeId id{INVALID_NODE};
    std::string name;
    NodeKind kind{NodeKind::STABLE};
    Resource compute{0};
    Resource memory{0};
    Cost cost{0.0};
};

/// One directed link. An undirected physical link is stored as two directed links by the topology builder.
struct Link
{
    NodeId from{INVALID_NODE};
    NodeId to{INVALID_NODE};
};

/// Critical-value payment grid: bids are {0, bidStep, ..., alphaBar}.
struct PaymentConfig
{
    Cost alphaBar{1.0};
    Cost bidStep{0.1};
};

}
