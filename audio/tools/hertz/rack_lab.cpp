// Private Rack audition fixture. Does not register in the production plugin.
#include <sc/ui.hpp>
#include "build/rack_fir.hpp"
#include "hertz.hpp"
using namespace rack;
static Plugin* labPlugin;

struct Audition : sc::ModuleBase {
    enum {RUN, RESET, LISTEN, DUAL, WAVE, PITCH, RATE, DEPTH, SHAPE, DRIFT, OFFSET, PULL, LEVEL, NUM};
    enum {SIN_IN, TRI_IN, SAW_IN, PULSE_IN, VOCT, NUM_IN};
    enum {CV, FM, REF, TEST, LEFT, RIGHT, NUM_OUT};
    Hertz a, b;
    Decimator firOut;
    dsp::BooleanTrigger rst;
    double phase=0, clock=0;
    float dc[2]{}, energy[2]{}, mix=0, volume=0;
    Audition(){
        setDefaultAccent(sc::ProductId::Audio);
        config(NUM, NUM_IN, NUM_OUT, 0);
        configSwitch(RUN,0,1,0,"Monitor",{"Stopped","Running"});
        configButton(RESET,"Reset HERTZ and modulator");
        configSwitch(LISTEN,0,1,1,"Listen",{"A · VCV","B · HERTZ"});
        configSwitch(DUAL,0,1,0,"HERTZ voices",{"Single","Double"});
        configSwitch(WAVE,0,3,0,"Wave",{"Sine","Triangle","Saw","Pulse"});
        configParam(PITCH,-36,36,-3,"Shared pitch"," Hz",dsp::FREQ_SEMITONE,dsp::FREQ_C4);
        configParam(RATE,1,1100,110,"FM frequency"," Hz");
        configParam(DEPTH,0,1200,0,"Linear FM deviation"," Hz");
        configParam(SHAPE,0,1,.32f,"Shape"," %",0,100);
        configParam(DRIFT,0,15,0,"Drift"," ct");
        configParam(OFFSET,0,10,1,"Second voice offset"," Hz");
        configParam(PULL,0,12,0,"Phase coupling"," Hz");
        configParam(LEVEL,0,1,.18f,"Listen level"," %",0,100);
        const char* names[]={"VCV sine","VCV triangle","VCV saw","VCV pulse","Shared pitch"};
        for(int j=0;j<NUM_IN;++j)configInput(j,names[j]);
        const char* ports[]={"Shared 1 V/oct","Linear FM","VCV scope","HERTZ scope","Monitor L","Monitor R"};
        for(int j=0;j<NUM_OUT;++j)configOutput(j,ports[j]);
        for(int j:{RUN,RESET,LEVEL}) getParamQuantity(j)->randomizeEnabled=false;
    }
    void process(const ProcessArgs& args) override {
        const double dt=args.sampleTime;
        if(rst.process(params[RESET].getValue()>.5f)){
            a={}; b={}; firOut={}; phase=clock=0;volume=0;
        }
        const bool running=params[RUN].getValue()>.5f;
        const bool dual=params[DUAL].getValue()>.5f;
        int wave=math::clamp(int(params[WAVE].getValue()+.5f),0,3);
        float pitch=math::clamp(params[PITCH].getValue()/12+inputs[VOCT].getVoltage(),-7.f,5.f);
        float fm=std::sin(2*M_PI*phase)*params[DEPTH].getValue();
        outputs[CV].setVoltage(pitch);
        outputs[FM].setVoltage(fm/dsp::FREQ_C4);
        if(running){
            phase+=dt*params[RATE].getValue();
            phase-=std::floor(phase);
            clock+=dt;
        }
        const double base=dsp::FREQ_C4*std::exp2(double(pitch))+fm;
        const double drift=params[DRIFT].getValue();
        const double thermal=drift*(.64*std::sin(2*M_PI*.31*clock)+.36*std::sin(2*M_PI*1.17*clock));
        const double fa=base*std::exp2(thermal/1200);
        const double fb=(base+params[OFFSET].getValue())*std::exp2((.5*thermal+.5*drift*std::sin(2*M_PI*.53*clock))/1200);
        const float shape=params[SHAPE].getValue();
        for(int j=0;j<8;++j){
            double force=dual?.5*params[PULL].getValue()*std::sin(2*M_PI*(b.phase-a.phase)):0;
            a.advance((fa+force)*dt/8);
            float v=a.value(wave,.5f,shape);
            if(dual){
                b.advance((fb-force)*dt/8);
                v=.5f*(v+b.value(wave,.5f,shape));
            }else b=a;
            firOut.push(v);
        }
        float y[]={inputs[wave].getVoltage()*.2f,firOut.read(fir)};
        for(int j=0;j<2;++j){
            dc[j]+=float(25*dt)*(y[j]-dc[j]);
            y[j]-=dc[j];
            outputs[REF+j].setVoltage(5.f*y[j]);
            energy[j]+=float(3*dt)*(y[j]*y[j]-energy[j]);
            y[j]*=std::min(2.f,.55f/std::sqrt(energy[j]+.0001f));
        }
        mix+=float(250*dt)*(params[LISTEN].getValue()-mix);
        volume+=float(120*dt)*((running?params[LEVEL].getValue():0.f)-volume);
        float out=math::clamp(5.f*volume*((1-mix)*y[0]+mix*y[1]),-5.f,5.f);
        outputs[LEFT].setVoltage(out);
        outputs[RIGHT].setVoltage(out);
    }
};
struct LabPanel : sc::ui::PanelBase {
    LabPanel(Audition* m){
        using namespace sc::ui;
        setModule(m);
        initPanel(labPlugin,"res/lab.svg","res/lab-dark.svg",m);
        auto* panel=addPanelBrand(*this,labPlugin,"HERTZ   /   LISTENING LAB",20,390,true,"SIGNAL CULT AUDIO");
        using K=SectionCard::Kind;
        auto card=[&](float x,float y,float w,float h,K kind){
            panel->addChild(new SectionCard({x,y},{w,h},kind));
        };
        auto text=[&](float x,float y,const char* s,bool inv=false,float w=74){
            panel->addChild(new Caption({x-w/2,y-6},{w,12},s,9,inv));
        };
        card(10,49,54,300,K::Input);
        card(386,49,54,300,K::Output);
        card(70,49,310,88,K::Cv);
        card(70,143,310,101,K::Cv);
        card(70,250,310,99,K::Cv);
        const char* ins[]={"SIN","TRI","SAW","PULSE","V/OCT"};
        const char* outs[]={"V/OCT","FM","A","B","LEFT","RIGHT"};
        for(int j=0;j<6;++j){
            float y=80+49*j;
            text(413,y-18,outs[j],true);
            addOutput(createOutputCentered<OutputPort>({413,y},m,j));
            if(j<5){
                text(37,y-18,ins[j]);
                addInput(createInputCentered<InputPort>({37,y},m,j));
            }
        }
        text(37,311,"VCV");
        text(37,324,"INPUTS");
        auto toggle=[&](float x,float y,int id,const char* off,const char* on,float width){
            auto* p=createParam<PillToggle>({x-width/2,y-12},m,id);
            p->box.size={width,24};p->offLabel=off;p->onLabel=on;p->momentary=false;
            addParam(p);
        };
        text(98,61,"RUN");
        toggle(98,82,Audition::RUN,"OFF","ON",40);
        text(98,126,"RST");
        addParam(createParamCentered<VCVButton>({98,108},m,Audition::RESET));
        text(167,67,"LISTEN");
        toggle(167,96,Audition::LISTEN,"A   VCV","B   HERTZ",73);
        text(255,67,"HERTZ");
        toggle(255,96,Audition::DUAL,"SINGLE","DOUBLE",70);
        text(337,65,"LEVEL");
        addParam(createParamCentered<RoundBlackKnob>({337,98},m,Audition::LEVEL));
        text(225,157,"SHARED   /   VCV + HERTZ",false,260);
        text(225,264,"HERTZ   /   SINGLE + DOUBLE",false,260);
        const char* labels[]={"WAVE","PITCH","FM RATE","FM DEPTH","SHAPE","DRIFT","OFFSET","PULL"};
        for(int j=0;j<8;++j){
            float x=108+78*(j%4), y=j<4?195:301;
            text(x,y+30,labels[j]);
            if(!j)addParam(createParamCentered<RoundBlackSnapKnob>({x,y},m,Audition::WAVE));
            else addParam(createParamCentered<RoundBlackKnob>({x,y},m,Audition::WAVE+j));
        }
    }
};
__declspec(dllexport) void init(Plugin* p){
    labPlugin=p;
    p->addModel(createModel<Audition,LabPanel>("HertzLab"));
}

