#pragma once

#include <string>
#include <vector>

#include "core/Types.hpp"

namespace offline
{

/// One entry of a node's spec template list (the YAML `*_spec` / `*_specs` entries).
struct NodeSpecTemplate
{
    std::string id;
    Resource compute{0};
    Resource memory{0};
};

/// One entry of the per-operator demand template list.
struct OperatorSpecTemplate
{
    std::string id;
    Demand demand;
};

/// The device and demand templates read from `specs.yaml`.
struct SpecSheet
{
    std::vector<NodeSpecTemplate> cloudSpecs;
    std::vector<NodeSpecTemplate> edgeSpecs;
    std::vector<NodeSpecTemplate> chargerSpecs;
    std::vector<NodeSpecTemplate> carSpecs;

    Cost cloudAlpha{1.0};
    Cost edgeAlpha{1.0};
    Cost chargerAlpha{1.0};
    Cost carAlpha{0.1};

    std::vector<OperatorSpecTemplate> operatorSpecs;
};

/// The defaults mirror `../nes-exps/experiment/specs.yaml` and add per-operator demand templates. The four
/// operator templates keep the 2D knapsack meaningful: F and M vary independently and all of them fit the
/// smallest stable node (charger e2: 2C/4G).
[[nodiscard]] inline SpecSheet defaultSpecSheet()
{
    return SpecSheet{
        .cloudSpecs = {NodeSpecTemplate{.id = "cloud", .compute = 16, .memory = 32}},
        .edgeSpecs = {NodeSpecTemplate{.id = "edge", .compute = 8, .memory = 16}},
        .chargerSpecs = {
            NodeSpecTemplate{.id = "e1", .compute = 4, .memory = 8},
            NodeSpecTemplate{.id = "e2", .compute = 2, .memory = 4}},
        .carSpecs = {
            NodeSpecTemplate{.id = "f1", .compute = 2, .memory = 4},
            NodeSpecTemplate{.id = "f2", .compute = 1, .memory = 2}},
        .cloudAlpha = 1.0,
        .edgeAlpha = 1.0,
        .chargerAlpha = 1.0,
        .carAlpha = 0.1,
        .operatorSpecs = {
            OperatorSpecTemplate{.id = "o1", .demand = Demand{.compute = 1, .memory = 1}},
            OperatorSpecTemplate{.id = "o2", .demand = Demand{.compute = 1, .memory = 2}},
            OperatorSpecTemplate{.id = "o3", .demand = Demand{.compute = 2, .memory = 1}},
            OperatorSpecTemplate{.id = "o4", .demand = Demand{.compute = 2, .memory = 2}}}};
}

/// Throws std::invalid_argument when a required template list is empty or a template has zero capacity.
void validateSpecSheet(const SpecSheet& specs);

}
