#include "../source/LimiterQuality.h"
#include <cassert>
#include <iostream>

using namespace dynamis;

int main()
{
    // Six unique permutations, each contains each effect exactly once.
    for (std::size_t i = 0; i < fxOrders.size(); ++i)
    {
        std::array<int, 3> counts {};
        for (auto stage : fxOrders[i]) ++counts[static_cast<std::size_t>(stage)];
        for (int count : counts) assert(count == 1);
        for (std::size_t j = 0; j < i; ++j) assert(fxOrders[i] != fxOrders[j]);
    }
    assert(fxOrders[0] == (FxOrder { FxStage::expander, FxStage::compressor, FxStage::multiband }));
    // Exhaustive drop mapping: two positions swap, third stays unchanged.
    // Dropping on the final limiter, outside the strip, or on the same slot is a no-op.
    for (int choice = 0; choice < static_cast<int>(fxOrders.size()); ++choice)
        for (int from = -1; from <= 3; ++from)
            for (int to = -1; to <= 3; ++to)
            {
                const int swapped = swapFxOrderSlots(choice, from, to);
                auto expected = fxOrders[static_cast<std::size_t>(choice)];
                if (from >= 0 && from < 3 && to >= 0 && to < 3)
                    std::swap(expected[static_cast<std::size_t>(from)], expected[static_cast<std::size_t>(to)]);
                else assert(swapped == choice);
                assert(fxOrders[static_cast<std::size_t>(swapped)] == expected);
                assert(swapFxOrderSlots(swapped, from, to) == choice);
            }
    for (double sr : { 44100., 48000., 96000., 192000. })
    {
        FxOrderTransition transition;
        transition.prepare(sr, 0);
        assert(transition.wet() == 1.f);
        // Every pair of orders, including interrupted requests.
        for (int a = 0; a < 6; ++a)
            for (int b = 0; b < 6; ++b)
            {
                transition.reset(a);
                transition.request(b);
                for (int i = 0; i < static_cast<int>(sr * 0.03); ++i)
                {
                    const auto old = transition.order();
                    const float previous = transition.wet();
                    transition.advance();
                    assert(transition.wet() >= 0 && transition.wet() <= 1);
                    assert(std::abs(transition.wet() - previous) <= 1.0 / (sr * 0.01) + 1.0e-6);
                    if (old != transition.order()) assert(transition.wet() == 0.f);
                    if (i == static_cast<int>(sr * 0.004)) transition.request((b + 1) % 6);
                    if (i == static_cast<int>(sr * 0.007)) transition.request(b);
                }
                assert(transition.order() == fxOrders[static_cast<std::size_t>(b)]);
                assert(transition.wet() == 1.f);
            }
        DeltaMonitor delta;
        delta.prepare(sr);
        const DeltaMonitor::Stereo dry { 0.8f, -0.6f }, normal { 0.2f, -0.1f };
        assert(delta.process(normal, dry, false) == normal);
        for (int i = 0; i < static_cast<int>(sr * 0.025); ++i) delta.process(normal, dry, true);
        const auto residual = delta.process(normal, dry, true);
        assert(residual[0] == (dry[0] - normal[0]) * 0.5f);
        assert(residual[1] == (dry[1] - normal[1]) * 0.5f);
        assert(delta.process(dry, dry, true) == (DeltaMonitor::Stereo { 0.f, 0.f }));
        assert(delta.process({ -8.f, 8.f }, { 8.f, -8.f }, true) == (DeltaMonitor::Stereo { 1.f, -1.f }));
        for (int i = 0; i < static_cast<int>(sr * 0.025); ++i) delta.process(normal, dry, false);
        assert(!delta.active() && delta.process(normal, dry, false) == normal);
        // Cancellation/prepare returns the normal path immediately.
        delta.process(normal, dry, true);
        delta.reset();
        assert(!delta.active() && delta.process(normal, dry, false) == normal);

        // Exercise every LOOK/OS/TP latency selection using the actual
        // limiter output and its aligned dry tap, in active and inactive paths.
        for (int look = 0; look < 5; ++look)
            for (int os = 0; os < 4; ++os)
                for (bool tp : { false, true })
                {
                    QualityLimiter limiter;
                    limiter.prepare(sr);
                    limiter.setQuality(lookaheadSamples(look, sr), os, tp);
                    limiter.configure(-6.f, 50.f, 0.f);
                    delta.prepare(sr);
                    const int length = limiter.latency() + static_cast<int>(sr * 0.024);
                    for (int i = 0; i < length; ++i)
                    {
                        const LimiterStereo value { i % 11 ? 0.8f : -0.13f, i % 17 ? -0.5f : 0.25f };
                        const auto quality = limiter.process({ value, value, value }, false, 1.f, 0.f);
                        const auto difference = delta.process(quality.delayed.raw, quality.delayed.dry, true);
                        if (i >= length - 2) assert(difference == (LimiterStereo { 0.f, 0.f }));
                    }
                    for (int i = 0; i < 400; ++i)
                    {
                        const LimiterStereo value { 0.92f, -0.88f };
                        const auto quality = limiter.process({ value, value, value }, true, 1.f, 0.f);
                        const auto difference = delta.process(quality.limited, quality.delayed.dry, true);
                        for (std::size_t ch = 0; ch < 2; ++ch)
                        {
                            assert(std::abs(quality.limited[ch]) <= fromDb(-6.f) + 0.00001f);
                            assert(difference[ch] == std::clamp(0.5f * (quality.delayed.dry[ch] - quality.limited[ch]), -1.f, 1.f));
                        }
                    }
                }
    }
    std::cout << "PASS: all slot swaps and rejected drops, six order permutations, interrupted wet ramps, Delta polarity/level/null/reset, all LOOK/OS/TP aligned dry paths and limiter ceilings at 44.1-192 kHz\n";
}
