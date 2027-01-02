#include "../src/series2/processors.hpp"
#include "../../video/src/paper.hpp"
#include <cassert>
#include <cstdio>
using namespace series2;

static double response(double freq,int rate) {
    Fourier f;
    Inputs in;
    Ports out;
    Controls c{0,0,0,1,0,1,0,1};
    double energy=0;
    for (int i=0;i<rate*4;++i) {
        in.v[0]=float(std::sin(tau*freq*i/rate));
        f.process(c,in,out,1./rate);
        if (i>=3*rate) energy+=out[0]*out[0];
    }
    return std::sqrt(energy*2/rate);
}

int main() {
    for (int rate:{44100,48000,96000}) {
        const double dt=1./rate;
        double centre=response(220,rate),edge=response(220.5,rate),off=response(230,rate);
        std::printf("%d Hz Fourier centre %.5f half-width %.5f 10Hz offset %.2f dB\n",rate,centre,edge,20*std::log10(off));
        assert(std::abs(centre-1)<.01 && std::abs(edge-.707)<.01 && off<.01);
        Inputs in;
        Ports out{};
        Fourier f;
        Controls c{0,1,0,1,1.3,1,0,1};
        for (int i=0;i<2*rate;++i) f.process(c,in,out,dt);
        assert(f.level>1 && f.level<10);
        Schmitt pulse;
        c={1,-2,25,5,-4,-3,.5,3};
        in.patched[0]=true;
        int a=0,b=0,e=0,first=-1;
        for (int i=0;i<rate;++i) {
            in.edge[0]=i==0;
            auto prev=out;
            pulse.process(c,in,out,dt);
            if (out[2]>0 && prev[2]==0) {++a;if(first<0) first=i;}
            if (out[3]>0 && prev[3]==0) ++b;
            if (out[5]>0 && prev[5]==0) ++e;
        }
        assert(a==3 && b==3 && e==1 && std::abs(first-.005*rate)<=1.01);
        c={1,-5,0,.001f,-5,-5,0,1};
        int hits=0;
        for (int i=0;i<8;i++) {
            in.edge[0]=i==0;
            pulse.process(c,in,out,dt);
            if (out[2]>0) ++hits;
        }
        assert(hits==1);
        Kelvin bridge;
        c={0,.2f,.2f,10,.4f,0,3,1};
        for (int i=0;i<6*rate;++i) {
            in.v[0]=float(4*std::sin(tau*100*i/rate));
            in.v[1]=in.v[0]*.5f;
            bridge.process(c,in,out,dt);
        }
        std::printf("Kelvin position %.5f error %.6f\n",out[3],out[0]);
        assert(std::abs(out[3]-1)<.01 && out[5]==10);
        Faraday tx;
        c={1,1,-1,1,1,.25f,1,.5f};
        double energy=0;
        in.v[1]=0;
        for (int i=0;i<rate;++i) {
            in.v[0]=float(5*std::sin(tau*120*i/rate));
            tx.process(c,in,out,dt);
            assert(out[1]==-out[2] && std::abs(out[4])<=5);
            energy+=out[1]*out[1];
        }
        assert(energy>rate);
        in.v[0]=0;
        in.edge[3]=true;
        tx.process(c,in,out,dt);
        assert(out[4]==0 && out[5]==0);
        Paper paper;
        Paper::Pens target{1,2,-3,4},read;
        bool turn;
        for (int i=0;i<rate*2;++i) {
            paper.advance(target,1,30,.7,0,0,dt,false,read,turn);
            if (i>rate/2) assert(std::abs(read[0]-1)<.001);
        }
        for (int j=0;j<4;++j) assert(std::abs(read[j]-target[j])<.001);
        int pos=paper.head;
        paper.advance(target,1,30,.7,1,0,dt,false,read,turn);
        assert(paper.head==pos);
        for (int i=0;i<rate/4;++i) paper.advance(target,1,30,.7,3,0,dt,false,read,turn);
        assert(std::abs((pos-paper.head+2048)%2048-512)<=1);
    }
    Madsen rec;
    Inputs in;
    Ports out{};
    Controls c{1,.1f,.25f,10,16,1,2,0};
    for (int i=0;i<3000;++i) {
        in.edge[2]=i==2000;
        in.v[0]=i==2000?5:0;
        rec.process(c,in,out,.0001);
    }
    assert(rec.count==1000 && rec.read(250,0)>4.99f && rec.read(249,0)==0 && rec.read(251,0)==0);
    c[5]=-1;
    in.edge[4]=true;
    for (int i=0;i<1000;++i) {
        rec.process(c,in,out,.0001);
        assert((out[0]>4)==(i==749));
        in.edge[4]=false;
    }
    assert(!rec.playing && out[5]>0);
    for (int sense : {0,1}) {
        rec.arm();
        c={.5f,.01f,0,10,3,1,float(sense),1};
        in={};
        in.patched[1]=true;
        for (int i=0;i<500;++i) {
            in.v[0]=float(5*std::sin(tau*i/10));
            in.v[1]=-in.v[0];
            rec.process(c,in,out,.0001);
            assert(std::abs(out[0]+out[1])<1e-5);
        }
        assert(rec.playing && rec.count==100);
        in.edge[5]=true;
        rec.process(c,in,out,.0001);
        assert(out[4]==0 && !rec.playing);
    }
    std::puts("Series II DSP checks passed");
}
