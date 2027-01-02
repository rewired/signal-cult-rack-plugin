"""Private, isolated VCV Rack listening fixture. Never install this test DLL globally."""
from pathlib import Path
import json, os, shutil, sys

base=Path(__file__).resolve().parent
profile=base/'build'/('Rack-Light' if '--light' in sys.argv else 'Rack-Hertz')
dark='--light' not in sys.argv
modules_mode='--modules' in sys.argv
if modules_mode:
    profile=base.parents[2]/'build'/('Hertz-Rack' if dark else 'Hertz-Light')
plugins=profile/'plugins-win-x64'
local=Path(os.environ['LOCALAPPDATA'])/'Rack2/plugins-win-x64'
host=plugins/'SignalCult'
(host/'res/brand').mkdir(parents=True,exist_ok=True)
root=base.parents[2]
def save(path,data):
    path.write_text(json.dumps(data,indent=2,ensure_ascii=False),encoding='utf8')
version=json.loads((root/'plugin.json').read_bytes())['version']
dependencies=['Stoermelder-P1','Inklen-CableColourKey','Fundamental']
if modules_mode:
    dependencies.append('MindMeldModular')
for slug in dependencies:
    if not (plugins/slug).exists():
        shutil.copytree(local/slug,plugins/slug)
if modules_mode:
    for file in ['plugin.dll','plugin.json']:
        shutil.copy2(root/file,host)
    shutil.copytree(root/'res',host/'res',dirs_exist_ok=True)
    shutil.copytree(root/'licenses',host/'licenses',dirs_exist_ok=True)
else:
    for f in (root/'shared/kit/assets/brand').iterdir():
        if f.suffix in ('.svg','.ttf','.txt'):
            shutil.copy2(f,host/'res/brand')
    shutil.copy2(base/'build/plugin.dll',host)
    save(host/'plugin.json',dict(slug='SignalCult',name='Signal Cult',brand='Signal Cult',author='Signal Cult',
         version=version,license='GPL-3.0-or-later',modules=[dict(slug='HertzLab',name='HERTZ Listening Lab',
         description='Local A/B fixture for the HERTZ DSP prototype',tags=['Oscillator'])]))
    for suffix,gray,line in [('', '#ecece9','#aeaeab'),('-dark','#232425','#494a4c')]:
        (host/f'res/lab{suffix}.svg').write_text(f'<svg xmlns="http://www.w3.org/2000/svg" width="450" height="380" viewBox="0 0 450 380"><rect width="450" height="380" fill="{gray}"/><path d="M10 41.5H440M10 355.5H440" stroke="{line}"/></svg>')
settings=profile/'settings.json'
if not settings.exists():
    save(settings,dict(autoCheckUpdates=False,showTipsOnLaunch=False,preferDarkPanels=dark,
         threads=2 if modules_mode else 1,sampleRate=48000.0,windowMaximized=False,windowSize=[1830,950] if modules_mode else [1370,790],windowPos=[60,65],
         cableOpacity=.22,cableTension=.55,autosaveInterval=5.0))
modules,cables,labels=[],[],[]
colors=['#f3374b','#ffb437','#00b56e','#3695ef','#e548d0','#343438','#ff8126','#d1d1d5','#24d9dc']
def add(mid,slug,model,x,hp,role='',data=None,params=None):
    v='2.6.6' if slug=='Core' else json.loads((plugins/slug/'plugin.json').read_bytes())['version']
    m=dict(id=mid,plugin=slug,model=model,version=v,pos=[x,0],
           params=[dict(id=k,value=float(v)) for k,v in (params or {}).items()])
    if data is not None:m['data']=data
    modules.append(m)
    if role:
        w=6.5*len(role)+7.0
        labels.append(dict(moduleId=mid,text=role,x=(hp*15-w)/2,y=1.0,width=w,size=10.0,
                      angle=0.0,skew=0.0,opacity=1.0,font=0,color='#ffae88',fontColor='#121216'))
    return m
add(1,'Inklen-CableColourKey','CableColourKey',0,3,data=dict(theme=3,keyMappings=list(range(49,58))+[48],cableColors=colors))
add(2,'Stoermelder-P1','Glue',4,3,data=dict(labels=labels,cableLabels=[],skewLabels=False))
def wire(src,out,dst,jack,color=0):
    cables.append(dict(id=100+len(cables),outputModuleId=src,outputId=out,inputModuleId=dst,inputId=jack,color=colors[color]))
