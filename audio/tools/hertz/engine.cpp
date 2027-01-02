// GPL-3.0-or-later. Rack/Fundamental code generated locally by build.py.
#define M_PI 3.14159265358979323846
extern "C" double sin(double);
extern "C" double exp2(double);
extern "C" double tanh(double);
extern "C" void* memset(void* ptr, int c, unsigned long n) {
    auto p = (volatile unsigned char*) ptr;
    for (unsigned long j=0;j<n;++j) p[j]=c;
    return ptr;
}
float clamp(float x,float lo,float hi){ return x<lo?lo:x>hi?hi:x; }
namespace simd {
using ::clamp;
using ::sin;
float floor(float x){return __builtin_floorf(x);}
float trunc(float x){return __builtin_truncf(x);}
float fabs(float x){return __builtin_fabsf(x);}
float fmin(float x,float y){return x<y?x:y;}
float pow(float x,int n){float y=x; while(--n>0)y*=x; return y;}
int movemask(float x){return x!=0;}
float ifelse(float m,float a,float b){return m?a:b;}
}
namespace math {
float interpolateLinear(const float* a,float pos){
    int i=int(pos);
    return a[i]+(a[i+1]-a[i])*(pos-i);
}
}
#include "build/scalar.hpp"
void dsp::minBlepImpulse(int z,int o,float* p) {
    for(int j=0;j<2*z*o;++j)p[j]=kernel[j];
}
using VCV=VoltageControlledOscillator<16,16,float>;
constexpr int rate=48000, count=rate*5;
constexpr float dt=1.f/rate;
static float samples[2*count];

extern "C" float* check(){
    VCV a;
    a.analog=true;
    a.channels=1;
    for(int n=0;n<rate;++n){
        a.freq=float((n*13)%4300);
        a.setPulseWidth(.1f+float(n%800)*.001f);
        a.syncEnabled=n>=16000;
        a.soft=n>=32000;
        a.process(dt,float(n%307)-150.5f);
        samples[4*n]=a.sin();
        samples[4*n+1]=a.tri();
        samples[4*n+2]=a.saw();
        samples[4*n+3]=a.sqr();
    }
    return samples;
}
#include "hertz.hpp"

float output(VCV& osc,int wave){
    switch(wave){
        case 0:return osc.sin();
        case 1:return osc.tri();
        case 2:return osc.saw();
        default:return osc.sqr();
    }
}

// Hz at the core boundary, bypassing pitch conversion for both engines.
// modes: free, linear FM, hard sync, soft sync, PWM, pair, sweep.
extern "C" float* render(int wave,int mode,float hz,float mod,float amount,
                         float pw,float shape,float drift,float pull){
    VCV a,b;
    a.analog=b.analog=true;
    a.channels=b.channels=1;
    a.syncEnabled=mode==2||mode==3;
    a.soft=mode==3;
    Hertz h,k;
    Decimator dec;
    float prevSync=0;
    for(int n=-2400;n<count;++n){
        double t=n/48000.;
        float m=sin(2*M_PI*mod*t);
        float f=mode==6?hz*exp2((t<0?0:t)*.8):hz;
        if(mode==1) f+=m*amount;
        float width=clamp(pw+(mode==4?amount*m:0.f),.01f,.99f);
        a.freq=clamp(f,0,rate/2);
        a.setPulseWidth(width);
        a.process(dt,m);
        float av=output(a,wave);
        if(mode==5){
            b.freq=hz+amount;
            b.setPulseWidth(width);
            b.process(dt,0);
            av=.5f*(av+output(b,wave));
        }
        float crossing=-1;
        if(a.syncEnabled && prevSync<0 && m>=0) crossing=-prevSync/(m-prevSync);
        prevSync=m;
        double thermal=drift*(.64*sin(2*M_PI*.31*t)+.36*sin(2*M_PI*1.17*t));
        double fa=f*exp2(thermal/1200.);
        double fb=(hz+amount)*exp2((thermal*.5+drift*.5*sin(2*M_PI*.53*t))/1200.);
        for(int j=0;j<8;++j){
            double force=mode==5 ? .5*pull*sin(2*M_PI*(k.phase-h.phase)) : 0;
            double step=(fa+force)/(8*rate);
            if(crossing>=0 && crossing*8>j && crossing*8<=j+1){
                double part=crossing*8-j;
                h.advance(part*step);
                if(a.soft) h.direction*=-1;
                else h.phase=0;
                step*=1-part;
            }
            h.advance(step);
            float bv=h.value(wave,width,shape);
            if(mode==5){
                k.advance((fb-force)/(8*rate));
                bv=.5f*(bv+k.value(wave,width,shape));
            }
            dec.push(bv);
        }
        if(n>=0){
            samples[n]=av;
            samples[count+n]=dec.read(fir);
        }
    }
    return samples;
}

