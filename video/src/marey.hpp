#pragma once
#include "paper.hpp"
namespace video {
struct MareySpec {
    static constexpr auto product=sc::ProductId::Video;
    static constexpr const char *name="MAREY", *type="GRAPH", *footer="LABORATORY    /    GRAPHIC REGISTER";
    static constexpr const char *inputs[]={"PEN A","PEN B","PEN C","PEN D","IMAGE","RST","SPEED","SCAN"};
    static constexpr const char *outputs[]={"POLY","SUM","VEC","IMAGE","MASK","TURN"};
    static constexpr lab::LabControl controls[]={
        {"SPEED",-5,1,-2,6," Hz",1,nullptr,2},{"MASS",0,1,.4f},{"DAMP",.1f,2,.7f},
        {"GAIN",0,2,1},{"SCAN",0,1,.15f,7," %",100},{"ROW",0,1,.5f},
        {"LIGHT",0,1,1},{"PAPER",0,3,0,-1,"",1,"Write|Hold|Play|Reverse"}};
    static float perVolt(int i) {return i==0?1.f:.1f;}
};
struct Marey : lab::Instrument<StyledModule,MareySpec> {
    series2::Paper paper;
    sc::SchmittGate resetGate;
    std::array<std::atomic<float>,4> light{};
    std::atomic<float> row{.5f};
    float pulse=0;
    Marey() { for (auto &v:light) v.store(0); }
    void onReset(const ResetEvent &e) override {
        StyledModule::onReset(e);
        paper.reset(); pulse=0; resetGate.reset();
    }
    void process(const ProcessArgs &args) override {
        series2::Paper::Pens in,out;
        row.store(control(5),std::memory_order_relaxed);
        for (int i=0;i<4;++i)
            in[i]=std::clamp(control(3)*(voltage(i)+light[i].load(std::memory_order_relaxed)*control(6)),-5.f,5.f);
        bool wrap=false;
        paper.advance(in,std::exp2(control(0)),std::exp2(6-6*control(1)),control(2),
                      int(std::round(control(7))),control(4),args.sampleTime,resetGate.process(voltage(5)),out,wrap);
        if (wrap) pulse=.001f;
        outputs[0].setChannels(4);
        for (int j=0;j<4;++j) outputs[0].setVoltage(out[j],j);
        outputs[1].setVoltage(.25f*(out[0]+out[1]+out[2]+out[3]));
        outputs[5].setVoltage(pulse>0?10:0);
        pulse=std::max(0.f,pulse-args.sampleTime);
    }
    template<class F> void trace(int j,F emit) {
        int base=paper.head.load(std::memory_order_acquire);
        for (int i=0;i<512;++i)
            emit(i/511.f,paper.at((base+i*4)%series2::Paper::length,j));
    }
};
static constexpr int penColors[]={0xb72d38,0x19519a,0x197154,0x5b327b};
struct MareyState : LabTraceState {
    bool accepts(int port) const { return port==4; }
    scv::Scene makeScene() override {
        auto &m=*static_cast<Marey*>(module);
        scv::Topology topology;
        std::vector<scv::Style> styles;
        for (int j=0;j<4;++j) {
            scv::Path path;
            m.trace(j,[&](float x,float v){
                scv::Vec p{(x-.5)*3.1,.69-j*.46+v*.042};
                if (x==0) path.start=p;
                else path.segments.push_back({scv::Segment::Type::Line,p});
            });
            scv::Geometry geo;
            geo.paths.push_back(std::move(path));
            topology.rows.push_back({scv::Id(j+1),topology.library.size()});
            topology.library.push_back(std::move(geo));
            scv::Style style;
            style.hasFill=false;
            int c=penColors[j];
            style.stroke={.22f+(c>>16)/330.f,.22f+((c>>8)&255)/330.f,.22f+(c&255)/330.f,1.f};
            style.strokeWidth=.008f;
            styles.push_back(style);
        }
        return scv::Scene(std::move(topology),0,std::move(styles));
    }
};
struct MareyPanel : EvaluationPanel<VideoNode,MareyState> {
    VideoProgram program;
    RenderTarget target;
    LiveRead reader;
    double sampled=-1;
    explicit MareyPanel(Marey *m) : EvaluationPanel(m,24,"Marey",nullptr,6) {
        if (brand) brand->parent->visible=false;
        auto *screen=lab::instrumentPanel<MareySpec>(*this,m,pluginInstance,4);
        auto *in=createInputCentered<VideoPort>(lab::inputCentre<MareySpec>(4),m,4);
        in->kind=VideoKind::Image;
        addInput(in);
        addTracePorts(*this,m);
        auto font=APP->window->loadFont(sc::ui::brandTitleFontPath(pluginInstance));
        auto &draw=m?screen->emission:screen->plot;
        draw=[m,font](NVGcontext *vg,Vec) {
            // Keep the chart legible under low rack lighting.
            if (m) nvgGlobalAlpha(vg,.45f+.55f*std::clamp(settings::rackBrightness,0.f,1.f));
            nvgFontFaceId(vg,(font?font:APP->window->uiFont)->handle);
            nvgBeginPath(vg); nvgRoundedRect(vg,4,4,218,140,3);
            nvgFillPaint(vg,nvgLinearGradient(vg,0,4,0,144,rgb(0xfff8de),rgb(0xdac99f)));
            nvgFill(vg);
            int head=m?m->paper.head.load():0;
            for (int i=0;i<35;++i) {
                float x=210-(head%64)*.1f-i*6.4f;
                if (x>8) lab::line(vg,x,8,x,134,i%4?.32f:.65f,rgb(0xc9a982));
            }
            for (int j=0;j<4;++j) {
                float y=21+29*j;
                lab::line(vg,10,y,215,y,.5f,rgb(0x9e8366));
                auto c=rgb(penColors[j]);
                lab::label(vg,12,y-8,std::string(1,'A'+j).c_str(),7,c);
                nvgBeginPath(vg);
                float last=y;
                auto draw=[&](float x,float v){
                    last=y-2.65f*v;
                    if (x==0) nvgMoveTo(vg,18,last); else nvgLineTo(vg,18+x*192,last);
                };
                if (m) m->trace(j,draw);
                else for(int i=0;i<250;++i) draw(i/249.f,3*std::sin(i*(j+1)*.04f));
                nvgStrokeWidth(vg,1.15f); nvgStrokeColor(vg,c); nvgStroke(vg);
                lab::line(vg,211,last,225,y-6,2.4f,rgb(0x514839));
                lab::disc(vg,210,last,1.7f,c);
            }
            int offset=m?(m->paper.cursor.load()-head+2048)%2048:1600;
            float x=18+offset*(192.f/2048);
            lab::line(vg,x,6,x,121,1.2f,rgb(0x9e221d));
            const char *names[]={"WRITE","HOLD","PLAY","REVERSE"};
            int mode=m?int(std::round(m->params[7].getValue())):0;
            lab::label(vg,113,134,names[mode],8,rgb(0x473521),1);
        };
    }
    bool samplesOnly(int port,const GraphSnapshot&) const override { return port==4; }
    void step() override {
        EvaluationPanel::step();
        auto *m=static_cast<Marey*>(module);
        if (!m || !glfwGetCurrentContext()) return;
        double time=APP->window->getFrameTime();
        if (time==sampled) return;
        sampled=time;
        if (!m->isBypassed() && m->inputs[4].isConnected()) {
            ScopedGlState state;
            Size size{128,1};
            if (program.initialize() && target.resize(size,GL_RGBA16)) {
                Frame f=readSampledVideo({m->graphId(),4},{program,time});
                if (f.texture.id) {
                    glBindFramebuffer(GL_FRAMEBUFFER,target.fbo);
                    glViewport(0,0,128,1);
                    program.draw(Pass::ReadRow,size,f.texture,{},0,m->row.load());
                    std::array<float,128> data{};
                    if (!reader.read(size,GL_RED,GL_FLOAT,data.data(),sizeof(data),true)) return;
                    for (int j=0;j<4;++j) {
                        float sum=0;
                        for (int i=0;i<32;++i) sum+=data[j*32+i];
                        m->light[j].store(std::isfinite(sum)?5*std::clamp(sum/32,0.f,1.f):0);
                    }
                    return;
                }
            }
        }
        for (auto &v:m->light) v.store(0);
    }
    void onContextDestroy(const widget::Widget::ContextDestroyEvent &e) override {
        reader.release(); target.release(); program.release();
        EvaluationPanel::onContextDestroy(e);
    }
};
} // namespace video
