#include "../source/DynamicsDSP.h"
#include <cassert>
#include <cmath>
#include <iostream>
using namespace dynamis;
static double response(int slope, bool high, float cutoff, float frequency, double sr)
{
    DetectorFilter f;
    f.configure(high?cutoff:0,high?20000:cutoff,sr,high?slope:0,high?0:slope);
    double out=0,in=0;
    for(int i=0;i<static_cast<int>(sr);++i)
    {
        const float x=static_cast<float>(std::sin(6.283185307179586*frequency*i/sr));
        const auto y=f.process(x,x);
        assert(std::isfinite(y[0]) && y[0]==y[1]);
        if(i>sr/2) {in+=x*x;out+=y[0]*y[0];}
    }
    return 10*std::log10(out/in);
}
int main()
{
    for(double sr:{44100.,48000.,96000.,192000.})
    {
        for(bool high:{false,true})
        {
            double prev=0;
            for(int s=1;s<=4;++s)
            {
                const double cutoff=response(s,high,1000,1000,sr);
                assert(std::abs(cutoff+3.0103)<0.06);
                const double stop=response(s,high,1000,high?500:2000,sr);
                assert(stop<prev-4); prev=stop;
                const double pass=response(s,high,1000,high?2000:500,sr);
                assert(pass>-0.4 && pass<0.1);
            }
        }
        DetectorFilter f;
        for(int i=0;i<10000;++i)
        {
            if(i%29==0) f.configure(static_cast<float>(20+(i*17)%19980),static_cast<float>(20+(i*37)%19980),sr,(i/29)%5,(i/13)%5);
            const auto y=f.process(std::sin(i*0.1f),std::cos(i*0.1f));
            assert(std::isfinite(y[0]) && std::isfinite(y[1]) && std::abs(y[0])<10 && std::abs(y[1])<10);
        }
        BandDynamics band;
        for (float signal:{0.01f,0.7f})
        {
            for (float up:{0.f,100.f}) for(float down:{0.f,100.f})
            {
                band.reset(); band.configure(-25,10,0,1,20,sr,BandMode::both,false,100,false,up,down);
                float gain=1;
                for(int i=0;i<static_cast<int>(sr);++i) gain=band.gain(signal,signal);
                if(signal<0.1f) assert(up==0?std::abs(gain-1)<1e-5f:gain>1.1f);
                else assert(down==0?std::abs(gain-1)<1e-5f:gain<0.9f);
            }
        }
    }
    std::cout<<"PASS: independent 12/24/48/72 dB/octave Butterworth slopes, cutoff, pass and stop bands, live transitions, independent OTT upward/downward strengths\n";
}
