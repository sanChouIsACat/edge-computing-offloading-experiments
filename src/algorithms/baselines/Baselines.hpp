#pragma once

#include <map>
#include <string>

#include "core/Placement.hpp"

namespace offline
{

/// The shared output of every adapted baseline. The kernel wraps it with the common score/legality checks.
struct BaselineOutput
{
    Placement placement;
    std::string status{"ok"};
    std::map<std::string, double> metrics;
};

/// RTR-W (Veith'18). Hardcoded missing parameters: hop latency = 1, no link bandwidth/rates; reverse-topological
/// greedy with a static response-time proxy.
[[nodiscard]] BaselineOutput placeRtrW(const PlacementInput& input);

/// MST-Greedy (Lambert'20). Hardcoded: link bandwidth = 1, one replica per stage, slots from F/M.
[[nodiscard]] BaselineOutput placeMstGreedy(const PlacementInput& input);

/// SOO (SOO'21). Hardcoded: layers from node names, rates/selectivity = 1, link bandwidth = 1, one Fog host per
/// source flow, replicated subgraphs collapsed to one placement.
[[nodiscard]] BaselineOutput placeSoo(const PlacementInput& input);

/// NEMO-GEN (NEMO'24; no DAF/multi-source in the shared input). Single-copy capacity-penalised nearest placement.
[[nodiscard]] BaselineOutput placeNemoGen(const PlacementInput& input);

/// CESP (CESP'20, CESP-lite). Hardcoded: arrival rate/selectivity/compression = 1, CPU price = alpha,
/// Mem/BW price = 0, shortest path/hop latency; a binary placement MILP with cost + latency.
[[nodiscard]] BaselineOutput placeCesp(const PlacementInput& input);

}
