#pragma once
#include "DynamicsDSP.h"

namespace dynamis
{
// Mirrored ring: all age-indexed taps are contiguous. Storage is sized
// during prepare, and neither pushing nor changing the tap allocates.
template <class T> class LimiterHistory
{
public:
    void prepare(int maximumAge)
    {
        length = static_cast<std::size_t>(maximumAge) + 1;
        values.assign(length * 2, T {});
        position = 0;
    }
    void reset(const T& initial = T {}) noexcept { std::fill(values.begin(), values.end(), initial); position = 0; }
    void push(const T& x) noexcept
    {
        if (position == 0) position = length;
        --position;
        values[position] = values[position + length] = x;
    }
    const T* taps() const noexcept { return values.data() + position; }
    const T& at(int age) const noexcept { return taps()[static_cast<std::size_t>(age)]; }
private:
    std::vector<T> values;
    std::size_t length = 0, position = 0;
};

using LimiterStereo = std::array<float, 2>;
inline constexpr std::array<int, 4> limiterOversamplingFactors { 1, 2, 4, 8 };

class LimiterFIR
{
public:
    static constexpr int radius = 16;
    static constexpr int taps = 2 * radius + 1;
    static constexpr int phases = 8;
    using Kernel = std::array<float, taps>;
    void prepare()
    {
        for (int phase = 0; phase < phases; ++phase)
        {
            auto& row = interpolation[static_cast<std::size_t>(phase)];
            double total = 0;
            for (int k = 0; k < taps; ++k)
            {
                const double x = k - radius + static_cast<double>(phase) / phases;
                const double w = window(x) * sinc(x);
                row[static_cast<std::size_t>(k)] = static_cast<float>(w);
                total += w;
            }
            for (auto& w : row) w = static_cast<float>(w / total);
        }
        for (std::size_t index = 1; index < limiterOversamplingFactors.size(); ++index)
        {
            const int factor = limiterOversamplingFactors[index];
            auto& row = decimation[index - 1];
            double total = 0;
            for (int k = 0; k <= 2 * radius * factor; ++k)
            {
                const double x = static_cast<double>(k - radius * factor) / factor;
                // Band-limit before decimation; linear phase, unity DC.
                const double w = window(x) * sinc(0.96 * x);
                row[static_cast<std::size_t>(k)] = static_cast<float>(w);
                total += w;
            }
            for (int k = 0; k <= 2 * radius * factor; ++k)
                row[static_cast<std::size_t>(k)] = static_cast<float>(row[static_cast<std::size_t>(k)] / total);
        }
    }
    const Kernel& phaseKernel(int p) const noexcept { return interpolation[static_cast<std::size_t>(p)]; }
    LimiterStereo interpolate(const LimiterStereo* x, int phase) const noexcept
    {
        if (phase == 0) return x[radius];
        return dot(x, phaseKernel(phase).data(), taps);
    }
    LimiterStereo downsample(const LimiterStereo* x, int choice) const noexcept
    {
        const int factor = limiterOversamplingFactors[static_cast<std::size_t>(choice)];
        return dot(x + factor - 1, decimation[static_cast<std::size_t>(choice - 1)].data(), 2 * radius * factor + 1);
    }
private:
    static double sinc(double x) noexcept
    {
        constexpr double pi = 3.14159265358979323846;
        return std::abs(x) < 1e-12 ? 1.0 : std::sin(pi * x) / (pi * x);
    }
    static double window(double x) noexcept
    {
        constexpr double pi = 3.14159265358979323846;
        if (std::abs(x) >= radius) return 0.0;
        return 0.42 + 0.5 * std::cos(pi * x / radius) + 0.08 * std::cos(2 * pi * x / radius);
    }
    static LimiterStereo dot(const LimiterStereo* x, const float* w, int count) noexcept
    {
        LimiterStereo y {};
        for (int k = 0; k < count; ++k)
        {
            y[0] += x[k][0] * w[k];
            y[1] += x[k][1] * w[k];
        }
        return y;
    }
    std::array<Kernel, phases> interpolation {};
    std::array<std::array<float, 2 * radius * phases + 1>, 3> decimation {};
};

// Post-decimation true-peak guard. The 8-phase sinc estimate is made
// BEFORE gain is applied. Bound possible reconstruction error due to gain
// variation: |g[j] - g[k]| <= |j-k|/(N+1), because the gain smoother is a
// moving average of N+1 bounded values. Subtract this conservative error
// from the target ceiling. This is stronger than simply measuring the
// pre-gain interpolated peak, which can miss modulation-induced overshoot.
class TruePeakGuard
{
public:
    static int smoothingSamples(double sr) noexcept { return std::max(64, static_cast<int>(std::ceil(sr * 0.002))); }
    void prepare(double sr)
    {
        anticipation = smoothingSamples(sr);
        history.prepare(LimiterFIR::radius + anticipation + LimiterFIR::taps);
        gainHistory.prepare(latency());
        for (auto& smoother : smooth) smoother.prepare(anticipation);
        reset();
    }
    int latency() const noexcept { return LimiterFIR::radius + anticipation; }
    void reset() noexcept
    {
        history.reset(); gainHistory.reset({ 1, 1 });
        recovery = applied = { 1, 1 };
        for (auto& smoother : smooth) smoother.reset(anticipation);
    }
    void configure(double sr, float releaseMs) noexcept { release = timeCoefficient(releaseMs, sr); }
    LimiterStereo process(const LimiterFIR& fir, LimiterStereo input, LimiterStereo mainGain,
                          float ceiling, float link, bool active) noexcept
    {
        history.push(input); gainHistory.push(mainGain);
        LimiterStereo target { 1, 1 };
        if (active)
        {
            // 0.2 dB reserve for extrema between the finite detector phases.
            const float limit = ceiling * fromDb(-0.2f);
            const auto* x = history.taps();
            const float slope = 1.0f / static_cast<float>(anticipation + 1);
            for (int p = 0; p < LimiterFIR::phases; ++p)
            {
                const auto reconstructed = fir.interpolate(x, p);
                LimiterStereo error {};
                if (p != 0)
                {
                    const auto& weights = fir.phaseKernel(p);
                    for (int k = 0; k < LimiterFIR::taps; ++k)
                    {
                        const float w = std::abs(weights[static_cast<std::size_t>(k)])
                            * static_cast<float>(std::abs(k - LimiterFIR::radius)) * slope;
                        error[0] += std::abs(x[k][0]) * w;
                        error[1] += std::abs(x[k][1]) * w;
                    }
                }
                for (std::size_t ch = 0; ch < 2; ++ch)
                {
                    const float budget = std::max(0.0f, limit - error[ch]);
                    const float peak = std::abs(reconstructed[ch]);
                    if (peak > budget) target[ch] = std::min(target[ch], budget / peak);
                }
            }
            const float common = std::min(target[0], target[1]);
            for (auto& t : target) t += link * (common - t);
        }
        auto output = history.at(latency());
        const auto priorGain = gainHistory.at(latency());
        for (std::size_t ch = 0; ch < 2; ++ch)
        {
            recovery[ch] = target[ch] < recovery[ch] ? target[ch] : target[ch] + release * (recovery[ch] - target[ch]);
            const float g = smooth[ch].process(recovery[ch]);
            output[ch] *= g;
            applied[ch] = active ? priorGain[ch] * g : 1.0f;
            if (active) output[ch] = std::clamp(output[ch], -ceiling, ceiling);
        }
        return output;
    }
    LimiterStereo gain() const noexcept { return applied; }
private:
    LimiterHistory<LimiterStereo> history, gainHistory;
    std::array<LookaheadGain, 2> smooth;
    LimiterStereo recovery { 1, 1 }, applied { 1, 1 };
    int anticipation = 64;
    float release = 0;
};

class QualityLimiter
{
public:
    using Frame = LookaheadDelay::Frame;
    struct Result { Frame delayed; LimiterStereo limited, gain; };
    void prepare(double rate)
    {
        sr = rate;
        const int maxLook = lookaheadSamples(4, sr);
        fir.prepare();
        tp.prepare(sr);
        source.prepare(maxLook + 2 * LimiterFIR::radius + tp.latency());
        up.prepare(LimiterFIR::taps - 1);
        down.prepare(2 * LimiterFIR::radius * 8 + 7);
        highHistory.prepare(maxLook * 8);
        meterHistory.prepare(LimiterFIR::radius);
        for (auto& envelope : smoothing) envelope.prepare(maxLook * 8);
        look = osChoice = 0; truePeak = false;
        ready = true;
        reset();
    }
    void reset() noexcept
    {
        if (!ready) return;
        source.reset();
        resetGain();
    }
    void resetGain() noexcept
    {
        if (!ready) return;
        limiter.reset(); tp.reset(); up.reset(); down.reset(); highHistory.reset(); meterHistory.reset({ 1, 1 });
        for (auto& envelope : smoothing) envelope.reset(look * factor());
        meter = { 1, 1 };
        wasActive = false; inactiveSeen = false; transitionLeft = 0;
    }
    void setQuality(int samples, int quality, bool protect) noexcept
    {
        if (!ready) return;
        samples = std::clamp(samples, 0, lookaheadSamples(4, sr));
        quality = std::clamp(quality, 0, 3);
        if (samples == look && quality == osChoice && protect == truePeak) return;
        const bool rateChanged = quality != osChoice;
        const bool tpChanged = protect != truePeak;
        look = samples; osChoice = quality; truePeak = protect;
        // Preserve the warm base-rate source history through latency changes.
        for (auto& envelope : smoothing) envelope.reset(look * factor());
        if (rateChanged)
        {
            limiter.reset(); up.reset(); down.reset(); highHistory.reset(); meterHistory.reset({ 1, 1 });
            transitionLeft = wasActive && osChoice > 0 ? mainLatency() + transitionFade() : 0;
        }
        if (rateChanged || tpChanged) tp.reset();
    }
    int factor() const noexcept { return limiterOversamplingFactors[static_cast<std::size_t>(osChoice)]; }
    int mainLatency() const noexcept { return look + (osChoice > 0 ? 2 * LimiterFIR::radius : 0); }
    int latency() const noexcept { return ready ? mainLatency() + (truePeak ? tp.latency() : 0) : 0; }
    void configure(float ceilingDb, float releaseMs, float holdMs, float kneeDb = 0.0f, float releaseShape = 0.0f, float transientShape = 0.0f) noexcept
    {
        ceiling = fromDb(ceilingDb);
        limiter.configure(ceilingDb, releaseMs, sr * factor(), holdMs, kneeDb, releaseShape);
        transientTarget = std::clamp(transientShape, -1.0f, 1.0f);
        transientCoefficient = timeCoefficient(10.0f, sr);
        tp.configure(sr, releaseMs);
    }
    Result process(Frame frame, bool active, float link, float automatic) noexcept
    {
        if (!ready) return { frame, frame.driven, { 1, 1 } };
        source.push(frame);
        transient = transientTarget + transientCoefficient * (transient - transientTarget);
        if (std::abs(transient - transientTarget) < 0.00001f) transient = transientTarget;
        LimiterStereo limited {}, gain { 1, 1 };
        const auto input = frame.driven;
        if (osChoice == 0)
        {
            if (active) limited = limiter.process(input[0], input[1], link, automatic);
            else limiter.reset();
            LimiterStereo smoothGain {};
            for (std::size_t ch = 0; ch < 2; ++ch)
                smoothGain[ch] = smoothing[ch].process(limiter.meterGain(ch), transient);
            if (look > 0 && active)
                limited = limiter.applyLookahead(source.at(look).driven, smoothGain, link);
            gain = { limiter.meterGain(0), limiter.meterGain(1) };
        }
        else
        {
            up.push(input);
            if (active)
            {
                if (!wasActive && inactiveSeen)
                    transitionLeft = mainLatency() + transitionFade();
                const int f = factor();
                for (int phase = 0; phase < f; ++phase)
                {
                    const auto x = fir.interpolate(up.taps(), phase * LimiterFIR::phases / f);
                    auto high = limiter.process(x[0], x[1], link, automatic);
                    highHistory.push(x);
                    LimiterStereo smoothGain {};
                    for (std::size_t ch = 0; ch < 2; ++ch)
                        smoothGain[ch] = smoothing[ch].process(limiter.meterGain(ch), transient);
                    if (look > 0) high = limiter.applyLookahead(highHistory.at(look * f), smoothGain, link);
                    down.push(high);
                    for (std::size_t ch = 0; ch < 2; ++ch)
                        gain[ch] = std::min(gain[ch], limiter.meterGain(ch));
                }
                limited = fir.downsample(down.taps(), osChoice);
                // Decimation can ring past the high-rate sample ceiling.
                // A base-rate linked sample guard handles that overshoot.
                const auto guarded = limiter.applyLookahead(limited, { 1, 1 }, link);
                meterHistory.push(gain);
                gain = meterHistory.at(LimiterFIR::radius);
                for (std::size_t ch = 0; ch < 2; ++ch)
                    gain[ch] = gain[ch] * limiter.meterGain(ch);
                limited = guarded;
                // When waking a sleeping high-rate path, use a time-aligned
                // sample-limited tap until its filter/delay history is valid,
                // then fade in the high-rate result. No startup silence hole.
                if (transitionLeft > 0)
                {
                    const float blend = 1.0f - std::min(1.0f,
                        static_cast<float>(transitionLeft) / static_cast<float>(transitionFade()));
                    const auto fallback = limiter.applyLookahead(source.at(mainLatency()).driven, { 1, 1 }, link);
                    for (std::size_t ch = 0; ch < 2; ++ch)
                    {
                        limited[ch] = fallback[ch] + blend * (limited[ch] - fallback[ch]);
                        limited[ch] = std::clamp(limited[ch], -ceiling, ceiling);
                        gain[ch] = limiter.meterGain(ch) + blend * (gain[ch] - limiter.meterGain(ch));
                    }
                    --transitionLeft;
                }
            }
            else if (wasActive)
            {
                limiter.reset(); down.reset(); highHistory.reset(); meterHistory.reset({ 1, 1 });
                for (auto& envelope : smoothing) envelope.reset(look * factor());
            }
        }
        if (!active)
        {
            limited = source.at(mainLatency()).driven;
            inactiveSeen = true;
        }
        wasActive = active;
        if (truePeak)
        {
            // TP operates on the base-rate result, after the decimator.
            // Bound input through the same sample guard during power fades.
            if (!active) for (auto& x : limited) x = std::clamp(x, -ceiling, ceiling);
            limited = tp.process(fir, limited, gain, ceiling, link, active);
            gain = tp.gain();
        }
        meter = active ? gain : LimiterStereo { 1, 1 };
        return { source.at(latency()), limited, meter };
    }
    float meterGain(std::size_t ch) const noexcept { return meter[ch]; }
    float reductionDb(std::size_t ch) const noexcept { return -toDb(meter[ch]); }
private:
    int transitionFade() const noexcept { return std::max(1, static_cast<int>(std::lround(sr * 0.002))); }
    Limiter limiter;
    LimiterFIR fir;
    TruePeakGuard tp;
    LimiterHistory<Frame> source;
    LimiterHistory<LimiterStereo> up, down, highHistory, meterHistory;
    std::array<LookaheadGain, 2> smoothing;
    LimiterStereo meter { 1, 1 };
    double sr = 44100;
    float ceiling = 1;
    float transient = 0.0f, transientTarget = 0.0f, transientCoefficient = 0.0f;
    int look = 0, osChoice = 0, transitionLeft = 0;
    bool truePeak = false, ready = false, wasActive = false, inactiveSeen = false;
};
}
