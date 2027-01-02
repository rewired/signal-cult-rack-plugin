#include "../shared/plugin.hpp"
#include "../nixie/tube.hpp"
#include <sc/lab_instrument.hpp>
#include "processors.hpp"
#include "../hertz/voice.hpp"

namespace quartet {
using namespace rack;
using namespace sc::ui;
using namespace sc::ui::laboratory;
using namespace labdsp;
struct Fess {
    using DSP=Fessenden;
    static constexpr auto product=sc::ProductId::Audio;
    static constexpr const char *name="FESSENDEN", *type="FS", *footer="LABORATORY    /    FREQUENCY TRANSLATOR";
    static constexpr const char *inputs[]={"IN L","IN R","SHIFT","FM","RETURN","MIX"};
    static constexpr const char *outputs[]={"UP","DOWN","RING","SEND","L","R"};
    static constexpr LabControl controls[]={
        {"SHIFT",-1,1,.25f,2," %",100},{"FINE",-1,1,0,-1," Hz"},{"RANGE",0,4,2,-1," log Hz"},
        {"FEEDBACK",-.98f,.98f,0},{"BALANCE",0,1,1},{"PHASE",-180,180,0,-1,"°"},
        {"WIDTH",0,1,1},{"MIX",0,1,1,5}};
    static float perVolt(int i) {return i==0?.2f:.1f;}
};
struct Helm {
    using DSP=Helmholtz;
    static constexpr auto product=sc::ProductId::Audio;
    static constexpr const char *name="HELMHOLTZ", *type="BANK", *footer="LABORATORY    /    EIGHT RESONATORS";
    static constexpr const char *inputs[]={"IN","STRIKE","V/OCT","DECAY","DAMP","MIX"};
    static constexpr const char *outputs[]={"ODD","EVEN","LOW","HIGH","L","R"};
    static constexpr LabControl controls[]={
        {"ROOT",-3.45f,5.5f,0,2," oct"},{"SPREAD",.1f,1.8f,1},{"EXCITE",0,2,1},{"DECAY",.03f,12,2,3," s"},
        {"DAMP",0,1,.2f,4},{"COUPLE",0,1,.1f},{"WIDTH",0,1,.6f},{"MIX",0,1,1,5}};
    static float perVolt(int i) {return i==0?1.f:(controls[i].high-controls[i].low)*.1f;}
};
struct Random {
    using DSP=Brown;
    static constexpr auto product=sc::ProductId::Audio;
    static constexpr const char *name="BROWN", *type="CV", *footer="LABORATORY    /    STOCHASTIC MODULATION";
    static constexpr const char *inputs[]={"CLOCK","RESET","RATE A","RATE B","SAMPLE","LINK"};
    static constexpr const char *outputs[]={"A","B","DRIFT","NOISE","HOLD","SUM"};
    static constexpr LabControl controls[]={
        {"RATE A",.01f,20,3,2," Hz"},{"RATE B",.01f,20,5,3," Hz"},{"SKEW A",-1,1,0},
        {"LINK",-1,1,0,5},{"SKEW B",-1,1,0},{"DRIFT",0,1,.6f},{"NOISE",0,1,1},{"SLEW",0,2,.08f,-1," s"}};
    static float perVolt(int i) {return i==3?.2f:2.f;}
};
template<class S> struct Engine : Instrument<sc::ModuleBase,S> {
    struct Voice {
        typename S::DSP dsp;
        hertz::Subsonic hp;
        sc::SchmittGate tick,reset,sample;
    } voices[16];
    std::atomic<float> meters[8];
    float smoothed[2]{};
    unsigned step=0;
    int active=0;
    uint32_t seed=random::u32()|1u;
    std::atomic<bool> colour{false};
    json_t *dataToJson() override {
        auto *data=sc::ModuleBase::dataToJson();
        if (colour.load()) json_object_set_new(data,"colour",json_true());
        return data;
    }
    void dataFromJson(json_t *data) override {
        sc::ModuleBase::dataFromJson(data);
        colour.store(json_is_true(json_object_get(data,"colour")));
    }
    Engine() {
        if constexpr (std::is_same_v<S,Fess>) {
            auto *q=this->getParamQuantity(2);
            q->displayBase=10;
            q->unit=" Hz";
        } else if constexpr (std::is_same_v<S,Helm>) {
            auto *q=this->getParamQuantity(0);
            q->displayBase=2;
            q->displayMultiplier=220;
            q->unit=" Hz";
        }
        for (auto &v:meters) v.store(0);
    }
    void onReset(const engine::Module::ResetEvent &e) override {
        sc::ModuleBase::onReset(e);
        active=0;
        colour.store(false);
    }
    void process(const engine::Module::ProcessArgs &args) override {
        int n=1;
        for (auto &i:this->inputs) n=std::max(n,i.getChannels());
        for (int j=active;j<n;++j) {
            voices[j]={};
            if constexpr (std::is_same_v<S,Random>)
                voices[j].dsp.seed=(seed+0x9e3779b9u*j)|1u;
        }
        active=n;
        for (auto &o:this->outputs) o.setChannels(n);
        bool publish=(++step%64)==0;
        for (int ch=0;ch<n;++ch) {
            auto &v=voices[ch];
            if constexpr (!std::is_same_v<S,Random>) v.dsp.enabled=colour.load(std::memory_order_relaxed);
            Values c;
            Ports in,out;
            for (int i=0;i<8;++i) c[i]=this->control(i,ch);
            for (int i=0;i<6;++i) in[i]=this->voltage(i,ch);
            if constexpr (std::is_same_v<S,Fess>) {
                if (!this->inputs[1].isConnected()) in[1]=in[0];
                v.dsp.process(c,in,out,args.sampleTime,this->inputs[4].isConnected());
                if (publish && !ch) {
                    meters[0].store(v.dsp.shift);
                    meters[1].store(std::pow(10.f,c[2]));
                }
            } else if constexpr (std::is_same_v<S,Helm>) {
                v.dsp.process(c,in,out,args.sampleTime,v.tick.process(in[1]));
                if (publish && !ch)
                    for (int i=0;i<8;++i)
                        meters[i].store(v.dsp.energy[i]);
                if (!ch && publish) root.store(v.dsp.root);
            } else {
                v.dsp.process(c,out,args.sampleTime,this->inputs[0].isConnected(),v.tick.process(in[0]),
                              v.reset.process(in[1]),v.sample.process(in[4]),this->inputs[4].isConnected());
                if (!ch) {
                    for (int i=0;i<2;++i) {
                        smoothed[i]+=(out[i]-smoothed[i])*args.sampleTime*24;
                        if (publish) meters[i].store(smoothed[i]);
                    }
                    if (publish) {
                        meters[2].store(c[3]);
                        meters[3].store(out[4]);
                    }
                }
            }
            if constexpr (!std::is_same_v<S,Random>) v.hp.process(out.data(),args.sampleTime);
            for (int i=0;i<6;++i) this->outputs[i].setVoltage(out[i],ch);
        }
    }
    std::atomic<float> root{220};
};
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
        auto point=[&](float d){return Vec(d*std::sin(a),10+r-d*std::cos(a));};
        Vec p=point(r),q=point(r-(i%5?3:7));
        line(vg,p.x,p.y,q.x,q.y,i%5?.6f:1,ink);
        if (i%(ice?10:5)==0) {
            Vec t=point(r-13);
            auto text=ice ? string::f("%.2g",(i/5-4)*1.25) : std::to_string((i/5-4)*25);
            label(vg,t.x,t.y,text.c_str(),ice?6:7,ink,0);
        }
    }
    label(vg,0,ice?49:57,legend,8,ink,.5f);
    float a=std::clamp(normalized,-1.f,1.f)*arc;
    line(vg,(r-60)*std::sin(a),r+10-(r-60)*std::cos(a),
         (r+3)*std::sin(a),r+10-(r+3)*std::cos(a),1.25f,sc::rgbHex(0xb22d0d));
    nvgRestore(vg);
}
inline void readout(NVGcontext *vg,const nixie::Tube &tube,float hz,bool sign) {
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
    label(vg,113,139,sign?"SHIFT  /  Hz":"ROOT  /  Hz",6.5f,sc::rgbHex(0xe4b687),.9f);
}
template<class S> struct Face : PanelBase {
    using M=Engine<S>;
    explicit Face(M *m) {
        setModule(m);
        initPanel(pluginInstance,"res/Hertz.svg","res/Hertz-dark.svg",m);
        auto *screen=instrumentPanel<S>(*this,m,pluginInstance);
        for (int i=0;i<6;++i)
            addOutput(createOutputCentered<OutputPort>(labOutput(i),m,i));
        auto font=APP->window->loadFont(brandTitleFontPath(pluginInstance));
        auto tube=std::is_same_v<S,Random>?nullptr:std::make_shared<nixie::Tube>(pluginInstance);
        auto &draw=m?screen->emission:screen->plot;
        draw=[m,font,tube](NVGcontext *vg,Vec) {
            nvgFontFaceId(vg,(font?font:APP->window->uiFont)->handle);
            if constexpr (std::is_same_v<S,Random>) {
                for (int j=0;j<2;++j) {
                    float v=m?m->meters[j].load():(j?2.f:-1.5f);
                    meter(vg,59+108*j,7,103,v/5,true,j?"B":"A");
                    auto t=string::f("%+.2f V",v);
                    label(vg,59+108*j,102,t.c_str(),12,sc::rgbHex(0x9fe5ff),.45f);
                }
                line(vg,9,116,217,116,.6f,sc::rgbHex(0x2d4d60));
                auto link=string::f("LINK  %+.0f%%",m?m->meters[2].load()*100:0.);
                auto hold=string::f("HOLD  %+.2f V",m?m->meters[3].load():0.);
                label(vg,59,131,link.c_str(),8,sc::rgbHex(0x92d6fe));
                label(vg,167,131,hold.c_str(),8,sc::rgbHex(0x92d6fe));
            } else if constexpr (std::is_same_v<S,Fess>) {
                float hz=m?m->meters[0].load():25;
                float range=m?std::max(1.f,m->meters[1].load()):100;
                auto t=string::f("±%.4g Hz",range);
                meter(vg,113,5,212,hz/range,false,t.c_str());
                readout(vg,*tube,hz,true);
            } else {
                for (int j=0;j<8;++j) {
                    float x=22+26*j;
                    float n=m?13+2*std::log10(std::max(1e-8f,m->meters[j].load()/25)):12-j;
                    for (int k=0;k<13;++k) {
                        nvgBeginPath(vg);
                        nvgRoundedRect(vg,x-7,65-4.5f*k,14,3,1);
                        nvgFillColor(vg,sc::rgbHex(k>=n?0x352718:k<5?0xe47825:k<10?0xffab35:0xffe59a));
                        nvgFill(vg);
                    }
                    label(vg,x,78,std::to_string(j+1).c_str(),7,sc::rgbHex(0xccaf89));
                }
                readout(vg,*tube,m?m->root.load():220,false);
            }
        };
    }
    void appendContextMenu(ui::Menu *menu) override {
        PanelBase::appendContextMenu(menu);
        CvVoiceDisplay::appendMenu(menu,static_cast<M*>(module),M::all);
        if constexpr (!std::is_same_v<S,Random>) {
            if (!module) return;
            auto id=module->id;
            menu->addChild(createCheckMenuItem(std::is_same_v<S,Fess> ?
                "Diode feedback (WDF + ADAA)" : "Magnetic output transformer","",
                [id] { auto *m=sc::findModule<M>(id); return m && m->colour.load(); },
                [id] {
                    auto *m=sc::findModule<M>(id);
                    if (!m) return;
                    bool before=m->colour.load();
                    m->colour.store(!before);
                    sc::pushPropertyAction<M,bool>(m,"Change circuit model",before,!before,
                        [](M *target,const bool &v){target->colour.store(v);});
                }));
        }
    }
};
} // namespace quartet
void registerQuartetAudio(rack::Plugin *plugin) {
    using namespace quartet;
    plugin->addModel(rack::createModel<quartet::Engine<Fess>,quartet::Face<Fess>>("Fessenden"));
    plugin->addModel(rack::createModel<quartet::Engine<Helm>,quartet::Face<Helm>>("Helmholtz"));
    plugin->addModel(rack::createModel<quartet::Engine<Random>,quartet::Face<Random>>("Brown"));
}
