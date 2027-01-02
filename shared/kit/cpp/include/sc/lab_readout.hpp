#pragma once
#include "laboratory.hpp"
namespace sc::ui::laboratory {
inline void meter(NVGcontext *vg,float x,float y,float width,float normalized,bool ice,const char *legend) {
    nvgSave(vg);
    nvgTranslate(vg,x,y);
    nvgBeginPath(vg);
    nvgRoundedRect(vg,-width/2,0,width,77,4);
    nvgFillPaint(vg,nvgLinearGradient(vg,0,0,0,77,sc::rgbHex(ice?0x71c8ec:0xe69639),
                                      sc::rgbHex(ice?0xe4fdff:0xffe9ad)));
    nvgFill(vg);
    auto ink=sc::rgbHex(ice?0x183246:0x432818);
    float r=ice?67:152;
    float arc=ice?.64f:.66f;
    for (int i=0;i<=40;++i) {
        float a=(i/20.f-1)*arc;
        auto point=[&](float d){return rack::math::Vec(d*std::sin(a),10+r-d*std::cos(a));};
        rack::math::Vec p=point(r),q=point(r-(i%5?3:7));
        line(vg,p.x,p.y,q.x,q.y,i%5?.6f:1,ink);
        if (i%(ice?10:5)==0) {
            rack::math::Vec t=point(r-13);
            auto text=ice ? rack::string::f("%.2g",(i/5-4)*1.25) : std::to_string((i/5-4)*25);
            label(vg,t.x,t.y,text.c_str(),ice?6:7,ink,0);
        }
    }
    label(vg,0,ice?49:57,legend,8,ink,.5f);
    float a=std::clamp(normalized,-1.f,1.f)*arc;
    line(vg,(r-60)*std::sin(a),r+10-(r-60)*std::cos(a),
         (r+3)*std::sin(a),r+10-(r+3)*std::cos(a),1.25f,sc::rgbHex(0xb22d0d));
    nvgRestore(vg);
}
template<class Tube> inline void readout(NVGcontext *vg,const Tube &tube,float hz,bool sign,const char *legend=nullptr) {
    double value=std::abs(hz);
    int decimals=value<999.995?2:value<9999.95?1:0;
    int digits=int(std::round(value*(decimals==2?100:decimals?10:1)));
    float left=sign?66.f:54.f;
    for (int j=4;j>=0;--j) {
        if (!digits && j<4-decimals) break;
        nvgSave(vg);
        nvgTranslate(vg,left+j*24,90);
        nvgScale(vg,.115f,.135f);
        tube.trace(vg,digits%10);
        tube.stroke(vg,41,0xe85216,.12f);
        tube.stroke(vg,20,0xff6812,.58f);
        tube.stroke(vg,9,0xffd88b);
        nvgRestore(vg);
        digits/=10;
    }
    if (decimals)
        disc(vg,left+(5-decimals)*24-1,124,1.85f,sc::rgbHex(0xffbf57));
    if (sign) {
        for (int pass=0;pass<2;++pass) {
            auto color=pass?nvgRGBA(255,215,132,255):nvgRGBA(255,91,16,85);
            float w=pass?1.35f:4.f;
            line(vg,45,109,58,109,w,color);
            if (hz>=0) line(vg,51.5,102.5,51.5,115.5,w,color);
        }
    }
    nvgSave(vg);
    nvgIntersectScissor(vg,34,87,158,45);
    for (int i=-10;i<50;++i)
        for (int d : {-1,1})
            line(vg,34+i*4,87,34+i*4+d*26,132,.45f,nvgRGBA(240,164,103,49));
    nvgRestore(vg);
    label(vg,113,139,legend?legend:(sign?"SHIFT  /  Hz":"ROOT  /  Hz"),6.5f,sc::rgbHex(0xe4b687),.9f);
}
} // namespace sc::ui::laboratory
