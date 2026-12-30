#include "../source/DynamicsDSP.h"
#include <cassert>
#include <cmath>
#include <iostream>

int main()
{
    using namespace dynamis;
    for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        const auto near = [](float a, float b) { return std::abs(a - b) < 0.03f; };
        for (bool rms : { false, true })
            for (bool automatic : { false, true })
                for (auto mode : { BandMode::downward, BandMode::upward, BandMode::both })
                    for (float level : { -36.0f, -12.0f, -24.0f, -100.0f })
                    {
                        AdvancedCompressor c;
                        c.configure(-24, 4, 0, 1, 20, rms, 100, 0, 20000, sr, automatic, mode);
                        AdvancedCompressor::Stereo g {};
                        for (int i = 0; i < static_cast<int>(sr * 0.7); ++i)
                            g = c.gain(fromDb(level), fromDb(level));
                        const float expected = (mode == BandMode::downward ? 0.0f : upwardBoostDb(level, -24, 4, 0))
                            - (mode == BandMode::upward ? 0.0f : gainReductionDb(level, -24, 4, 0));
                        assert(near(c.adjustmentDb(0), expected));
                        assert(near(c.adjustmentDb(1), expected));
                        assert(near(toDb(g[0]), expected));
                        assert(g[0] == g[1]);
                        assert(near(c.reductionDb(0), std::max(0.0f, -expected)));
                    }
        // Independent versus linked detection, including mono.
        for (const float link : { 0.0f, 100.0f })
        {
            AdvancedCompressor c;
            c.configure(-24, 4, 0, 1, 20, false, link, 0, 20000, sr, false, BandMode::both);
            for (int i = 0; i < static_cast<int>(sr * 0.5); ++i)
                c.gain(fromDb(-36), fromDb(-12));
            assert(near(c.adjustmentDb(0), link == 0.0f ? 9.0f : -9.0f));
            assert(near(c.adjustmentDb(1), -9.0f));
            for (int i = 0; i < static_cast<int>(sr * 0.5); ++i)
                c.gain(fromDb(-36), fromDb(-36), true);
            assert(near(c.adjustmentDb(0), 9.0f));
            assert(near(c.adjustmentDb(1), 9.0f));
        }
        // Live switching, including interrupted mode ramps, stays finite and
        // never changes gain abruptly on a sustained input.
        AdvancedCompressor c;
        auto configure = [&](BandMode m, float ratio = 4.0f)
        { c.configure(-24, ratio, 0, 1, 20, false, 100, 0, 20000, sr, false, m); };
        configure(BandMode::downward);
        float previous = 0.0f;
        for (auto mode : { BandMode::upward, BandMode::both, BandMode::downward, BandMode::upward, BandMode::downward })
        {
            configure(mode);
            for (int i = 0; i < static_cast<int>(sr * 0.003); ++i)
            {
                const auto gain = c.gain(fromDb(-36), fromDb(-36));
                const float db = toDb(gain[0]);
                assert(std::isfinite(db) && std::abs(db - previous) < 0.1f);
                previous = db;
            }
        }
        for (int i = 0; i < static_cast<int>(sr * 0.5); ++i)
            c.gain(fromDb(-36), fromDb(-36));
        assert(near(c.adjustmentDb(0), 0));
        c.reset();
        configure(BandMode::upward);
        for (int i = 0; i < static_cast<int>(sr * 0.5); ++i)
            assert(c.gain(0, 0)[0] == 1.0f);
        c.reset();
        configure(BandMode::both, 1.0f);
        for (int i = 0; i < static_cast<int>(sr * 0.1); ++i)
            assert(c.gain(fromDb(-36), fromDb(-12))[0] == 1.0f);
    }
    std::cout << "PASS: COMP Down/Up/Both, RMS/adaptive release, link/mono, signed meters, ramps and silence at 44.1–192 kHz\n";
}
