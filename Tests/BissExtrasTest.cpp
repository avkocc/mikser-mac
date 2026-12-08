// Biss 0.2 extras: Auto Level holds the volume, SC Low Cut ignores bass.  g++ -O2 -std=c++17 -ISource/Biss Tests/BissExtrasTest.cpp
#include "BissEngine.h"
#include <cstdio>
#include <vector>
int main(){ const double sr=96000; int fails=0;
 auto rmsOut=[&](float inDb, BissEngine::Ratio r, bool au, float cut, double hz, float amp){ BissEngine e; e.prepare(sr,1); e.setExtras(cut,0.5f,au); e.setParams(inDb,0,r,0.45f,0.7f,1); std::vector<float> x((size_t)(sr*2)); for(size_t i=0;i<x.size();++i) x[i]=amp*(float)std::sin(6.283185307*hz*i/sr); float* io[1]={x.data()}; e.process(io,1,(int)x.size()); double s=0; for(size_t i=x.size()/2;i<x.size();++i) s+=x[i]*x[i]; return std::pair<double,float>(10*std::log10(s/(x.size()/2)), e.getReductionDb()); };
 const float amp=0.2512f; // -12 dBFS peak
 const double dry=20*std::log10(amp/std::sqrt(2.0));
 for (float in : {0.f,6.f,12.f,24.f}) for (int r=0;r<5;++r){ auto o=rmsOut(in,(BissEngine::Ratio)r,true,20,1000,amp); const double d=o.first-dry; std::printf("in %+3.0f ratio %d: auto level leaves %+.2f dB (GR %.1f)\n",in,r,d,o.second); if(std::abs(d)>1.5) ++fails; }
 auto bass=rmsOut(12,BissEngine::R4,false,20,60,amp), bassCut=rmsOut(12,BissEngine::R4,false,200,60,amp), mid=rmsOut(12,BissEngine::R4,false,200,1000,amp), mid0=rmsOut(12,BissEngine::R4,false,20,1000,amp);
 std::printf("60 Hz: GR %.1f dB without low cut, %.1f dB with 200 Hz low cut. 1 kHz: %.1f vs %.1f\n",bass.second,bassCut.second,mid0.second,mid.second);
 if(!(bass.second>4 && bassCut.second<bass.second-3 && std::abs(mid.second-mid0.second)<0.6)) ++fails;
 std::printf(fails?"FAIL\n":"ALL OK\n"); return fails; }
