#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace dynamis
{
// Smooth, finite-slope, invertible GUI travel. Does not affect DSP parameters.
inline double knobValue(double lo, double hi, double offset, double position) noexcept
{
    if (position <= 0.0) return lo;
    if (position >= 1.0) return hi;
    return lo + offset * std::expm1(position * std::log1p((hi - lo) / offset));
}
inline double knobPosition(double lo, double hi, double offset, double value) noexcept
{
    if (value <= lo) return 0.0;
    if (value >= hi) return 1.0;
    return std::log1p((value - lo) / offset) / std::log1p((hi - lo) / offset);
}
// A linked peak compressor, with gain smoothing in dB. The transfer curve
// is also used by the editor, so its hard/soft knee matches the DSP.
inline float gainReductionDb(float inputDb, float threshold, float ratio, float knee) noexcept
{
    const float over = inputDb - threshold;
    const float slope = 1.0f - 1.0f / std::max(1.0f, ratio);
    if (knee > 0.0f && over > -0.5f * knee && over < 0.5f * knee)
    {
        const float x = over + 0.5f * knee;
        return slope * x * x / (2.0f * knee);
    }
    return slope * std::max(0.0f, over);
}

inline float toDb(float magnitude) noexcept
{
    return 20.0f * std::log10(std::max(1.0e-9f, magnitude));
}
inline float fromDb(float db) noexcept { return std::pow(10.0f, db * 0.05f); }
inline float timeCoefficient(float ms, double sampleRate) noexcept
{
    return static_cast<float>(std::exp(-1000.0 / (std::max(0.05f, ms) * std::max(1.0, sampleRate))));
}

// Instantaneous block-peak attack with a time-based release so a short
// transient remains visible between GUI refreshes. No audio gain is applied.
inline float peakMeterDecay(int samples, double sampleRate) noexcept
{
    return static_cast<float>(std::exp(-static_cast<double>(std::max(0, samples))
        / (0.3 * std::max(1.0, sampleRate))));
}

inline float peakMeterEnvelope(float previous, float peak, float decay) noexcept
{
    const float safePeak = std::isfinite(peak) ? std::max(0.0f, peak) : 0.0f;
    const float next = std::max(safePeak, previous * decay);
    return next < 0.0001f ? 0.0f : next;
}

// Held meter markers use dB above the meter floor for signal, or positive
// dB attenuation for GR. Audio time, not GUI refresh, controls the hold.
inline float signalMeterDb(float magnitude) noexcept
{
    return std::isfinite(magnitude) ? std::max(0.0f, toDb(magnitude) + 60.0f) : 0.0f;
}
class PeakHold
{
public:
    void reset() noexcept
    {
        held = 0.0f;
        remaining = 0.0;
        published.store(0.0f, std::memory_order_relaxed);
    }
    void advance(float peakDb, int samples, double sampleRate) noexcept
    {
        const float peak = std::isfinite(peakDb) ? std::max(0.0f, peakDb) : 0.0f;
        const double elapsed = static_cast<double>(std::max(0, samples)) / std::max(1.0, sampleRate);
        if (peak > 0.0f && peak >= held)
        {
            held = peak;
            remaining = 1.5;
        }
        else
        {
            const double fallTime = std::max(0.0, elapsed - remaining);
            remaining = std::max(0.0, remaining - elapsed);
            held = std::max(peak, held - static_cast<float>(24.0 * fallTime));
        }
        published.store(held, std::memory_order_relaxed);
    }
    float value() const noexcept { return published.load(std::memory_order_relaxed); }
private:
    float held = 0.0f;
    double remaining = 0.0;
    std::atomic<float> published { 0.0f };
};

inline constexpr std::array<float, 4> expanderKneeWidths { 0.0f, 3.0f, 6.0f, 12.0f };
inline float expanderKneeWidth(int choice) noexcept
{
    return expanderKneeWidths[static_cast<std::size_t>(std::clamp(choice, 0, static_cast<int>(expanderKneeWidths.size()) - 1))];
}

// Positive attenuation below threshold; a gate uses the full range.
// Unlike a symmetric compressor knee, the expansion knee lies entirely
// below the open threshold, preserving unity when the detector opens.
// A monotone cubic joins the hard curve with matching slope at both ends.
inline float expansionReductionDb(float inputDb, float threshold, float ratio,
                                  float range, bool gate, float kneeDb = 0.0f) noexcept
{
    if (inputDb >= threshold) return 0.0f;
    if (gate) return range;
    const float deficit = threshold - inputDb;
    const float slope = std::max(0.0f, ratio - 1.0f);
    if (kneeDb <= 0.0f || deficit >= kneeDb)
        return std::min(range, deficit * slope);
    const float x = deficit / kneeDb;
    return std::min(range, deficit * (x * (2.0f - x)) * slope);
}

// Follow programme demand independently of the smoothed gain envelope.
class ProgrammeRelease
{
public:
    void reset() noexcept { history = 0.0f; }
    void configure(float rel, double sr) noexcept
    {
        fast = timeCoefficient(rel * 0.35f, sr);
        slow = timeCoefficient(rel * 3.0f, sr);
        rise = timeCoefficient(80.0f, sr);
        fall = timeCoefficient(250.0f, sr);
    }
    void advance(float targetDb) noexcept
    {
        const float demand = std::clamp(targetDb / 12.0f, 0.0f, 1.0f);
        history = demand + (demand > history ? rise : fall) * (history - demand);
    }
    float coefficient(float manual, float adaptiveMix) const noexcept
    {
        if (adaptiveMix <= 0.0f) return manual;
        return manual + adaptiveMix * (fast + history * (slow - fast) - manual);
    }
private:
    float history = 0.0f, fast = 0.0f, slow = 0.0f, rise = 0.0f, fall = 0.0f;
};

class Compressor
{
public:
    void reset() noexcept { reduction = 0.0f; programme.reset(); }
    void configure(float t, float r, float k, float a, float rel, double sr) noexcept
    {
        threshold = t; ratio = r; knee = k;
        attack = timeCoefficient(a, sr); release = timeCoefficient(rel, sr);
        kneeStart = fromDb(t - 0.5f * k);
        programme.configure(rel, sr);
    }
    float targetFor(float peak) const noexcept
    {
        return peak > kneeStart && ratio > 1.0f
            ? gainReductionDb(toDb(peak), threshold, ratio, knee) : 0.0f;
    }
    void advance(float left, float right, float autoMix = 0.0f) noexcept
    {
        advanceTarget(targetFor(std::max(std::abs(left), std::abs(right))), autoMix);
    }
    void advanceTarget(float target, float autoMix = 0.0f) noexcept
    {
        programme.advance(target);
        const float coeff = target > reduction ? attack : programme.coefficient(release, autoMix);
        reduction = target + coeff * (reduction - target);
        if (reduction < 0.00001f) reduction = 0.0f;
    }
    float gain(float left, float right) noexcept
    {
        advance(left, right);
        return reduction == 0.0f ? 1.0f : fromDb(-reduction);
    }
    float reductionDb() const noexcept { return reduction; }
private:
    float threshold = 0.0f, ratio = 4.0f, knee = 0.0f;
    float attack = 0.0f, release = 0.0f, kneeStart = 1.0f;
    float reduction = 0.0f;
    ProgrammeRelease programme;
};

// Detector-only selectable Butterworth slopes. Choice zero preserves the
// original 6 dB/octave filter exactly for existing presets.
class DetectorFilter
{
public:
    using Stereo = std::array<float, 2>;
    void reset() noexcept { hp = {}; lp = {}; lastOutput = {}; initialised = false; }
    Stereo filteredKey() const noexcept { return lastOutput; }
    void configure(float hpHz, float lpHz, double sr, int hpSlope = 0, int lpSlope = 0) noexcept
    {
        const auto coefficient = [sr](float frequency)
        {
            const double f = std::clamp(static_cast<double>(frequency), 1.0, std::max(1.0, sr * 0.45));
            return static_cast<float>(std::exp(-6.283185307179586 * f / std::max(1.0, sr)));
        };
        const auto tangent = [sr](float frequency)
        {
            const double f = std::clamp(static_cast<double>(frequency), 1.0, std::max(1.0, sr * 0.45));
            return static_cast<float>(std::tan(3.14159265358979323846 * f / std::max(1.0, sr)));
        };
        smooth = timeCoefficient(10.0f, sr);
        hp.configure(hpHz > 0.0f, coefficient(hpHz), tangent(hpHz), hpSlope, initialised);
        lp.configure(lpHz < 20000.0f, coefficient(lpHz), tangent(lpHz), lpSlope, initialised);
        initialised = true;
    }
    Stereo process(float left, float right) noexcept
    {
        lastOutput = lp.process(hp.process({left,right}, true, smooth), false, smooth);
        return lastOutput;
    }
private:
    static float smoothTo(float current, float target, float smooth) noexcept
    {
        const float next = target + smooth * (current - target);
        return std::abs(next - target) < 1.0e-6f ? target : next;
    }
    struct Section
    {
        float s1=0, s2=0;
        float process(float x, float g, float k, bool high) noexcept
        {
            const float a1=1.0f/(1.0f+g*(g+k));
            const float v1=a1*(s1+g*(x-s2));
            const float v2=s2+g*v1;
            s1=2*v1-s1; s2=2*v2-s2;
            return high ? x-k*v1-v2 : v2;
        }
    };
    struct Filter
    {
        // Each slope has its own history for smooth, reversible transitions.
        static constexpr std::array<int, 5> sections {0,1,2,4,6};
        std::array<std::array<std::array<Section,6>,2>,5> states {};
        std::array<float,5> weights {1,0,0,0,0};
        std::array<std::array<float,6>,5> damping {};
        Stereo legacy {};
        float mix=0, mixTarget=0, coeff=0, coeffTarget=0, g=0, gTarget=0;
        int selected=0;
        void configure(bool on, float newCoeff, float newG, int slope, bool ready) noexcept
        {
            mixTarget=on?1.0f:0.0f; coeffTarget=newCoeff; gTarget=newG;
            const int next=std::clamp(slope,0,4);
            if (!ready || next!=selected)
            {
                if (weights[static_cast<size_t>(next)]==0) states[static_cast<size_t>(next)]={};
                selected=next;
                for (size_t j=1;j<sections.size();++j)
                    for (int i=0;i<sections[j];++i)
                        damping[j][static_cast<size_t>(i)]=static_cast<float>(2.0*std::cos(
                            (2.0*i+1.0)*3.14159265358979323846/(4.0*sections[j])));
            }
            if (!ready)
            {
                mix=mixTarget; coeff=coeffTarget; g=gTarget;
                weights={}; weights[static_cast<size_t>(selected)]=1;
            }
        }
        Stereo process(Stereo input, bool high, float smooth) noexcept
        {
            mix=DetectorFilter::smoothTo(mix,mixTarget,smooth);
            coeff=DetectorFilter::smoothTo(coeff,coeffTarget,smooth);
            g=DetectorFilter::smoothTo(g,gTarget,smooth);
            for (size_t j=0;j<weights.size();++j)
                weights[j]=DetectorFilter::smoothTo(weights[j],j==static_cast<size_t>(selected)?1.0f:0.0f,smooth);
            if (mix==0.0f) { legacy=input; return input; }
            const float sum=weights[0]+weights[1]+weights[2]+weights[3]+weights[4];
            Stereo output {};
            for (size_t ch=0;ch<input.size();++ch)
            {
                const float x=input[ch];
                legacy[ch]=x+coeff*(legacy[ch]-x);
                float filtered=weights[0]*(high?x-legacy[ch]:legacy[ch]);
                for (size_t j=1;j<weights.size();++j)
                {
                    if (weights[j]==0) continue;
                    float y=x;
                    for (int i=0;i<sections[j];++i)
                        y=states[j][ch][static_cast<size_t>(i)].process(y,g,damping[j][static_cast<size_t>(i)],high);
                    filtered += weights[j]*y;
                }
                // Fast legacy path preserves the previous arithmetic.
                output[ch]=weights[0]==1.0f && high ? x-mix*legacy[ch]
                    : x+mix*(filtered/sum-x);
            }
            return output;
        }
    };
    Filter hp,lp;
    Stereo lastOutput {};
    float smooth=0;
    bool initialised=false;
};

// Variable-link stereo Peak/RMS detector. Attack opens, hold delays closure, release
// closes. The hysteresis threshold is lower than the opening threshold.
class Expander
{
public:
    void reset() noexcept
    {
        detector.reset(); power = {}; appliedReduction = {};
        for (auto& state : envelopes)
        {
            state.programme.reset(); state.reduction = 0.0f;
            state.open = false; state.holdRemaining = 0;
        }
        initialised = false;
    }
    void configure(float t, float r, float maxReduction, float a, float h,
                   float rel, float hyst, bool gateMode, double sr,
                   float hpHz = 0.0f, float lpHz = 20000.0f,
                   bool rmsMode = false, bool autoRelease = false, float linkPercent = 100.0f, float kneeDb = 0.0f, int hpSlope = 0, int lpSlope = 0) noexcept
    {
        threshold = t; ratio = r; range = maxReduction; gate = gateMode;
        openLevel = fromDb(t); closeLevel = fromDb(t - hyst);
        attack = timeCoefficient(a, sr); release = timeCoefficient(rel, sr);
        holdSamples = static_cast<int>(std::llround(std::max(0.0f, h) * 0.001 * sr));
        for (auto& state : envelopes)
        {
            state.holdRemaining = std::min(state.holdRemaining, holdSamples);
            state.programme.configure(rel, sr);
        }
        detector.configure(hpHz, lpHz, sr, hpSlope, lpSlope);
        rmsCoeff = timeCoefficient(10.0f, sr);
        modeStep = static_cast<float>(1.0 / std::max(1.0, sr * 0.01));
        rmsTarget = rmsMode ? 1.0f : 0.0f;
        autoTarget = autoRelease ? 1.0f : 0.0f;
        linkTarget = std::clamp(linkPercent * 0.01f, 0.0f, 1.0f);
        kneeTarget = std::clamp(kneeDb, 0.0f, expanderKneeWidths.back());
        if (!initialised)
        {
            rmsMix = rmsTarget; autoMix = autoTarget; linkMix = linkTarget; kneeWidth = kneeTarget; initialised = true;
        }
    }
    // Only the detector sees the selected key. The returned gain is applied
    // to the main input by the caller, never to or mixed with the key itself.
    using Stereo = std::array<float, 2>;
    float gain(float left, float right, float keyLeft = 0.0f, float keyRight = 0.0f,
               float keyMix = 0.0f) noexcept
    {
        return stereoGain(left, right, keyLeft, keyRight, keyMix)[0];
    }
    Stereo stereoGain(float left, float right, float keyLeft = 0.0f, float keyRight = 0.0f,
                      float keyMix = 0.0f, bool mono = false) noexcept
    {
        if (keyMix >= 1.0f)
        {
            left = keyLeft; right = keyRight;
        }
        else if (keyMix > 0.0f)
        {
            left += keyMix * (keyLeft - left);
            right += keyMix * (keyRight - right);
        }
        const auto filtered = detector.process(left, right);
        const auto ramp = [this](float value, float target)
        {
            return value + std::clamp(target - value, -modeStep, modeStep);
        };
        rmsMix = ramp(rmsMix, rmsTarget);
        autoMix = ramp(autoMix, autoTarget);
        linkMix = ramp(linkMix, linkTarget);
        const float kneeStep = expanderKneeWidths.back() * modeStep;
        kneeWidth += std::clamp(kneeTarget - kneeWidth, -kneeStep, kneeStep);
        // Keep a separate mean-square history for each filtered key channel,
        // even in Peak mode. Link after detection, not before squaring.
        for (std::size_t ch = 0; ch < power.size(); ++ch)
        {
            const float square = filtered[ch] * filtered[ch];
            power[ch] = square + rmsCoeff * (power[ch] - square);
        }
        Stereo levels { std::abs(filtered[0]), std::abs(filtered[1]) };
        if (rmsMix > 0.0f)
        {
            const auto channelLevel = [this](float sample, float meanSquare)
            {
                const float magnitude = std::abs(sample);
                const float rms = std::sqrt(std::max(0.0f, meanSquare));
                return rmsMix >= 1.0f ? rms : magnitude + rmsMix * (rms - magnitude);
            };
            levels = { channelLevel(filtered[0], power[0]), channelLevel(filtered[1], power[1]) };
        }
        // Maintain linked and independent latches, hold timers and release
        // histories concurrently, even at 100% link. Interpolate in dB.
        const std::size_t louder = levels[0] < levels[1] ? 1u : 0u;
        advanceLatch(envelopes[0], levels[louder]);
        advanceLatch(envelopes[1], levels[0]);
        advanceLatch(envelopes[2], levels[1]);
        // A linked detector selects one of the very same input levels.
        // Share its static curve calculation, not its stateful envelope.
        Stereo closedTargets {};
        if (gate)
            closedTargets = { range, range };
        else
        {
            for (std::size_t ch = 0; ch < levels.size(); ++ch)
                if (!envelopes[ch + 1].open || (ch == louder && !envelopes[0].open))
                    closedTargets[ch] = expansionReductionDb(toDb(levels[ch]), threshold, ratio, range, false, kneeWidth);
        }
        advanceGain(envelopes[0], closedTargets[louder]);
        advanceGain(envelopes[1], closedTargets[0]);
        advanceGain(envelopes[2], closedTargets[1]);
        const float shared = envelopes[0].reduction;
        if (mono || linkMix >= 1.0f)
        {
            appliedReduction = { shared, shared };
            const float g = shared == 0.0f ? 1.0f : fromDb(-shared);
            return { g, g };
        }
        Stereo gains {};
        for (std::size_t ch = 0; ch < gains.size(); ++ch)
        {
            const float own = envelopes[ch + 1].reduction;
            appliedReduction[ch] = linkMix <= 0.0f ? own : own + linkMix * (shared - own);
            gains[ch] = appliedReduction[ch] == 0.0f ? 1.0f : fromDb(-appliedReduction[ch]);
        }
        return gains;
    }
    float reductionDb() const noexcept { return appliedReduction[0]; }
    float reductionDb(std::size_t ch) const noexcept { return appliedReduction[ch]; }
    DetectorFilter::Stereo filteredKey() const noexcept { return detector.filteredKey(); }
private:
    struct Envelope
    {
        ProgrammeRelease programme;
        float reduction = 0.0f;
        int holdRemaining = 0;
        bool open = false;
    };
    void advanceLatch(Envelope& state, float level) noexcept
    {
        // Follow actual open-signal activity, not the attenuation target.
        const bool active = level >= openLevel || (state.open && level >= closeLevel);
        state.programme.advance(active ? 12.0f : 0.0f);
        if (level >= openLevel) { state.open = true; state.holdRemaining = holdSamples; }
        else if (state.open)
        {
            if (level >= closeLevel) state.holdRemaining = holdSamples;
            else if (state.holdRemaining > 0) --state.holdRemaining;
            else state.open = false;
        }
    }
    void advanceGain(Envelope& state, float closedTarget) noexcept
    {
        const float target = state.open ? 0.0f : closedTarget;
        const float coefficient = target < state.reduction ? attack : state.programme.coefficient(release, autoMix);
        state.reduction = target + coefficient * (state.reduction - target);
        if (state.reduction < 0.00001f) state.reduction = 0.0f;
    }
    DetectorFilter detector;
    float threshold = -40.0f, ratio = 2.0f, range = 60.0f;
    float openLevel = 0.01f, closeLevel = 0.01f, attack = 0.0f, release = 0.0f;
    int holdSamples = 0;
    bool gate = false;
    std::array<Envelope, 3> envelopes {};
    Stereo power {}, appliedReduction {};
    float rmsCoeff = 0.0f, modeStep = 1.0f, rmsMix = 0.0f, rmsTarget = 0.0f;
    float autoMix = 0.0f, autoTarget = 0.0f, linkMix = 1.0f, linkTarget = 1.0f;
    float kneeWidth = 0.0f, kneeTarget = 0.0f;
    bool initialised = false;
};

// Static compensation, bounded and opt-in. A manual makeup offset remains
// available. This is not a measurement of programme loudness.
inline float automaticMakeupDb(float threshold, float ratio, float knee) noexcept
{
    return std::clamp(0.5f * gainReductionDb(0.0f, threshold, ratio, knee), 0.0f, 18.0f);
}

// Optional compressor-only transient and harmonic character. The input
// envelope is stereo-linked so transient relief cannot shift the image.
class CompressorCharacter
{
public:
    void prepare(double sampleRate) noexcept
    {
        fastCoefficient = timeCoefficient(1.0f, sampleRate);
        slowCoefficient = timeCoefficient(30.0f, sampleRate);
        reset();
    }

    void reset() noexcept { fast = slow = 0.0f; }

    float transientRelief(float left, float right, float punch) noexcept
    {
        const float peak = std::max(std::abs(left), std::abs(right));
        fast = fastCoefficient * fast + (1.0f - fastCoefficient) * peak;
        slow = slowCoefficient * slow + (1.0f - slowCoefficient) * peak;
        const float onset = std::clamp((fast - slow) / (fast + 0.00001f), 0.0f, 1.0f);
        return std::clamp(punch, 0.0f, 1.0f) * onset;
    }

    static float reliefGain(float gain, float relief) noexcept
    {
        return gain + relief * (1.0f - gain);
    }

    // Soft, symmetrical saturation with a continuous neutral end point.
    // At maximum drive the internal signal is driven 24 dB into the curve.
    static float saturate(float sample, float driveDb) noexcept
    {
        if (driveDb <= 0.0f) return sample;
        const float drive = fromDb(driveDb);
        const float amount = driveDb / 24.0f;
        const float shaped = std::tanh(sample * drive) / std::sqrt(drive);
        return sample + amount * (shaped - sample);
    }

    static float blend(float dry, float wet, float amount) noexcept
    {
        if (amount <= 0.0f) return dry;
        if (amount >= 1.0f) return wet;
        return dry + amount * (wet - dry);
    }

private:
    float fast = 0.0f, slow = 0.0f;
    float fastCoefficient = 0.0f, slowCoefficient = 0.0f;
};

// Independent compression direction. Upward compression is the reflected
// soft-knee curve: quieter signals are lifted towards the threshold.
enum class BandMode { downward = 0, upward = 1, both = 2 };
inline float upwardBoostDb(float inputDb, float threshold, float ratio, float knee) noexcept
{
    // Bound maximum lift and fade the target to unity at very low levels.
    // This avoids attempting to raise numerical silence or the noise floor.
    const float fade = std::clamp((inputDb + 100.0f) / 20.0f, 0.0f, 1.0f);
    return fade * std::min(24.0f, gainReductionDb(-inputDb, -threshold, ratio, knee));
}
class AdvancedCompressor
{
public:
    using Stereo = std::array<float, 2>;
    void reset() noexcept
    {
        detector.reset(); power = {}; reduction = {}; activity = {};
        boost = {}; adjustment = {};
        for (auto& programme : upwardProgramme) programme.reset();
        initialised = false;
    }
    void configure(float t, float r, float k, float a, float rel, bool rmsMode,
                   float linkPercent, float hpHz, float lpHz, double sr, bool autoRelease = false,
                   BandMode mode = BandMode::downward, int hpSlope = 0, int lpSlope = 0) noexcept
    {
        threshold = t; ratio = r; knee = k;
        attack = timeCoefficient(a, sr); release = timeCoefficient(rel, sr);
        kneeStart = fromDb(t - 0.5f * k);
        rmsCoeff = timeCoefficient(10.0f, sr);
        controlSmooth = timeCoefficient(10.0f, sr);
        fastRelease = timeCoefficient(rel * 0.35f, sr);
        slowRelease = timeCoefficient(rel * 3.0f, sr);
        activityAttack = timeCoefficient(80.0f, sr);
        activityRelease = timeCoefficient(250.0f, sr);
        adaptiveTarget = autoRelease ? 1.0f : 0.0f;
        rmsTarget = rmsMode ? 1.0f : 0.0f;
        linkTarget = std::clamp(linkPercent * 0.01f, 0.0f, 1.0f);
        downTarget = mode == BandMode::upward ? 0.0f : 1.0f;
        upTarget = mode == BandMode::downward ? 0.0f : 1.0f;
        modeStep = static_cast<float>(1.0 / std::max(1.0, sr * 0.01));
        for (auto& programme : upwardProgramme) programme.configure(rel, sr);
        if (!initialised)
        {
            rmsMix = rmsTarget; link = linkTarget; adaptiveMix = adaptiveTarget;
            downMix = downTarget; upMix = upTarget; initialised = true;
        }
        detector.configure(hpHz, lpHz, sr, hpSlope, lpSlope);
    }
    Stereo gain(float left, float right, bool mono = false) noexcept
    {
        const auto input = detector.process(left, right);
        rmsMix = smoothTo(rmsMix, rmsTarget);
        link = smoothTo(link, linkTarget);
        adaptiveMix = smoothTo(adaptiveMix, adaptiveTarget);
        Stereo level {};
        for (std::size_t ch = 0; ch < level.size(); ++ch)
        {
            const float x = input[ch];
            power[ch] = x * x + rmsCoeff * (power[ch] - x * x);
            const float peak = std::abs(x);
            level[ch] = rmsMix > 0.0f ? peak + rmsMix * (std::sqrt(std::max(0.0f, power[ch])) - peak) : peak;
        }
        const float linked = link > 0.0f || mono ? targetFor(std::max(level[0], level[1])) : 0.0f;
        if ((link >= 1.0f || mono) && reduction[0] == reduction[1])
        {
            // Once fully linked, use one programme history and one
            // envelope for both channels (including mono).
            activity[0] = std::max(activity[0], activity[1]);
            reduction[0] = advanceReduction(reduction[0], linked, activity[0]);
            activity[1] = activity[0];
            if (reduction[0] < 0.00001f) reduction[0] = 0.0f;
            reduction[1] = reduction[0];
            const float sharedGain = reduction[0] > 0.0f ? fromDb(-reduction[0]) : 1.0f;
            return applyDirection({ sharedGain, sharedGain }, level, mono);
        }
        // During the tail of a link transition the two gain envelopes may
        // still differ. Share their programme history as soon as full
        // linking is reached, but let the gain envelopes converge smoothly.
        if (link >= 1.0f || mono)
            activity[0] = activity[1] = std::max(activity[0], activity[1]);
        Stereo gains {};
        for (std::size_t ch = 0; ch < gains.size(); ++ch)
        {
            const float independent = link < 1.0f && !mono ? targetFor(level[ch]) : linked;
            const float target = link >= 1.0f || mono ? linked : independent + link * (linked - independent);
            reduction[ch] = advanceReduction(reduction[ch], target, activity[ch]);
            if (reduction[ch] < 0.00001f) { reduction[ch] = 0.0f; gains[ch] = 1.0f; }
            else gains[ch] = fromDb(-reduction[ch]);
        }
        return applyDirection(gains, level, mono);
    }
    float reductionDb(std::size_t ch) const noexcept { return std::max(0.0f, -adjustment[ch]); }
    float adjustmentDb(std::size_t ch) const noexcept { return adjustment[ch]; }
    Stereo filteredKey() const noexcept { return detector.filteredKey(); }
private:
    Stereo applyDirection(Stereo downwardGains, const Stereo& level, bool mono) noexcept
    {
        downMix += std::clamp(downTarget - downMix, -modeStep, modeStep);
        upMix += std::clamp(upTarget - upMix, -modeStep, modeStep);
        if (upMix <= 0.0f && upTarget <= 0.0f)
        {
            boost = {};
            for (auto& programme : upwardProgramme) programme.reset();
            if (downMix >= 1.0f)
            {
                adjustment = { -reduction[0], -reduction[1] };
                return downwardGains; // Preserve the exact established Down path.
            }
        }
        else
        {
            const float shared = upwardBoostDb(toDb(std::max(level[0], level[1])), threshold, ratio, knee);
            for (std::size_t ch = 0; ch < boost.size(); ++ch)
            {
                const float own = link < 1.0f && !mono
                    ? upwardBoostDb(toDb(level[ch]), threshold, ratio, knee) : shared;
                const float target = link >= 1.0f || mono ? shared : own + link * (shared - own);
                auto& programme = upwardProgramme[ch];
                programme.advance(target);
                // Same timing direction as MBC: attack removes lift as the
                // signal rises; release brings up quiet detail gradually.
                const float coefficient = target < boost[ch] ? attack : programme.coefficient(release, adaptiveMix);
                boost[ch] = target + coefficient * (boost[ch] - target);
                if (boost[ch] < 0.00001f) boost[ch] = 0.0f;
            }
        }
        Stereo gains {};
        for (std::size_t ch = 0; ch < gains.size(); ++ch)
        {
            adjustment[ch] = upMix * boost[ch] - downMix * reduction[ch];
            gains[ch] = adjustment[ch] == 0.0f ? 1.0f : fromDb(adjustment[ch]);
        }
        return gains;
    }
    float smoothTo(float current, float target) const noexcept
    {
        const float next = target + controlSmooth * (current - target);
        return std::abs(next - target) < 1.0e-6f ? target : next;
    }
    float targetFor(float magnitude) const noexcept
    {
        return magnitude > kneeStart && ratio > 1.0f ? gainReductionDb(toDb(magnitude), threshold, ratio, knee) : 0.0f;
    }
    float advanceReduction(float previous, float target, float& history) const noexcept
    {
        // Follow detector demand rather than the released gain envelope.
        // This distinguishes brief transients from sustained compression
        // even when they reach the same instantaneous reduction.
        const float demand = std::clamp(target / 12.0f, 0.0f, 1.0f);
        const float historyCoeff = demand > history ? activityAttack : activityRelease;
        history = demand + historyCoeff * (history - demand);
        float coefficient = target > previous ? attack : release;
        if (target <= previous && adaptiveMix > 0.0f)
        {
            const float adaptive = fastRelease + history * (slowRelease - fastRelease);
            coefficient += adaptiveMix * (adaptive - release);
        }
        // The manual branch uses precisely the original arithmetic.
        return target + coefficient * (previous - target);
    }
    DetectorFilter detector;
    Stereo power {}, reduction {}, activity {}, boost {}, adjustment {};
    std::array<ProgrammeRelease, 2> upwardProgramme {};
    float downMix = 1.0f, downTarget = 1.0f, upMix = 0.0f, upTarget = 0.0f, modeStep = 1.0f;
    float threshold = 0.0f, ratio = 4.0f, knee = 0.0f, kneeStart = 1.0f;
    float attack = 0.0f, release = 0.0f, rmsCoeff = 0.0f, controlSmooth = 0.0f;
    float link = 1.0f, linkTarget = 1.0f, rmsMix = 0.0f, rmsTarget = 0.0f;
    float fastRelease = 0.0f, slowRelease = 0.0f, activityAttack = 0.0f, activityRelease = 0.0f;
    float adaptiveMix = 0.0f, adaptiveTarget = 0.0f;
    bool initialised = false;
};

// Temporary editor-only monitoring. The dry endpoint is returned exactly;
// key audio replaces (rather than adds to) the normal path while auditioning.
enum class AuditionSource : int { off = 0, compressor = 1, expander = 2, delta = 3, match = 4 };

// The final limiter remains downstream of all six zero-latency orders,
// global mix, output gain and Gate. Choice zero is the historical order.
enum class FxStage { expander, compressor, multiband };
using FxOrder = std::array<FxStage, 3>;
inline constexpr std::array<FxOrder, 6> fxOrders {{
    { FxStage::expander, FxStage::compressor, FxStage::multiband },
    { FxStage::compressor, FxStage::expander, FxStage::multiband },
    { FxStage::compressor, FxStage::multiband, FxStage::expander },
    { FxStage::expander, FxStage::multiband, FxStage::compressor },
    { FxStage::multiband, FxStage::compressor, FxStage::expander },
    { FxStage::multiband, FxStage::expander, FxStage::compressor }
}};
inline constexpr std::array<const char*, 6> fxOrderNames {{
    "EXP > COMP > MBC", "COMP > EXP > MBC", "COMP > MBC > EXP",
    "EXP > MBC > COMP", "MBC > COMP > EXP", "MBC > EXP > COMP"
}};
inline int validFxOrder(int choice) noexcept { return std::clamp(choice, 0, static_cast<int>(fxOrders.size()) - 1); }
// Swap two of the three reorderable slots, retaining the existing saved
// permutation indices. Slot 3 is the fixed final limiter, never swappable.
inline int swapFxOrderSlots(int choice, int from, int to) noexcept
{
    choice = validFxOrder(choice);
    if (from < 0 || from >= 3 || to < 0 || to >= 3 || from == to) return choice;
    auto order = fxOrders[static_cast<std::size_t>(choice)];
    std::swap(order[static_cast<std::size_t>(from)], order[static_cast<std::size_t>(to)]);
    for (std::size_t i = 0; i < fxOrders.size(); ++i)
        if (fxOrders[i] == order) return static_cast<int>(i);
    return choice;
}
// Fade the reorderable wet chain to its input, switch at zero wet, then
// return to wet. The same stage histories keep running; no duplicate DSP.
class FxOrderTransition
{
public:
    void prepare(double sr, int choice) noexcept
    {
        step = static_cast<float>(1.0 / std::max(1.0, sr * 0.01));
        reset(choice);
    }
    void reset(int choice) noexcept { current = requested = validFxOrder(choice); amount = 1.0f; }
    void request(int choice) noexcept { requested = validFxOrder(choice); }
    void advance() noexcept
    {
        if (requested != current)
        {
            amount = std::max(0.0f, amount - step);
            if (amount == 0.0f) current = requested;
        }
        else amount = std::min(1.0f, amount + step);
    }
    const FxOrder& order() const noexcept { return fxOrders[static_cast<std::size_t>(current)]; }
    float wet() const noexcept { return amount; }
private:
    int current = 0, requested = 0;
    float amount = 1.0f, step = 1.0f;
};

// Latency-matched dry minus normal processed output. This is audition only,
// not a second dynamics path: preserve the normal endpoint exactly.
class DeltaMonitor
{
public:
    using Stereo = std::array<float, 2>;
    void prepare(double sr) noexcept { step = static_cast<float>(1.0 / std::max(1.0, sr * 0.02)); reset(); }
    void reset() noexcept { weight = 0.0f; }
    bool active() const noexcept { return weight > 0.0f; }
    Stereo process(Stereo normal, const Stereo& alignedDry, bool wanted) noexcept
    {
        weight += std::clamp((wanted ? 1.0f : 0.0f) - weight, -step, step);
        if (weight == 0.0f) return normal;
        for (std::size_t ch = 0; ch < normal.size(); ++ch)
        {
            const float difference = (alignedDry[ch] - normal[ch]) * 0.5f;
            const float delta = std::isfinite(difference) ? std::clamp(difference, -1.0f, 1.0f) : 0.0f;
            normal[ch] = weight >= 1.0f ? delta : normal[ch] + weight * (delta - normal[ch]);
        }
        return normal;
    }
private:
    float weight = 0.0f, step = 1.0f;
};
class SidechainAudition
{
public:
    using Stereo = std::array<float, 2>;
    void prepare(double sr) noexcept
    {
        step = static_cast<float>(1.0 / std::max(1.0, sr * 0.02));
        reset();
    }
    void reset() noexcept { target = AuditionSource::off; weights = {}; }
    void setTarget(AuditionSource source) noexcept { target = source; }
    bool active() const noexcept { return weights[0] > 0.0f || weights[1] > 0.0f; }
    Stereo process(Stereo normal, const Stereo& comp, const Stereo& exp, float outputGain,
                   bool mono = false) noexcept
    {
        for (std::size_t i = 0; i < weights.size(); ++i)
        {
            const float wanted = static_cast<int>(target) == static_cast<int>(i + 1) ? 1.0f : 0.0f;
            weights[i] += std::clamp(wanted - weights[i], -step, step);
        }
        if (weights[0] == 0.0f && weights[1] == 0.0f) return normal;
        const float normalWeight = std::max(0.0f, 1.0f - weights[0] - weights[1]);
        const auto monitor = [outputGain](float x)
        {
            const float sample = x * (0.5f * outputGain);
            return std::isfinite(sample) ? std::clamp(sample, -1.0f, 1.0f) : 0.0f;
        };
        for (std::size_t ch = 0; ch < normal.size(); ++ch)
        {
            const float compKey = mono ? 0.5f * (comp[0] + comp[1]) : comp[ch];
            const float expKey = mono ? 0.5f * (exp[0] + exp[1]) : exp[ch];
            normal[ch] = normal[ch] * normalWeight + monitor(compKey) * weights[0] + monitor(expKey) * weights[1];
        }
        return normal;
    }
private:
    AuditionSource target = AuditionSource::off;
    std::array<float, 2> weights {};
    float step = 1.0f;
};

class BandDynamics
{
public:
    void reset() noexcept
    {
        downward.reset();
        for (auto& channel : independent) channel.reset();
        power = {}; channelBoost = {}; channelAdjustment = {};
        for (auto& programme : upwardProgramme) programme.reset();
        boost = adjustment = 0.0f;
        initialised = false;
    }
    void configure(float t, float r, float k, float a, float rel, double sr, BandMode mode,
                   bool rmsMode = false, float linkPercent = 100.0f, bool autoRelease = false,
                   float upwardPercent = 100.0f, float downwardPercent = 100.0f) noexcept
    {
        threshold = t; ratio = r; knee = k;
        downward.configure(t, r, k, a, rel, sr);
        for (auto& channel : independent) channel.configure(t, r, k, a, rel, sr);
        linkTarget = std::clamp(linkPercent * 0.01f, 0.0f, 1.0f);
        attack = timeCoefficient(a, sr); release = timeCoefficient(rel, sr);
        for (auto& programme : upwardProgramme) programme.configure(rel, sr);
        autoTarget = autoRelease ? 1.0f : 0.0f;
        modeStep = static_cast<float>(1.0 / std::max(1.0, sr * 0.01));
        rmsCoeff = timeCoefficient(10.0f, sr);
        rmsTarget = rmsMode ? 1.0f : 0.0f;
        downTarget = mode == BandMode::upward ? 0.0f : std::clamp(downwardPercent * 0.01f,0.0f,1.0f);
        upTarget = mode == BandMode::downward ? 0.0f : std::clamp(upwardPercent * 0.01f,0.0f,1.0f);
        if (!initialised)
        {
            downMix = downTarget; upMix = upTarget; rmsMix = rmsTarget; linkMix = linkTarget; autoMix = autoTarget;
            initialised = true;
        }
    }
    using Stereo = std::array<float, 2>;
    float gain(float left, float right) noexcept { return stereoGain(left, right)[0]; }
    Stereo stereoGain(float left, float right) noexcept
    {
        const auto ramp = [this](float value, float target)
        {
            return value + std::clamp(target - value, -modeStep, modeStep);
        };
        downMix = ramp(downMix, downTarget);
        upMix = ramp(upMix, upTarget);
        rmsMix = ramp(rmsMix, rmsTarget);
        linkMix = ramp(linkMix, linkTarget);
        autoMix = ramp(autoMix, autoTarget);
        // Maintain independent channel mean-square histories even in Peak
        // mode so live detector changes never begin with an empty RMS window.
        // The 10 ms time constant matches the full-band compressor.
        const std::array<float, 2> samples { left, right };
        for (std::size_t ch = 0; ch < power.size(); ++ch)
        {
            const float square = samples[ch] * samples[ch];
            power[ch] = square + rmsCoeff * (power[ch] - square);
        }
        float detectorL = left, detectorR = right;
        if (rmsMix > 0.0f)
        {
            const auto blendDetector = [this](float sample, float meanSquare)
            {
                const float peak = std::abs(sample);
                const float rms = std::sqrt(std::max(0.0f, meanSquare));
                return rmsMix >= 1.0f ? rms : peak + rmsMix * (rms - peak);
            };
            detectorL = blendDetector(left, power[0]);
            detectorR = blendDetector(right, power[1]);
        }
        // Warm the linked and independent envelopes concurrently, so a
        // link change never restarts or abruptly replaces gain histories.
        const float magnitudeL = std::abs(detectorL), magnitudeR = std::abs(detectorR);
        const bool rightLouder = magnitudeL < magnitudeR;
        // All three envelopes share the same static curve. Evaluate at
        // most two targets, but advance every history independently.
        const float downL = downward.targetFor(magnitudeL);
        const float downR = magnitudeL == magnitudeR ? downL : downward.targetFor(magnitudeR);
        downward.advanceTarget(rightLouder ? downR : downL, autoMix);
        independent[0].advanceTarget(downL, autoMix);
        independent[1].advanceTarget(downR, autoMix);
        if (upMix <= 0.0f && upTarget <= 0.0f)
        {
            boost = 0.0f;
            channelBoost = {};
            for (auto& programme : upwardProgramme) programme.reset();
        }
        else
        {
            const auto updateBoost = [this](float target, float& envelope, ProgrammeRelease& programme)
            {
                // Attack responds to louder signals; release allows quiet
                // detail to rise gradually, reducing transient overshoot.
                programme.advance(target);
                const float coefficient = target < envelope ? attack : programme.coefficient(release, autoMix);
                envelope = target + coefficient * (envelope - target);
                if (envelope < 0.00001f) envelope = 0.0f;
            };
            const float upL = upwardBoostDb(toDb(magnitudeL), threshold, ratio, knee);
            const float upR = magnitudeL == magnitudeR ? upL : upwardBoostDb(toDb(magnitudeR), threshold, ratio, knee);
            updateBoost(rightLouder ? upR : upL, boost, upwardProgramme[0]);
            updateBoost(upL, channelBoost[0], upwardProgramme[1]);
            updateBoost(upR, channelBoost[1], upwardProgramme[2]);
        }
        adjustment = upMix <= 0.0f && upTarget <= 0.0f && downMix >= 1.0f
            ? -downward.reductionDb() : upMix * boost - downMix * downward.reductionDb();
        if (linkMix >= 1.0f)
        {
            // Identical gain conversion to the original fully linked path.
            channelAdjustment = { adjustment, adjustment };
            const float gain = adjustment == 0.0f ? 1.0f : fromDb(adjustment);
            return { gain, gain };
        }
        Stereo gains {};
        for (std::size_t ch = 0; ch < gains.size(); ++ch)
        {
            const float own = upMix * channelBoost[ch] - downMix * independent[ch].reductionDb();
            channelAdjustment[ch] = linkMix <= 0.0f ? own : own + linkMix * (adjustment - own);
            gains[ch] = channelAdjustment[ch] == 0.0f ? 1.0f : fromDb(channelAdjustment[ch]);
        }
        return gains;
    }
    float adjustmentDb(std::size_t channel) const noexcept { return channelAdjustment[channel]; }
    float adjustmentDb() const noexcept
    {
        return std::abs(channelAdjustment[0]) >= std::abs(channelAdjustment[1])
            ? channelAdjustment[0] : channelAdjustment[1];
    }
private:
    Compressor downward;
    std::array<Compressor, 2> independent {};
    std::array<ProgrammeRelease, 3> upwardProgramme {};
    float autoMix = 0.0f, autoTarget = 0.0f;
    Stereo channelBoost {}, channelAdjustment {};
    float linkMix = 1.0f, linkTarget = 1.0f;
    float threshold = 0.0f, ratio = 1.0f, knee = 0.0f;
    float attack = 0.0f, release = 0.0f, boost = 0.0f, adjustment = 0.0f;
    float downMix = 1.0f, upMix = 0.0f, downTarget = 1.0f, upTarget = 0.0f, modeStep = 1.0f;
    std::array<float, 2> power {};
    float rmsCoeff = 0.0f, rmsMix = 0.0f, rmsTarget = 0.0f;
    bool initialised = false;
};

// Optional Linkwitz-Riley crossover orders. The first-order legacy
// path remains exactly complementary in the time domain. LR2/LR4 sum to
// an all-pass response, and the low band receives the upper split's
// matching all-pass so all three bands add coherently.
enum class CrossoverSlope { gentle = 0, lr12 = 1, lr24 = 2 };
class SteepCrossover
{
public:
    struct Pair { float low, high; };
    Pair split(float x, float lo, float hi, CrossoverSlope lowSlope, CrossoverSlope highSlope,
               float& mid) noexcept
    {
        // All three bands must share the upper split's all-pass phase.
        // Each crossover chooses its own filter order; 6 dB is
        // complementary and requires no extra phase correction.
        const auto gentleSplit = [](float input, float g, float& state)
        {
            const float low = firstOrder(input, g, state);
            return Pair { low, input - low };
        };
        const auto lower = lowSlope == CrossoverSlope::gentle ? gentleSplit(x, lo, low6)
            : lowSlope == CrossoverSlope::lr12 ? low12.split(x, lo) : low24.split(x, lo);
        if (highSlope == CrossoverSlope::gentle)
        {
            const auto upper = gentleSplit(lower.high, hi, high6);
            mid = upper.low;
            return { lower.low, upper.high };
        }
        if (highSlope == CrossoverSlope::lr12)
        {
            const auto upper = high12.split(lower.high, hi);
            mid = upper.low;
            return { 2.0f * firstOrder(lower.low, hi, correction12) - lower.low, upper.high };
        }
        const auto upper = high24.split(lower.high, hi);
        mid = upper.low;
        const auto phase = correction24.process(lower.low, hi);
        return { lower.low - 2.0f * damping * phase.band, upper.high };
    }
private:
    static constexpr float damping = 1.4142135623730951f;
    static float firstOrder(float x, float g, float& state) noexcept
    {
        const float v = (x - state) * g;
        const float y = v + state;
        state = y + v;
        return y;
    }
    struct LR2
    {
        float first = 0.0f, secondLow = 0.0f, secondHigh = 0.0f;
        Pair split(float x, float g) noexcept
        {
            const float low = firstOrder(x, g, first);
            const float high = x - low;
            return { firstOrder(low, g, secondLow),
                     -(high - firstOrder(high, g, secondHigh)) };
        }
    };
    struct SVF
    {
        float s1 = 0.0f, s2 = 0.0f;
        struct Output { float low, band, high; };
        Output process(float x, float normalized) noexcept
        {
            // TPT biquad with Butterworth Q; coefficients use the same
            // prewarped, smoothed cutoff as the legacy split.
            const float g = normalized / (1.0f - normalized);
            const float a1 = 1.0f / (1.0f + g * (g + damping));
            const float a2 = g * a1, a3 = g * a2;
            const float v3 = x - s2;
            const float v1 = a1 * s1 + a2 * v3;
            const float v2 = s2 + a2 * s1 + a3 * v3;
            s1 = 2.0f * v1 - s1;
            s2 = 2.0f * v2 - s2;
            return { v2, v1, x - damping * v1 - v2 };
        }
    };
    struct LR4
    {
        SVF first, secondLow, secondHigh;
        Pair split(float x, float g) noexcept
        {
            const auto one = first.process(x, g);
            return { secondLow.process(one.low, g).low,
                     secondHigh.process(one.high, g).high };
        }
    };
    LR2 low12, high12;
    LR4 low24, high24;
    float low6 = 0.0f, high6 = 0.0f, correction12 = 0.0f;
    SVF correction24;
};

// Complementary first-order crossover: the three bands sum to the original
// sample, with no latency or phase change when all gains are unity.
// Two TPT lowpasses operate in parallel; their difference is the mid band.
inline constexpr std::size_t bandCount = 3;
inline constexpr std::size_t bandControls = 6;
inline constexpr const char* bandIds[bandCount][bandControls] = {
    { "mbLowThreshold", "mbLowRatio", "mbLowKnee", "mbLowAttack", "mbLowRelease", "mbLowMakeup" },
    { "mbMidThreshold", "mbMidRatio", "mbMidKnee", "mbMidAttack", "mbMidRelease", "mbMidMakeup" },
    { "mbHighThreshold", "mbHighRatio", "mbHighKnee", "mbHighAttack", "mbHighRelease", "mbHighMakeup" }
};
inline constexpr const char* bandBypassIds[bandCount] = { "mbLowBypass", "mbMidBypass", "mbHighBypass" };
inline constexpr const char* bandSoloIds[bandCount] = { "mbLowSolo", "mbMidSolo", "mbHighSolo" };
inline constexpr const char* bandModeIds[bandCount] = { "mbLowMode", "mbMidMode", "mbHighMode" };
inline constexpr const char* bandRmsIds[bandCount] = { "mbLowRms", "mbMidRms", "mbHighRms" };
inline constexpr const char* bandLinkIds[bandCount] = { "mbLowLink", "mbMidLink", "mbHighLink" };
inline constexpr const char* bandMixIds[bandCount] = { "mbLowMix", "mbMidMix", "mbHighMix" };
inline constexpr const char* bandAutoReleaseIds[bandCount] = { "mbLowAutoRelease", "mbMidAutoRelease", "mbHighAutoRelease" };
inline constexpr const char* bandFullNames[bandCount] = { "Low Band", "Mid Band", "High Band" };
class Multiband
{
public:
    using Stereo = std::array<float, 2>;
    using Bands = std::array<Stereo, bandCount>;
    using BandFlags = std::array<bool, bandCount>;
    void reset() noexcept
    {
        lowState = {}; highState = {};
        slopeFilters = {};
        for (auto& band : compressors) band.reset();
        initialised = false;
    }
    void configureCrossovers(float lowHz, float highHz, double sr,
                             CrossoverSlope slope = CrossoverSlope::gentle) noexcept
    {
        configureCrossovers(lowHz, highHz, sr, slope, slope);
    }
    void configureCrossovers(float lowHz, float highHz, double sr,
                             CrossoverSlope lowSlope, CrossoverSlope highSlope) noexcept
    {
        const double rate = std::max(1.0, sr);
        const auto coefficient = [rate](float hz) {
            const double f = std::clamp(static_cast<double>(hz), 0.001, rate * 0.45);
            const double g = std::tan(3.14159265358979323846 * f / rate);
            return static_cast<float>(g / (1.0 + g));
        };
        const float safeLow = std::min(lowHz, static_cast<float>(rate * 0.20));
        lowTarget = coefficient(safeLow);
        highTarget = coefficient(std::max(safeLow, highHz));
        smooth = timeCoefficient(20.0f, rate);
        routingStep = static_cast<float>(1.0 / std::max(1.0, rate * 0.01));
        slopeStep = static_cast<float>(1.0 / std::max(1.0, rate * 0.03));
        const auto choice = 3 * static_cast<std::size_t>(lowSlope) + static_cast<std::size_t>(highSlope);
        if (choice != slopeTarget)
        {
            // Each pair has its own state so automation can reverse an
            // in-progress crossfade without resetting an audible path.
            if (choice != 0 && slopeWeights[choice] == 0.0f) slopeFilters[choice] = {};
            slopeTarget = choice;
        }
    }
    void configureBand(std::size_t band, float threshold, float ratio, float knee,
                       float attack, float release, float makeupDb, double sr,
                       BandMode mode = BandMode::downward, bool rmsMode = false, float linkPercent = 100.0f,
                       float mixPercent = 100.0f, bool autoRelease = false,
                       float upwardPercent = 100.0f, float downwardPercent = 100.0f) noexcept
    {
        compressors[band].configure(threshold, ratio, knee, attack, release, sr, mode, rmsMode, linkPercent, autoRelease, upwardPercent, downwardPercent);
        makeupTarget[band] = fromDb(makeupDb);
        mixTarget[band] = std::clamp(mixPercent * 0.01f, 0.0f, 1.0f);
    }
    void configureRouting(const BandFlags& bypassed, const BandFlags& soloed) noexcept
    {
        const bool anySolo = std::any_of(soloed.begin(), soloed.end(), [](bool value) { return value; });
        for (std::size_t band = 0; band < bandCount; ++band)
        {
            // Solo temporarily overrides bypass without changing its parameter.
            enableTarget[band] = bypassed[band] && !soloed[band] ? 0.0f : 1.0f;
            listenTarget[band] = !anySolo || soloed[band] ? 1.0f : 0.0f;
        }
    }
    Bands split(float left, float right) noexcept
    {
        if (!initialised)
        {
            lowCoeff = lowTarget; highCoeff = highTarget;
            makeup = makeupTarget;
            bandMix = mixTarget;
            enableMix = enableTarget; listenMix = listenTarget;
            slopeWeights = {}; slopeWeights[slopeTarget] = 1.0f;
            initialised = true;
        }
        else
        {
            lowCoeff = lowTarget + smooth * (lowCoeff - lowTarget);
            highCoeff = highTarget + smooth * (highCoeff - highTarget);
            // Move the entire weight vector toward the requested endpoint,
            // preserving its sum during rapid direction changes.
            const float remaining = 1.0f - slopeWeights[slopeTarget];
            if (remaining <= slopeStep)
            {
                slopeWeights = {}; slopeWeights[slopeTarget] = 1.0f;
            }
            else
            {
                const float amount = slopeStep / remaining;
                for (std::size_t i = 0; i < slopeWeights.size(); ++i)
                    slopeWeights[i] += amount * ((i == slopeTarget ? 1.0f : 0.0f) - slopeWeights[i]);
            }
        }
        const Stereo input { left, right };
        Bands bands {};
        for (std::size_t ch = 0; ch < 2; ++ch)
        {
            const float low = lowpass(input[ch], lowCoeff, lowState[ch]);
            const float upper = lowpass(input[ch], highCoeff, highState[ch]);
            bands[0][ch] = low;
            bands[1][ch] = upper - low;
            bands[2][ch] = input[ch] - upper;
            if (slopeWeights[0] < 1.0f)
            {
                for (auto& band : bands) band[ch] *= slopeWeights[0];
                for (std::size_t order = 1; order < slopeWeights.size(); ++order)
                {
                    if (slopeWeights[order] <= 0.0f) continue;
                    float mid = 0.0f;
                    auto& filter = slopeFilters[order][ch];
                    const auto pair = filter.split(input[ch], lowCoeff, highCoeff,
                        static_cast<CrossoverSlope>(order / 3), static_cast<CrossoverSlope>(order % 3), mid);
                    bands[0][ch] += slopeWeights[order] * pair.low;
                    bands[1][ch] += slopeWeights[order] * mid;
                    bands[2][ch] += slopeWeights[order] * pair.high;
                }
            }
        }
        return bands;
    }
    Stereo process(float left, float right) noexcept
    {
        const auto bands = split(left, right);
        const auto ramp = [this](float value, float target)
        {
            return value + std::clamp(target - value, -routingStep, routingStep);
        };
        for (std::size_t band = 0; band < bandCount; ++band)
        {
            enableMix[band] = ramp(enableMix[band], enableTarget[band]);
            bandMix[band] = ramp(bandMix[band], mixTarget[band]);
            listenMix[band] = ramp(listenMix[band], listenTarget[band]);
        }
        const bool allAudible = std::all_of(listenMix.begin(), listenMix.end(),
            [](float value) { return value >= 1.0f; });
        // With all bands audible, add only the changes to the dry input
        // (exact unity reconstruction). During solos sum the selected
        // bands directly so excluded frequencies contribute no residual.
        Stereo output = allAudible ? Stereo { left, right } : Stereo {};
        if (allAudible && slopeWeights[0] < 1.0f)
            for (std::size_t ch = 0; ch < 2; ++ch)
                output[ch] = bands[0][ch] + bands[1][ch] + bands[2][ch];
        for (std::size_t band = 0; band < bandCount; ++band)
        {
            makeup[band] = makeupTarget[band] + smooth * (makeup[band] - makeupTarget[band]);
            const auto gains = compressors[band].stereoGain(bands[band][0], bands[band][1]);
            for (std::size_t ch = 0; ch < 2; ++ch)
            {
                const float processedGain = gains[ch] * makeup[band];
                // Blend within the already split band, including makeup.
                // At 100% this is the previous path exactly; 0% leaves
                // the band unprocessed without muting its frequencies.
                const float delta = (enableMix[band] * bandMix[band]) * (processedGain - 1.0f);
                const float contribution = allAudible ? delta : listenMix[band] * (1.0f + delta);
                output[ch] += bands[band][ch] * contribution;
            }
        }
        return output;
    }
    bool meterActive(std::size_t band) const noexcept { return enableTarget[band] > 0.0f && listenTarget[band] > 0.0f; }
    float gainAdjustmentDb(std::size_t band, std::size_t channel) const noexcept
    {
        const float wet = enableMix[band] * bandMix[band];
        if (wet <= 0.0f || listenMix[band] <= 0.0f) return 0.0f;
        const float adjustment = compressors[band].adjustmentDb(channel);
        if (wet >= 1.0f) return adjustment;
        // Display the effective compression adjustment after parallel
        // blend, still excluding manual makeup as before.
        return toDb(1.0f + wet * (fromDb(adjustment) - 1.0f));
    }
    float gainAdjustmentDb(std::size_t band) const noexcept
    {
        const float left = gainAdjustmentDb(band, 0), right = gainAdjustmentDb(band, 1);
        return std::abs(left) >= std::abs(right) ? left : right;
    }
    float reductionDb(std::size_t band) const noexcept
    {
        return std::max(0.0f, -std::min(gainAdjustmentDb(band, 0), gainAdjustmentDb(band, 1)));
    }
private:
    static float lowpass(float x, float g, float& state) noexcept
    {
        const float v = (x - state) * g;
        const float y = v + state;
        state = y + v;
        return y;
    }
    std::array<BandDynamics, bandCount> compressors {};
    Stereo lowState {}, highState {};
    // Pair 0 is the exact legacy first-order parallel crossover. The
    // other eight routes are evaluated only while selected or fading.
    std::array<std::array<SteepCrossover, 2>, 9> slopeFilters {};
    std::array<float, 9> slopeWeights { 1.0f };
    std::size_t slopeTarget = 0;
    float slopeStep = 1.0f;
    std::array<float, bandCount> makeup { 1, 1, 1 }, makeupTarget { 1, 1, 1 };
    std::array<float, bandCount> bandMix { 1, 1, 1 }, mixTarget { 1, 1, 1 };
    std::array<float, bandCount> enableMix { 1, 1, 1 }, enableTarget { 1, 1, 1 };
    std::array<float, bandCount> listenMix { 1, 1, 1 }, listenTarget { 1, 1, 1 };
    float lowCoeff = 0, highCoeff = 0, lowTarget = 0, highTarget = 0, smooth = 0;
    float routingStep = 1.0f;
    bool initialised = false;
};

// Zero-latency sample-peak limiter. Maintain independent and linked
// gain envelopes concurrently, so changing stereo link never resets gain
// history and every interpolation is bounded by the safe peak gain.
class Limiter
{
public:
    void reset() noexcept
    {
        independent = {};
        linked = {};
        applied = { 1.0f, 1.0f };
    }

    void configure(float ceilingDb, float releaseMs, double sr, float holdMs = 0.0f, float kneeDb = 0.0f, float shape = 0.0f) noexcept
    {
        ceiling = fromDb(ceilingDb);
        kneeTarget = std::clamp(kneeDb, 0.0f, 24.0f);
        shapeTarget = std::clamp(shape, -1.0f, 1.0f);
        shapeSmoothing = timeCoefficient(10.0f, sr);
        release = timeCoefficient(releaseMs, sr);
        fastRelease = timeCoefficient(releaseMs * 0.35f, sr);
        slowRelease = timeCoefficient(releaseMs * 3.0f, sr);
        activityAttack = timeCoefficient(80.0f, sr);
        activityRelease = timeCoefficient(180.0f, sr);
        holdSamples = static_cast<int>(std::lround(std::clamp(holdMs, 0.0f, 100.0f) * 0.001 * sr));
    }

    std::array<float, 2> process(float left, float right, float link = 1.0f, float automatic = 0.0f) noexcept
    {
        knee = kneeTarget + shapeSmoothing * (knee - kneeTarget);
        releaseShape = shapeTarget + shapeSmoothing * (releaseShape - shapeTarget);
        if (std::abs(knee - kneeTarget) < 0.00001f) knee = kneeTarget;
        if (std::abs(releaseShape - shapeTarget) < 0.00001f) releaseShape = shapeTarget;
        const auto targetFor = [this](float sample)
        {
            const float peak = std::abs(sample);
            if (knee > 0.0f && peak > 0.0f)
            {
                const float level = toDb(peak / ceiling);
                const float half = knee * 0.5f;
                if (level > -half && level < half)
                {
                    const float distance = level + half;
                    return fromDb(-distance * distance / (2.0f * knee));
                }
            }
            return peak > ceiling ? ceiling / peak : 1.0f;
        };
        const float targetL = targetFor(left), targetR = targetFor(right);
        const float commonTarget = std::min(targetL, targetR);
        const float commonGain = advance(linked, commonTarget, automatic);
        const float gainL = advance(independent[0], targetL, automatic);
        const float gainR = advance(independent[1], targetR, automatic);
        const auto linkGain = [link, commonGain](float gain)
        {
            if (link >= 1.0f) return commonGain;
            if (link <= 0.0f) return gain;
            return gain + link * (commonGain - gain);
        };
        applied = { std::min(targetL, linkGain(gainL)), std::min(targetR, linkGain(gainR)) };
        return { std::clamp(left * applied[0], -ceiling, ceiling),
                 std::clamp(right * applied[1], -ceiling, ceiling) };
    }
    // Delayed audio and anticipatory gain are aligned by LookaheadDelay.
    // A final sample guard handles e.g. a newly automated lower ceiling,
    // preserving the stereo link even when the guard must intervene.
    std::array<float, 2> applyLookahead(std::array<float, 2> input,
                                      std::array<float, 2> gains, float link) noexcept
    {
        const auto target = [this](float x)
        {
            return std::abs(x) > ceiling ? ceiling / std::abs(x) : 1.0f;
        };
        const float l = target(input[0]), r = target(input[1]);
        const float common = std::min(l, r);
        const auto safe = [link, common](float own)
        {
            if (link >= 1.0f) return common;
            if (link <= 0.0f) return own;
            return own + link * (common - own);
        };
        applied = { std::min(gains[0], safe(l)), std::min(gains[1], safe(r)) };
        return { std::clamp(input[0] * applied[0], -ceiling, ceiling),
                 std::clamp(input[1] * applied[1], -ceiling, ceiling) };
    }
    float meterGain(std::size_t channel) const noexcept { return applied[channel]; }
    float reductionDb(std::size_t channel = 0) const noexcept { return -toDb(applied[channel]); }

private:
    struct Envelope
    {
        float gain = 1.0f;
        float activity = 0.0f;
        float releaseSpan = 0.0f;
        int remaining = 0;
    };

    float advance(Envelope& state, float target, float automatic) const noexcept
    {
        // Follow the duration and depth of demand for limiting, not the
        // released envelope. Isolated peaks use the faster recovery,
        // while sustained limiting moves towards the slower recovery.
        const float demand = 1.0f - target;
        const float activityCoeff = demand > state.activity ? activityAttack : activityRelease;
        state.activity = demand + activityCoeff * (state.activity - demand);

        state.remaining = std::min(state.remaining, holdSamples);
        if (target <= state.gain)
        {
            state.gain = target;
            state.releaseSpan = 1.0f - target;
            if (target < 1.0f) state.remaining = holdSamples;
        }
        else if (state.remaining > 0)
        {
            --state.remaining;
        }
        else
        {
            float coefficient = release;
            if (automatic > 0.0f)
            {
                const float sustained = std::clamp(state.activity * 4.0f, 0.0f, 1.0f);
                const float adaptive = fastRelease + sustained * (slowRelease - fastRelease);
                coefficient += automatic * (adaptive - release);
            }
            if (releaseShape != 0.0f)
            {
                const float gap = target - state.gain;
                const float fraction = std::clamp(gap / std::max(state.releaseSpan, gap), 0.0f, 1.0f);
                const float scale = 1.0f + 0.75f * releaseShape * (1.0f - 2.0f * fraction);
                coefficient = std::clamp(1.0f - (1.0f - coefficient) * scale, 0.0f, 1.0f);
            }
            state.gain = target + coefficient * (state.gain - target);
        }
        return state.gain;
    }

    std::array<Envelope, 2> independent {};
    Envelope linked {};
    std::array<float, 2> applied { 1.0f, 1.0f };
    float ceiling = 1.0f, release = 0.0f;
    float fastRelease = 0.0f, slowRelease = 0.0f, activityAttack = 0.0f, activityRelease = 0.0f;
    float knee = 0.0f, kneeTarget = 0.0f, releaseShape = 0.0f, shapeTarget = 0.0f, shapeSmoothing = 0.0f;
    int holdSamples = 0;
};

// A causal window minimum followed by a moving average, both of length
// N+1. At time t+N every minimum in that average included gain[t], so
// the average is <= gain[t]. Applying it to audio delayed by N gives
// a gradual linear pre-attack while retaining the sample-peak ceiling.
// Monotonic minimum deque and running sum: O(1) amortised work/sample,
// all storage allocated before processing; no scan of the lookahead window.
class LookaheadGain
{
public:
    void prepare(int maximum)
    {
        minima.resize(static_cast<std::size_t>(maximum) + 2);
        average.resize(static_cast<std::size_t>(maximum) + 1);
        reset(0);
    }
    void reset(int samples) noexcept
    {
        window = static_cast<std::size_t>(samples) + 1;
        head = tail = count = clock = position = used = 0;
        sum = static_cast<double>(window);
    }
    float process(float value, float shape = 0.0f) noexcept
    {
        if (window == 1) return value;
        const auto n = minima.size();
        while (count > 0 && clock - minima[head].time >= window)
        {
            head = (head + 1) % n;
            --count;
        }
        while (count > 0)
        {
            const auto back = (tail + n - 1) % n;
            if (minima[back].gain < value) break;
            tail = back;
            --count;
        }
        minima[tail] = { value, clock++ };
        tail = (tail + 1) % n;
        ++count;
        const float minimum = minima[head].gain;
        const float previous = used < window ? 1.0f : average[position];
        if (used < window) ++used;
        sum += static_cast<double>(minimum) - static_cast<double>(previous);
        average[position] = minimum;
        if (++position == window) position = 0;
        const float mean = static_cast<float>(std::clamp(sum / static_cast<double>(window), 0.0, 1.0));
        if (shape == 0.0f) return mean;
        // Warp the linear ramp with a bounded quadratic shoulder. Positive
        // shape eases into attenuation sooner; negative keeps the onset sharper.
        const float depth = std::max(0.0f, 1.0f - minimum);
        if (depth <= 0.000001f) return mean;
        const float p = std::clamp((1.0f - mean) / depth, 0.0f, 1.0f);
        return std::clamp(mean - shape * depth * p * (1.0f - p), 0.0f, 1.0f);
    }
private:
    struct Entry { float gain = 1.0f; std::size_t time = 0; };
    std::vector<Entry> minima;
    std::vector<float> average;
    std::size_t window = 1, head = 0, tail = 0, count = 0, clock = 0, position = 0, used = 0;
    double sum = 1.0;
};

inline constexpr std::array<float, 5> lookaheadTimesMs { 0, 1, 2, 5, 10 };
inline int lookaheadSamples(int choice, double sr) noexcept
{
    return static_cast<int>(std::lround(lookaheadTimesMs[static_cast<std::size_t>(
        std::clamp(choice, 0, static_cast<int>(lookaheadTimesMs.size()) - 1))] * 0.001 * sr));
}
class LookaheadDelay
{
public:
    using Stereo = std::array<float, 2>;
    struct Frame { Stereo raw {}, driven {}, dry {}; };
    void prepare(double sr)
    {
        const auto maximum = lookaheadSamples(static_cast<int>(lookaheadTimesMs.size()) - 1, sr);
        ring.assign(static_cast<std::size_t>(maximum) + 1, Frame {});
        for (auto& envelope : envelopes) envelope.prepare(maximum);
        delay = 0;
        reset();
    }
    // Clear histories on prepare/release, but keep the delay-line warm
    // across selection, limiter power and bypass changes.
    void reset() noexcept
    {
        std::fill(ring.begin(), ring.end(), Frame {});
        write = 0;
        resetGain();
    }
    void resetGain() noexcept
    {
        for (auto& envelope : envelopes) envelope.reset(delay);
        applied = { 1.0f, 1.0f };
    }
    void setDelay(int samples) noexcept
    {
        const int next = ring.empty() ? 0 : std::clamp(samples, 0, static_cast<int>(ring.size()) - 1);
        if (next == delay) return;
        delay = next;
        resetGain();
    }
    int delaySamples() const noexcept { return delay; }
    Frame push(Frame frame, Stereo gain) noexcept
    {
        if (ring.empty()) return frame;
        ring[write] = frame;
        const auto read = (write + ring.size() - static_cast<std::size_t>(delay)) % ring.size();
        const auto output = ring[read];
        if (++write == ring.size()) write = 0;
        for (std::size_t ch = 0; ch < applied.size(); ++ch)
            applied[ch] = envelopes[ch].process(gain[ch]);
        return output;
    }
    Stereo gain() const noexcept { return applied; }
private:
    std::vector<Frame> ring;
    std::array<LookaheadGain, 2> envelopes;
    Stereo applied { 1.0f, 1.0f };
    int delay = 0;
    std::size_t write = 0;
};

// A fixed-duration, peak-preserving history of signed waveform extrema.
// Pack all four values into one atomic word so the GUI never sees torn
// input/output buckets, even when the ring wraps during a repaint.
struct WavePoint { float inLow = 0, inHigh = 0, outLow = 0, outHigh = 0; };
class WaveformHistory
{
public:
    static constexpr std::size_t capacity = 256;
    using Snapshot = std::array<WavePoint, capacity>;
    void prepare(double sampleRate) noexcept
    {
        stride = std::max(1, static_cast<int>(std::lround(sampleRate * 0.01)));
        reset();
    }
    void reset() noexcept { position = 0; used = 0; published.store(0, std::memory_order_release); }
    void push(float inL, float inR, float outL, float outR) noexcept
    {
        const WavePoint next { std::min(inL, inR), std::max(inL, inR),
                               std::min(outL, outR), std::max(outL, outR) };
        if (used == 0) bucket = next;
        else
        {
            bucket.inLow = std::min(bucket.inLow, next.inLow);
            bucket.inHigh = std::max(bucket.inHigh, next.inHigh);
            bucket.outLow = std::min(bucket.outLow, next.outLow);
            bucket.outHigh = std::max(bucket.outHigh, next.outHigh);
        }
        if (++used < stride) return;
        used = 0;
        slots[position % capacity].store(pack(bucket), std::memory_order_relaxed);
        published.store(++position, std::memory_order_release);
    }
    Snapshot snapshot() const noexcept
    {
        Snapshot result {};
        const auto end = published.load(std::memory_order_acquire);
        const auto count = std::min<std::uint64_t>(end, capacity);
        for (std::uint64_t i = 0; i < count; ++i)
            result[capacity - count + i] = unpack(slots[(end - count + i) % capacity].load(std::memory_order_relaxed));
        return result;
    }
private:
    static std::uint64_t encode(float v) noexcept
    {
        if (!std::isfinite(v)) v = 0.0f;
        return static_cast<std::uint64_t>(std::lround((std::clamp(v, -2.0f, 2.0f) + 2.0f) * 16383.75f));
    }
    static float decode(std::uint64_t v) noexcept { return static_cast<float>(v & 65535u) / 16383.75f - 2.0f; }
    static std::uint64_t pack(WavePoint p) noexcept
    { return encode(p.inLow) | (encode(p.inHigh) << 16u) | (encode(p.outLow) << 32u) | (encode(p.outHigh) << 48u); }
    static WavePoint unpack(std::uint64_t v) noexcept
    { return { decode(v), decode(v >> 16u), decode(v >> 32u), decode(v >> 48u) }; }
    std::array<std::atomic<std::uint64_t>, capacity> slots {};
    std::atomic<std::uint64_t> published { 0 };
    std::uint64_t position = 0;
    int stride = 441, used = 0;
    WavePoint bucket {};
};
}
