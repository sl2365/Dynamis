#include "../source/LimiterQuality.h"
#include <cassert>
#include <iostream>
#include <limits>

using namespace dynamis;
static bool near(float a, float b, float tolerance = 0.00002f) { return std::abs(a-b) <= tolerance; }
static QualityLimiter::Frame frame(LimiterStereo v)
{
    return { v, v, v };
}

// Independent 16-phase, 65-tap windowed sinc reference. Test sampled
// reconstructed peaks, not a claim of standards certification.
static float reconstructedPeak(const std::vector<LimiterStereo>& samples)
{
    constexpr int r = 32, pcount = 16;
    constexpr double pi = 3.14159265358979323846;
    std::array<std::array<double,2*r+1>,pcount> kernels {};
    for (int p=0;p<pcount;++p)
    {
        double total=0;
        for (int k=-r;k<=r;++k)
        {
            const double x=static_cast<double>(k)-static_cast<double>(p)/pcount;
            const double window=std::abs(x)>=r ? 0 : 0.42+0.5*std::cos(pi*x/r)+0.08*std::cos(2*pi*x/r);
            const double sinc=std::abs(x)<1e-12 ? 1 : std::sin(pi*x)/(pi*x);
            kernels[static_cast<std::size_t>(p)][static_cast<std::size_t>(k+r)] = window*sinc;
            total += window*sinc;
        }
        for (double& w : kernels[static_cast<std::size_t>(p)]) w/=total;
    }
    double peak=0;
    for (std::size_t i=r;i+r<samples.size();++i)
        for (const auto& w:kernels)
        {
            double l=0, rr=0;
            for (std::size_t k=0;k<w.size();++k)
            {
                l+=w[k]*samples[i+k-r][0];
                rr+=w[k]*samples[i+k-r][1];
            }
            peak=std::max({peak,std::abs(l),std::abs(rr)});
        }
    return static_cast<float>(peak);
}
int main()
{
    for (double rate : {44100.,48000.,96000.,192000.})
    {
        QualityLimiter quality;
        quality.prepare(rate);
        const float ceiling=fromDb(-1);
        // Full native/LOOK regression against v0.1.23's exact engines,
        // including release, hold, link changes and asymmetric input.
        for (int choice=0;choice<5;++choice)
        {
            Limiter original;
            LookaheadDelay previous;
            previous.prepare(rate);
            const int n=lookaheadSamples(choice, rate);
            previous.setDelay(n);
            quality.setQuality(n,0,false);
            quality.reset();
            for (int i=0;i<10000;++i)
            {
                const float link=static_cast<float>(i%101)*.01f;
                const float autoRelease=1-link;
                if(i%79==0)
                {
                    const float c=-24.0f*link;
                    original.configure(c,20+100*link,rate,10*link);
                    quality.configure(c,20+100*link,10*link);
                }
                const LimiterStereo x { 5*std::sin(i*.121f), 2*std::cos(i*.063f) };
                auto expected=original.process(x[0],x[1],link,autoRelease);
                const auto delayed=previous.push(frame(x),{original.meterGain(0),original.meterGain(1)});
                if(n>0) expected=original.applyLookahead(delayed.driven, previous.gain(),link);
                const auto result=quality.process(frame(x),true,link,autoRelease);
                assert(result.limited==expected && result.delayed.dry==delayed.dry);
                assert(result.gain[0]==original.meterGain(0) && result.gain[1]==original.meterGain(1));
            }
        }
        // All factors, lookahead delays and TP choices: exact dry tap,
        // transparent DC below threshold, fixed latency and mono equality.
        for (int os=0;os<4;++os)
            for (bool tp:{false,true})
                for (int choice:{0,4})
                {
                    const int look=lookaheadSamples(choice,rate);
                    quality.setQuality(look,os,tp);
                    quality.reset();
                    quality.configure(-1,100,0);
                    const int latency=look+(os?2*LimiterFIR::radius:0)
                        +(tp?LimiterFIR::radius+TruePeakGuard::smoothingSamples(rate):0);
                    assert(quality.latency()==latency);
                    int impulseIndex=-1; float impulsePeak=0;
                    for(int i=0;i<latency+120;++i)
                    {
                        const auto result=quality.process(frame({i==0?.1f:0.0f,i==0?.1f:0.0f}),true,1,0);
                        assert(result.delayed.dry[0]==(i==latency?.1f:0.0f));
                        assert(result.limited[0]==result.limited[1]);
                        if(std::abs(result.limited[0])>impulsePeak) { impulsePeak=std::abs(result.limited[0]); impulseIndex=i; }
                    }
                    assert(impulseIndex==latency);
                    for(int i=0;i<latency+100;++i)
                    {
                        const auto result=quality.process(frame({.15f,.15f}),true,1,0);
                        if(i==latency+99) assert(near(result.limited[0],.15f));
                    }
                    for(int i=0;i<latency+200;++i)
                    {
                        const auto result=quality.process(frame({.15f,-.2f}),false,1,0);
                        if(i>=latency) assert((result.delayed.dry==LimiterStereo{.15f,-.2f}));
                    }
                    // Wake the sleeping engine on a steady signal, including
                    // lookahead. All paths should remain delay-aligned and
                    // free of a silence hole during a limiter power fade.
                    for(int i=0;i<latency+static_cast<int>(rate*.004)+100;++i)
                    {
                        const auto result=quality.process(frame({.15f,-.2f}),true,1,0);
                        assert(near(result.limited[0],.15f) && near(result.limited[1],-.2f));
                    }
                }
        // A quarter-rate sine with phase offset peaks between samples.
        // A near-Nyquist tone, sharp bursts and DC also exercise the guard.
        for(int os=0;os<4;++os)
        {
            float unprotectedPeak=0;
            for(bool tp:{false,true})
            {
                quality.setQuality(lookaheadSamples(2,rate),os,tp);
                quality.reset();
                quality.configure(-1,30,0);
                const int n=quality.latency();
                std::vector<LimiterStereo> output;
                for(int i=0;i<n+4000;++i)
                {
                    const float time=static_cast<float>(i);
                    LimiterStereo x { 1.1f*std::sin(time*1.57079632679f+.78539816339f),
                                      1.2f*std::sin(time*2.39f+.33f) };
                    if(i%701==0) x={4.0f,-2.0f};
                    const auto result=quality.process(frame(x),true,1,0);
                    for(float v:result.limited) assert(std::isfinite(v)&&std::abs(v)<=ceiling+.000001f);
                    if(i>=n) output.push_back(result.limited);
                }
                const float peak=reconstructedPeak(output);
                if(!tp) unprotectedPeak=peak;
                else
                {
                    std::cout<<rate<<" OS "<<limiterOversamplingFactors[static_cast<std::size_t>(os)]
                        <<" reference dBFS "<<toDb(peak)<<" without TP "<<toDb(unprotectedPeak)<<"\n";
                    assert(peak<=ceiling*1.001f);
                }
            }
        }
        // An unlinked channel below threshold is unaffected by the other
        // channel's oversampling or true-peak gain. Full linking retains
        // common gain on a steady stereo signal.
        for(int os:{0,3})
            for(float link:{0.0f,.5f,1.0f})
            {
                quality.setQuality(0,os,true);
                quality.reset();
                quality.configure(-1,10,0);
                QualityLimiter::Result result {};
                for(int i=0;i<quality.latency()+static_cast<int>(rate*.05);++i)
                    result=quality.process(frame({2.0f,.1f}),true,link,0);
                assert(std::abs(result.limited[0])<=ceiling);
                if(link==0) assert(near(result.limited[1],.1f));
                if(link==1) assert(near(result.limited[0]*.05f,result.limited[1]));
            }
        // Switch choices and ceiling repeatedly, keep exact dry alignment and
        // finite bounded limited output throughout. Transitions are not sold
        // as click-free, nor as certified true-peak limiting while automated.
        quality.reset();
        for(int i=0;i<6000;++i)
        {
            const int os=(i/203)%4;
            const bool tp=(i/371)%2!=0;
            const int look=lookaheadSamples((i/97)%5,rate);
            quality.setQuality(look,os,tp);
            const float c=-24.0f*static_cast<float>(i%101)*.01f;
            quality.configure(c,5+static_cast<float>(i%500),static_cast<float>(i%100));
            const float x=static_cast<float>(i+1)*.001f;
            const auto result=quality.process(frame({x,-x}),true,static_cast<float>(i%101)*.01f,0.7f);
            const auto delayed=i<quality.latency()?0.0f:static_cast<float>(i-quality.latency()+1)*.001f;
            assert(result.delayed.dry[0]==delayed);
            for(float v:result.limited) assert(std::isfinite(v)&&std::abs(v)<=fromDb(c)+.000001f);
        }
    }
    std::cout<<"PASS: native/LOOK regression, all quality factors, latency, aligned taps, DC/impulse, mono, post-decimation peak guard, reference reconstruction and live selection\n";
}
