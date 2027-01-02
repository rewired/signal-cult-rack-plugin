#pragma once
#include "../shared/dsp/magnetic.hpp"
#include "../shared/dsp/wdf.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>

namespace series2 {
constexpr double tau=6.283185307179586;
using Controls=std::array<float,8>;
using Ports=std::array<float,6>;
struct Inputs {
    Controls v{};
    bool edge[8]{}, patched[8]{};
    bool fire=false,stop=false;
};
inline float sat(double x) { return float(10*std::tanh(x*.1)); }
inline double wrap(double x) { return x-std::floor(x); }
inline float mix(float a,float b,float t) { return a+(b-a)*t; }

struct Fourier {
    static constexpr int audio=3;
    double phase=0,sweep=0,i1=0,q1=0,i2=0,q2=0;
    float hz=220,level=0,send=0;
    sc::dsp::wdf::Clipper diode;
    void process(const Controls &c,const Inputs &in,Ports &out,double dt) {
        if (in.edge[5]) sweep=0;
        if (c[2]>0) sweep=wrap(sweep+dt*c[2]);
        double ramp=1.-4.*std::abs(wrap(sweep+.25)-.5);
        double oct=c[0]+(c[2]>0?c[3]*ramp:0);
        hz=float(std::clamp(220.*std::exp2(oct),20.,std::min(20000.,.45/dt)));
        phase=wrap(phase+hz*dt);
        double cs=std::cos(tau*phase),sn=std::sin(tau*phase);
        double feed=in.patched[1]?in.v[1]:send;
        double input=in.v[0]*c[5]+feed*c[6];
        // Coherent I/Q detection. Two equal lowpass poles give the selected
        // full -3 dB width after translating back to the carrier.
        double bw=std::min(std::pow(10.,c[1]),.5*hz);
        double k=-std::expm1(-tau*.776887*bw*dt);
        i1+=k*(2*input*cs-i1); q1+=k*(2*input*sn-q1);
        i2+=k*(i1-i2); q2+=k*(q1-q2);
        // Regeneration in the rotating frame. A tiny seed starts oscillation.
        double amount=c[4]/(1.+(i2*i2+q2*q2)*.012);
        if (c[4]>1 && std::abs(i2)+std::abs(q2)<1.e-6) i2=.00001;
        i1=std::clamp(i1+k*amount*i2,-24.,24.);
        q1=std::clamp(q1+k*amount*q2,-24.,24.);
        float selected=float(i2*cs+q2*sn);
        level=float(std::hypot(i2,q2));
        send=float(8.*diode.process(selected*.125,1./dt,1.));
        out={mix(in.v[0],selected,c[7]),float(q2*cs-i2*sn),send,
             float(std::log2(hz/261.625565)),std::min(level,10.f),float(ramp*5)};
    }
};

struct Schmitt {
    static constexpr int audio=0;
    double age=0,edge=0,x=0,velocity=0;
    int left=0;
    bool running=false;
    float done=0;
    void process(const Controls &c,const Inputs &in,Ports &out,double dt) {
        double period=std::pow(10.,-c[0]),width=std::max(dt,std::pow(10.,c[1]));
        double spacing=c[2]*.001;
        if (in.edge[1] || in.stop) {
            left=0; running=false; age=0; edge=x=velocity=0; done=0;
        }
        if (in.fire || in.edge[0] || (!in.patched[0] && !running && !in.edge[1] && !in.stop)) {
            age=-c[3]*.001;
            left=int(std::round(c[7]));
            running=true;
        }
        bool first=running && age>=0 && age<width;
        bool second=running && spacing>0 && age>=spacing && age<spacing+width;
        float gate=first||second?1.f:0.f;
        double duration=std::pow(10.,gate>edge?c[4]:c[5]);
        edge+=std::clamp(gate-edge,-dt/duration,dt/duration);
        // Damped output network, stable even with very short edge times.
        double k=std::min(.65,tau*dt*2400.);
        velocity=(velocity+k*(edge-x))/(1.+k*(2.-1.94*c[6]));
        x+=k*velocity;
        float v=float(5.*(edge+c[6]*(x-edge)));
        if (running) {
            age+=dt;
            // Do not truncate a wide or delayed doublet.
            double end=std::max(period,spacing+width+dt);
            if (age>=end) {
                age-=end;
                if (--left<=0) {running=false;done=.001;}
            }
        }
        out={v,-v,first?10.f:0.f,second?10.f:0.f,running?10.f:0.f,done>0?10.f:0.f};
        done=std::max(0.f,done-float(dt));
    }
};

struct Faraday {
    static constexpr int audio=4;
    sc::dsp::TransformerCore core;
    double flux=0,field=0;
    float magnetic=0,emf=0;
    void process(const Controls &c,const Inputs &in,Ports &out,double dt) {
        if (in.edge[3] || in.fire) { core={}; flux=field=0; }
        // Signed turns set winding polarity. One leaky flux integral is
        // shared by all three pickups. Leakage retains each local winding.
        double drive=std::exp2(c[4]);
        double sum=0;
        for (int j=0;j<3;++j) sum+=c[j]*in.v[j];
        double k=tau*dt*120;
        flux+=(sum*drive*.1-flux*(.12+1.9*c[5]))*k/(1.+k*(.12+1.9*c[5]));
        double loss=core.loss(flux,1./dt);
        double next=std::tanh((flux-c[6]*loss)*(1.+2.*c[7]));
        emf=float((next-field)/k*10./(drive*(1.+2.*c[7])));
        field=next;
        magnetic=float(5*next);
        for (int j=0;j<3;++j)
            out[j]=sat(mix(in.v[j],emf*c[j],c[3]));
        out[3]=sat(emf);
        out[4]=magnetic;
        out[5]=float(std::clamp(loss*30.,-5.,5.));
    }
};

struct Kelvin {
    static constexpr int audio=3;
    double a=0,b=0,pos=0,velocity=0,cross=0,power=0,error=0;
    void process(const Controls &c,const Inputs &in,Ports &out,double dt) {
        if (in.edge[2] || in.fire) pos=velocity=cross=power=error=0;
        // Two RC arms and a polarity-sensitive null detector. Correlation
        // with the reference winding supplies direction even for AC inputs.
        a+=(in.v[0]-a)*(-std::expm1(-dt*1000./c[1]));
        b+=(in.v[1]-b)*(-std::expm1(-dt*1000./c[2]));
        double ref=b*std::exp2(pos+c[0]);
        double diff=a-ref;
        double k=-std::expm1(-dt*50.);
        cross+=k*(diff*ref-cross);
        power+=k*(ref*ref-power);
        error+=k*(diff*diff-error);
        double torque=std::clamp(cross/(power+.001),-1.,1.);
        torque=std::copysign(std::max(0.,std::abs(torque)-c[5]),torque);
        if (in.v[3]<1) {
            velocity=(velocity+dt*c[3]*torque/c[4])/(1+dt*c[6]/c[4]);
            pos+=dt*velocity;
            if (std::abs(pos)>4) { pos=std::copysign(4.,pos); velocity=0; }
        } else velocity=0;
        out={sat(diff*c[7]),sat(a),sat(ref),float(pos),float(std::clamp(velocity,-5.,5.)),
             power>.001 && error<.0025?10.f:0.f};
    }
};

// Frozen event samples are read by Rack's display and patch storage. Only
// the audio thread writes the rolling buffer while the recorder is armed.
struct Madsen {
    static constexpr int audio=2, capacity=96000;
    using Pair=std::array<float,2>;
    std::unique_ptr<std::atomic<float>[]> memory=std::make_unique<std::atomic<float>[]>(capacity*2);
    int head=0,available=0,remain=0,length=0,first=0;
    float rate=0,done=0,previous=0;
    double clock=0,position=0,crossTime=0;
    bool armed=true,playing=false,seen=false;
    std::atomic<int> count{0},start{0},recordRate{0},status{0};
    std::atomic<unsigned> revision{0};
    std::atomic<float> playhead{0};
    void arm() {
        revision.fetch_add(1);
        count.store(0); status.store(0);
        head=available=remain=length=first=0;
        armed=true; playing=seen=false;
        rate=previous=done=0; clock=position=crossTime=0;
    }
    void publish() {
        start.store(first); recordRate.store(int(rate)); count.store(length);
        revision.fetch_add(1);
    }
    void restore(int size,int hz) {
        first=0; length=size; rate=float(hz); armed=playing=false;
        remain=0; publish(); status.store(2);
    }
    float read(int index,int channel) const {
        return memory[2*((first+index)%capacity)+channel].load(std::memory_order_relaxed);
    }
    void process(const Controls &c,const Inputs &in,Ports &out,double dt) {
        if (in.edge[3]) arm();
        bool reverse=c[5]<0;
        if (armed) {
            float target=std::min(float(std::round(1./dt)),float(std::round(c[3]*1000)));
            if (!remain && rate!=target) {rate=target; head=available=0; clock=0;}
            bool trigger=in.edge[2] || in.fire;
            crossTime+=dt;
            float v=in.v[0];
            if (c[6]<.5f && std::abs(previous)<c[0] && std::abs(v)>=c[0]) trigger=true;
            if (previous<=0 && v>0) {
                if (seen && c[6]>.5f && c[6]<1.5f && 1./crossTime>=c[0]*1000.) trigger=true;
                crossTime=0; seen=true;
            }
            previous=v;
            if (!remain && trigger) {
                int n=std::clamp(int(std::round(rate*c[1])),2,capacity);
                int pre=std::min(available,int(n*c[2]));
                first=(head+capacity-pre)%capacity;
                length=n;
                remain=n-pre;
            }
            clock+=dt*rate;
            if (clock>=1.) {
                clock-=1.;
                int steps=(1<<(int(std::round(c[4]))-1))-1;
                for (int j=0;j<2;++j) {
                    float sample=in.v[j && !in.patched[1]?0:j];
                    float q=std::round(std::clamp(sample*.1f,-1.f,1.f)*steps)*10.f/steps;
                    memory[2*head+j].store(q,std::memory_order_relaxed);
                }
                head=(head+1)%capacity;
                available=std::min(available+1,capacity);
                if (remain && --remain==0) {
                    armed=false; playing=true;
                    position=reverse?length-1:0;
                    publish();
                }
            }
        } else if (in.edge[4] || in.fire) {
            position=reverse?length-1:0;
            playing=true;
        }
        if (in.edge[5] || in.stop) playing=false;
        out={};
        if (playing && length>0) {
            int i=int(position),j=std::min(i+1,length-1);
            for (int ch=0;ch<2;++ch)
                out[ch]=mix(read(i,ch),read(j,ch),float(position-i));
            position+=c[5]*dt*rate;
            if (position>=length || position<0) {
                done=.001f;
                if (c[7]>.5f) position=std::fmod(length*wrap(position/length),double(length));
                else { playing=false; position=reverse?0:length-1; }
            }
        }
        float pos=length?float(position/length):0.f;
        out[2]=10*pos; out[3]=armed?10:0; out[4]=playing?10:0; out[5]=done>0?10:0;
        done=std::max(0.f,done-float(dt));
        status.store(armed?(remain?1:0):(playing?3:2),std::memory_order_relaxed);
        playhead.store(pos,std::memory_order_relaxed);
    }
};
} // namespace series2
