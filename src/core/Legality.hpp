#pragma once

#include <string>

#include "core/Placement.hpp"

namespace offline
{

struct Legality
{
    bool legal{false};
    std::string reason;
};

/// Checks the paper's constraints for a complete placement: completeness, pins, reachability and F/M capacity.
[[nodiscard]] Legality checkPlacement(const PlacementInput& input, const Placement& placement);

}
