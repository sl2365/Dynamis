#pragma once
#include "LimiterQuality.h"

namespace dynamis
{
// Attenuation-only, stereo-linked level matching for temporary listening.
// Compare the undriven, latency-aligned limiter input with its normal output.
class LimiterMatch
{
public:
    void prepare(double rate) noexcept
    {
        meterCoeff = timeCoefficient(400.0f, rate);
        gainCoeff = timeCoefficient(80.0f, rate);
        fadeStep = static_cast<float>(1.0 / std::max(1.0, rate * 0.02));
        reset();
    }
    void reset() noexcept { inputEnergy = outputEnergy = 0; gain = 1; wet = 0; }
    bool active() const noexcept { return wet > 0.0f; }
    LimiterStereo process(LimiterStereo input, LimiterStereo output, bool wanted, bool measure) noexcept
    {
        if (measure)
        {
            const float in = 0.5f * (input[0]*input[0] + input[1]*input[1]);
            const float out = 0.5f * (output[0]*output[0] + output[1]*output[1]);
            inputEnergy = in + meterCoeff * (inputEnergy - in);
            outputEnergy = out + meterCoeff * (outputEnergy - out);
            const float target = inputEnergy > 1.0e-10f && outputEnergy > 1.0e-10f
                ? std::clamp(std::sqrt(inputEnergy / outputEnergy), 0.015625f, 1.0f) : 1.0f;
            gain = target + gainCoeff * (gain - target);
        }
        wet += std::clamp((wanted ? 1.0f : 0.0f) - wet, -fadeStep, fadeStep);
        if (wet == 0.0f) return output;
        const float scale = 1.0f + wet * (gain - 1.0f);
        return { output[0] * scale, output[1] * scale };
    }
private:
    float inputEnergy = 0, outputEnergy = 0, gain = 1, wet = 0;
    float meterCoeff = 0, gainCoeff = 0, fadeStep = 1;
};

// Approximate integrated BS.1770-style gated loudness using K weighting,
// 400 ms windows with 100 ms hops, absolute and relative energy gates.
// Bounded 0.1 LU histogram; actual energy sums retained inside each bin.
// No allocation or lock in the audio path. Not a certified meter.
class MasteringStats
{
public:
    struct Snapshot { float truePeak = 0, reduction = 0, integrated = -100; std::uint32_t clips = 0; };
    void prepare(double sr)
    {
        constexpr double pi = 3.14159265358979323846;
        const double rate = std::max(8000.0, sr);
        const double k = std::tan(pi * 1681.974450955533 / rate);
        constexpr double q = 0.7071752369554196;
        const double vh = std::pow(10.0, 3.999843853973347 / 20.0);
        const double vb = std::pow(vh, 0.4996667741545416);
        const double a = 1.0 + k/q + k*k;
        shelf = {(vh + vb*k/q + k*k)/a, 2.0*(k*k-vh)/a,
            (vh-vb*k/q+k*k)/a, 2.0*(k*k-1.0)/a, (1.0-k/q+k*k)/a};
        const double h = std::tan(pi * 38.13547087602444 / rate);
        constexpr double hq = 0.5003270373238773;
        const double ha = 1.0 + h/hq + h*h;
        highpass = {1.0, -2.0, 1.0, 2.0*(h*h-1.0)/ha, (1.0-h/hq+h*h)/ha};
        hop = std::max(1, static_cast<int>(std::lround(sr * 0.1)));
        fir.prepare();
        history.prepare(LimiterFIR::taps - 1);
        reset();
    }
    void reset() noexcept
    {
        histogram = {}; total = {}; windows = {}; current = {}; shelfState = {}; hpState = {};
        result = {}; pending = 0; blocks = 0; pos = 0; history.reset();
    }
    // Pause without joining disparate audio into a single loudness window.
    void pause() noexcept
    {
        current = {}; windows = {}; pending = blocks = pos = 0;
        shelfState = {}; hpState = {}; history.reset();
    }
    void process(LimiterStereo output, float gain, bool mono) noexcept
    {
        if (mono) output[1] = output[0];
        history.push(output);
        const auto centre = history.at(LimiterFIR::radius);
        float peak = std::max(std::abs(centre[0]), std::abs(centre[1]));
        for (int phase = 2; phase < LimiterFIR::phases; phase += 2)
        {
            const auto v = fir.interpolate(history.taps(), phase);
            peak = std::max(peak, std::max(std::abs(v[0]), std::abs(v[1])));
        }
        result.truePeak = std::max({result.truePeak, peak, std::abs(output[0]), std::abs(output[1])});
        if (peak > 1.0f && result.clips < 999999999u) ++result.clips;
        result.reduction = std::max(result.reduction, -toDb(gain));
        double e = 0;
        for (int ch = 0; ch < (mono ? 1 : 2); ++ch)
        {
            const double y = filter(highpass, hpState[ch], filter(shelf, shelfState[ch], output[ch]));
            e += y*y;
        }
        current += e;
        if (++pending < hop) return;
        windows[pos] = current / hop;
        pos = (pos + 1) % 4;
        current = 0; pending = 0;
        if (++blocks < 4) return;
        blocks = 4;
        const double energy = 0.25 * (windows[0]+windows[1]+windows[2]+windows[3]);
        const double lu = loudness(energy);
        if (lu < -70.0) return;
        const auto bin = static_cast<std::size_t>(std::clamp(static_cast<int>((lu+70.0)*10.0), 0, 1199));
        histogram[bin] += 1.0; total[bin] += energy;
        double sum = 0, count = 0;
        for (std::size_t i = 0; i < histogram.size(); ++i) { sum += total[i]; count += histogram[i]; }
        const double gate = std::max(-70.0, loudness(sum / count) - 10.0);
        const auto first = static_cast<std::size_t>(std::clamp(static_cast<int>(std::ceil((gate+70.0)*10.0)), 0, 1199));
        sum = count = 0;
        for (std::size_t i = first; i < histogram.size(); ++i) { sum += total[i]; count += histogram[i]; }
        // If quantisation places a very narrow distribution in the gate bin,
        // include that bin rather than divide by zero.
        if (count == 0) { sum = total[bin]; count = histogram[bin]; }
        result.integrated = static_cast<float>(loudness(sum / count));
    }
    Snapshot snapshot() const noexcept { return result; }
private:
    struct Coeff { double b0=1,b1=0,b2=0,a1=0,a2=0; };
    struct State { double z1=0,z2=0; };
    static double filter(const Coeff& c, State& s, double x) noexcept
    {
        const double y = c.b0*x+s.z1;
        s.z1 = c.b1*x-c.a1*y+s.z2; s.z2 = c.b2*x-c.a2*y;
        return y;
    }
    static double loudness(double energy) noexcept { return -0.691 + 10.0*std::log10(std::max(1e-20, energy)); }
    Coeff shelf, highpass;
    std::array<State, 2> shelfState {}, hpState {};
    std::array<double, 1200> histogram {}, total {};
    std::array<double, 4> windows {};
    double current = 0;
    int hop = 4410, pending = 0, blocks = 0, pos = 0;
    LimiterFIR fir;
    LimiterHistory<LimiterStereo> history;
    Snapshot result {};
};
}
