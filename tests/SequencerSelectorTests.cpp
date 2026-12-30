#include "../source/TemplateSequencer.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main()
{
    using namespace templatefx::sequencer;
    const auto test = [](float canonical, bool bipolar, bool negative)
    {
        for (float depth : { 0.0f, 0.49f, 0.5f, 0.75f, 1.0f })
        {
            const ModulationSample s { canonical, depth, true, bipolar, negative };
            const float magnitude = bipolar ? std::abs(2.0f * canonical - 1.0f) : 2.0f * canonical - 1.0f;
            for (float base : { 0.0f, 1.0f })
                assert(mirroredSelectorNormalised(base, s, 2) == (depth < 0.5f ? base : magnitude >= 0.5f ? 1.0f : 0.0f));
            for (float base : { 0.0f, 0.5f, 1.0f })
            {
                const float selected = std::round(magnitude * 2.0f) / 2.0f;
                const float expected = std::round((base + (selected - base) * depth) * 2.0f) / 2.0f;
                assert(mirroredSelectorNormalised(base, s, 3) == expected);
            }
        }
    };
    for (float canonical : { 0.0f, 0.25f, 0.375f, 0.5f, 0.625f, 0.75f, 1.0f })
    {
        test(canonical, true, false);
        if (canonical >= 0.5f)
        {
            test(canonical, false, false);
            test(canonical, false, true);
        }
    }
    // A shaped peak at just >=50% switches on even at 50% target depth.
    for (bool bipolar : { false, true })
        for (bool negative : { false, true })
        {
            const float shaped = applyDepthOffset(1.0f, bipolar ? 0.0f : 0.5f, 1.0f, -0.4f, 0.0f, bipolar);
            assert(mirroredSelectorNormalised(0, { shaped, 0.5f, true, bipolar, negative }, 2) == 1.0f);
        }
    std::array<ModulationFrame, bankCount> frames {};
    frames[1][1] = { 0.25f, 1, true, true, false };
    assert(combineModulation(0, frames, 1, 2) == 1.0f);
    assert(combineModulation(0.5f, frames, 1) == 0.25f); // rotary, not mirrored
    frames[1][1] = { 1, 1, true, false, true };
    assert(combineModulation(0.5f, frames, 1) == 0.0f); // Unipolar- rotary
    frames[1][1].assigned = false;
    assert(combineModulation(1, frames, 1, 2) == 1.0f);
    std::cout << "PASS: Template v0.1.85 mirrored binary/multi-choice thresholds, shaped steps, depth, all polarities and unchanged rotary path\n";
}
