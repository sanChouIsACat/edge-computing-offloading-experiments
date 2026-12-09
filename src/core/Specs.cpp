#include "core/Specs.hpp"

#include <stdexcept>
#include <string>

namespace offline
{
namespace
{

void requireTemplates(const std::vector<NodeSpecTemplate>& templates, const char* role)
{
    if (templates.empty())
    {
        throw std::invalid_argument(std::string("specs.yaml has no ") + role + " specification");
    }
    for (const auto& spec : templates)
    {
        if (spec.compute == 0 || spec.memory == 0)
        {
            throw std::invalid_argument(std::string("spec ") + spec.id + " of " + role + " has zero capacity");
        }
    }
}

}

void validateSpecSheet(const SpecSheet& specs)
{
    requireTemplates(specs.cloudSpecs, "cloud");
    requireTemplates(specs.edgeSpecs, "edge");
    requireTemplates(specs.chargerSpecs, "charger");
    requireTemplates(specs.carSpecs, "car");

    if (specs.cloudAlpha < 0.0 || specs.edgeAlpha < 0.0 || specs.chargerAlpha < 0.0 || specs.carAlpha < 0.0)
    {
        throw std::invalid_argument("specs.yaml contains a negative alpha");
    }

    if (specs.operatorSpecs.empty())
    {
        throw std::invalid_argument("specs.yaml has no operator_specs templates");
    }
    for (const auto& spec : specs.operatorSpecs)
    {
        if (spec.demand.compute == 0 || spec.demand.memory == 0)
        {
            throw std::invalid_argument("operator spec " + spec.id + " has zero demand");
        }
    }
}

}
