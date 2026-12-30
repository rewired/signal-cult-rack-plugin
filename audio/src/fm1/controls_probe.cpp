// Isolated Rack probe with the stopped Night Glass patch.
#include "plugin.cpp"
struct ControlsProbe : fm1::Panel {
    using Panel::Panel;
    int tick=0;
    float peak=0;
    void step() override {
        Panel::step();
        if (!module) return;
        ++tick;
        auto *d=static_cast<fm1::Device *>(module);
        if(tick==80)
            for(int a:{GLFW_PRESS,GLFW_RELEASE})
                APP->event->handleKey({120,100},GLFW_KEY_6,0,a,GLFW_MOD_SHIFT);

        auto *dial=static_cast<sc::ui::RelativeEncoder *>(targetWidgets[44]);
        if(tick==180 || tick==210 || tick==240 || tick==270 || tick==300) {
            std::lock_guard<std::mutex> g(d->lock);
            std::ofstream out(rack::asset::user("lcd"+std::to_string(tick)+".rgb"),std::ios::binary);
            for(auto p:d->pixels) {out.put((p>>11)*255/31);out.put(((p>>5)&63)*255/63);out.put((p&31)*255/31);}
        }
        if(tick==180)dial->dragPixels(-12,false);
        if(tick==210)dial->dragPixels(-35,true);
        if(tick==240)dial->dragPixels(-1,true);
        if(tick==270)dial->dragPixels(96,false);
        if(tick>=300 && tick<840){
            int i=(tick-300)/20, t=tick%20;
            auto *key=targetWidgets[14+i];
            auto v=key->getAbsoluteOffset({key->box.size.x/2,22.f});
            if(t==0 || t==3){
                APP->event->handleHover(v,{0,0});
                APP->event->handleButton(v,GLFW_MOUSE_BUTTON_LEFT,t?GLFW_RELEASE:GLFW_PRESS,0);
            }
            peak=std::max(peak,std::abs(module->outputs[0].getVoltage()));
            if(t==18){INFO("KEY %d x %.1f y %.1f peak %.4f",i,v.x,v.y,peak);peak=0;}
        }
        if(tick==845) APP->window->close();
    }
};
extern "C" __declspec(dllexport) void init(rack::Plugin *p){
    pluginInstance=p;
    p->addModel(rack::createModel<fm1::Device,ControlsProbe>("Pocketport"));
}
