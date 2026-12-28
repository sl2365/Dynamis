#include "../source/MasteringMonitor.h"
#include <cassert>
#include <iostream>

using namespace dynamis;
static bool near(float a, float b, float tol = 0.0001f) { return std::abs(a-b) <= tol; }
static QualityLimiter::Frame frame(LimiterStereo v) { return {v,v,v}; }

int main()
{
    constexpr double pi = 3.14159265358979323846;
    for (double sr : {44100.0, 48000.0, 96000.0, 192000.0})
    {
        Limiter hard, soft;
        hard.configure(-1, 100, sr);
        soft.configure(-1, 100, sr, 0, 12);
        const float below = fromDb(-4);
        float x = 0, y = 0;
        for (int i = 0; i < static_cast<int>(sr*0.2); ++i)
        {
            x = hard.process(below, below)[0];
            y = soft.process(below, below)[0];
        }
        assert(near(x, below) && y < x && y > 0.85f*x);
        Limiter quick, gentle, neutral;
        quick.configure(-1,100,sr,0,0,-1);
        gentle.configure(-1,100,sr,0,0,1);
        neutral.configure(-1,100,sr);
        for (int i = 0; i < static_cast<int>(sr*0.2); ++i)
        {
            quick.process(2,2); gentle.process(2,2); neutral.process(2,2);
        }
        for (int i = 0; i < static_cast<int>(sr*0.015); ++i)
        {
            quick.process(0.1f,0.1f); gentle.process(0.1f,0.1f); neutral.process(0.1f,0.1f);
        }
        assert(quick.meterGain(0) > neutral.meterGain(0));
        assert(gentle.meterGain(0) < neutral.meterGain(0));
        LookaheadGain sharp, smooth, linear;
        for (auto* g : {&sharp,&smooth,&linear}) { g->prepare(32); g->reset(32); }
        assert(sharp.process(0.3f,-1) > linear.process(0.3f));
        assert(smooth.process(0.3f,1) < 1.0f - 0.7f/33.0f);
        for (int os = 0; os < 4; ++os)
        {
            QualityLimiter q; q.prepare(sr); q.setQuality(lookaheadSamples(2,sr),os,true);
            q.configure(-1,50,5,12,0.8f,-0.8f);
            for (int i = 0; i < static_cast<int>(sr*0.045); ++i)
            {
                if (i == static_cast<int>(sr*0.02)) q.configure(-1,50,5,3,-0.9f,0.9f);
                const float a = 1.4f*static_cast<float>(std::sin(2*pi*997*i/sr));
                const auto r = q.process(frame({a,-0.75f*a}),true,0.65f,0.6f);
                for (float v : r.limited) assert(std::isfinite(v) && std::abs(v) <= fromDb(-1)+0.00001f);
            }
        }
        LimiterMatch match; match.prepare(sr);
        LimiterStereo m {};
        for (int i=0; i<static_cast<int>(sr*1.0); ++i)
            m=match.process({0.1f,0.1f},{0.4f,0.4f},true,true);
        assert(near(m[0],0.1f,0.001f));
        for(int i=0;i<static_cast<int>(sr*0.025);++i)
            m=match.process({0.1f,0.1f},{0.4f,0.4f},false,true);
        assert(near(m[0],0.4f));
        MasteringStats meter; meter.prepare(sr);
        for(int i=0;i<static_cast<int>(sr*0.7);++i)
        {
            const float v=fromDb(-23.0f)*static_cast<float>(std::sin(2*pi*997*i/sr));
            meter.process({v,v},fromDb(-3),false);
        }
        const auto stats=meter.snapshot();
        assert(std::abs(stats.integrated+23.0f)<0.35f);
        assert(std::abs(toDb(stats.truePeak)+23.0f)<0.1f);
        assert(near(stats.reduction,3,0.001f) && stats.clips==0);
        meter.process({1.2f,-1.2f},1,false);
        for (int i=0; i<32; ++i) meter.process({0,0},1,false);
        assert(meter.snapshot().clips>=1);
        const auto beforePause = meter.snapshot();
        meter.pause();
        assert(meter.snapshot().integrated==beforePause.integrated);
        meter.reset();
        assert(meter.snapshot().truePeak==0 && meter.snapshot().clips==0 && meter.snapshot().integrated==-100);
    }
    std::cout << "PASS: soft knee, shaped recovery and lookahead, quality ceilings, MATCH attenuation/fade, K-weighted reference, true peak, clipping, pause and reset across 44.1–192 kHz\n";
}
