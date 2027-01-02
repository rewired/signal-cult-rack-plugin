#pragma once
#include <array>
#include <atomic>
#include <cmath>
#include <algorithm>
namespace series2 {
struct Paper {
    static constexpr int length=2048;
    using Pens=std::array<float,4>;
    std::array<std::array<std::atomic<float>,4>,length> ink{};
    double position=0;
    Pens pen{},velocity{};
    std::atomic<int> head{0}, cursor{0};
    int written=0;
    std::atomic<int> valid{0};
    Paper() { clearInk(); }
    void clearInk() {
        for (auto &point : ink)
            for (auto &channel : point) channel.store(0.f,std::memory_order_relaxed);
    }
    void reset() {
        position=0; pen={}; velocity={}; written=0;
        valid.store(0); clearInk(); head.store(0); cursor.store(0);
    }
    void advance(const Pens &input,float speed,float resonance,float damping,int mode,
                 float scan,double dt,bool rewind,Pens &out,bool &wrapped) {
        // Semi-implicit second-order movement, sampled onto a fixed strip.
        float k=float(6.283185307*resonance*dt);
        for (int j=0;j<4;++j) {
            velocity[j]=(velocity[j]+k*(input[j]-pen[j]))/(1+2*damping*k);
            pen[j]=std::clamp(pen[j]+k*velocity[j],-5.f,5.f);
        }
        if (rewind) position=0;
        int old=int(position);
        position+=mode==1?0:(mode==3?-1:1)*dt*speed*length;
        wrapped=position>=length || position<0;
        if (wrapped) position-=std::floor(position/length)*length;
        if (position>=length) position=0;
        int x=int(position);
        if (mode==0 && old!=x) {
            for (int j=0;j<4;++j) ink[old][j].store(pen[j],std::memory_order_relaxed);
            written=std::max(written,old+1);
            valid.store(written,std::memory_order_release);
        }
        head.store(x,std::memory_order_release);
        // Interpolate between two completed samples at the write head.
        double read=position-scan*(length-2)-2;
        read-=std::floor(read/length)*length;
        int i=int(read)%length;
        cursor.store(i,std::memory_order_release);
        for (int j=0;j<4;++j) {
            float a=at(i,j),b=at((i+1)%length,j);
            out[j]=a+float(read-std::floor(read))*(b-a);
        }
    }
    float at(int i,int j) const {
        return i>=valid.load(std::memory_order_acquire)?0:ink[i][j].load(std::memory_order_relaxed);
    }
};
}