if modules_mode:
    add(3,'Stoermelder-P1','Goto',7,3,data=dict(panelTheme=-1,ignoreZoom=False,smoothTransition=True,
        triggerMode=0,centerModule=1,jumpPoints=[dict(moduleIds=[5] if i==0 else [6,7] if i==5 else [],zoom=-.67 if i==0 else 0.0) for i in range(10)]))
    
    add(4,'Fundamental','Pulses',10,8,'Gate + sync',params={9:1})
    labels[-1]['color']='#ffda65'
    maps=[dict(moduleId=-1,paramId=0,rangeMin=0.0,rangeMax=1.0) for _ in range(32)]
    for slot, param in [(0,0),(4,1)]:
        maps[slot].update(moduleId=4,paramId=param)
    maps[1].update(moduleId=4,paramId=9,rangeMin=1.0,rangeMax=0.0)
    add(5,'MindMeldModular','PatchMaster',18,4,params={0:0,1:0},
        data=dict(miscSettings=65793,miscSettings2=1,
                  tileInfos=[197,196,196,162,162,51,51,51]+[155]*8,
                  tileNames=['RUN','RST']+['No name']*6+['PLAY']+['No name']*7,
                  maps=maps,radioLits=[0]*8,tileOrders=[8,0,1]+[-1]*13,
                  tileSettings=[6]*8+[0]*8))
    add(6,'SignalCult','LabHertz',22,24,'Left / mix')
    add(7,'SignalCult','LabDoubleHertz',46,24,'Right / beating')
    add(8,'Fundamental','Scope',70,13,'Left + right',params={1:5,3:-5,4:6.25})
    add(9,'Fundamental','VCA',83,5,'L / R gate',params={0:1,1:1})
    audio=add(10,'Core','AudioInterface2',88,5,'L + R',dict(dcFilter=True),{0:.32})
    for i in range(2):
        wire(4,10,9,1+3*i,3)
        wire(4,1,6+i,5+2*i,3)
        wire(6+i,5-3*i,9,2+3*i)
        wire(9,i,8,i)
        wire(9,i,10,i)
    patch=dict(version='2.6.6',zoom=.60,gridOffset=[-2.5,-.22],modules=modules,cables=cables)
    neutral='Lab-Oscillators-Neutral.vcv'
    name='Lab Hertz + Double Hertz.vcv'
else:
    add(3,'Stoermelder-P1','Goto',7,3,data=dict(panelTheme=-1,ignoreZoom=False,smoothTransition=True,
        triggerMode=0,centerModule=1,jumpPoints=[dict(moduleIds=[5] if i==0 else [],zoom=-.67) for i in range(10)]))
    add(4,'Fundamental','VCO',10,9,'Reference A',params={2:0,4:1,5:.5,7:1})
    add(5,'SignalCult','HertzLab',19,30,'A/B monitor',params={0:0,1:0,2:1,3:0,4:0,5:-3,6:110,7:0,8:.32,9:0,10:1,11:0,12:.18})
    add(6,'Fundamental','Scope',49,13,'A / B traces',params={1:5,3:-5,4:6.25})
    audio=add(7,'Core','AudioInterface2',62,5,'L + R',dict(dcFilter=True),{0:1})
    for i in range(4):wire(4,i,5,i)
    wire(5,0,4,0,1)
    wire(5,1,4,1,2)
    for i in range(2):
        wire(5,2+i,6,i)
        wire(5,4+i,7,i)
    patch=dict(version='2.6.6',zoom=.63,gridOffset=[-2.5,-.22],modules=modules,cables=cables)
    neutral='Hertz-Neutral.vcv'
    name='Hertz AB.vcv'
if not (profile/neutral).exists():
    save(profile/neutral,patch)
audio['data']['audio']=dict(driver=6,deviceName='Line (Steinberg UR816C)',sampleRate=48000.0,
                            blockSize=256,inputOffset=0,outputOffset=0)
personal=profile/'patches/Signal Cult/Audio/Hertz/Listening'
personal.mkdir(parents=True,exist_ok=True)
if not (personal/name).exists():
    save(personal/name,patch)
print(profile)

