#pragma once
#include "laboratory.hpp"

namespace sc::ui::laboratory {
struct LabControl {
    const char *name;
    float low, high, initial;
    int input = -1;
    const char *unit = "";
    float scale = 1.f;
    const char *choices = nullptr;
    float exponent = 0.f;
};
template<class Base, class Spec> struct Instrument : Base {
    static constexpr int all = 16;
    Instrument() {
        this->setDefaultAccent(Spec::product);
        this->hasSelectableAccent = true;
        this->config(17, int(std::size(Spec::inputs)), 6, 0);
        for (int i=0; i<8; ++i) {
            const auto &c = Spec::controls[i];
            if (c.choices) {
                std::vector<std::string> labels;
                std::string list=c.choices;
                size_t start=0;
                for (;;) {
                    size_t end=list.find('|',start);
                    labels.push_back(list.substr(start,end-start));
                    if (end==std::string::npos) break;
                    start=end+1;
                }
                this->configSwitch(i,c.low,c.high,c.initial,c.name,labels);
            } else
                this->configParam(i,c.low,c.high,c.initial,c.name,c.unit,c.exponent,c.scale);
            if (c.input>=0)
                this->configParam(i+8,-1,1,1,std::string(c.name)+" influence"," %",0,100);
        }
        CvVoiceDisplay::configure(*this,all);
        for (int i=0; i<int(std::size(Spec::inputs)); ++i)
            this->configInput(i,Spec::inputs[i]);
        for (int i=0; i<6; ++i) {
            this->configOutput(i,Spec::outputs[i]);
        }
    }
    float voltage(int i,int ch=0,float normal=0) {
        float v = this->inputs[i].getNormalPolyVoltage(normal,ch);
        return std::isfinite(v) ? std::clamp(v,-24.f,24.f) : 0.f;
    }
    float control(int i,int ch=0) {
        const auto &c = Spec::controls[i];
        float v = this->params[i].getValue();
        if (c.input>=0)
            v += voltage(c.input,ch)*this->params[i+8].getValue()*Spec::perVolt(i);
        return std::clamp(v,c.low,c.high);
    }
};
inline rack::math::Vec labInput(int i) { return {23.f+32*(i%2),94.f+96*(i/2)}; }
template<class S> inline rack::math::Vec inputCentre(int i) {
    if constexpr (std::size(S::inputs)==8)
        return {23.f+32*(i%2), 87.f+74*(i/2)};
    return labInput(i);
}
inline rack::math::Vec labOutput(int i) { return {333.5f,79.f+48*i}; }
inline rack::math::Vec labKnob(int i) { return {102.f+59*(i%4),i<4 ? 239.f : 310.f}; }

template<class S> struct Legends : rack::widget::TransparentWidget {
    std::shared_ptr<rack::window::Font> font;
    void draw(const DrawArgs &a) override {
        auto *vg = a.vg;
        nvgFontFaceId(vg,(font ? font : APP->window->uiFont)->handle);
        auto ink = panelGray(30,239);
        for (int i=0;i<int(std::size(S::inputs));++i) {
            auto p=inputCentre<S>(i);
            label(vg,p.x,p.y-16,S::inputs[i],6.6f,ink,.05f);
        }
        for (int i=0;i<6;++i) {
            auto q=labOutput(i);
            label(vg,q.x,q.y-16,S::outputs[i],7.5f,surfacePalette().outputInk,.15f);
        }
        line(vg,76,208,304,208,.65f,surfacePalette().divider);
        for (int i=0;i<8;++i) {
            auto p=labKnob(i);
            ticks(vg,p.x,p.y,22,S::controls[i].choices ? int(S::controls[i].high-S::controls[i].low) : 20,panelGray(80,185));
            label(vg,p.x,p.y+31,S::controls[i].name,7.6f,ink,.2f);
        }
    }
};
template<class S,class M> PassiveDisplay *instrumentPanel(rack::app::ModuleWidget &w,M *m,rack::Plugin *plugin,int customInput=-1) {
    auto *chrome=new ThemeFramebuffer;
    chrome->box.size=w.box.size;
    w.addChild(chrome);
    auto *header=new LaboratoryBrand(plugin,S::name,S::type,S::footer);
    header->box.size=w.box.size;
    w.addChild(header);
    if constexpr (std::size(S::inputs)==8) {
        for (int i=0;i<4;++i)
            chrome->addChild(new SectionCard({8,52.f+74*i},{62,67},SectionCard::Kind::Input));
    } else {
        for (int i=0;i<3;++i)
            chrome->addChild(new SectionCard({8,54.f+96*i},{62,70},SectionCard::Kind::Input));
    }
    chrome->addChild(new SectionCard({315,50},{37,297},SectionCard::Kind::Output));
    auto *face=new Legends<S>;
    face->font=APP->window->loadFont(brandTitleFontPath(plugin));
    face->box.size=w.box.size;
    chrome->addChild(face);
    for (int i=0;i<int(std::size(S::inputs));++i)
        if (i!=customInput)
            w.addInput(rack::createInputCentered<InputPort>(inputCentre<S>(i),m,i));
    for (int i=0;i<8;++i) {
        int jack=S::controls[i].input;
        if (jack<0) {
            if (S::controls[i].choices)
                addEncoder<SteppedBaseCenterKnob>(w,labKnob(i),m,i,38);
            else
                addEncoder(w,labKnob(i),m,i,38);
            continue;
        }
        addCvKnobPair<>(w,labKnob(i),m,i,i+8,
            [m,i,jack,points=std::array<float,16>{}]() mutable {
                CvKnobVisualState s;
                if (!m) return s;
                const auto &c=S::controls[i];
                s.baseNorm=m->getParamQuantity(i)->getScaledValue();
                int n=m->inputs[jack].getChannels();
                s.cvConnected=n>0;
                float span=5*std::abs(m->params[i+8].getValue())*S::perVolt(i)/(c.high-c.low);
                s.spanLow=std::max(0.f,s.baseNorm-span);
                s.spanHigh=std::min(1.f,s.baseNorm+span);
                for (int j=0;j<n;++j)
                    points[j]=(m->control(i,j)-c.low)/(c.high-c.low);
                s.liveNorm=points[0];
                if (m->params[M::all].getValue()>.5f) {
                    s.polyVoices=n;
                    s.polyLiveNorms=points.data();
                }
                return s;
            },[m]()->const AccentSpec & { return m ? m->getAccentSpec() : productAccent(S::product); },
            encoderGeometry(38),nullptr);
    }
    auto *screen=new PassiveDisplay;
    screen->box.pos={78,52};
    screen->box.size={226,148};
    w.addChild(screen);
    return screen;
}
} // namespace sc::ui::laboratory
