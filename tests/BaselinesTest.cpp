#include "TestFramework.hpp"

#include <functional>
#include <utility>
#include <vector>

#include "TestHelpers.hpp"
#include "algorithms/baselines/Baselines.hpp"
#include "core/Legality.hpp"

using namespace offline;

namespace
{

constexpr NodeId stableA = 1;
constexpr NodeId temporaryB = 2;
constexpr NodeId stableC = 3;

PlacementInput makeSmallInput()
{
    Topology topology;
    topology.addNode(test_helpers::stableNode(stableA, 0.1));
    topology.addNode(test_helpers::temporaryNode(temporaryB, 0.1));
    topology.addNode(test_helpers::stableNode(stableC, 1.0));
    test_helpers::link(topology, stableA, temporaryB);
    test_helpers::link(topology, temporaryB, stableC);
    test_helpers::link(topology, stableA, stableC);
    return test_helpers::makeInput(test_helpers::chain(stableA, stableC), std::move(topology));
}

}

TEST_CASE(BaselinesProduceLegalPlacements)
{
    const auto input = makeSmallInput();
    const std::vector<std::pair<const char*, std::function<BaselineOutput(const PlacementInput&)>>> baselines{
        {"RTR-W", placeRtrW}, {"MST-Greedy", placeMstGreedy}, {"SOO", placeSoo}, {"NEMO-GEN", placeNemoGen}, {"CESP", placeCesp}};
    for (const auto& [name, algorithm] : baselines)
    {
        const auto result = algorithm(input);
        CHECK_TRUE(result.status == "ok");
        CHECK_EQ(result.placement.size(), input.operators.operators().size());
        const auto legality = checkPlacement(input, result.placement);
        CHECK_TRUE(legality.legal);
        const auto second = algorithm(input);
        CHECK_EQ(second.placement.size(), result.placement.size());
        for (const auto id : input.operators.operators())
        {
            CHECK_EQ(second.placement.at(id), result.placement.at(id));
        }
    }
}

TEST_CASE(BaselineScoresAreComparable)
{
    const auto input = makeSmallInput();
    for (const auto& algorithm : {placeRtrW, placeMstGreedy, placeSoo, placeNemoGen, placeCesp})
    {
        const auto result = algorithm(input);
        CHECK_TRUE(result.status == "ok");
        const auto legality = checkPlacement(input, result.placement);
        CHECK_TRUE(legality.legal);
    }
}
