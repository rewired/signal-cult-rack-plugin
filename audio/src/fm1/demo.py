"""Build Night Glass from the tested FM6 snapshot. Never write into a Rack profile."""
import base64
import hashlib
import io
import json
from pathlib import Path
import subprocess
import tarfile

root = Path(__file__).resolve().parents[3] / "build/fm1"
digest = "B8A1A4619C6104236FA0C138F9B52E7F0B89E9D48CB5E37A0AAFEE0B25170D6D"
image = (root / "qa/FM1" / (digest + ".bin")).read_bytes()
if hashlib.sha256(image).hexdigest().upper() != digest or not image.startswith(b"FM6\0"):
    raise ValueError("Expected the tested FM6 Dock snapshot")
program = """(score "Night Glass"
  (tempo 96)
  (let keys (omn "e d3f4a4 mp stacc e5 stacc a4 stacc c5 stacc d3a4 stacc f4 stacc e5 stacc a4 stacc
    g3b3f4 mf stacc d5 stacc b4 stacc a4 stacc g3f4 stacc d4 stacc a4 stacc b4 stacc
    c3e4b4 mp stacc g4 stacc d5 stacc e5 stacc c3g4 stacc b4 stacc d5 stacc g4 stacc
    a2e4g4 mf stacc b4 stacc c5 stacc e5 stacc a2g4 stacc e4 stacc b4 stacc e5 stacc"))
  (out poly A keys))""".replace("\n    ", " ")
colors = ["#f3374b", "#ffb437", "#00b56e", "#3695ef", "#e548d0", "#343438",
          "#ff8126", "#d1d1d5", "#24d9dc"]
modules, labels, cables = [], [], []
versions = {"Core":"2.6.6", "SignalCult":"2.2.3", "Pocketport":"2.0.0-beta3",
            "MindMeldModular":"2.5.1", "Stoermelder-P1":"2.7.0", "Inklen-CableColourKey":"2.0.3"}


def add(mid, plugin, model, x, data, params=()):
    modules.append(dict(id=mid, plugin=plugin, version=versions[plugin], model=model, pos=[x,0],
                        params=[dict(id=i, value=float(v)) for i,v in enumerate(params)], data=data))


def label(mid, hp, text, y=1.0, color="#ffae88"):
    width = 6.5 * len(text) + 7.0
    labels.append(dict(moduleId=mid, text=text, x=(hp*15-width)/2, y=y, width=width,
                       size=10.0, angle=0.0, skew=0.0, opacity=1.0, font=0,
                       color=color, fontColor="#121216"))


add(8200,"Inklen-CableColourKey","CableColourKey",0,
    dict(theme=3,keyMappings=list(range(49,58))+[48],cableColors=colors))
add(620,"Stoermelder-P1","Glue",4,dict(labels=labels,cableLabels=[],skewLabels=False))
targets = {1:601, 2:101, 6:200}
add(621,"Stoermelder-P1","Goto",7,dict(panelTheme=-1,ignoreZoom=False,smoothTransition=True,
    triggerMode=0,centerModule=1,jumpPoints=[
        dict(moduleIds=[targets[i]] if i in targets else [],zoom=.35 if i==1 else -.05)
        for i in [*range(1,10),0]]))
maps = [dict(moduleId=-1,paramId=0,rangeMin=0.0,rangeMax=1.0) for _ in range(32)]
for i in range(2):
    maps[4*i].update(moduleId=101,paramId=i)
add(601,"MindMeldModular","PatchMaster",10,dict(miscSettings=65793,miscSettings2=1,
    tileInfos=[197,196,196,162,162,51,51,51]+[155]*8,
    tileNames=["RUN","RST"]+["No name"]*6+["PLAY"]+["No name"]*7,
    maps=maps,radioLits=[0]*8,tileOrders=[8,0,1]+[-1]*13,tileSettings=[6]*8+[0]*8),[0,0])
add(101,"SignalCult","Score",14,dict(schema=4,program=program,
    settings=[0,-1,1984,0,-1],take=[0,48000,[]]),[0,0])
add(200,"Pocketport","Pocketport",54,dict(snapshot=digest,portable=True,
    dockImage=base64.b64encode(image).decode(),shortcuts=False,midiBindings=[0]*53))
add(15,"Core","AudioInterface2",106,dict(dcFilter=True,audio={}),[.85])
label(101,40,"96 BPM / chord loop",346.0,"#ffe593")
label(200,52,"FM6 / Tine EP")
label(15,5,"L + R")
for src,dst,palette in [(101,200,[1,3,2]),(200,15,[0,0])]:
    for i,c in enumerate(palette):
        cables.append(dict(id=1000+len(cables),outputModuleId=src,outputId=i,
                           inputModuleId=dst,inputId=i,color=colors[c]))
patch = dict(version="2.6.6",zoom=.78,gridOffset=[-3.0,-.35],modules=modules,cables=cables)
for variant in ["portable","personal"]:
    if variant=="personal":
        modules[-1]["data"]["audio"]=dict(driver=6,deviceName="Line (Steinberg UR816C)",
            sampleRate=48000.0,blockSize=256,inputOffset=0,outputOffset=0)
    buf = io.BytesIO()
    with tarfile.open(fileobj=buf,mode="w",format=tarfile.USTAR_FORMAT) as tar:
        member = tarfile.TarInfo("patch.json")
        raw = json.dumps(patch).encode()
        member.size = len(raw)
        tar.addfile(member,io.BytesIO(raw))
    out = root/"demo"/variant/"Pocketport - Night Glass.vcv"
    out.parent.mkdir(parents=True,exist_ok=True)
    out.write_bytes(subprocess.run([r"D:\msys64\mingw64\bin\zstd.exe","-q","-c"],
        input=buf.getvalue(),capture_output=True,check=True).stdout)
