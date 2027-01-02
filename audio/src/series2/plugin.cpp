#include "../shared/plugin.hpp"
#include "../hertz/voice.hpp"
#include "../nixie/tube.hpp"
#include <sc/lab_instrument.hpp>
#include <sc/lab_readout.hpp>
#include "processors.hpp"
#include <filesystem>
#include <fstream>

namespace series2 {
using namespace rack;
using namespace sc::ui;
using namespace sc::ui::laboratory;
struct BaseSpec {
    static constexpr auto product=sc::ProductId::Audio;
};
struct Analyzer : BaseSpec {
    using DSP=Fourier;
    static constexpr const char *name="FOURIER",*type="WAVE",*footer="LABORATORY    /    SELECTIVE WAVE ANALYZER";
    static constexpr const char *inputs[]={"IN","RET","V/OCT","BW","SWEEP","RST","FDBK","MIX"};
    static constexpr const char *outputs[]={"OUT","QUAD","SEND","PITCH","ENV","SCAN"};
    static constexpr LabControl controls[]={
        {"TUNE",-3.46f,6.51f,0,2," Hz",220,nullptr,2},{"BAND",-1,3,1,3," Hz",1,nullptr,10},
        {"SWEEP",0,2,0,4," Hz"},{"SPAN",0,5,1,-1," oct"},{"REGEN",0,1.35f,0},
        {"GAIN",0,4,1},{"FEED",-.95f,.95f,0,6},{"MIX",0,1,1,7}};
    static float perVolt(int i) {return i==0?1.f:(controls[i].high-controls[i].low)*.1f;}
};
struct Recorder : BaseSpec {
    using DSP=Madsen;
    static constexpr const char *name="MADSEN",*type="DER",*footer="LABORATORY    /    DIGITAL EVENT RECORDER";
    static constexpr const char *inputs[]={"IN L","IN R","TRIG","ARM","PLAY","STOP","SPEED","LEVEL"};
    static constexpr const char *outputs[]={"L","R","POS","ARM","RUN","EOC"};
    static constexpr LabControl controls[]={
        {"LEVEL",.01f,10,1,7},{"TIME",.01f,2,.5f,-1," s"},{"PRE",0,.95f,.25f,-1," %",100},
        {"RATE",1,48,16,-1," kHz"},{"BITS",3,16,10,-1," bit"},{"SPEED",-4,4,1,6," x"},
        {"SENSE",0,2,0,-1,"",1,"Level (V)|Frequency (kHz)|External"},
        {"REPEAT",0,1,1,-1,"",1,"One shot|Loop"}};
    static float perVolt(int i) {return i==5?.8f:1.f;}
};
struct Generator : BaseSpec {
    using DSP=Schmitt;
    static constexpr const char *name="SCHMITT",*type="PULSE",*footer="LABORATORY    /    PRECISION PULSE GENERATOR";
    static constexpr const char *inputs[]={"TRIG","RST","RATE","WIDTH","PAIR","DELAY","RISE","FALL"};
    static constexpr const char *outputs[]={"+P","-P","A","B","BUSY","EOC"};
    static constexpr LabControl controls[]={
        {"RATE",-1,3,.6f,2," Hz",1,nullptr,10},{"WIDTH",-5,-.3f,-2,3," ms",1000,nullptr,10},
        {"PAIR",0,250,35,4," ms"},{"DELAY",0,250,0,5," ms"},
        {"RISE",-5,-1,-4,6," ms",1000,nullptr,10},{"FALL",-5,-1,-3,7," ms",1000,nullptr,10},
        {"RING",0,1,0},{"BURST",1,16,1,-1,"",1,"1|2|3|4|5|6|7|8|9|10|11|12|13|14|15|16"}};
    static float perVolt(int i) {return (controls[i].high-controls[i].low)*.1f;}
};
struct Magnet : BaseSpec {
    using DSP=Faraday;
    static constexpr const char *name="FARADAY",*type="TX",*footer="LABORATORY    /    INDUCTIVE COUPLING";
    static constexpr const char *inputs[]={"A","B","C","ZERO","LINK","DRIVE","LOAD","SAT"};
    static constexpr const char *outputs[]={"A","B","C","EMF","FLUX","LOSS"};
    static constexpr LabControl controls[]={
        {"TURNS A",-3,3,1},{"TURNS B",-3,3,1},{"TURNS C",-3,3,-1},{"LINK",0,1,.85f,4},
        {"DRIVE",-3,4,0,5," x",1,nullptr,2},{"LOAD",0,1,.25f,6},{"MEMORY",0,1,1},{"SAT",0,1,.3f,7}};
    static float perVolt(int i) {return i==4?.7f:.1f;}
};
struct Bridge : BaseSpec {
    using DSP=Kelvin;
    static constexpr const char *name="KELVIN",*type="NULL",*footer="LABORATORY    /    SERVO BALANCE BRIDGE";
    static constexpr const char *inputs[]={"A","B","RST","HOLD","RATIO","TIME A","TIME B","MOTOR"};
    static constexpr const char *outputs[]={"DIFF","ARM A","ARM B","POS","VEL","NULL"};
    static constexpr LabControl controls[]={
        {"RATIO",-3,3,0,4," x",1,nullptr,2},{"RC A",.01f,10,.2f,5," ms"},{"RC B",.01f,10,.2f,6," ms"},
        {"MOTOR",0,50,10,7},{"MASS",.02f,2,.4f},{"FRICTION",0,.5f,.01f},{"DAMP",.1f,10,3},{"GAIN",0,10,1}};
    static float perVolt(int i) {return (controls[i].high-controls[i].low)*.1f;}
};
struct Plot {
    static constexpr int n=512;
    struct Point {std::atomic<float> x{0},y{0};};
    Point points[n];
    int index=0;
    std::atomic<int> end{0};
    std::atomic<float> a{0},b{0},c{0};
    double elapsed=0;
    void push(float x,float y,double dt,double seconds) {
        elapsed+=dt;
        if (elapsed<seconds/n) return;
        elapsed=0;
        points[index].x.store(x,std::memory_order_relaxed);
        points[index].y.store(y,std::memory_order_relaxed);
        index=(index+1)%n;
        end.store(index,std::memory_order_release);
    }
};
template<class S> struct Device : Instrument<sc::ModuleBase,S> {
    using D=typename S::DSP;
    D dsp;
    Plot plot;
    sc::SchmittGate gates[8];
    hertz::Subsonic hp;
    std::atomic<int> action{0};
    Device() {
        if constexpr (std::is_same_v<D,Madsen>)
            this->getParamQuantity(4)->snapEnabled=true;
    }
    void onReset(const engine::Module::ResetEvent &e) override {
        sc::ModuleBase::onReset(e);
        if constexpr (std::is_same_v<D,Madsen>) dsp.arm();
        else dsp=D{};
        hp={};
        for (auto &g:gates) g.reset();
    }
    void onAdd(const engine::Module::AddEvent &e) override {
        sc::ModuleBase::onAdd(e);
        if constexpr (std::is_same_v<D,Madsen>) {
            auto dir=this->getPatchStorageDirectory();
            if (dir.empty()) return;
            std::ifstream f(std::filesystem::u8path(dir)/"event.bin",std::ios::binary);
            int32_t h[3]{};
            if (!f.read(reinterpret_cast<char*>(h),sizeof(h)) || h[0]!=0x53434531 ||
                h[1]<2 || h[1]>Madsen::capacity || h[2]<1000 || h[2]>48000) return;
            for (int i=0;i<h[1]*2;++i) {
                float v;
                if (!f.read(reinterpret_cast<char*>(&v),sizeof(v)) || !std::isfinite(v) || std::abs(v)>10) return;
                dsp.memory[i].store(v);
            }
            dsp.restore(h[1],h[2]);
        }
    }
    void onSave(const engine::Module::SaveEvent &e) override {
        sc::ModuleBase::onSave(e);
        if constexpr (std::is_same_v<D,Madsen>) {
            auto file=std::filesystem::u8path(this->createPatchStorageDirectory())/"event.bin";
            auto version=dsp.revision.load();
            int32_t h[]={0x53434531,dsp.count.load(),dsp.recordRate.load()};
            int first=dsp.start.load();
            std::vector<float> data(2*h[1]);
            for (int i=0;i<h[1]*2;++i)
                data[i]=dsp.memory[(first*2+i)%(Madsen::capacity*2)].load();
            if (version!=dsp.revision.load()) return;
            std::ofstream f(file,std::ios::binary);
            f.write(reinterpret_cast<const char*>(h),sizeof(h));
            if (!data.empty()) f.write(reinterpret_cast<const char*>(data.data()),data.size()*sizeof(float));
        }
    }
    void process(const engine::Module::ProcessArgs &args) override {
        Controls c;
        Inputs in;
        Ports out{};
        int command=action.exchange(0,std::memory_order_relaxed);
        in.fire=command==1; in.stop=command==2;
        for (int i=0;i<8;++i) {
            c[i]=this->control(i);
            in.v[i]=this->voltage(i);
            in.patched[i]=this->inputs[i].isConnected();
            in.edge[i]=gates[i].process(in.v[i]);
        }
        if constexpr (std::is_same_v<D,Madsen>) in.edge[3]|=command==3;
        dsp.process(c,in,out,args.sampleTime);
        if constexpr (D::audio>0) {
            auto filtered=out;
            hp.process(filtered.data(),args.sampleTime);
            for (int i=0;i<D::audio;++i) out[i]=filtered[i];
        }
        for (int j=0;j<6;++j) this->outputs[j].setVoltage(out[j]);
        if constexpr (std::is_same_v<D,Fourier>) {
            plot.a.store(dsp.hz); plot.b.store(dsp.level); plot.c.store(std::min(.5f*dsp.hz,std::pow(10.f,c[1])));
        } else if constexpr (std::is_same_v<D,Madsen>) {
            plot.push(in.v[0],in.v[1],args.sampleTime,c[1]);
            plot.a.store(c[0]); plot.b.store(c[6]); plot.c.store(c[7]);
        } else if constexpr (std::is_same_v<D,Schmitt>) {
            plot.a.store(std::pow(10.f,c[0])); plot.b.store(std::max(args.sampleTime,std::pow(10.f,c[1]))*1000); plot.c.store(c[7]);
            plot.push(out[0],out[3],args.sampleTime,std::min(2.,2.*std::pow(10.,-c[0])));
        } else if constexpr (std::is_same_v<D,Faraday>) {
            plot.push(float(dsp.flux),dsp.magnetic,args.sampleTime,.04);
            plot.a.store(out[4]); plot.b.store(out[5]);
        } else {
            plot.a.store(float(std::clamp(dsp.cross/(dsp.power+.001),-1.,1.)));
            plot.b.store(out[3]); plot.c.store(out[5]);
            plot.push(out[3],out[0],args.sampleTime,4.);
        }
    }
};
inline void grid(NVGcontext *vg,float y,float h,int color) {
    for (int i=0;i<13;++i) line(vg,11+17*i,y,11+17*i,y+h,.55f,sc::rgbHex(color));
    for (int j=0;j<=6;++j) line(vg,11,y+h*j/6,215,y+h*j/6,.55f,sc::rgbHex(color));
}
template<class F> void curve(NVGcontext *vg,int color,F point) {
    nvgBeginPath(vg);
    for (int j=0;j<Plot::n;++j) {
        auto p=point(j,j/511.f);
        if (!j) nvgMoveTo(vg,p.x,p.y);
        else nvgLineTo(vg,p.x,p.y);
    }
    auto ink=sc::rgbHex(color);
    for (float w:{4.f,1.15f}) {
        ink.a=w>2?.16f:1.f;
        nvgStrokeWidth(vg,w);
        nvgStrokeColor(vg,ink);
        nvgStroke(vg);
    }
}
template<class S> struct Panel : PanelBase {
    using M=Device<S>;
    using D=typename S::DSP;
    explicit Panel(M *m) {
        setModule(m);
        initPanel(pluginInstance,"res/Hertz.svg","res/Hertz-dark.svg",m);
        auto *screen=instrumentPanel<S>(*this,m,pluginInstance);
        for (int i=0;i<6;++i)
            addOutput(createOutputCentered<OutputPort>(labOutput(i),m,i));
        auto font=APP->window->loadFont(brandTitleFontPath(pluginInstance));
        auto tube=(std::is_same_v<D,Fourier> || std::is_same_v<D,Schmitt>)?
            std::make_shared<nixie::Tube>(pluginInstance):nullptr;
        auto &draw=m?screen->emission:screen->plot;
        draw=[m,font,tube](NVGcontext *vg,Vec) {
            nvgFontFaceId(vg,(font?font:APP->window->uiFont)->handle);
            int end=m?m->plot.end.load():0;
            float a=m?m->plot.a.load():0,b=m?m->plot.b.load():0,c=m?m->plot.c.load():0;
            auto text=[&](float x,float y,std::string s,int color,float size=8) {
                label(vg,x,y,s.c_str(),size,sc::rgbHex(color),.45f);
            };
            auto sample=[&](int i,bool second) {
                if (!m) return float(3*std::sin(i*(second?.037:.049)));
                auto &p=m->plot.points[(end+i)%Plot::n];
                return second?p.y.load():p.x.load();
            };
            if constexpr (std::is_same_v<D,Fourier>) {
                auto legend=string::f("LEVEL   /   %.2f V",b);
                meter(vg,113,5,212,std::clamp(b*.2f-1,-1.f,1.f),false,legend.c_str());
                readout(vg,*tube,m?a:220,false,"TUNE  /  Hz");
                text(23,103,"BW",0xf4af62);
                text(23,117,string::f("%.2g",c),0xf4af62,7);
            } else if constexpr (std::is_same_v<D,Schmitt>) {
                grid(vg,10,49,0x443321);
                curve(vg,0xffbc62,[&](int i,float t) {
                    return Vec(11+204*t,53-std::clamp(sample(i,false),-1.f,7.f)*6);
                });
                text(113,73,string::f("%.3g Hz    /    %d %s",a,int(c),int(c)==1?"PULSE":"PULSES"),0xffca87);
                readout(vg,*tube,m?b:10,false,"WIDTH  /  ms");
            } else if constexpr (std::is_same_v<D,Kelvin>) {
                meter(vg,113,5,212,a,false,"NULL");
                grid(vg,90,28,0x48311d);
                curve(vg,0xffbe61,[&](int i,float t){return Vec(11+204*t,104-sample(i,false)*3);});
                text(70,132,string::f("SERVO  %+.2f V",b),0xffc887);
                text(176,132,c>0?"NULL":"SEEK",c>0?0xabffcb:0xf6995a);
            } else if constexpr (std::is_same_v<D,Faraday>) {
                grid(vg,9,108,0x49341a);
                line(vg,113,9,113,117,1,sc::rgbHex(0x92663d));
                line(vg,11,63,215,63,1,sc::rgbHex(0x92663d));
                curve(vg,0xffc36c,[&](int i,float) {
                    return Vec(113+std::clamp(sample(i,false),-2.f,2.f)*50,63-sample(i,true)*10);
                });
                text(113,132,string::f("FLUX %+.2f   /   LOSS %+.2f",a,b),0xffc36c);
            } else {
                grid(vg,26,82,0x1b4736);
                const char *names[]={"ARMED","CAPTURE","READY","PLAY"};
                const char *modes[]={"LEVEL","FREQ","EXT"};
                text(40,15,names[m?m->dsp.status.load():0],0x8befb5);
                text(109,15,modes[int(std::round(b))],0xa0eac4);
                text(185,15,c>.5f?"LOOP":"ONCE",0xa0eac4);
                int n=m?m->dsp.count.load():0;
                int first=m?m->dsp.start.load():0;
                for (int j=0;j<2;++j) {
                    curve(vg,j?0x8edfff:0x79f6a9,[&](int i,float t) {
                        float value=n?m->dsp.memory[2*((first+int(t*(n-1)))%Madsen::capacity)+j].load():sample(i,j);
                        return Vec(11+204*t,47+41*j-std::clamp(value,-10.f,10.f)*1.95f);
                    });
                }
                if (n) {
                    float x=11+m->dsp.playhead.load()*204;
                    line(vg,x,24,x,110,1,sc::rgbHex(0xf6d194));
                }
                text(113,127,n?string::f("%d SAMPLES   /   %d Hz",n,m->dsp.recordRate.load()):
                     string::f("THRESHOLD    %.3g %s",a,b>.5f?"kHz":"V"),0x82e6ab);
            }
        };
    }
    void appendContextMenu(ui::Menu *menu) override {
        PanelBase::appendContextMenu(menu);
        auto *m=static_cast<M*>(module);
        if (!m) return;
        auto add=[&](const char *name,int command) {
            menu->addChild(createMenuItem(name,"",[id=m->id,command] {
                if (auto *target=sc::findModule<M>(id)) target->action.store(command);
            }));
        };
        if constexpr (std::is_same_v<D,Madsen>) {
            add("Arm new event",3); add("Trigger / replay",1); add("Stop playback",2);
        } else if constexpr (std::is_same_v<D,Schmitt>) add("Trigger burst",1);
        else if constexpr (std::is_same_v<D,Faraday>) add("Demagnetize",1);
        else if constexpr (std::is_same_v<D,Kelvin>) add("Centre servo",1);
    }
};
} // namespace series2

void registerSeriesTwo(rack::Plugin *plugin) {
    plugin->addModel(rack::createModel<series2::Device<series2::Analyzer>,series2::Panel<series2::Analyzer>>("LabFourier"));
    plugin->addModel(rack::createModel<series2::Device<series2::Recorder>,series2::Panel<series2::Recorder>>("LabMadsen"));
    plugin->addModel(rack::createModel<series2::Device<series2::Generator>,series2::Panel<series2::Generator>>("LabSchmitt"));
    plugin->addModel(rack::createModel<series2::Device<series2::Magnet>,series2::Panel<series2::Magnet>>("LabFaraday"));
    plugin->addModel(rack::createModel<series2::Device<series2::Bridge>,series2::Panel<series2::Bridge>>("LabKelvin"));
}
