#include "../src/quartet/processors.hpp"
#include <cassert>
#include <cstdio>
using namespace labdsp;

static void sidebands(int rate,int carrier,int shift) {
    Fessenden f;
    Values c{shift*.001f,0,3,0,1,0,1,1};
    Ports in{},out{};
    double re[2][2]{},im[2][2]{};
    for (int i=-rate;i<rate;++i) {
        in[0]=in[1]=float(std::sin(tau*carrier*i/rate));
        f.process(c,in,out,1./rate,false);
        if (i<0) continue;
        for (int j=0;j<2;++j) for (int k=0;k<2;++k) {
            double angle=tau*(carrier+(k?-shift:shift))*i/rate;
            re[j][k]+=out[j]*std::cos(angle);
            im[j][k]+=out[j]*std::sin(angle);
        }
    }
    for (int j=0;j<2;++j) {
        double wanted=std::hypot(re[j][j],im[j][j])*2/rate;
        double image=std::hypot(re[j][1-j],im[j][1-j])*2/rate;
        std::printf("%d %d %+d side %d wanted %.4f image %.2f dB\n",rate,carrier,shift,j,wanted,20*std::log10(image));
        assert(wanted>.98 && image<.01);
    }
}
static void models(int rate) {
    Fessenden clean,diode;
    Helmholtz direct,iron;
    Values c{.1f,0,3,.65f,.7f,0,1,1};
    Values r{0,1,1,1,0,.7f,1,1};
    Ports in{},a{},b{};
    double delta=0,loss=0;
    for (int i=0;i<rate/2;++i) {
        diode.enabled=iron.enabled=i>=rate/10 && i<rate/3;
        in[0]=in[1]=float(4*std::sin(tau*220*i/rate));
        clean.process(c,in,a,1./rate,false);
        diode.process(c,in,b,1./rate,false);
        if (i<rate/10) assert(a==b);
        for (int j=0;j<6;++j) assert(std::isfinite(b[j]));
        delta+=std::abs(a[4]-b[4]);
        direct.process(r,in,a,1./rate,i==0);
        iron.process(r,in,b,1./rate,i==0);
        if (i<rate/10 || i>rate*.4) assert(a==b);
        for (int j=0;j<6;++j) assert(std::isfinite(b[j]));
        loss+=std::abs(a[0])-std::abs(b[0]);
    }
    assert(delta>1 && loss>1 && diode.wet==0 && iron.wet==0);
}

int main() {
    for (int rate : {44100,48000,96000}) {
        models(rate);
        sidebands(rate,1000,123);
        sidebands(rate,220,-25);
        sidebands(rate,8500,321);
        Helmholtz h;
        Values c{0,1,1,.5,0,1,1,1};
        Ports in{},out{};
        double peak[8]{};
        for (int i=0;i<rate;++i) {
            h.process(c,in,out,1./rate,i==0);
            for (float v:out) assert(std::isfinite(v) && std::abs(v)<=10);
            for (int j=0;j<8;++j)
                peak[j]=std::max(peak[j],double(h.energy[j]));
        }
        for (int j=0;j<8;++j) {
            // Excitation and pickup both fall as 1/sqrt(mode index).
            assert(peak[j]>30./((j+1)*(j+1)) && h.energy[j]<1.e-8);
        }
        c[0]=1;
        h.process(c,in,out,1./rate,true);
        assert(h.root==440);
        Brown b;
        c={5,5,0,-1,0,1,1,0};
        float held=0;
        for (int i=0;i<rate;++i) {
            b.process(c,out,1./rate,false,false,false,i==100,true);
            if (i==100) held=out[3];
            assert(held==out[4] && out[0]==-out[1]);
            for (float v:out) assert(std::isfinite(v) && std::abs(v)<=5);
        }
        b.process(c,out,1./rate,false,false,true,false,true);
        assert(out[0]==0 && out[1]==0 && out[4]==0);
    }
}
