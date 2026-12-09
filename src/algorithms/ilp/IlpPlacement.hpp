#pragma once

#include <string>

#include "core/Placement.hpp"

namespace offline
{

struct IlpOptions
{
    /// Wall-clock limit for HiGHS, seconds.
    double timeLimitSeconds{30.0};
    /// Relative MIP gap; 0 means "prove optimality".
    double mipGap{0.0};
    bool verbose{false};
};

struct IlpResult
{
    bool optimal{false};
    bool feasible{false};
    PlacementResult placement;
    double objective{0.0};
    std::string status;
};

/// Exact MILP for eq:stream_target. Temporary nodes are treated as platform-owned nodes (true alpha, no payment).
///
/// W is not linear because the locality denominator depends on how many consumers share a node. The model uses:
///   x[o][n]  binary placement;
///   v[o][n'] the gamma-weighted locality from o's node to n';
///   h[o][n'][k] exactly k consumers of o sit on n';
///   w[o][n'][k] = v[o][n'] * h[o][n'][k], linearised with big-M (v is in [0,1]).
/// The objective is linear in x and w, and the model is exact.
[[nodiscard]] IlpResult solveIlp(const PlacementInput& input, const IlpOptions& options = IlpOptions{});

}
