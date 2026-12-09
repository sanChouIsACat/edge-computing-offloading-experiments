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

/// B1: P1 Veith RTR. Hardcoded missing parameters: hop latency = 1, no link bandwidth/rates; reverse-topological
/// greedy with a static response-time proxy.
[[nodiscard]] BaselineOutput placeB1(const PlacementInput& input);

/// B2: P2 Lambert MST-Greedy. Hardcoded: link bandwidth = 1, one replica per stage, slots from F/M.
[[nodiscard]] BaselineOutput placeB2(const PlacementInput& input);

/// B3: P3 SOO. Hardcoded: layers from node names, rates/selectivity = 1, link bandwidth = 1, one Fog host per
/// source flow, replicated subgraphs collapsed to one placement.
[[nodiscard]] BaselineOutput placeB3(const PlacementInput& input);

/// B4: P4 NEMO-GEN (no DAF/multi-source in the shared input). Single-copy capacity-penalised nearest placement.
[[nodiscard]] BaselineOutput placeB4(const PlacementInput& input);

/// B5: P5 CESP-lite. Hardcoded: arrival rate/selectivity/compression = 1, CPU price = alpha, Mem/BW price = 0,
/// shortest path/hop latency; a binary placement MILP with cost + latency.
[[nodiscard]] BaselineOutput placeB5(const PlacementInput& input);

}
