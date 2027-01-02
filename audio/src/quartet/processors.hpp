#pragma once
#include <algorithm>
#include <array>
#include "../shared/dsp/wdf.hpp"
#include "../shared/dsp/magnetic.hpp"
#include <cmath>
#include <cstdint>

namespace labdsp {
constexpr double tau=6.283185307179586;
using Values=std::array<float,8>;
using Ports=std::array<float,6>;
inline float limit(float v) { return 10.f*std::tanh(v*.1f); }
inline float mix(float a,float b,float t) { return t==1.f ? b : a+(b-a)*t; }

// Interleave two equal-length allpass cascades on a log-frequency grid.
// Each branch has unit magnitude. The leading arm is in quadrature.
struct Quadrature {
    static constexpr int order=20;
    double state[2][order]{};
    static std::array<double,2*order> coefficients(double rate) {
        std::array<double,2*order> c;
        for (int i=0;i<2*order;++i) {
            double k=.075*std::exp2(.69*i)*tau/(2*rate);
            c[i]=(1-k)/(1+k);
        }
        return c;
    }
    double process(double x,int arm,const std::array<double,2*order> &c) {
        for (int i=0;i<order;++i) {
            double a=c[2*i+arm];
            double y=a*x+state[arm][i];
            state[arm][i]=a*y-x;
            x=y;
        }
        return x;
    }
};
struct Colour {
    float wet=0;
    bool enabled=false;
    void fade(double dt) {
        float step=float(200.*dt);
        wet=std::clamp(wet+(enabled?step:-step),0.f,1.f);
    }
};
struct Fessenden : Colour {
    sc::dsp::wdf::Clipper diode[2];
    Quadrature filters[2];
    std::array<double,2*Quadrature::order> coeff{};
    double rate=0,phase=0;
    float feedback[2]{}, shift=0;
    void process(const Values &c,const Ports &in,Ports &out,double dt,bool external) {
        fade(dt);
        if (rate!=1./dt) {
            rate=1./dt;
            coeff=Quadrature::coefficients(rate);
        }
        shift=std::clamp(c[0]*std::pow(10.f,c[2])+c[1]+100*in[3],-20000.f,20000.f);
        phase+=dt*std::clamp(double(shift),-.45*rate,.45*rate);
        phase-=std::floor(phase);
        float up[2],down[2],ring=0;
        for (int i=0;i<2;++i) {
            double p=tau*(phase+(i?1:-1)*c[5]/720.);
            float loop=external?in[4]:feedback[i];
            if (wet>0)
                loop=mix(loop,float(5.*diode[i].process(.34*loop,rate,1.)),wet);
            float v=in[i]+c[3]*loop;
            double a=filters[i].process(v,0,coeff), b=filters[i].process(v,1,coeff);
            double x=a*std::cos(p),y=b*std::sin(p);
            up[i]=float(x+y);
            down[i]=float(x-y);
            ring+=.5f*v*float(std::cos(p));
            feedback[i]=limit(mix(down[i],up[i],c[4]));
        }
        out[0]=.5f*(up[0]+up[1]);
        out[1]=.5f*(down[0]+down[1]);
        out[2]=ring;
        out[3]=.5f*(feedback[0]+feedback[1]);
        for (int i=0;i<2;++i)
            out[i+4]=mix(in[i],mix(out[3],feedback[i],c[6]),c[7]);
    }
};

struct Helmholtz : Colour {
    sc::dsp::TransformerCore core;
    double flux=0;
    struct Mode {
        double x=0,y=0,cs=0,sn=0;
        float gain=0;
    } modes[8];
    float root=0,energy[8]{};
    double previousDt=0;
    Values prev{};
    double coupling=0,through=1;
    void process(const Values &c,const Ports &in,Ports &out,double dt,bool strike) {
        if (previousDt!=dt || c!=prev) {
            root=std::clamp(220.f*std::exp2(c[0]),20.f,10000.f);
            for (int j=0;j<8;++j) {
                auto &m=modes[j];
                double f=root*std::pow(1.+j,c[1]);
                double a=tau*dt*std::min(f,.45/dt);
                double r=std::exp(-dt*6.907755*(1+c[4]*j*j*.32)/c[3]);
                m.cs=r*std::cos(a);
                m.sn=r*std::sin(a);
                m.gain=float(std::clamp((.45-f*dt)*20.,0.,1.)/std::sqrt(j+1.));
            }
            coupling=std::sin(80.*c[5]*dt);
            through=std::cos(80.*c[5]*dt);
            previousDt=dt;
            prev=c;
        }
        // Orthogonal pair rotations transfer energy without amplifying it.
        for (int j=1;j<8 && coupling!=0;++j) {
            double &a=modes[j-1].x,&b=modes[j].x;
            double temp=a*through-b*coupling;
            b=b*through+a*coupling;
            a=temp;
        }
        out={};
        for (int j=0;j<8;++j) {
            auto &m=modes[j];
            double force=(strike?6.:0.)+in[0]*(360.*dt);
            m.y+=force*c[2]*m.gain;
            double x=m.cs*m.x-m.sn*m.y;
            m.y=std::clamp(m.sn*m.x+m.cs*m.y,-32.,32.);
            m.x=std::clamp(x,-32.,32.);
            float v=float(m.x)*m.gain;
            energy[j]=float((m.x*m.x+m.y*m.y)*m.gain*m.gain);
            out[j%2]+=v;
            out[2+(j>=4)]+=v;
        }
        // Shared output transformer. Flux follows the sum of all pickups,
        // never the dry signal and never another polyphonic voice.
        fade(dt);
        if (wet>0) {
            flux+=(.16*(out[0]+out[1])-flux)*(950.*dt/(1.+950.*dt));
            double field=flux-core.loss(flux,1./dt);
            float gain=mix(1.f,float(1./std::sqrt(1.+field*field)),wet);
            for (int i=0;i<4;++i) out[i]*=gain;
        }
        float mid=.5f*(out[0]+out[1]),side=.5f*(out[0]-out[1])*c[6];
        for (int i=0;i<4;++i) out[i]=limit(out[i]);
        out[4]=mix(in[0],limit(mid+side),c[7]);
        out[5]=mix(in[0],limit(mid-side),c[7]);
    }
};

struct Brown {
    uint32_t seed=1;
    double phase[2]{},elapsed=0,period=0;
    bool started=false;
    float walk[2]{},smooth[2]{},drift=0,held=0;
    float noise() {
        seed^=seed<<13;
        seed^=seed>>17;
        seed^=seed<<5;
        return float(seed>>8)*(2.f/16777216.f)-1.f;
    }
    void process(const Values &c,Ports &out,double dt,bool clocked,bool tick,bool reset,bool sample,bool patched) {
        if (reset) {
            phase[0]=phase[1]=0;
            walk[0]=walk[1]=smooth[0]=smooth[1]=held=drift=0;
        }
        elapsed+=dt;
        if (!clocked) { started=false; period=0; }
        if (tick) {
            if (started && elapsed>.001) period=elapsed;
            elapsed=0;
            started=true;
        }
        float white=noise();
        bool hit=false;
        for (int j=0;j<2;++j) {
            phase[j]+=c[j]*dt/(period>0?period:1.);
            if (phase[j]>=1.) {
                phase[j]-=std::floor(phase[j]);
                float step=(j?noise():white)+c[j?4:2];
                float next=walk[j]+step*.38f;
                if (std::abs(next)>1) next=std::copysign(2-std::abs(next),next);
                if (j) next=mix(next,std::copysign(1.f,c[3])*walk[0],std::abs(c[3]));
                walk[j]=next;
                if (!j) hit=true;
            }
            smooth[j]=mix(smooth[j],walk[j],float(dt/(dt+c[7])));
        }
        drift=std::clamp(float(drift*(1.-dt*.2)+white*std::sqrt(dt)*.8),-1.f,1.f);
        out[0]=5*smooth[0]; out[1]=5*smooth[1];
        out[2]=5*drift*c[5]; out[3]=5*white*c[6];
        if (patched?sample:hit) held=out[3];
        out[4]=held;
        out[5]=std::clamp(.5f*(out[0]+out[1])+out[2],-5.f,5.f);
    }
};
} // namespace labdsp
