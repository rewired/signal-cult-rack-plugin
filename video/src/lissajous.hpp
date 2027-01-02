#pragma once
#include <sc/lab_instrument.hpp>
namespace video {
namespace lab = sc::ui::laboratory;
struct LissajousSpec {
    static constexpr auto product=sc::ProductId::Video;
    static constexpr const char *name="LISSAJOUS", *type="XY", *footer="LABORATORY    /    VECTOR OSCILLOSCOPE";
    static constexpr const char *inputs[]={"X","Y","Z","SYNC","ROT","TRAIL"};
    static constexpr const char *outputs[]={"X","Y","VEC","IMAGE","MASK","SYNC"};
    static constexpr lab::LabControl controls[]={
        {"GAIN X",0,4,1},{"GAIN Y",0,4,1},{"ROTATE",-180,180,0,4,"°"},{"TRAIL",.005f,.25f,.055f,5," s"},
        {"FOCUS",0,1,.65f},{"BEND",-1,1,0},{"BEAM",0,1,.8f},{"ZOOM",.1f,4,1}};
    static float perVolt(int i) {return (controls[i].high-controls[i].low)*.1f;}
};
struct Lissajous : lab::Instrument<StyledModule,LissajousSpec> {
    static constexpr int capacity=65536;
    struct Point { std::atomic<float> x{0},y{0},z{0}; };
    std::unique_ptr<Point[]> samples=std::make_unique<Point[]>(capacity);
    TimedValue<int> cursor,available;
    std::atomic<float> focus{.65f};
    int head=0, valid=0;
    sc::SchmittGate gate;
    void onReset(const ResetEvent &e) override {
        StyledModule::onReset(e);
        valid=0;
        gate.reset();
    }
    void process(const ProcessArgs &args) override {
        if (gate.process(voltage(3))) valid=0;
        float x=voltage(0)*.2f*control(0), y=voltage(1)*.2f*control(1);
        float a=control(2)*.017453293f, cs=std::cos(a), sn=std::sin(a);
        float zoom=control(7)*(1.f+control(5)*std::min(1.f,(x*x+y*y)*.5f));
        float u=std::clamp(zoom*(cs*x-sn*y),-2.f,2.f);
        float v=std::clamp(zoom*(sn*x+cs*y),-2.f,2.f);
        outputs[0].setVoltage(5*u);
        outputs[1].setVoltage(5*v);
        outputs[5].setVoltage(gate.isHigh()?10.f:0.f);
        focus.store(control(4),std::memory_order_relaxed);
        if (inputs[0].isConnected() || inputs[1].isConnected()) {
            auto &p=samples[head];
            p.x.store(u,std::memory_order_relaxed);
            p.y.store(v,std::memory_order_relaxed);
            p.z.store(control(6)*std::clamp(voltage(2,0,10)*.1f,0.f,1.f),std::memory_order_relaxed);
            head=(head+1)%capacity;
            valid=std::min(valid+1,capacity/2);
        } else valid=0;
        available.store(std::min(valid,int(control(3)*args.sampleRate)),std::memory_order_relaxed);
        cursor.store(head,std::memory_order_release);
        if (args.frame%CaptureClock::stride==0 && CaptureClock::readers.load()) {
            available.sampleAt(args.frame);
            cursor.sampleAt(args.frame);
        }
    }
    template<class F> void visit(F emit) {
        const int end=cursor.load(std::memory_order_acquire);
        int n=available.load(std::memory_order_relaxed);
        int count=std::min(1024,n);
        for (int i=0;i<count;++i) {
            int k=int((n-1)*double(i)/std::max(1,count-1));
            auto &p=samples[(end+capacity-n+k)%capacity];
            float t=float(i+1)/count;
            emit(p.x.load(),p.y.load(),p.z.load()*t*t,i*12/count);
        }
    }
};
struct LabTraceState : VectorState {
    virtual scv::Scene makeScene()=0;
    static constexpr int outputCount=6;
    VectorRenderState raster;
    Frame snapshot;
    double stamp=std::numeric_limits<double>::quiet_NaN();
    void resetVideo() override {
        stamp=std::numeric_limits<double>::quiet_NaN();
        snapshot={};
    }
    void releaseState() override {
        resetVideo();
        raster.releaseState();
        VectorState::releaseState();
    }
    Frame evaluateVector(const RenderContext &context,int output,const scv::Scene*) override {
        if (output<2 || output>4) return {};
        // Freeze one geometry per graph time for all three video outlets.
        if (stamp!=context.time || !snapshot.scene) {
            snapshot=result(makeScene());
            snapshot.version=contentVersion();
            stamp=context.time;
        }
        if (output==2) return snapshot;
        ScopedGlState guard;
        Size size=context.format.canvas({1280,720});
        raster.sourceVersion=snapshot.version;
        auto &target=targets[output-3];
        if (!raster.ensurePrograms() || !raster.renderWorkSurface(*snapshot.scene,size,1,1,1,1)
            || !raster.resolveSurface(target,size,output==4))
            return {{},"Trace raster unavailable"};
        return {target.texture,nullptr,contentVersion()};
    }
};
template<class M> void addTracePorts(rack::app::ModuleWidget &w,M *m) {
    for (int i=0;i<6;++i) {
        if (i>=2 && i<=4) {
            auto *port=createOutputCentered<VideoPort>(lab::labOutput(i),m,i);
            port->kind=i==2?VideoKind::Vector:i==3?VideoKind::Image:VideoKind::Mask;
            w.addOutput(port);
        } else w.addOutput(createOutputCentered<sc::ui::OutputPort>(lab::labOutput(i),m,i));
    }

}
struct LissajousState : LabTraceState {
    scv::Scene makeScene() override {
        auto &m=*static_cast<Lissajous*>(module);
        scv::Topology topology;
        std::vector<scv::Style> styles;
        std::array<scv::Geometry,12> bands;
        scv::Vec previous{};
        int last=-1;
        m.visit([&](float x,float y,float z,int) {
            int band=int(z*12+.5f)-1;
            if (band>=0) {
                auto &paths=bands[band].paths;
                if (band!=last)
                    paths.push_back({last<0 ? scv::Vec{x,y} : previous,{},false});
                paths.back().segments.push_back({scv::Segment::Type::Line,{x,y}});
            }
            last=band;
            previous={x,y};
        });
        float width=.003f+.024f*(1-m.focus.load());
        for (int i=0;i<12;++i) {
            if (bands[i].paths.empty()) continue;
            scv::Style style;
            style.hasFill=false;
            style.stroke={.24f,1.f,.48f,(i+1)/12.f};
            style.strokeWidth=width;
            styles.push_back(style);
            topology.rows.push_back({scv::Id(i+1),topology.library.size()});
            topology.library.push_back(std::move(bands[i]));
        }
        return scv::Scene(std::move(topology),0,std::move(styles));
    }
};
struct LissajousPanel : EvaluationPanel<VideoNode,LissajousState> {
    explicit LissajousPanel(Lissajous *m) : EvaluationPanel(m,24,"Lissajous",nullptr,6) {
        if (brand) brand->parent->visible=false;
        auto *screen=lab::instrumentPanel<LissajousSpec>(*this,m,pluginInstance);
        addTracePorts(*this,m);
        auto &draw=m?screen->emission:screen->plot;
        draw=[m](NVGcontext *vg,Vec size) {
            nvgTranslate(vg,size.x/2,size.y/2);
            for (int k=-7;k<=7;++k) {
                auto ink=rgb(k?0x234e34:0x32684a);
                lab::line(vg,14*k,-70,14*k,70,.55f,ink);
                if (std::abs(k)<=5) lab::line(vg,-98,14*k,98,14*k,.55f,ink);
            }
            float w=m?2.4f-1.9f*m->focus.load():1;
            for (int pass=0;pass<2;++pass) {
                int band=-1;
                float px=0,py=0;
                auto plot=[&](float x,float y,float z,int) {
                    int next=int(z*12+.5f);
                    if (next!=band) {
                        if (band>0) nvgStroke(vg);
                        nvgBeginPath(vg);
                        nvgStrokeWidth(vg,pass?w:4*w);
                        nvgStrokeColor(vg,nvgRGBA(100,255,158,next*(pass?20:4)));
                        if (band>0) nvgMoveTo(vg,px,py);
                        else nvgMoveTo(vg,x*65,-y*65);
                        band=next;
                    }
                    px=x*65; py=-y*65;
                    nvgLineTo(vg,px,py);
                };
                if (m) m->visit(plot);
                else for (int i=0;i<=300;++i) plot(std::sin(i*.042f),std::sin(i*.063f+.4f),.9f,0);
                if (band>0) nvgStroke(vg);
            }
        };
    }
};
} // namespace video
