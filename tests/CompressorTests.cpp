#include "../source/DynamicsDSP.h"
#include <cassert>
#include <iostream>
#include <limits>

static bool close(float a, float b, float tolerance = 0.001f)
{
    return std::abs(a - b) <= tolerance;
}

int main()
{
    using namespace dynamis;
    // Character stage is neutral by default and its local blend can
    // completely bypass even driven/makeup-boosted compressor processing.
    for (const double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        CompressorCharacter character;
        character.prepare(rate);
        for (int sample = 0; sample < static_cast<int>(rate * 0.05); ++sample)
            assert(character.transientRelief(0.7f, -0.7f, 0.0f) == 0.0f);
        character.reset();
        const float attackRelief = character.transientRelief(1.0f, -0.5f, 1.0f);
        assert(attackRelief > 0.5f && attackRelief <= 1.0f);
        assert(CompressorCharacter::reliefGain(0.2f, attackRelief) > 0.2f);
        float sustainedRelief = attackRelief;
        for (int sample = 0; sample < static_cast<int>(rate * 0.5); ++sample)
            sustainedRelief = character.transientRelief(1.0f, -0.5f, 1.0f);
        assert(sustainedRelief < 0.005f);
        for (const float value : { -64.0f, -1.0f, -0.1f, 0.0f, 0.1f, 1.0f, 64.0f })
        {
            assert(CompressorCharacter::reliefGain(value, 0.0f) == value);
            assert(CompressorCharacter::saturate(value, 0.0f) == value);
            for (const float drive : { 0.1f, 6.0f, 12.0f, 24.0f })
            {
                const float wet = CompressorCharacter::saturate(value, drive);
                assert(std::isfinite(wet));
                assert(close(wet, -CompressorCharacter::saturate(-value, drive)));
                assert(CompressorCharacter::blend(value, wet, 0.0f) == value);
                assert(CompressorCharacter::blend(value, wet, 1.0f) == wet);
                assert(close(CompressorCharacter::blend(value, wet, 0.5f), (value + wet) * 0.5f));
            }
        }
        assert(std::abs(CompressorCharacter::saturate(1.0f, 24.0f) - 1.0f) > 0.1f);
        assert(close(CompressorCharacter::saturate(1.0f, 0.0001f), 1.0f));
    }
    assert(close(gainReductionDb(-24, -18, 4, 0), 0));
    assert(close(gainReductionDb(-6, -18, 4, 0), 9));
    assert(close(gainReductionDb(0, -18, 1, 12), 0));
    assert(close(gainReductionDb(-24, -18, 4, 12), 0));
    assert(close(gainReductionDb(-18, -18, 4, 12), 1.125f));
    assert(close(gainReductionDb(-12, -18, 4, 12), 4.5f));
    // Every GUI curve has exact endpoints, strictly increasing travel,
    // a bounded first/last legal increment and a consistent inverse.
    for (const auto& spec : std::array<std::array<double, 4>, 6> {{
        {{1.0, 20.0, 1.5, 0.1}}, {{0.1, 200.0, 2.0, 0.1}},
        {{5.0, 2000.0, 25.0, 0.1}}, {{40.0, 1000.0, 40.0, 1.0}},
        {{1200.0, 12000.0, 300.0, 1.0}}, {{0.0, 500.0, 15.0, 0.1}} }})
    {
        const auto lo = spec[0], hi = spec[1], offset = spec[2], step = spec[3];
        assert(knobValue(lo, hi, offset, 0) == lo && knobValue(lo, hi, offset, 1) == hi);
        assert(knobPosition(lo, hi, offset, lo) == 0 && knobPosition(lo, hi, offset, hi) == 1);
        assert(knobPosition(lo, hi, offset, lo + step) < 0.03);
        assert(1.0 - knobPosition(lo, hi, offset, hi - step) < 0.03);
        double previous = lo;
        for (int i = 1; i <= 1000; ++i)
        {
            const double pos = i / 1000.0, value = knobValue(lo, hi, offset, pos);
            assert(value > previous);
            assert(std::abs(knobPosition(lo, hi, offset, value) - pos) < 1.0e-10);
            previous = value;
        }
    }
    assert(close(expansionReductionDb(-50, -40, 2, 60, false), 10));
    assert(close(expansionReductionDb(-50, -40, 5, 20, false), 20));
    assert(close(expansionReductionDb(-30, -40, 20, 80, false), 0));
    assert(close(expansionReductionDb(-100, -40, 1, 80, false), 0));
    assert(close(expansionReductionDb(-41, -40, 1, 60, true), 60));
    // One-sided knee joins the exact hard curve at the selected width,
    // and retains unity/zero slope just at the opening threshold.
    assert(expanderKneeWidth(-1) == 0.0f && expanderKneeWidth(20) == 12.0f);
    for (float width : expanderKneeWidths)
    {
        float previous = 0.0f;
        for (int step = 0; step <= 2000; ++step)
        {
            const float db = -30.0f - 0.02f * static_cast<float>(step);
            const float hard = expansionReductionDb(db,-30,4,60,false);
            const float soft = expansionReductionDb(db,-30,4,60,false,width);
            assert(soft >= previous - 0.00001f && soft <= hard + 0.00001f);
            assert(soft >= 0.0f && soft <= 60.0f);
            if (width == 0.0f || -30.0f-db >= width) assert(soft == hard);
            assert(expansionReductionDb(db,-30,1,60,false,width) == 0.0f);
            assert(expansionReductionDb(db,-30,4,60,true,width) == expansionReductionDb(db,-30,4,60,true));
            previous = soft;
        }
        if (width > 0.0f)
        {
            assert(close(expansionReductionDb(-30-width*0.5f,-30,3,80,false,width), width*0.75f, 0.0001f));
            const float near = expansionReductionDb(-30.001f,-30,4,80,false,width);
            assert(near < 0.00001f);
            const float lower = expansionReductionDb(-30-width+0.001f,-30,4,80,false,width);
            const float at = expansionReductionDb(-30-width,-30,4,80,false,width);
            assert(close((at-lower)/0.001f,3.0f,0.025f));
        }
    }

    for (const double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        // The neutral advanced settings reproduce the original peak
        // compressor's gain exactly on both channels at all sample rates.
        Compressor original;
        AdvancedCompressor advanced;
        original.configure(-24, 5, 8, 3, 120, sr);
        advanced.configure(-24, 5, 8, 3, 120, false, 100, 0, 20000, sr);
        for (int i = 0; i < static_cast<int>(sr * 0.2); ++i)
        {
            const float a = 0.8f * std::sin(static_cast<float>(i) * 0.037f);
            const float b = 0.4f * std::cos(static_cast<float>(i) * 0.071f);
            const auto gains = advanced.gain(a, b);
            const float oldGain = original.gain(a, b);
            assert(gains[0] == oldGain && gains[1] == oldGain);
        }
        for (const float link : { 0.0f, 50.0f, 100.0f })
        {
            advanced.reset();
            advanced.configure(-24, 4, 0, 0.1f, 20, false, link, 0, 20000, sr);
            for (int i = 0; i < static_cast<int>(sr * 0.1); ++i) advanced.gain(1.0f, 0.01f);
            assert(close(advanced.reductionDb(0), 18.0f, 0.02f));
            assert(close(advanced.reductionDb(1), 18.0f * link / 100.0f, 0.02f));
        }
        advanced.reset();
        advanced.configure(-24, 4, 0, 0.1f, 20, false, 0, 0, 20000, sr);
        for (int i = 0; i < static_cast<int>(sr * 0.1); ++i) advanced.gain(0.01f, 1.0f, true);
        assert(close(advanced.reductionDb(0), advanced.reductionDb(1), 0.001f));
        // RMS reads a sine's energy (~-3 dB relative to peak).
        advanced.reset();
        advanced.configure(-24, 4, 0, 0.1f, 100, true, 100, 0, 20000, sr);
        for (int i = 0; i < static_cast<int>(sr * 0.3); ++i)
        {
            const float x = std::sin(static_cast<float>(i * 6283.185307179586 / sr));
            advanced.gain(x, x);
        }
        assert(advanced.reductionDb(0) > 15.0f && advanced.reductionDb(0) < 16.6f);
        {
            // Program-dependent compressor release: short bursts and extended
            // compression reach the same reduction but recover differently.
            AdvancedCompressor shortAuto, longAuto, manual;
            shortAuto.configure(-24, 4, 0, 0.1f, 100, false, 100, 0, 20000, sr, true);
            longAuto.configure(-24, 4, 0, 0.1f, 100, false, 100, 0, 20000, sr, true);
            manual.configure(-24, 4, 0, 0.1f, 100, false, 100, 0, 20000, sr, false);
            const int shortBurst = static_cast<int>(sr * 0.005);
            const int longBurst = static_cast<int>(sr * 0.7);
            for (int i = 0; i < shortBurst; ++i)
            {
                const auto automatic = shortAuto.gain(1.0f, 0.1f);
                const auto fixed = manual.gain(1.0f, 0.1f);
                // Auto affects release only, not the initial attack.
                assert(automatic == fixed);
            }
            for (int i = 0; i < longBurst; ++i) longAuto.gain(1.0f, 0.1f);
            assert(close(shortAuto.reductionDb(0), longAuto.reductionDb(0), 0.02f));
            const float initial = manual.reductionDb(0);
            for (int i = 0; i < static_cast<int>(sr * 0.03); ++i)
            {
                shortAuto.gain(0, 0);
                longAuto.gain(0, 0);
                manual.gain(0, 0);
            }
            assert(close(manual.reductionDb(0), initial * std::exp(-0.3f), 0.03f));
            assert(shortAuto.reductionDb(0) < manual.reductionDb(0) - 2.0f);
            assert(longAuto.reductionDb(0) > manual.reductionDb(0) + 1.0f);
            assert(shortAuto.reductionDb(0) == shortAuto.reductionDb(1));
            assert(longAuto.reductionDb(0) == longAuto.reductionDb(1));
            // Independent stereo histories distinguish short and sustained
            // demand; full linkage and mono retain one shared envelope.
            AdvancedCompressor stereoAuto, linkedAuto, monoAuto;
            stereoAuto.configure(-24, 4, 0, 0.1f, 100, false, 0, 0, 20000, sr, true);
            linkedAuto.configure(-24, 4, 0, 0.1f, 100, false, 100, 0, 20000, sr, true);
            monoAuto.configure(-24, 4, 0, 0.1f, 100, false, 0, 0, 20000, sr, true);
            for (int i = 0; i < longBurst; ++i)
            {
                const float right = i >= longBurst - shortBurst ? 1.0f : 0.0f;
                stereoAuto.gain(1.0f, right);
                const auto shared = linkedAuto.gain(1.0f, right);
                const auto monoGain = monoAuto.gain(1.0f, right, true);
                assert(shared[0] == shared[1] && monoGain[0] == monoGain[1]);
            }
            assert(close(stereoAuto.reductionDb(0), stereoAuto.reductionDb(1), 0.02f));
            for (int i = 0; i < static_cast<int>(sr * 0.03); ++i)
            {
                stereoAuto.gain(0, 0);
                const auto shared = linkedAuto.gain(0, 0);
                const auto monoGain = monoAuto.gain(0, 0, true);
                assert(shared[0] == shared[1] && monoGain[0] == monoGain[1]);
            }
            assert(stereoAuto.reductionDb(0) > stereoAuto.reductionDb(1) + 3.0f);
            // Live switching retains the envelope and has a warmed programme
            // history; automatic recovery cannot exceed the fast/slow bounds.
            AdvancedCompressor switching;
            switching.configure(-24, 4, 0, 0.1f, 100, false, 100, 0, 20000, sr);
            for (int i = 0; i < longBurst; ++i) switching.gain(1.0f, 1.0f);
            float previous = switching.reductionDb(0);
            switching.configure(-24, 4, 0, 0.1f, 100, false, 100, 0, 20000, sr, true);
            for (int i = 0; i < static_cast<int>(sr * 0.2); ++i)
            {
                if (i % 331 == 0)
                    switching.configure(-24, 4, 0, 0.1f, 100, false, 100, 0, 20000, sr, (i / 331) % 2 == 0);
                switching.gain(0, 0);
                const float next = switching.reductionDb(0);
                assert(std::isfinite(next) && next <= previous);
                assert(next >= previous * timeCoefficient(35, sr) - 0.00001f);
                assert(next <= previous * timeCoefficient(300, sr) + 0.00001f);
                previous = next;
            }
            // RMS and filtered-key operation retain finite and bounded gain
            // throughout rapid link and auto-release automation.
            for (int i = 0; i < 2000; ++i)
            {
                switching.configure(-30, 8, 5, 0.1f, 5.0f, true, static_cast<float>(i % 101),
                    100, 6000, sr, (i % 3) != 0);
                const auto out = switching.gain(std::sin(static_cast<float>(i) * 0.13f), -0.3f);
                for (float gain : out) assert(std::isfinite(gain) && gain > 0.0f && gain <= 1.0f);
            }
            switching.reset();
            assert(switching.reductionDb(0) == 0.0f && switching.reductionDb(1) == 0.0f);
        }
        {
            // The monitor observes the very same filtered detector signal
            // without reprocessing it or altering the gain envelope.
            AdvancedCompressor monitorComp;
            Expander monitorExp;
            DetectorFilter monitorReference;
            monitorComp.configure(-24, 4, 0, 1, 100, false, 100, 250, 6000, sr);
            monitorExp.configure(-40, 2, 60, 5, 20, 100, 3, false, sr, 250, 6000);
            monitorReference.configure(250, 6000, sr);
            for (int i = 0; i < static_cast<int>(sr * 0.1); ++i)
            {
                const float l = 0.3f * std::sin(static_cast<float>(i) * 0.013f);
                const float r = 0.2f * std::cos(static_cast<float>(i) * 0.1f);
                const auto referenceKey = monitorReference.process(l, r);
                monitorComp.gain(l, r);
                // Explicit external key: the detector sees only l/r, not main.
                monitorExp.gain(1.0f, -1.0f, l, r, 1.0f);
                assert(monitorComp.filteredKey() == referenceKey);
                assert(monitorExp.filteredKey() == referenceKey);
            }
            monitorComp.reset(); monitorExp.reset();
            const SidechainAudition::Stereo silent {};
            assert(monitorComp.filteredKey() == silent && monitorExp.filteredKey() == silent);

            // Off is exact normal audio, even with a loud sidechain.
            SidechainAudition listen;
            listen.prepare(sr);
            const SidechainAudition::Stereo normal { 0.3f, -0.6f };
            const SidechainAudition::Stereo compKey { 0.6f, -0.2f };
            const SidechainAudition::Stereo expKey { -0.4f, 0.8f };
            const int settled = static_cast<int>(sr * 0.025);
            assert(listen.process(normal, compKey, expKey, 1.0f) == normal);
            listen.setTarget(AuditionSource::compressor);
            const auto first = listen.process(normal, compKey, expKey, 1.0f);
            assert(close(first[1], normal[1], 0.002f));
            SidechainAudition::Stereo result {};
            for (int i = 0; i < settled; ++i) result = listen.process(normal, compKey, expKey, 1.0f);
            assert(result == (SidechainAudition::Stereo { 0.3f, -0.1f }));
            // OUT controls monitor level; mono hears either key channel.
            result = listen.process(normal, compKey, expKey, 0.5f, true);
            assert(close(result[0], 0.05f) && close(result[1], 0.05f));
            listen.setTarget(AuditionSource::expander);
            for (int i = 0; i < settled; ++i) result = listen.process(normal, compKey, expKey, 1.0f);
            assert(result == (SidechainAudition::Stereo { -0.2f, 0.4f }));
            result = listen.process(normal, compKey, { -64.0f, 64.0f }, 8.0f);
            assert(result == (SidechainAudition::Stereo { -1.0f, 1.0f }));
            // A connected but silent key is silence, not internal fallback.
            assert(listen.process(normal, compKey, silent, 1.0f) == silent);
            for (int i = 0; i < 1000; ++i)
            {
                listen.setTarget(static_cast<AuditionSource>((i / 19) % 3));
                result = listen.process(normal, compKey, expKey, 1.0f);
                assert(std::isfinite(result[0]) && std::isfinite(result[1]));
                assert(std::abs(result[0]) <= 1.0f && std::abs(result[1]) <= 1.0f);
            }
            listen.setTarget(AuditionSource::off);
            for (int i = 0; i < settled; ++i) result = listen.process(normal, compKey, expKey, 1.0f);
            assert(result == normal);
            listen.setTarget(AuditionSource::compressor);
            listen.process(normal, compKey, expKey, 1.0f);
            listen.reset();
            assert(listen.process(normal, compKey, expKey, 1.0f) == normal);
        }
        DetectorFilter filter;
        for (const auto& test : std::array<std::array<float, 3>, 2> {{
            {{500.0f, 20000.0f, 20.0f}}, {{0.0f, 1000.0f, 10000.0f}} }})
        {
            filter.reset(); filter.configure(test[0], test[1], sr);
            double energy = 0.0;
            const auto n = static_cast<int>(sr * 0.5);
            for (int i = 0; i < n; ++i)
            {
                const float x = std::sin(static_cast<float>(i * 6.283185307179586 * test[2] / sr));
                const auto filtered = filter.process(x, x);
                if (i > n / 2) energy += filtered[0] * filtered[0];
                assert(filtered[0] == filtered[1]);
            }
            assert(std::sqrt(energy / (n / 2)) < 0.2);
        }
        filter.reset(); filter.configure(0, 20000, sr);
        assert(filter.process(0.123f, -0.456f) == (DetectorFilter::Stereo {0.123f, -0.456f}));
        advanced.reset();
        advanced.configure(-24, 4, 0, 0.1f, 20, false, 100, 0, 20000, sr);
        // A silent key opens the compressor; a loud external key ducks it.
        for (int i = 0; i < static_cast<int>(sr * 0.1); ++i) advanced.gain(0.0f, 0.0f);
        assert(advanced.reductionDb(0) == 0.0f);
        for (int i = 0; i < static_cast<int>(sr * 0.1); ++i) advanced.gain(1.0f, 1.0f);
        assert(close(advanced.reductionDb(0), 18.0f, 0.02f));
        assert(close(automaticMakeupDb(-24, 4, 0), 9.0f));
        assert(close(automaticMakeupDb(-60, 20, 0), 18.0f));
        assert(close(automaticMakeupDb(-24, 1, 0), 0.0f));
        Expander exp;
        exp.configure(-40, 2, 60, 5, 30, 100, 3, false, sr);
        for (int i = 0; i < static_cast<int>(sr * 2); ++i)
            exp.gain(fromDb(-50.0f), 0.0f);
        assert(close(exp.reductionDb(), 10.0f, 0.02f));
        // A loud right channel opens the linked detector and restores unity.
        for (int i = 0; i < static_cast<int>(sr * 0.1); ++i)
            exp.gain(0.0f, fromDb(-20.0f));
        assert(exp.reductionDb() < 0.01f);
        // Hysteresis keeps it open below the opening threshold.
        for (int i = 0; i < static_cast<int>(sr * 0.1); ++i)
            exp.gain(fromDb(-42.0f), 0.0f);
        assert(exp.reductionDb() < 0.01f);
        // Hold must prevent closure for its complete requested duration.
        for (int i = 0; i < static_cast<int>(sr * 0.025); ++i)
            exp.gain(0.0f, 0.0f);
        assert(exp.reductionDb() < 0.01f);
        for (int i = 0; i < static_cast<int>(sr * 0.15); ++i)
            exp.gain(0.0f, 0.0f);
        assert(exp.reductionDb() > 10.0f && exp.reductionDb() < 60.0f);
        exp.reset();
        exp.configure(-40, 1, 40, 0.1f, 0, 5, 0, true, sr);
        for (int i = 0; i < static_cast<int>(sr * 0.15); ++i)
            exp.gain(fromDb(-60.0f), 0.0f);
        assert(close(exp.reductionDb(), 40.0f, 0.02f));
        assert(close(exp.gain(0.0f, 0.0f), fromDb(-40.0f), 0.0001f));
        for (int i = 0; i < static_cast<int>(sr * 0.01); ++i)
            exp.gain(0.0f, 0.5f);
        assert(exp.reductionDb() < 0.01f);
        // Expander detector changes are opt-in. The neutral signal and
        // explicitly bypassed filters produce identical gain trajectories.
        Expander neutralExp, explicitExp;
        neutralExp.configure(-30, 3, 60, 2, 15, 60, 3, false, sr);
        explicitExp.configure(-30, 3, 60, 2, 15, 60, 3, false, sr, 0, 20000);
        for (int i = 0; i < 10000; ++i)
        {
            const float l = 0.15f * std::sin(static_cast<float>(i) * 0.017f);
            const float r = 0.07f * std::cos(static_cast<float>(i) * 0.021f);
            assert(neutralExp.gain(l, r) == explicitExp.gain(l, r, 1.0f, -1.0f, 0.0f));
        }
        // Detector-only highpass rejects bass, lowpass rejects treble.
        // A passband key must still open either mode. The hold covers the
        // zero crossings at each tested frequency.
        const auto reductionFor = [sr](float frequency, float hp, float lp, bool gateMode, bool external, bool rms = false, bool autoRel = false)
        {
            Expander filtered;
            filtered.configure(-20, 3, 40, 0.1f, 15, 5, 0, gateMode, sr, hp, lp, rms, autoRel);
            for (int i = 0; i < static_cast<int>(sr * 0.4); ++i)
            {
                const float tone = 0.4f * static_cast<float>(std::sin(
                    6.283185307179586 * frequency * static_cast<double>(i) / sr));
                if (external) filtered.gain(0.7f, -0.7f, tone, tone, 1.0f);
                else filtered.gain(tone, tone);
            }
            return filtered.reductionDb();
        };
        for (const bool gateMode : { false, true })
            for (const bool external : { false, true })
            {
                assert(reductionFor(40, 0, 20000, gateMode, external) < 0.01f);
                assert(reductionFor(40, 1000, 20000, gateMode, external) > 15.0f);
                assert(reductionFor(2500, 1000, 20000, gateMode, external) < 0.01f);
                assert(reductionFor(12000, 0, 1000, gateMode, external) > 10.0f);
                assert(reductionFor(200, 0, 1000, gateMode, external) < 0.01f);
                assert(reductionFor(40, 1000, 20000, gateMode, external, true, true) > 15.0f);
                assert(reductionFor(2500, 1000, 20000, gateMode, external, true, true) < 0.01f);
            }
        // A silent external key is valid and closes the gate even over a
        // loud main input. A loud key on the right opens it while a silent
        // main input remains silent (only gain is returned).
        Expander keyed, internal;
        keyed.configure(-20, 2, 40, 0.1f, 0, 5, 0, true, sr);
        internal.configure(-20, 2, 40, 0.1f, 0, 5, 0, true, sr);
        for (int i = 0; i < static_cast<int>(sr * 0.15); ++i)
        {
            keyed.gain(0.7f, -0.3f, 0.0f, 0.0f, 1.0f);
            internal.gain(0.7f, -0.3f);
        }
        assert(close(keyed.reductionDb(), 40.0f, 0.02f));
        assert(internal.reductionDb() == 0.0f);
        for (int i = 0; i < static_cast<int>(sr * 0.02); ++i)
        {
            const float gain = keyed.gain(0.0f, 0.0f, 0.0f, 0.75f, 1.0f);
            assert(0.0f * gain == 0.0f);
        }
        assert(keyed.reductionDb() < 0.01f);
        // Smooth filter and key automation must never yield invalid gain,
        // boost the main signal, or exceed the chosen attenuation range.
        for (int i = 0; i < 3000; ++i)
        {
            const float fraction = static_cast<float>(i % 101) * 0.01f;
            if (i % 64 == 0) keyed.configure(-30, 3, 40, 1, 15, 20, 3, false, sr,
                fraction * 1000.0f, 1000.0f + fraction * 19000.0f);
            const float gain = keyed.gain(0.1f, -0.2f, 0.8f, -0.3f, fraction);
            assert(std::isfinite(gain) && gain <= 1.0f && gain >= fromDb(-40.0f) - 0.000001f);
        }
        // Expander optional detector and programme-dependent closing.
        for (const bool gateMode : { false, true })
        {
            Expander expPeak, expRms, expRmsReference;
            expPeak.configure(-20, 4, 40, 0.1f, 0, 5, 0, gateMode, sr);
            expRms.configure(-20, 4, 40, 0.1f, 0, 5, 0, gateMode, sr, 0, 20000, true);
            expRmsReference.configure(-20, 4, 40, 0.1f, 0, 5, 0, gateMode, sr);
            for (int i = 0; i < static_cast<int>(sr * 0.2); ++i)
            {
                expPeak.gain(0,0); expRms.gain(0,0); expRmsReference.gain(0,0);
            }
            const float beforePulse = expRms.reductionDb();
            expPeak.gain(0,0.5f); expRms.gain(0,0.5f);
            assert(expPeak.reductionDb() < beforePulse - 1.0f);
            assert(expRms.reductionDb() > expPeak.reductionDb());
            // Reference uses independent channel mean-square detectors, with
            // the existing linked peak gate fed their square roots directly.
            expRms.reset();
            expRms.configure(-20, 4, 40, 0.1f, 15, 50, 3, gateMode, sr, 0, 20000, true);
            expRmsReference.reset();
            expRmsReference.configure(-20, 4, 40, 0.1f, 15, 50, 3, gateMode, sr);
            std::array<float,2> expPower {};
            const float expRmsCoeff = timeCoefficient(10, sr);
            for (int i = 0; i < static_cast<int>(sr * 0.15); ++i)
            {
                const float right = 0.5f * std::sin(static_cast<float>(i)*0.13f);
                const float left = 0.03f * std::sin(static_cast<float>(i)*0.07f);
                const std::array<float,2> samples {left,right};
                for (std::size_t ch=0; ch<2; ++ch)
                {
                    const float square = samples[ch]*samples[ch];
                    expPower[ch] = square + expRmsCoeff*(expPower[ch]-square);
                }
                const auto actual = expRms.gain(0.35f,-0.2f,left,right,1);
                const auto expected = expRmsReference.gain(std::sqrt(expPower[0]),std::sqrt(expPower[1]));
                assert(actual == expected);
                assert((expRms.filteredKey() == DetectorFilter::Stereo {left,right}));
            }
            assert(expRms.reductionDb() < 0.01f);

            // Short hits close faster than manual; long sustained signals
            // close more slowly. Neither changes the exact hold duration.
            for (const bool sustained : { false,true })
            {
                Expander expManual, expAuto;
                const float holdMs = 10.0f;
                expManual.configure(-20, 3, 40, 0.1f, holdMs, 100, 3, gateMode, sr);
                expAuto.configure(-20, 3, 40, 0.1f, holdMs, 100, 3, gateMode, sr, 0, 20000, false, true);
                for (int i=0; i<static_cast<int>(sr*(sustained ? 0.5 : 0.002)); ++i)
                    assert(expManual.gain(0,0.5f) == expAuto.gain(0,0.5f));
                // In the hysteresis window, the existing open latch stays open.
                assert(expManual.gain(fromDb(-22),0) == 1.0f);
                assert(expAuto.gain(fromDb(-22),0) == 1.0f);
                for (int i=0; i<static_cast<int>(std::llround(sr*holdMs*0.001)); ++i)
                    assert(expManual.gain(0,0) == 1.0f && expAuto.gain(0,0) == 1.0f);
                for (int i=0; i<static_cast<int>(sr*0.02); ++i)
                {
                    expManual.gain(0,0); expAuto.gain(0,0);
                }
                if (sustained) assert(expAuto.reductionDb() < expManual.reductionDb() - 1.0f);
                else assert(expAuto.reductionDb() > expManual.reductionDb() + 1.0f);
                const float priorReduction = expAuto.reductionDb();
                expAuto.gain(1,0);
                assert(close(expAuto.reductionDb(), timeCoefficient(0.1f,sr)*priorReduction, 0.001f));
            }
            // Warm mode changes: enable both while a sustained key is open.
            Expander liveExp, autoReference;
            liveExp.configure(-20, 3, 40, 0.1f, 10, 100, 3, gateMode, sr);
            autoReference.configure(-20, 3, 40, 0.1f, 10, 100, 3, gateMode, sr, 0, 20000, true, true);
            for (int i=0; i<static_cast<int>(sr*0.5); ++i)
            {
                liveExp.gain(0,0.5f); autoReference.gain(0,0.5f);
            }
            liveExp.configure(-20, 3, 40, 0.1f, 10, 100, 3, gateMode, sr, 0, 20000, true, true);
            for (int i=0; i<static_cast<int>(sr*0.012); ++i)
                assert(liveExp.gain(0,0.5f) == 1.0f);
            // The warm RMS state and active-programme history should track the
            // already-enabled path with no spike or false closure.
            for (int i=0; i<static_cast<int>(sr*0.1); ++i)
            {
                const float actual = liveExp.gain(0,0);
                const float expected = autoReference.gain(0,0);
                assert(close(actual,expected,0.002f));
            }
            for (int i=0; i<2000; ++i)
            {
                const float fraction = static_cast<float>(i%101)*0.01f;
                liveExp.configure(-30, 3, 40, 1, 15, 20, 3, gateMode,sr,
                                  fraction*1000,1000+fraction*19000,i%2!=0,i%3==0);
                const float actual = liveExp.gain(0.1f,-0.2f,0.8f,-0.3f,fraction);
                assert(std::isfinite(actual) && actual <= 1.0f && actual >= fromDb(-40)-0.000001f);
            }
        }
        // Expander link endpoints, partial link, independent key timers and
        // programme histories, warm automation and mono compatibility.
        for (const bool gateMode : { false,true })
            for (const bool rmsMode : { false,true })
                for (const bool adaptiveMode : { false,true })
                {
                    Expander fullyLinked, independentExp, halfLinked, ownLeft, ownRight, monoExp;
                    const auto configureLink = [&](Expander& stage, float link)
                    {
                        stage.configure(-24, 4, 40, 0.2f, 13, 70, 3, gateMode, sr,
                                        100, 10000, rmsMode, adaptiveMode, link);
                    };
                    configureLink(fullyLinked,100); configureLink(independentExp,0);
                    configureLink(halfLinked,50); configureLink(ownLeft,100);
                    configureLink(ownRight,100); configureLink(monoExp,0);
                    bool differs = false;
                    const int n = static_cast<int>(sr*0.24);
                    for (int i=0; i<n; ++i)
                    {
                        const float kl = (i<n/2 ? 0.8f : 0.005f)*std::sin(static_cast<float>(i)*0.13f);
                        const float kr = (i<n/3 ? 0.001f : 0.4f)*std::cos(static_cast<float>(i)*0.17f);
                        const auto linked = fullyLinked.stereoGain(0.2f,-0.2f,kl,kr,1);
                        const auto independent = independentExp.stereoGain(0.2f,-0.2f,kl,kr,1);
                        const auto half = halfLinked.stereoGain(0.2f,-0.2f,kl,kr,1);
                        const auto monoLinked = monoExp.stereoGain(0.2f,0.2f,kl,kr,1,true);
                        assert(linked[0]==linked[1] && linked==monoLinked);
                        assert(independent[0]==ownLeft.gain(0.2f,0.2f,kl,kl,1));
                        assert(independent[1]==ownRight.gain(0.2f,0.2f,kr,kr,1));
                        assert(fullyLinked.filteredKey()==independentExp.filteredKey());
                        for (std::size_t ch=0;ch<2;++ch)
                        {
                            const float own=independentExp.reductionDb(ch);
                            const float shared=fullyLinked.reductionDb(ch);
                            assert(close(halfLinked.reductionDb(ch), own+0.5f*(shared-own), 0.00001f));
                            assert(close(half[ch], fromDb(-halfLinked.reductionDb(ch)), 0.00001f));
                            assert(independent[ch]<=1.0f && independent[ch]>=fromDb(-40)-0.000001f);
                        }
                        differs |= std::abs(independentExp.reductionDb(0)-independentExp.reductionDb(1))>3.0f;
                    }
                    assert(differs);
                    // Change fully linked to independent; both states have
                    // been running in the background so endpoints coincide.
                    configureLink(fullyLinked,0);
                    for (int i=0;i<static_cast<int>(sr*0.012);++i)
                    {
                        const float key=0.7f*std::sin(static_cast<float>(i)*0.1f);
                        const auto g=fullyLinked.stereoGain(0.2f,-0.2f,key,0,1);
                        independentExp.stereoGain(0.2f,-0.2f,key,0,1);
                        assert(std::isfinite(g[0]) && std::isfinite(g[1]));
                    }
                    assert(fullyLinked.stereoGain(0.2f,-0.2f,0.5f,0,1)==independentExp.stereoGain(0.2f,-0.2f,0.5f,0,1));
                    // Repeated live changes do not reset detectors or latches.
                    for (int i=0;i<1000;++i)
                    {
                        if (i%32==0) configureLink(fullyLinked, static_cast<float>(i%101));
                        for (float g : fullyLinked.stereoGain(0.3f,-0.01f))
                            assert(std::isfinite(g) && g>=fromDb(-40)-0.000001f && g<=1.0f);
                    }
                }
        // Soft-knee static targets, filtered key independence, per-channel
        // linking and live changes. Gate mode ignores the knee exactly.
        for (bool rmsMode : {false,true})
            for (bool autoMode : {false,true})
            {
                Expander softExp, hardExp, gateSoft, gateHard;
                const auto configure = [&](Expander& e,bool gateMode,float knee)
                {
                    e.configure(-30,3,40,0.1f,0,5,0,gateMode,sr,0,20000,rmsMode,autoMode,0,knee);
                };
                configure(softExp,false,12); configure(hardExp,false,0);
                configure(gateSoft,true,12); configure(gateHard,true,0);
                const float l=fromDb(-36),r=fromDb(-48);
                for (int i=0;i<static_cast<int>(sr*0.3);++i)
                {
                    softExp.stereoGain(0.5f,0.5f,l,r,1); hardExp.stereoGain(0.5f,0.5f,l,r,1);
                    assert(gateSoft.stereoGain(0.5f,0.5f,l,r,1)==gateHard.stereoGain(0.5f,0.5f,l,r,1));
                    assert(softExp.filteredKey()==hardExp.filteredKey());
                }
                assert(close(softExp.reductionDb(0),9.0f,0.03f));
                assert(close(hardExp.reductionDb(0),12.0f,0.03f));
                assert(close(softExp.reductionDb(1),36.0f,0.03f));
                assert(softExp.reductionDb(1)==hardExp.reductionDb(1));
                const auto prior=softExp.reductionDb(0);
                configure(softExp,false,0);
                softExp.stereoGain(0.5f,0.5f,l,r,1);
                assert(std::abs(softExp.reductionDb(0)-prior)<0.02f);
                for(int i=0;i<static_cast<int>(sr*0.2);++i)
                    softExp.stereoGain(0.5f,0.5f,l,r,1);
                assert(close(softExp.reductionDb(0),12.0f,0.03f));
                for(int i=0;i<1000;++i)
                {
                    if(i%31==0) configure(softExp,false,expanderKneeWidth((i/31)%4));
                    for(float g:softExp.stereoGain(0.3f,-0.01f))
                        assert(std::isfinite(g) && g>=fromDb(-40)-0.000001f && g<=1.0f);
                }
            }
        // Hysteresis and hold still preserve unity before closure even
        // with a soft knee selected.
        {
            Expander softHold;
            softHold.configure(-30,3,40,0.1f,20,10,3,false,sr,0,20000,false,false,100,12);
            assert(softHold.gain(0.5f,0)==1.0f);
            assert(softHold.gain(fromDb(-32),0)==1.0f);
            for(int i=0;i<static_cast<int>(std::llround(sr*0.02));++i)
                assert(softHold.gain(fromDb(-36),0)==1.0f);
            assert(softHold.gain(fromDb(-36),0)<1.0f);
        }
        // Independent held markers retain a momentary peak for 1.5 s,
        // then fall by 24 dB/s, regardless of block length/sample rate.
        PeakHold heldMarker, independentPeak;
        assert(signalMeterDb(0.0f) == 0.0f);
        assert(close(signalMeterDb(1.0f), 60.0f));
        assert(signalMeterDb(1.1f) > 60.0f);
        assert(close(signalMeterDb(0.1f), 40.0f));
        assert(signalMeterDb(std::numeric_limits<float>::infinity()) == 0.0f);
        heldMarker.advance(42.0f, 1, sr);
        independentPeak.advance(9.0f, 1, sr);
        heldMarker.advance(10.0f, static_cast<int>(sr), sr);
        assert(heldMarker.value() == 42.0f && independentPeak.value() == 9.0f);
        heldMarker.advance(0.0f, static_cast<int>(sr * 0.5), sr);
        assert(close(heldMarker.value(), 42.0f));
        heldMarker.advance(0.0f, static_cast<int>(sr * 0.25), sr);
        assert(close(heldMarker.value(), 36.0f, 0.001f));
        heldMarker.advance(39.0f, 1, sr);
        heldMarker.advance(0.0f, static_cast<int>(sr), sr);
        assert(heldMarker.value() == 39.0f);
        heldMarker.reset();
        assert(heldMarker.value() == 0.0f);
        heldMarker.advance(62.0f, 1, sr);
        heldMarker.advance(0.0f, static_cast<int>(sr * 5), sr);
        assert(heldMarker.value() == 0.0f);
        // A block peak rises immediately and decays by elapsed audio time,
        // even if the host changes its block size.
        assert(close(peakMeterEnvelope(0.1f, 1.25f, peakMeterDecay(64, sr)), 1.25f));
        assert(close(peakMeterEnvelope(0.5f, 0.0f, peakMeterDecay(static_cast<int>(sr * 0.3), sr)),
            0.5f * std::exp(-1.0f)));
        const float splitDecay = peakMeterDecay(128, sr) * peakMeterDecay(512, sr);
        assert(close(splitDecay, peakMeterDecay(640, sr)));
        assert(peakMeterEnvelope(0.0f, std::numeric_limits<float>::infinity(), 0.9f) == 0.0f);
        assert(peakMeterEnvelope(0.00001f, 0.0f, 0.9f) == 0.0f);
        // Two independent meter channels retain different peaks.
        assert(close(peakMeterEnvelope(0.0f, 0.9f, 0.9f), 0.9f));
        assert(close(peakMeterEnvelope(0.0f, 0.2f, 0.9f), 0.2f));
        Limiter limiter;
        limiter.configure(-1.0f, 100.0f, sr);
        const float ceiling = fromDb(-1.0f);
        auto limited = limiter.process(2.0f, -0.5f);
        assert(close(limited[0], ceiling));
        assert(close(limited[1], -ceiling * 0.25f));
        assert(close(limiter.reductionDb(), toDb(2.0f / ceiling)));
        const float startGain = ceiling / 2.0f;
        for (int i = 0; i < static_cast<int>(sr * 0.1); ++i)
            limited = limiter.process(0.1f, -0.05f);
        assert(close(limited[0], 0.1f * (1.0f + (startGain - 1.0f) * std::exp(-1.0f)), 0.0001f));
        limiter.reset();
        assert(close(limiter.process(0.1f, -0.2f)[1], -0.2f));
        // Independent threshold attenuation/drive and ceiling.
        const float drive = fromDb(-1.0f - (-12.0f));
        limiter.reset();
        assert(close(limiter.process(fromDb(-12.0f) * drive, 0.0f)[0], ceiling));
        for (int i = 0; i < 10000; ++i)
        {
            limited = limiter.process(40.0f * std::sin(static_cast<float>(i)), -0.6f);
            assert(std::isfinite(limited[0]) && std::isfinite(limited[1]));
            assert(std::abs(limited[0]) <= ceiling && std::abs(limited[1]) <= ceiling);
        }
        // New settings leave the previous linked/manual algorithm intact.
        limiter.reset();
        float legacyGain = 1.0f;
        const float legacyRelease = timeCoefficient(100.0f, sr);
        for (int i = 0; i < 10000; ++i)
        {
            const float l = 2.0f * std::sin(static_cast<float>(i) * 0.037f);
            const float r = 3.0f * std::cos(static_cast<float>(i) * 0.029f);
            const float peak = std::max(std::abs(l), std::abs(r));
            const float target = peak > ceiling ? ceiling / peak : 1.0f;
            legacyGain = target < legacyGain ? target : target + legacyRelease * (legacyGain - target);
            limited = limiter.process(l, r);
            assert(close(limited[0], std::clamp(l * legacyGain, -ceiling, ceiling), 0.000001f));
            assert(close(limited[1], std::clamp(r * legacyGain, -ceiling, ceiling), 0.000001f));
            assert(limiter.reductionDb(0) == limiter.reductionDb(1));
        }
        // Link extremes, intermediate link, and mono.
        limiter.reset();
        limited = limiter.process(2.0f, -0.5f, 0.0f);
        assert(close(limited[0], ceiling) && limited[1] == -0.5f);
        assert(limiter.reductionDb(0) > 0.0f && close(limiter.reductionDb(1), 0.0f));
        limited = limiter.process(2.0f, -0.5f, 0.5f);
        assert(close(limited[1], -0.5f * (1.0f + startGain) * 0.5f));
        limited = limiter.process(2.0f, -0.5f, 1.0f);
        assert(close(limited[1], -0.5f * startGain));
        limiter.reset();
        for (int i = 0; i < 3000; ++i)
        {
            const float input = 2.0f * std::sin(static_cast<float>(i) * 0.09f);
            limited = limiter.process(input, input, static_cast<float>(i % 101) * 0.01f, 1.0f);
            assert(close(limited[0], limited[1], 0.000001f));
        }

        // Hold guarantees no recovery for the requested number of samples,
        // but a new higher peak is still limited immediately.
        limiter.reset();
        limiter.configure(-1.0f, 100.0f, sr, 20.0f);
        limiter.process(2.0f, 0.5f);
        const int hold = static_cast<int>(std::lround(0.02 * sr));
        for (int i = 0; i < hold; ++i)
            assert(close(limiter.process(0.5f, 0.5f)[0], 0.5f * startGain, 0.000001f));
        assert(limiter.process(0.5f, 0.5f)[0] > 0.5f * startGain);
        assert(close(limiter.process(4.0f, 0.5f)[0], ceiling));
        limiter.configure(-1.0f, 100.0f, sr, 0.0f);
        assert(limiter.process(0.5f, 0.5f)[0] > 0.5f * ceiling / 4.0f);

        // Adaptive release: isolated transients recover faster than manual,
        // while sustained heavy limiting produces slower recovery.
        Limiter manual, adaptive;
        manual.configure(-1.0f, 100.0f, sr);
        adaptive.configure(-1.0f, 100.0f, sr);
        manual.process(2.0f, 0.5f);
        adaptive.process(2.0f, 0.5f, 1.0f, 1.0f);
        for (int i = 0; i < static_cast<int>(sr * 0.02); ++i)
        {
            manual.process(0.1f, 0.1f);
            adaptive.process(0.1f, 0.1f, 1.0f, 1.0f);
        }
        assert(adaptive.reductionDb() < manual.reductionDb());
        manual.reset(); adaptive.reset();
        for (int i = 0; i < static_cast<int>(sr * 0.5); ++i)
        {
            manual.process(2.0f, 0.5f);
            adaptive.process(2.0f, 0.5f, 1.0f, 1.0f);
        }
        for (int i = 0; i < static_cast<int>(sr * 0.02); ++i)
        {
            manual.process(0.1f, 0.1f);
            adaptive.process(0.1f, 0.1f, 1.0f, 1.0f);
        }
        assert(adaptive.reductionDb() > manual.reductionDb());

        // Sweep linkage, automatic release and hold during extreme asymmetric
        // peaks. Neither channel may exceed a changing ceiling.
        limiter.reset();
        for (int i = 0; i < 12000; ++i)
        {
            const float fraction = static_cast<float>(i % 1001) * 0.001f;
            const float ceilingDb = -24.0f * fraction;
            if (i % 64 == 0)
                limiter.configure(ceilingDb, 5.0f + fraction * 1995.0f, sr, fraction * 100.0f);
            const float lastCeiling = fromDb(-24.0f * static_cast<float>((i / 64 * 64) % 1001) * 0.001f);
            limited = limiter.process(1024.0f * std::sin(static_cast<float>(i) * 0.17f),
                -32.0f * std::cos(static_cast<float>(i) * 0.073f), fraction, 1.0f - fraction);
            assert(std::isfinite(limited[0]) && std::isfinite(limited[1]));
            assert(std::abs(limited[0]) <= lastCeiling + 0.000001f && std::abs(limited[1]) <= lastCeiling + 0.000001f);
        }
        limiter.reset();
        limiter.configure(-1.0f, 100.0f, sr);
        limited = limiter.process(0.1f, -0.2f, 0.5f, 1.0f);
        assert(close(limited[0], 0.1f) && close(limited[1], -0.2f));
        // Compare the fast minimum/average stage to a brute-force reference
        // including initialization and ring wrap. Its output at t+N must
        // never exceed the known safe gain for input sample t.
        {
            LookaheadGain envelope;
            const int maximum = lookaheadSamples(4, sr);
            envelope.prepare(maximum);
            for (int choice = 0; choice < 5; ++choice)
            {
                const int delaySamples = lookaheadSamples(choice, sr);
                const int count = delaySamples * 4 + 130;
                envelope.reset(delaySamples);
                std::vector<float> gains(static_cast<std::size_t>(count));
                std::vector<float> mins(static_cast<std::size_t>(count));
                for (int i = 0; i < count; ++i)
                {
                    const float inputGain = 0.52f + 0.48f * std::sin(static_cast<float>(i) * 0.053f);
                    gains[static_cast<std::size_t>(i)] = inputGain;
                    float minimum = 1.0f;
                    for (int j = std::max(0, i - delaySamples); j <= i; ++j)
                        minimum = std::min(minimum, gains[static_cast<std::size_t>(j)]);
                    mins[static_cast<std::size_t>(i)] = minimum;
                    double average = std::max(0, delaySamples - i);
                    for (int j = std::max(0, i - delaySamples); j <= i; ++j)
                        average += mins[static_cast<std::size_t>(j)];
                    average /= delaySamples + 1;
                    const float actual = envelope.process(inputGain);
                    assert(close(actual, static_cast<float>(average), 0.000001f));
                    if (i >= delaySamples)
                        assert(actual <= gains[static_cast<std::size_t>(i - delaySamples)] + 0.000001f);
                }
            }
            // Each delay choice time-aligns driven, undriven and bypass
            // paths. Choice changes read a warm history, not a new buffer.
            LookaheadDelay delayLine;
            delayLine.prepare(sr);
            const auto frameAt = [](int i)
            {
                if (i < 0) return LookaheadDelay::Frame {};
                const float sample = static_cast<float>(i + 1) * 0.0001f;
                return LookaheadDelay::Frame { { sample, -sample }, { sample * 2, -sample * 2 },
                                              { sample * 0.5f, -sample * 0.5f } };
            };
            for (int i = 0; i < maximum * 3 + 130; ++i)
            {
                const int choice = (i / 83) % 5;
                const int delaySamples = lookaheadSamples(choice, sr);
                delayLine.setDelay(delaySamples);
                assert(delayLine.delaySamples() == delaySamples);
                const auto delayedFrame = delayLine.push(frameAt(i), { 1.0f, 1.0f });
                const auto expected = frameAt(i - delaySamples);
                assert(delayedFrame.raw == expected.raw && delayedFrame.driven == expected.driven
                    && delayedFrame.dry == expected.dry);
                assert(delayLine.gain()[0] == 1.0f && delayLine.gain()[1] == 1.0f);
            }
            delayLine.reset();
            delayLine.setDelay(maximum);
            const auto cleared = delayLine.push(frameAt(0), { 1.0f, 1.0f });
            assert(cleared.raw == LookaheadDelay::Stereo {});

            // A single loud transient ramps gain before the delayed peak,
            // with exact Off response, coherent mono/stereo linking, safety
            // and the untouched quiet channel when unlinked.
            for (int choice = 0; choice < 5; ++choice)
                for (float link : { 0.0f, 0.5f, 1.0f })
                {
                    Limiter testLimiter, referenceLimiter;
                    testLimiter.configure(-1.0f, 100, sr, 10);
                    referenceLimiter.configure(-1.0f, 100, sr, 10);
                    delayLine.reset();
                    const int delaySamples = lookaheadSamples(choice, sr);
                    delayLine.setDelay(delaySamples);
                    const int peak = delaySamples * 2 + 120;
                    float previousGain = 1.0f;
                    for (int i = 0; i < peak + delaySamples + 500; ++i)
                    {
                        const float l = i == peak ? 2.0f : 0.1f, r = -0.2f;
                        const auto immediate = testLimiter.process(l, r, link, 1.0f);
                        const auto delayedFrame = delayLine.push({ { l,r }, { l,r }, { l,r } },
                            { testLimiter.meterGain(0), testLimiter.meterGain(1) });
                        const auto result = delaySamples == 0 ? immediate
                            : testLimiter.applyLookahead(delayedFrame.driven, delayLine.gain(), link);
                        assert(std::abs(result[0]) <= ceiling && std::abs(result[1]) <= ceiling);
                        if (delaySamples == 0)
                            assert(result == referenceLimiter.process(l, r, link, 1.0f));
                        else
                        {
                            if (i == peak - 1) assert(testLimiter.meterGain(0) == 1.0f);
                            if (i >= peak && i <= peak + delaySamples)
                            {
                                const float expected = 1.0f + (startGain - 1.0f)
                                    * static_cast<float>(i - peak + 1) / static_cast<float>(delaySamples + 1);
                                assert(close(testLimiter.meterGain(0), expected, 0.000002f));
                                assert(testLimiter.meterGain(0) < previousGain);
                            }
                            if (i == peak + delaySamples)
                                assert(close(result[0], ceiling, 0.000002f));
                            if (i >= delaySamples && link == 0.0f)
                                assert(result[1] == r);
                            if (link == 1.0f)
                                assert(testLimiter.meterGain(0) == testLimiter.meterGain(1));
                        }
                        previousGain = testLimiter.meterGain(0);
                    }
                }

            // Live changes in lookahead/ceiling/link never produce an
            // unsafe sample. Audio always uses the chosen integer delay.
            Limiter changing;
            delayLine.reset();
            for (int i = 0; i < 10000; ++i)
            {
                const int samples = lookaheadSamples((i / 73) % 5, sr);
                delayLine.setDelay(samples);
                const float amount = static_cast<float>(i % 101) * 0.01f;
                const float limit = -24.0f * amount;
                changing.configure(limit, 5.0f + 100.0f * amount, sr, 10.0f * amount);
                const auto input = frameAt(i);
                const auto immediate = changing.process(input.driven[0], input.driven[1], amount, 1.0f - amount);
                const auto delayedFrame = delayLine.push(input, { changing.meterGain(0), changing.meterGain(1) });
                const auto result = samples == 0 ? immediate
                    : changing.applyLookahead(delayedFrame.driven, delayLine.gain(), amount);
                assert(delayedFrame.dry == frameAt(i - samples).dry);
                for (float value : result)
                    assert(std::isfinite(value) && std::abs(value) <= fromDb(limit));
            }
        }
        WaveformHistory history;
        history.prepare(sr);
        const int stride = static_cast<int>(std::lround(sr * 0.01));
        for (int i = 0; i < stride; ++i) history.push(-0.5f, 1.0f, -0.25f, 0.5f);
        auto wave = history.snapshot();
        assert(close(wave.back().inLow, -0.5f) && close(wave.back().inHigh, 1.0f));
        assert(close(wave.back().outLow, -0.25f) && close(wave.back().outHigh, 0.5f));
        for (size_t bucket = 0; bucket < WaveformHistory::capacity + 5; ++bucket)
            for (int i = 0; i < stride; ++i) history.push(-0.8f, 0.1f, -0.4f, 0.05f);
        wave = history.snapshot();
        assert(close(wave.front().inLow, -0.8f) && close(wave.back().outHigh, 0.05f));
        history.reset();
        assert(history.snapshot().back().inHigh == 0.0f);
        Multiband mb;
        mb.configureCrossovers(250.0f, 2500.0f, sr);
        for (size_t band = 0; band < bandCount; ++band)
            mb.configureBand(band, 0, 1, 0, 10, 100, 0, sr);
        // Unity recombination is exact even as the crossovers move.
        for (int i = 0; i < 12000; ++i)
        {
            if (i == 4000) mb.configureCrossovers(900.0f, 1200.0f, sr);
            const float l = std::sin(static_cast<float>(i) * 0.31f) * 0.7f;
            const float r = std::cos(static_cast<float>(i) * 0.17f) * 0.4f;
            const auto output = mb.process(l, r);
            assert(output[0] == l && output[1] == r);
        }
        // Complementary band reconstruction and frequency selectivity.
        const std::array<float, 3> tones { 40.0f, 800.0f, 10000.0f };
        for (size_t tone = 0; tone < tones.size(); ++tone)
        {
            mb.reset();
            mb.configureCrossovers(250.0f, 2500.0f, sr);
            std::array<double, 3> power {};
            for (int i = 0; i < static_cast<int>(sr * 0.2); ++i)
            {
                const float l = std::sin(static_cast<float>(2.0 * 3.14159265358979323846 * tones[tone] * i / sr));
                const auto bands = mb.split(l, -l * 0.25f);
                assert(close(bands[0][0] + bands[1][0] + bands[2][0], l, 0.00001f));
                for (size_t band = 0; band < bandCount; ++band)
                {
                    assert(close(bands[band][1], -bands[band][0] * 0.25f, 0.00001f));
                    if (i > sr * 0.1) power[band] += bands[band][0] * bands[band][0];
                }
            }
            for (size_t band = 0; band < bandCount; ++band)
                if (band != tone) assert(power[tone] > power[band] * 2.0);
        }
        // Only the low band compresses; left and right remain linked.
        mb.reset();
        mb.configureBand(0, -24, 8, 0, 1, 100, 0, sr);
        for (size_t band = 1; band < bandCount; ++band)
            mb.configureBand(band, 0, 1, 0, 10, 100, 0, sr);
        for (int i = 0; i < static_cast<int>(sr * 0.2); ++i)
        {
            const float l = std::sin(static_cast<float>(2.0 * 3.14159265358979323846 * 40.0 * i / sr));
            const auto output = mb.process(l, l * 0.25f);
            assert(std::isfinite(output[0]) && close(output[1], output[0] * 0.25f, 0.00001f));
        }
        assert(mb.reductionDb(0) > 6.0f && mb.reductionDb(1) == 0.0f && mb.reductionDb(2) == 0.0f);
        mb.reset();
        assert(mb.reductionDb(0) == 0.0f);
        // Independent bypass removes both compression and makeup but never
        // mutes the band. All bypassed bands reconstruct the input exactly.
        mb.reset();
        mb.configureCrossovers(250.0f, 2500.0f, sr);
        for (size_t band = 0; band < bandCount; ++band)
            mb.configureBand(band, -40, 8, 0, 0.1f, 100, 12, sr);
        mb.configureRouting({ true, true, true }, { false, false, false });
        const int settling = static_cast<int>(sr * 0.02);
        for (int i = 0; i < 3000; ++i)
        {
            const float l = 0.75f * std::sin(static_cast<float>(i) * 0.043f);
            const float r = 0.4f * std::cos(static_cast<float>(i) * 0.07f);
            const auto out = mb.process(l, r);
            assert(out[0] == l && out[1] == r);
        }
        for (size_t band = 0; band < bandCount; ++band) assert(mb.reductionDb(band) == 0.0f);

        // With neutral band settings, each solo combination reconstructs only
        // the selected crossover outputs, even when bypass is latched.
        // Multiple solos combine additively; no solo restores all bands.
        Multiband reference;
        reference.configureCrossovers(250.0f, 2500.0f, sr);
        for (size_t band = 0; band < bandCount; ++band)
            mb.configureBand(band, 0, 1, 0, 1, 100, 0, sr);
        for (unsigned mask = 0; mask < 8; ++mask)
        {
            Multiband::BandFlags solo {};
            for (size_t band = 0; band < bandCount; ++band) solo[band] = (mask & (1u << band)) != 0;
            mb.reset();
            reference.reset();
            mb.configureRouting({ true, true, true }, solo);
            for (int i = 0; i < 2000; ++i)
            {
                const float l = 0.7f * std::sin(static_cast<float>(i) * 0.049f);
                const float r = -0.31f * std::cos(static_cast<float>(i) * 0.13f);
                const auto split = reference.split(l, r);
                const auto out = mb.process(l, r);
                Multiband::Stereo expected {};
                for (size_t band = 0; band < bandCount; ++band)
                    if (mask == 0 || solo[band])
                        for (size_t ch = 0; ch < 2; ++ch) expected[ch] += split[band][ch];
                assert(close(out[0], expected[0], 0.000001f) && close(out[1], expected[1], 0.000001f));
            }
        }
        // With only a single band's makeup changed, bypass acts as a local
        // wet/dry blend, and unbypassed bands retain their own treatment.
        mb.reset(); reference.reset();
        mb.configureRouting({ true, false, true }, {});
        for (size_t band = 0; band < bandCount; ++band)
            mb.configureBand(band, 0, 1, 0, 1, 100, 6.0f, sr);
        const float makeup = fromDb(6.0f);
        for (int i = 0; i < 3000; ++i)
        {
            const float l = 0.4f * std::sin(static_cast<float>(i) * 0.17f);
            const float r = -0.25f * l;
            const auto split = reference.split(l, r);
            const auto out = mb.process(l, r);
            assert(close(out[0], l + split[1][0] * (makeup - 1.0f), 0.000001f));
            assert(close(out[1], r + split[1][1] * (makeup - 1.0f), 0.000001f));
        }
        // Solo overrides a latched bypass, including makeup and compressor
        // gain; clearing solo restores the saved bypass without mutation.
        for (size_t selected = 0; selected < bandCount; ++selected)
        {
            Multiband bypassedSolo, normalSolo;
            bypassedSolo.configureCrossovers(250.0f, 2500.0f, sr);
            normalSolo.configureCrossovers(250.0f, 2500.0f, sr);
            Multiband::BandFlags solo {};
            solo[selected] = true;
            const Multiband::BandFlags allBypassed { true, true, true };
            bypassedSolo.configureRouting(allBypassed, {});
            normalSolo.configureRouting({}, solo);
            for (size_t band = 0; band < bandCount; ++band)
            {
                bypassedSolo.configureBand(band, -16, 4, 0, 1, 30, 6, sr);
                normalSolo.configureBand(band, -16, 4, 0, 1, 30, 6, sr);
            }
            for (int i = 0; i < settling; ++i)
            {
                const float input = 0.7f * std::sin(static_cast<float>(i) * 0.078f);
                const auto out = bypassedSolo.process(input, -input);
                normalSolo.process(input, -input);
                assert(out[0] == input && out[1] == -input);
            }
            bypassedSolo.configureRouting(allBypassed, solo);
            assert(bypassedSolo.meterActive(selected));
            double power = 0.0;
            for (int i = 0; i < 2 * settling; ++i)
            {
                const float input = 0.7f * std::sin(static_cast<float>(i) * 0.078f);
                const auto out = bypassedSolo.process(input, -input);
                const auto expected = normalSolo.process(input, -input);
                if (i >= settling)
                {
                    assert(close(out[0], expected[0], 0.00001f) && close(out[1], expected[1], 0.00001f));
                    power += out[0] * out[0];
                }
            }
            assert(power > 0.0001);
            bypassedSolo.configureRouting(allBypassed, {});
            assert(!bypassedSolo.meterActive(selected));
            for (int i = 0; i < 2 * settling; ++i)
            {
                const float input = 0.7f * std::sin(static_cast<float>(i) * 0.078f);
                const auto out = bypassedSolo.process(input, -input);
                if (i >= settling) assert(out[0] == input && out[1] == -input);
            }
        }
        for (size_t band = 0; band < bandCount; ++band)
            mb.configureBand(band, 0, 1, 0, 1, 100, 0, sr);
        // A routing change ramps across 10 ms instead of immediately
        // cutting or boosting a band. Verify the same endpoint after
        // rapid reversals and the final return to unity.
        mb.reset(); reference.reset();
        mb.configureRouting({ true, true, true }, {});
        for (int i = 0; i < settling; ++i)
        {
            mb.process(0.5f, -0.25f);
            reference.split(0.5f, -0.25f);
        }
        mb.configureRouting({ true, true, true }, { false, false, true });
        auto transition = mb.process(0.5f, -0.25f);
        reference.split(0.5f, -0.25f);
        assert(transition[0] > 0.49f);
        for (int i = 0; i < settling; ++i)
        {
            transition = mb.process(0.5f, -0.25f);
            const auto split = reference.split(0.5f, -0.25f);
            if (i == settling - 1)
                assert(close(transition[0], split[2][0], 0.000001f) && close(transition[1], split[2][1], 0.000001f));
        }
        for (int i = 0; i < 100; ++i)
        {
            mb.configureRouting({ true, true, true }, { (i % 2) == 0, false, (i % 2) != 0 });
            transition = mb.process(0.5f, -0.25f);
            assert(std::isfinite(transition[0]) && std::isfinite(transition[1]));
        }
        mb.configureRouting({ true, true, true }, {});
        for (int i = 0; i < settling; ++i) transition = mb.process(0.5f, -0.25f);
        assert(transition[0] == 0.5f && transition[1] == -0.25f);
        // Upward curve is the mirrored soft knee, limited to 24 dB,
        // neutral at ratio 1 and progressively disabled near silence.
        assert(close(upwardBoostDb(-36, -24, 4, 0), 9));
        assert(upwardBoostDb(-12, -24, 4, 0) == 0);
        assert(close(upwardBoostDb(-24, -24, 4, 8), gainReductionDb(24, 24, 4, 8)));
        assert(upwardBoostDb(-80, -24, 20, 0) == 24);
        assert(upwardBoostDb(-90, -24, 20, 0) == 12);
        assert(upwardBoostDb(-100, -24, 20, 0) == 0);
        assert(upwardBoostDb(-40, -24, 1, 24) == 0);
        BandDynamics direction;
        Compressor legacy;
        direction.configure(-24, 4, 6, 1, 20, sr, BandMode::downward);
        legacy.configure(-24, 4, 6, 1, 20, sr);
        for (int i = 0; i < 5000; ++i)
        {
            const float left = 0.5f * std::sin(static_cast<float>(i) * 0.031f);
            const float right = 0.12f * std::cos(static_cast<float>(i) * 0.07f);
            assert(direction.gain(left, right) == legacy.gain(left, right));
            assert(direction.adjustmentDb() == -legacy.reductionDb());
        }
        const int wait = static_cast<int>(sr * 0.25);
        for (const auto mode : { BandMode::upward, BandMode::both })
        {
            direction.reset();
            direction.configure(-24, 4, 0, 1, 20, sr, mode);
            const float quietLevel = fromDb(-36);
            for (int i = 0; i < wait; ++i) direction.gain(quietLevel, -quietLevel);
            assert(close(direction.adjustmentDb(), 9.0f, 0.03f));
            const float loudLevel = fromDb(-12);
            for (int i = 0; i < wait; ++i) direction.gain(loudLevel, -loudLevel);
            assert(close(direction.adjustmentDb(), mode == BandMode::both ? -9.0f : 0.0f, 0.03f));
            for (int i = 0; i < wait; ++i) direction.gain(0, 0);
            assert(close(direction.adjustmentDb(), 0.0f, 0.001f));
        }
        // A live direction change begins with a ramp, not a hard gain jump.
        direction.reset();
        direction.configure(-24, 4, 0, 1, 20, sr, BandMode::downward);
        for (int i = 0; i < wait; ++i) direction.gain(1, -0.5f);
        const float previous = direction.adjustmentDb();
        direction.configure(-24, 4, 0, 1, 20, sr, BandMode::upward);
        direction.gain(1, -0.5f);
        assert(std::abs(direction.adjustmentDb() - previous) < 0.1f);
        for (int i = 0; i < settling; ++i) direction.gain(1, -0.5f);
        assert(close(direction.adjustmentDb(), 0.0f));
        // A quiet soloed band retains upward processing despite bypass.
        Multiband uplift;
        uplift.configureCrossovers(250, 2500, sr);
        uplift.configureBand(0, -24, 4, 0, 1, 20, 0, sr, BandMode::both);
        uplift.configureBand(1, -24, 4, 0, 1, 20, 0, sr, BandMode::upward);
        uplift.configureBand(2, -24, 4, 0, 1, 20, 0, sr, BandMode::downward);
        uplift.configureRouting({ true, true, true }, {});
        for (int i = 0; i < wait; ++i)
        {
            const auto out = uplift.process(fromDb(-36), -fromDb(-36));
            assert(out[0] == fromDb(-36) && out[1] == -fromDb(-36));
        }
        assert(uplift.gainAdjustmentDb(0) == 0.0f);
        uplift.configureRouting({ true, true, true }, { true, false, false });
        Multiband::Stereo boosted {};
        for (int i = 0; i < settling; ++i) boosted = uplift.process(fromDb(-36), -fromDb(-36));
        assert(close(uplift.gainAdjustmentDb(0), 9.0f, 0.03f));
        assert(close(boosted[0], fromDb(-27), 0.0002f));
        assert(close(boosted[1], -fromDb(-27), 0.0002f));
        assert(uplift.reductionDb(0) == 0.0f);
        uplift.configureRouting({ true, true, true }, {});
        for (int i = 0; i < settling; ++i) boosted = uplift.process(fromDb(-36), -fromDb(-36));
        assert(boosted[0] == fromDb(-36) && boosted[1] == -fromDb(-36));
        assert(uplift.gainAdjustmentDb(0) == 0.0f);
        // All nine combinations must reconstruct flat magnitude with
        // matched phase between all three bands, including all-bypassed routing.
        // Use integer-cycle analysis windows to exclude RMS window error.
        for (const auto lowOrder : { CrossoverSlope::gentle, CrossoverSlope::lr12, CrossoverSlope::lr24 })
        for (const auto highOrder : { CrossoverSlope::gentle, CrossoverSlope::lr12, CrossoverSlope::lr24 })
        {
            for (const float frequency : { 50.0f, 250.0f, 800.0f, 2500.0f, 8000.0f })
            {
                Multiband crossover;
                crossover.configureCrossovers(250, 2500, sr, lowOrder, highOrder);
                crossover.configureRouting({ true, true, true }, {});
                const int length = static_cast<int>(sr * 0.1);
                double inputPower = 0, outputPower = 0;
                for (int i = 0; i < length * 2; ++i)
                {
                    const float x = 0.5f * static_cast<float>(std::sin(6.283185307179586 * frequency * i / sr));
                    const auto output = crossover.process(x, -0.5f * x);
                    assert(std::isfinite(output[0]) && std::isfinite(output[1]));
                    assert(close(output[1], -0.5f * output[0], 0.00001f));
                    if (lowOrder == CrossoverSlope::gentle && highOrder == CrossoverSlope::gentle)
                        assert(output[0] == x && output[1] == -0.5f * x);
                    if (i >= length)
                    {
                        inputPower += x * x;
                        outputPower += output[0] * output[0];
                    }
                }
                assert(std::abs(std::sqrt(outputPower / inputPower) - 1.0) < 0.002);
            }
        }
        // Measure leakage from a tone well below/above the relevant crossover.
        // Each increase in order must improve both-sided band isolation.
        const auto leakage = [sr](CrossoverSlope lowOrder, CrossoverSlope highOrder, float hz, std::size_t band)
        {
            Multiband crossover;
            crossover.configureCrossovers(250, 2500, sr, lowOrder, highOrder);
            const int length = static_cast<int>(sr * 0.1);
            double amplitude = 0;
            for (int i = 0; i < length * 2; ++i)
            {
                const float x = static_cast<float>(std::sin(6.283185307179586 * hz * i / sr));
                const auto out = crossover.split(x, x);
                if (i >= length) amplitude += out[band][0] * out[band][0];
            }
            return std::sqrt(amplitude * 2.0 / length);
        };
        for (const auto band : { std::size_t(0), std::size_t(2) })
        {
            const float hz = band == 0 ? 2500.0f : 250.0f;
            const auto other = CrossoverSlope::gentle;
            const auto measure = [&](CrossoverSlope chosen)
            {
                return band == 0 ? leakage(chosen, other, hz, band) : leakage(other, chosen, hz, band);
            };
            const auto gentle = measure(CrossoverSlope::gentle);
            const auto medium = measure(CrossoverSlope::lr12);
            const auto steep = measure(CrossoverSlope::lr24);
            assert(medium < gentle * 0.2 && steep < medium * 0.03);
        }
        // Validate steep split routing (including bypassed solos), then
        // interrupt order changes and return to exact legacy reconstruction.
        for (const auto lowOrder : { CrossoverSlope::gentle, CrossoverSlope::lr12, CrossoverSlope::lr24 })
        for (const auto highOrder : { CrossoverSlope::gentle, CrossoverSlope::lr12, CrossoverSlope::lr24 })
        {
            Multiband routed, splitReference;
            for (auto* test : { &routed, &splitReference })
                test->configureCrossovers(250, 2500, sr, lowOrder, highOrder);
            routed.configureRouting({ true, true, true }, { false, true, false });
            for (int i = 0; i < 3000; ++i)
            {
                const float x = 0.5f * std::sin(static_cast<float>(i) * 0.08f);
                const auto expected = splitReference.split(x, -x);
                const auto out = routed.process(x, -x);
                assert(close(out[0], expected[1][0], 0.000001f));
                assert(close(out[1], expected[1][1], 0.000001f));
            }
            assert(routed.meterActive(1));
            routed.configureRouting({ true, true, true }, {});
            for (int i = 0; i < 8000; ++i)
            {
                if (i % 113 == 0)
                    routed.configureCrossovers(40.0f + i * 0.1f, 1200.0f + i, sr,
                        static_cast<CrossoverSlope>((i / 113) % 3),
                        static_cast<CrossoverSlope>((i / 339) % 3));
                const float x = 0.4f * std::sin(static_cast<float>(i) * 0.13f);
                const auto output = routed.process(x, -x);
                assert(std::isfinite(output[0]) && std::abs(output[0]) < 2.0f);
            }
            routed.configureCrossovers(250, 2500, sr, CrossoverSlope::gentle);
            for (int i = 0; i < static_cast<int>(sr * 0.04); ++i)
                routed.process(0.25f, -0.1f);
            const auto legacyOutput = routed.process(0.25f, -0.1f);
            assert(legacyOutput[0] == 0.25f && legacyOutput[1] == -0.1f);
        }
        // Per-band RMS uses independent channel mean-square histories,
        // applying the louder channel's detector to both channels.
        // Compare its downward response to the existing full-band detector.
        BandDynamics rmsBand;
        AdvancedCompressor rmsReference;
        rmsBand.configure(-24, 4, 6, 1, 100, sr, BandMode::downward, true);
        rmsReference.configure(-24, 4, 6, 1, 100, true, 100, 0, 20000, sr);
        for (int i = 0; i < static_cast<int>(sr * 0.2); ++i)
        {
            const float l = 0.5f * std::sin(static_cast<float>(i) * 0.041f);
            const float r = 0.25f * std::cos(static_cast<float>(i) * 0.069f);
            const float gain = rmsBand.gain(l, r);
            const auto referenceGain = rmsReference.gain(l, r);
            assert(close(gain, referenceGain[0], 0.00001f));
            assert(referenceGain[0] == referenceGain[1]);
            assert(close(rmsBand.adjustmentDb(), -rmsReference.reductionDb(0), 0.0001f));
        }
        // On steady levels RMS and Peak converge; both upward and
        // combined compression use the chosen detector throughout.
        for (const auto mode : { BandMode::downward, BandMode::upward, BandMode::both })
        {
            rmsBand.reset();
            rmsBand.configure(-24, 4, 0, 1, 20, sr, mode, true);
            const int length = static_cast<int>(sr * 0.4);
            for (int i = 0; i < length; ++i) rmsBand.gain(fromDb(-36), -fromDb(-42));
            assert(close(rmsBand.adjustmentDb(), mode == BandMode::downward ? 0.0f : 9.0f, 0.03f));
            for (int i = 0; i < length; ++i) rmsBand.gain(fromDb(-24), -fromDb(-12));
            assert(close(rmsBand.adjustmentDb(), mode == BandMode::upward ? 0.0f : -9.0f, 0.03f));
            for (int i = 0; i < length * 2; ++i) rmsBand.gain(0, 0);
            assert(close(rmsBand.adjustmentDb(), 0.0f, 0.001f));
            rmsBand.reset();
            rmsBand.configure(-24, 1, 24, 1, 20, sr, mode, true);
            for (int i = 0; i < 1000; ++i)
                assert(rmsBand.gain(0.5f * std::sin(static_cast<float>(i) * 0.1f), 0.0f) == 1.0f);
        }
        // The RMS detector is warm before a mode change and changing
        // mode ramps detector amplitude rather than clearing gain history.
        BandDynamics warmPeak, unchangedPeak;
        for (auto* band : { &warmPeak, &unchangedPeak })
            band->configure(-24, 4, 0, 0.1f, 100, sr, BandMode::downward, false);
        const int warmLength = static_cast<int>(sr * 0.2);
        for (int i = 0; i < warmLength; ++i)
        {
            const float x = 0.5f * static_cast<float>(std::sin(6.283185307179586 * 1000.0 * i / sr));
            assert(warmPeak.gain(x, -0.5f * x) == unchangedPeak.gain(x, -0.5f * x));
        }
        warmPeak.configure(-24, 4, 0, 0.1f, 100, sr, BandMode::downward, true);
        assert(close(warmPeak.gain(0.4f, 0.0f), unchangedPeak.gain(0.4f, 0.0f), 0.001f));
        for (int i = 0; i < warmLength; ++i)
        {
            const float x = 0.5f * static_cast<float>(std::sin(6.283185307179586 * 1000.0 * i / sr));
            warmPeak.gain(x, -0.5f * x);
            unchangedPeak.gain(x, -0.5f * x);
        }
        assert(warmPeak.adjustmentDb() > unchangedPeak.adjustmentDb() + 1.0f);
        for (int i = 0; i < 1000; ++i)
        {
            warmPeak.configure(-24, 4, 0, 0.1f, 100, sr,
                static_cast<BandMode>(i % 3), (i % 2) == 0);
            const float gain = warmPeak.gain(0.25f, -0.5f);
            assert(std::isfinite(gain) && gain >= 0.0f && gain <= fromDb(24.0f));
        }
        // RMS choice is truly per band. Changing only MID must not
        // alter either neighbouring detector. Solo overrides power off
        // without losing the selected detector mode.
        Multiband allPeak, midRms, rmsSolo;
        for (auto* test : { &allPeak, &midRms, &rmsSolo })
        {
            test->configureCrossovers(250, 2500, sr);
            for (std::size_t band = 0; band < bandCount; ++band)
                test->configureBand(band, -40, 4, 0, 0.1f, 100, 0, sr,
                    BandMode::downward, test != &allPeak && band == 1);
        }
        rmsSolo.configureRouting({ true, true, true }, { false, true, false });
        midRms.configureRouting({}, { false, true, false });
        for (int i = 0; i < static_cast<int>(sr * 0.3); ++i)
        {
            const float sample = 0.5f * static_cast<float>(std::sin(6.283185307179586 * 1000.0 * i / sr));
            allPeak.process(sample, -sample);
            const auto expected = midRms.process(sample, -sample);
            const auto audition = rmsSolo.process(sample, -sample);
            assert(close(expected[0], audition[0], 0.000001f));
            assert(close(expected[1], audition[1], 0.000001f));
        }
        assert(midRms.gainAdjustmentDb(1) > allPeak.gainAdjustmentDb(1) + 1.0f);
        // Compare unmuted meter histories after clearing solo.
        midRms.configureRouting({}, {});
        rmsSolo.configureRouting({ true, true, true }, {});
        for (int i = 0; i < static_cast<int>(sr * 0.02); ++i)
        {
            const float sample = 0.5f * static_cast<float>(std::sin(6.283185307179586 * 1000.0 * i / sr));
            allPeak.process(sample, -sample);
            midRms.process(sample, -sample);
            rmsSolo.process(sample, -sample);
        }
        assert(midRms.gainAdjustmentDb(0) == allPeak.gainAdjustmentDb(0));
        assert(midRms.gainAdjustmentDb(2) == allPeak.gainAdjustmentDb(2));
        const auto restored = rmsSolo.process(0.25f, -0.1f);
        assert(restored[0] == 0.25f && restored[1] == -0.1f);
        assert(rmsSolo.gainAdjustmentDb(1) == 0.0f);
        // Independent gain, dB interpolation, all directions and both
        // detectors: the loud channel reduces while the quiet channel lifts.
        {
            const float left = fromDb(-12.0f), right = fromDb(-36.0f);
            const int settle = static_cast<int>(sr * 0.4);
            for (auto mode : { BandMode::downward, BandMode::upward, BandMode::both })
                for (bool rms : { false, true })
                    for (float link : { 0.0f, 25.0f, 50.0f, 75.0f, 100.0f })
                    {
                        BandDynamics band, mono;
                        band.configure(-24, 4, 0, 1, 20, sr, mode, rms, link);
                        mono.configure(-24, 4, 0, 1, 20, sr, mode, rms, link);
                        BandDynamics::Stereo gains {};
                        for (int i = 0; i < settle; ++i)
                        {
                            gains = band.stereoGain(left, -right);
                            const auto equal = mono.stereoGain(left, -left);
                            assert(equal[0] == equal[1]);
                        }
                        const float down = mode == BandMode::upward ? 0.0f : -9.0f;
                        const float up = mode == BandMode::downward ? 0.0f : 9.0f;
                        const float rightExpected = up + link * 0.01f * (down - up);
                        assert(close(band.adjustmentDb(0), down, 0.03f));
                        assert(close(band.adjustmentDb(1), rightExpected, 0.03f));
                        assert(close(gains[0], fromDb(down), 0.005f));
                        assert(close(gains[1], fromDb(rightExpected), 0.005f));
                    }
            BandDynamics warm, independent;
            warm.configure(-24, 4, 0, 1, 100, sr, BandMode::both, true, 100);
            independent.configure(-24, 4, 0, 1, 100, sr, BandMode::both, true, 0);
            for (int i = 0; i < settle; ++i)
            {
                warm.stereoGain(left, -right);
                independent.stereoGain(left, -right);
            }
            const float previousLinkAdjustment = warm.adjustmentDb(1);
            warm.configure(-24, 4, 0, 1, 100, sr, BandMode::both, true, 0);
            warm.stereoGain(left, -right);
            independent.stereoGain(left, -right);
            assert(std::abs(warm.adjustmentDb(1) - previousLinkAdjustment) < 0.05f);
            for (int i = 0; i < static_cast<int>(sr * 0.011); ++i)
            {
                warm.stereoGain(left, -right);
                independent.stereoGain(left, -right);
            }
            assert(warm.adjustmentDb(1) == independent.adjustmentDb(1));
            for (int i = 0; i < 1000; ++i)
            {
                warm.configure(-24, 4, 0, 1, 20, sr, static_cast<BandMode>(i % 3),
                               i % 2 == 0, static_cast<float>((i % 5) * 25));
                for (float gain : warm.stereoGain(left, -right))
                    assert(std::isfinite(gain) && gain > 0.0f && gain <= fromDb(24.0f));
            }
            // Solo overrides power-off, including simultaneous reduction
            // and upward lift on opposite channels of the same band.
            Multiband solo, powered;
            for (auto* linkBand : { &solo, &powered })
            {
                linkBand->configureCrossovers(250, 2500, sr);
                linkBand->configureBand(0, -24, 4, 0, 1, 20, 0, sr, BandMode::both, false, 0);
                linkBand->configureRouting({ linkBand == &solo, true, true }, { true, false, false });
            }
            Multiband::Stereo result {};
            for (int i = 0; i < settle; ++i)
            {
                result = solo.process(left, right);
                const auto poweredResult = powered.process(left, right);
                assert(result == poweredResult);
            }
            assert(close(result[0], fromDb(-21.0f), 0.0001f));
            assert(close(result[1], fromDb(-27.0f), 0.0001f));
            assert(close(solo.gainAdjustmentDb(0, 0), -9.0f, 0.03f));
            assert(close(solo.gainAdjustmentDb(0, 1), 9.0f, 0.03f));
            assert(close(solo.reductionDb(0), 9.0f, 0.03f));
            solo.configureRouting({ true, true, true }, {});
            for (int i = 0; i < static_cast<int>(sr * 0.02); ++i)
                result = solo.process(left, right);
            assert(result[0] == left && result[1] == right);
            assert(solo.gainAdjustmentDb(0) == 0.0f);

            // Only MID is unlinked. Identical neighbouring band gain
            // histories survive completely independent stereo processing.
            Multiband linked, midIndependent;
            for (auto* linkBand : { &linked, &midIndependent })
            {
                linkBand->configureCrossovers(250, 2500, sr);
                for (std::size_t band = 0; band < bandCount; ++band)
                    linkBand->configureBand(band, -40, 4, 0, 1, 20, 0, sr, BandMode::both, true,
                                      linkBand == &midIndependent && band == 1 ? 0.0f : 100.0f);
            }
            for (int i = 0; i < settle; ++i)
            {
                const float sample = 0.5f * static_cast<float>(std::sin(6.283185307179586 * 1000.0 * i / sr));
                linked.process(sample, sample * 0.125f);
                midIndependent.process(sample, sample * 0.125f);
            }
            for (std::size_t band : { std::size_t(0), std::size_t(2) })
                for (std::size_t ch = 0; ch < 2; ++ch)
                    assert(linked.gainAdjustmentDb(band, ch) == midIndependent.gainAdjustmentDb(band, ch));
            assert(std::abs(midIndependent.gainAdjustmentDb(1, 0) - midIndependent.gainAdjustmentDb(1, 1)) > 1.0f);
        }
        // Each band blends its own already split dry and processed
        // signals, including makeup. Check all directions, detector/link
        // settings and crossover combinations against wet/dry references.
        {
            for (const auto mode : { BandMode::downward, BandMode::upward, BandMode::both })
                for (int slope = 0; slope < 3; ++slope)
                {
                    Multiband dryBand, wetBand, partialBand;
                    const std::array<float, bandCount> amounts { 0.0f, 50.0f, 100.0f };
                    for (auto* testBand : { &dryBand, &wetBand, &partialBand })
                    {
                        testBand->configureCrossovers(250, 2500, sr,
                            static_cast<CrossoverSlope>(slope), static_cast<CrossoverSlope>((slope+1)%3));
                        for (std::size_t band = 0; band < bandCount; ++band)
                            testBand->configureBand(band, -30, 4, 3, 1, 20, 6, sr, mode, band != 0,
                                band == 1 ? 0.0f : 100.0f, testBand == &dryBand ? 0.0f :
                                testBand == &wetBand ? 100.0f : amounts[band]);
                    }
                    // Audition each band separately, so its exact filtered
                    // dry and wet signals can be compared sample-by-sample.
                    for (std::size_t band = 0; band < bandCount; ++band)
                    {
                        Multiband::BandFlags soloFlags {};
                        soloFlags[band] = true;
                        for (auto* testBand : { &dryBand, &wetBand, &partialBand })
                        {
                            testBand->reset();
                            testBand->configureRouting({}, soloFlags);
                        }
                        for (int i = 0; i < 3000; ++i)
                        {
                            const float l = 0.4f * std::sin(i * 0.071f), r = 0.08f * std::cos(i * 0.103f);
                            const auto dryResult = dryBand.process(l, r);
                            const auto wetResult = wetBand.process(l, r);
                            const auto partial = partialBand.process(l, r);
                            const float mixAmount = amounts[band] * 0.01f;
                            for (std::size_t ch = 0; ch < 2; ++ch)
                            {
                                assert(close(partial[ch], dryResult[ch] + mixAmount * (wetResult[ch] - dryResult[ch]), 0.00001f));
                                assert(dryBand.gainAdjustmentDb(band,ch) == 0.0f);
                                const float gainExpected = toDb(1.0f + mixAmount *
                                    (fromDb(wetBand.gainAdjustmentDb(band,ch)) - 1.0f));
                                assert(close(partialBand.gainAdjustmentDb(band,ch), gainExpected, 0.0001f));
                            }
                        }
                    }
                }
            // At 0% all bands pass the exact legacy complementary sum.
            // Solo remains an audition, not a forced 100% wet mix.
            Multiband neutral, blendSolo, blendPowered;
            for (auto* testBand : { &neutral, &blendSolo, &blendPowered })
            {
                testBand->configureCrossovers(250, 2500, sr);
                for (std::size_t band = 0; band < bandCount; ++band)
                    testBand->configureBand(band, -24, 4, 0, 1, 20, 12, sr, BandMode::both, false, 0,
                        testBand == &neutral ? 0.0f : 30.0f);
            }
            blendSolo.configureRouting({ true, true, true }, { false, true, false });
            blendPowered.configureRouting({}, { false, true, false });
            for (int i = 0; i < 5000; ++i)
            {
                const float l = 0.4f * std::sin(i * 0.09f), r = 0.1f * std::cos(i * 0.13f);
                assert((neutral.process(l,r) == Multiband::Stereo { l,r }));
                assert(blendSolo.process(l,r) == blendPowered.process(l,r));
            }
            blendSolo.configureRouting({ true,true,true }, {});
            Multiband::Stereo restoredBlend {};
            for (int i = 0; i < static_cast<int>(sr * 0.02); ++i)
                restoredBlend = blendSolo.process(0.25f,-0.1f);
            assert((restoredBlend == Multiband::Stereo { 0.25f,-0.1f }));
            assert(blendSolo.gainAdjustmentDb(1) == 0.0f);

            // Keep envelopes warm while dry; a live 0-to-100% transition
            // ramps over 10 ms without disturbing neighbouring bands.
            Multiband warmMix, alwaysWet;
            for (auto* testBand : { &warmMix, &alwaysWet })
            {
                testBand->configureCrossovers(250, 2500, sr);
                for (std::size_t band = 0; band < bandCount; ++band)
                    testBand->configureBand(band, -24, 4, 0, 1, 30, 0, sr, BandMode::downward, true, 100,
                        testBand == &warmMix && band == 0 ? 0.0f : 100.0f);
            }
            for (int i = 0; i < static_cast<int>(sr * 0.2); ++i)
            {
                warmMix.process(0.5f,0.2f);
                alwaysWet.process(0.5f,0.2f);
            }
            warmMix.configureBand(0, -24, 4, 0, 1, 30, 0, sr, BandMode::downward, true, 100, 100);
            auto w = warmMix.process(0.5f,0.2f);
            auto ref = alwaysWet.process(0.5f,0.2f);
            assert(w[0] > ref[0] && std::abs(warmMix.gainAdjustmentDb(0)) < 0.1f);
            for (int i = 0; i < static_cast<int>(sr * 0.011); ++i)
            {
                w = warmMix.process(0.5f,0.2f);
                ref = alwaysWet.process(0.5f,0.2f);
            }
            assert(w == ref);
            for (std::size_t band = 0; band < bandCount; ++band)
                assert(warmMix.gainAdjustmentDb(band) == alwaysWet.gainAdjustmentDb(band));
            for (int i = 0; i < 2000; ++i)
            {
                warmMix.configureBand(0, -24, 4, 0, 1, 30, 12, sr, BandMode::both, true, 25,
                    static_cast<float>(i%101));
                for (float sample : warmMix.process(0.4f, -0.1f))
                    assert(std::isfinite(sample));
            }
        }
        // Automatic release is independent per band, direction and link path.
        {
            for (const bool sustained : { false, true })
            {
                BandDynamics manualBand, autoRel;
                manualBand.configure(-24, 4, 0, 0.1f, 100, sr, BandMode::downward);
                autoRel.configure(-24, 4, 0, 0.1f, 100, sr, BandMode::downward, false, 100, true);
                for (int i = 0; i < static_cast<int>(sr * (sustained ? 0.4 : 0.002)); ++i)
                    assert(manualBand.stereoGain(1, 0.4f) == autoRel.stereoGain(1, 0.4f));
                for (int i = 0; i < static_cast<int>(sr * 0.02); ++i)
                {
                    manualBand.gain(0, 0); autoRel.gain(0, 0);
                }
                if (sustained)
                    assert(autoRel.adjustmentDb() < manualBand.adjustmentDb() - 0.5f);
                else
                    assert(autoRel.adjustmentDb() > manualBand.adjustmentDb() + 1.0f);
            }
            // Both mode: loud left channel is attenuated, quiet right lifted.
            BandDynamics manualBand, autoRel;
            manualBand.configure(-24, 4, 0, 0.1f, 100, sr, BandMode::both, false, 0);
            autoRel.configure(-24, 4, 0, 0.1f, 100, sr, BandMode::both, false, 0, true);
            const float quiet = fromDb(-48.0f);
            for (int i = 0; i < static_cast<int>(sr * 0.02); ++i)
            {
                manualBand.gain(1, quiet); autoRel.gain(1, quiet);
            }
            assert(manualBand.adjustmentDb(0) == autoRel.adjustmentDb(0));
            assert(autoRel.adjustmentDb(1) > manualBand.adjustmentDb(1) + 1.0f);
            for (int i = 0; i < static_cast<int>(sr * 3.0); ++i)
            {
                manualBand.gain(1, quiet); autoRel.gain(1, quiet);
            }
            assert(close(manualBand.adjustmentDb(1), autoRel.adjustmentDb(1), 0.12f));
            for (int i = 0; i < static_cast<int>(sr * 0.02); ++i)
            {
                manualBand.gain(0, fromDb(-60)); autoRel.gain(0, fromDb(-60));
            }
            assert(autoRel.adjustmentDb(0) < manualBand.adjustmentDb(0) - 0.5f);
            assert(autoRel.adjustmentDb(1) < manualBand.adjustmentDb(1) - 0.3f);

            // Enable after sustained manual compression: the programme history
            // is already warm, and enabling ramps rather than jumping gain.
            BandDynamics warm, fixed;
            for (auto* b : { &warm, &fixed })
                b->configure(-24, 4, 0, 0.1f, 100, sr, BandMode::downward, true, 100);
            for (int i = 0; i < static_cast<int>(sr * 0.4); ++i)
                assert(warm.stereoGain(1, 0.1f) == fixed.stereoGain(1, 0.1f));
            warm.configure(-24, 4, 0, 0.1f, 100, sr, BandMode::downward, true, 100, true);
            const auto prev = warm.adjustmentDb();
            warm.gain(0, 0); fixed.gain(0, 0);
            assert(std::abs(warm.adjustmentDb() - prev) < 0.02f);
            for (int i = 0; i < static_cast<int>(sr * 0.1); ++i)
            {
                const auto g = warm.stereoGain(0, 0);
                assert(g[0] == g[1]); fixed.gain(0, 0);
            }
            assert(warm.adjustmentDb() < fixed.adjustmentDb() - 0.5f);

            // One band's mode must not change neighbouring band envelopes.
            Multiband allManual, midAuto, bypassedSolo, poweredSolo;
            for (auto* testMb : { &allManual, &midAuto, &bypassedSolo, &poweredSolo })
            {
                testMb->configureCrossovers(250, 2500, sr);
                for (std::size_t band = 0; band < bandCount; ++band)
                    testMb->configureBand(band, -30, 4, 3, 0.1f, 100, 0, sr, BandMode::both,
                        true, 25, 70, band == 1 && testMb != &allManual);
            }
            bypassedSolo.configureRouting({ true,true,true }, { false,true,false });
            poweredSolo.configureRouting({}, { false,true,false });
            bool midDiffers = false;
            for (int i = 0; i < static_cast<int>(sr * 0.12); ++i)
            {
                const float signal = i < static_cast<int>(sr * 0.07) ? 0.9f : 0.005f;
                const float l = signal * std::sin(static_cast<float>(i) * 0.17f);
                const float r = signal * 0.1f * std::cos(static_cast<float>(i) * 0.13f);
                allManual.process(l,r); midAuto.process(l,r);
                assert(bypassedSolo.process(l,r) == poweredSolo.process(l,r));
                assert(allManual.gainAdjustmentDb(0) == midAuto.gainAdjustmentDb(0));
                assert(allManual.gainAdjustmentDb(2) == midAuto.gainAdjustmentDb(2));
                midDiffers |= std::abs(allManual.gainAdjustmentDb(1) - midAuto.gainAdjustmentDb(1)) > 0.1f;
            }
            assert(midDiffers);
            for (int i = 0; i < 2000; ++i)
            {
                midAuto.configureBand(1, -24, 4, 3, 1, 100, 0, sr,
                    static_cast<BandMode>(i % 3), i % 2 != 0, 25.0f * (i % 5), 70, i % 3 == 0);
                for (float x : midAuto.process(0.4f,-0.1f)) assert(std::isfinite(x));
            }
        }
        Compressor comp;
        comp.configure(0, 4, 0, 10, 100, sr);
        for (int i = 0; i < 512; ++i) assert(comp.gain(1.0f, -0.25f) == 1.0f);
        comp.configure(-18, 4, 0, 10, 100, sr);
        const auto attackSamples = static_cast<int>(sr * 0.01);
        for (int i = 0; i < attackSamples; ++i) comp.gain(1, 0.1f);
        assert(close(comp.reductionDb(), 13.5f * (1.0f - std::exp(-1.0f)), 0.02f));
        for (int i = 0; i < static_cast<int>(sr * 0.2); ++i) comp.gain(0.1f, -1);
        assert(close(comp.reductionDb(), 13.5f, 0.02f));
        const auto releaseStart = comp.reductionDb();
        for (int i = 0; i < static_cast<int>(sr * 0.1); ++i) comp.gain(0, 0);
        assert(close(comp.reductionDb(), releaseStart * std::exp(-1.0f), 0.02f));
        comp.reset();
        assert(comp.reductionDb() == 0);
        comp.configure(-60, 20, 24, 0.1f, 5, sr);
        for (int i = 0; i < 2000; ++i)
        {
            const float g = comp.gain(std::sin(static_cast<float>(i) * 0.7f), 0.2f);
            assert(std::isfinite(g) && g >= 0.0f && g <= 1.0f);
        }
    }
    std::cout << "PASS: character, transient relief, local blend, advanced compressor regression, compressor adaptive release short/long recovery, stereo linking and automation, Peak/RMS, stereo link, detector filters, exact filtered-key audition, monitor routing/level/fades/reset, auto makeup, knob travel, expansion, expander sidechain filters and key, optional RMS reference, adaptive closing, hold and warm mode changes, expander variable link, independent timers, mono and warm link switching, monotone soft knee, knee automation and hard gate regression, noise gate, hold, hysteresis, static curve, soft knee, stereo linking, attack/release, reset, extremes, stereo peak meters and timed peak holds, limiter ceiling, linked/manual regression, variable linkage, peak hold, adaptive release, lookahead minimum and average reference, pre-attack, all-path delay alignment, changing latency and ceiling, waveform history and multiband reconstruction/selectivity/linking, independent bypass and solo override, upward and combined compression, legacy response, mode ramps and signed band meters, independent crossover slope isolation, all nine LR magnitude/phase combinations and interrupted slope automation, per-band RMS reference/independence, upward/Both RMS, warm detector transitions, solo override, independent band stereo linking, signed stereo metering, warm link automation, independent parallel band mix including makeup, blend meters, solo override and warm mix transitions, independent adaptive band release in all directions, warm activation and solo override at 44.1–192 kHz\n";
}
