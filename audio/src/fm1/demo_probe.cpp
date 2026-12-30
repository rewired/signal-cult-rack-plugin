// Isolated Rack integration test only. Never installed.
#include "plugin.cpp"
struct MeteredDevice : fm1::Device {
    unsigned frames=0, gaps=0, missing=0, zeros=0, longest=0, zeroEnd=0;
    unsigned gapTimes[64]{};
    float previous=0, jump=0;
    void process(const ProcessArgs &args) override {
        bool ready=primed;
        Device::process(args);
        if (!active) return;
        ++frames;
        if(ready && !primed && gaps<64) gapTimes[gaps]=frames;
        gaps+=ready && !primed;
        missing+=!primed;
        float v=outputs[0].getVoltage();
        if (v!=0) {
            zeros=0;
            sounding=true;
        } else if(sounding && ++zeros>longest) {longest=zeros; zeroEnd=frames;}
        jump=std::max(jump,std::abs(v-previous));
        previous=v;
    }
    bool sounding=false;
    ~MeteredDevice() override {
        for(unsigned i=0;i<gaps && i<64;++i) INFO("Gap at %.4f",gapTimes[i]/48000.);
        INFO("DEMO audio frames=%u gaps=%u missing=%u longestZero=%u zeroEnd=%u jump=%.5f",frames,gaps,missing,longest,zeroEnd,jump);
    }
};
struct DemoProbe : fm1::Panel {
    using Panel::Panel;
    int tick=0;
    float l=0,r=0;
    void step() override {
        Panel::step();
        if (!module) return;
        ++tick;
        auto get=[](int id){return APP->scene->rack->getModule(id);};
        auto *pm=get(601), *score=get(101);
        if (!pm || !score || !get(620) || !get(621) || !get(15)) {
            if(tick==50) APP->window->close();
            return;
        }
        auto dump=[&](int id){
            auto j=get(id)->module->toJson();
            json_dump_file(j,rack::asset::user(std::to_string(id)+".json").c_str(),JSON_INDENT(2));
            json_decref(j);
        };
        if(tick==140){
            for(int id:{620,621,101,15,601}) dump(id);
            for(int id:{620,621,601,101,200,15}) INFO("DEMO %d width %.0f",id,get(id)->box.size.x);
        }
        if(tick==180 || tick==230) {
            GLint v[4];
            glGetIntegerv(GL_VIEWPORT,v);
            std::vector<char> buf(v[2]*v[3]*4);
            glReadBuffer(GL_FRONT);
            glReadPixels(0,0,v[2],v[3],GL_RGBA,GL_UNSIGNED_BYTE,buf.data());
            glReadBuffer(GL_BACK);
            std::ofstream out(rack::asset::user(tick==180?"dark.rgba":"light.rgba"),std::ios::binary);
            out.write(buf.data(),buf.size());
            INFO("DEMO capture %d x %d",v[2],v[3]);
            rack::settings::preferDarkPanels=false;
        }
        if(tick==240 || tick==4080)pm->module->params[0].setValue(tick==240?1.f:0.f);
        if(tick==4100 || tick==4110)pm->module->params[1].setValue(tick==4100?1.f:0.f);
        if(tick==250 || tick==330 || tick==410){
            int key=tick==250?49:tick==330?50:54;
            for(int a:{GLFW_PRESS,GLFW_RELEASE})
                APP->event->handleKey({120,100},key,0,a,GLFW_MOD_SHIFT);
        }
        if(tick==325 || tick==405 || tick==475){
            auto m=get(tick==325?601:tick==405?101:200);
            auto v=m->getAbsoluteOffset(m->box.size.div(2));
            INFO("DEMO center %.1f %.1f",v.x,v.y);
        }
        l=std::max(l,std::abs(module->outputs[0].getVoltage()));
        r=std::max(r,std::abs(module->outputs[1].getVoltage()));
        if(tick%60==0 || tick==4105 || tick==4120)
            INFO("DEMO %d run %.0f reset %.0f pitch %.3f gate %.1f vel %.2f poly %d peaks %.4f %.4f",tick,
                 score->module->params[0].getValue(),score->module->params[1].getValue(),
                 module->inputs[0].getVoltage(),module->inputs[1].getVoltage(),module->inputs[2].getVoltage(),
                 module->inputs[1].getChannels(),l,r);
        if(tick==4125) APP->window->close();
    }
};
extern "C" __declspec(dllexport) void init(rack::Plugin *p){
    pluginInstance=p;
    p->addModel(rack::createModel<MeteredDevice,DemoProbe>("Pocketport"));
}
