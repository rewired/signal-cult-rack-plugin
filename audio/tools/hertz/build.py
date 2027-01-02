"""Build the standalone lab against Fundamental 2.6.4 and verify the WASM port."""
from pathlib import Path
import base64, hashlib, math, os, struct, subprocess, urllib.request

here = Path(__file__).resolve().parent
os.chdir(here)
out = Path('build')
out.mkdir(exist_ok=True)
tools = next(p/'tools' for p in here.parents if (p/'tools/vector-sdk/Rack-SDK').exists())
sdk = tools/'vector-sdk/Rack-SDK'
zig = tools/'wasm-compiler/node_modules/@ryoppippi/zig-win32-x64/zig.exe'
os.environ['PATH'] = 'D:/msys64/mingw64/bin;' + os.environ['PATH']
def source(name, repo, digest=None):
    f = out/name
    if not f.exists():
        f.parent.mkdir(exist_ok=True, parents=True)
        data = urllib.request.urlopen('https://raw.githubusercontent.com/'+repo,timeout=25).read()
        if digest and hashlib.sha256(data).hexdigest()!=digest:
            raise ValueError(name)
        f.write_bytes(data)
    if digest and hashlib.sha256(f.read_bytes()).hexdigest()!=digest:
        raise ValueError(name)
    return f.read_text(encoding='utf8')
vco = source('VCO.cpp','VCVRack/Fundamental/e0ade9a23a9b41124ea3f4ec9aa2cb0b98c2529e/src/VCO.cpp',
             '53031376c80983f79a13a5546ea430e54b9a7e73037717e18ffd2b19190f37ec')
source('minblep.cpp','VCVRack/Rack/v2/src/dsp/minblep.cpp',
       '27c820084d7ef2b7b4a34b07c167b8908262786319e8eb225b734b96c95204a9')
for f in ['pffft.c','pffft.h','pffft_priv_impl.h','pffft_common.c']+[
        'simd/pf_'+t+'_float.h' for t in ('sse1','scalar','altivec','neon')]+['simd/pf_float.h']:
    source(f,'avaneev/pffft/20a601531c96b736d3e9a5e204eda768f86741d5/'+f)
def run(*args):
    subprocess.run(args,check=True)
ref = vco.split('struct VCO :')[0].replace('#include "plugin.hpp"','')
(out/'reference.hpp').write_text(ref)
for f in ('pffft','pffft_common'):
    run('gcc','-O3','-c',out/(f+'.c'),'-o',out/(f+'.o'))
run('g++','-std=gnu++17','-O3','-msse4.2','-I'+str(sdk/'include'),'-I'+str(sdk/'dep/include'),
    'native.cpp',out/'minblep.cpp',out/'pffft.o',out/'pffft_common.o','-o',out/'native.exe')
run(out/'native.exe','check')

# Retain the original oscillator template. Replace SSE masks with scalar booleans
# and evaluate only lane zero. See verify.cjs for the native comparison.
scalar = ref.replace('using simd::float_4;', '').replace('mask & (','(')
scalar = scalar.replace('(syncDirection == -1.f) & 1.f','(syncDirection == -1.f) ? 1.f : 0.f')
for name in ['wrapCrossing','pulseCrossing','halfCrossing','syncCrossing']:
    scalar = scalar.replace(name+'[i]',name)
# Lane masks are true inside the only active channel. Avoid changing syncMask etc.
scalar = scalar.replace('T mask = simd::movemaskInverse<T>(1 << i);','T mask = 1.f;')
def table(name, values):
    return 'static constexpr float '+name+'[] = {'+','.join(float(v).hex()+'f' for v in values)+'};\n'
impulse=struct.unpack('<513f',(out/'impulse.bin').read_bytes())
# 8x linear-phase Blackman-windowed sinc, ~21 kHz cutoff, 12 output samples latency.
def tap(n):
    x=n*0.875/8
    return (math.sin(math.pi*x)/(math.pi*x) if n else 1)*(
        .42+.5*math.cos(math.pi*n/96)+.08*math.cos(2*math.pi*n/96))
fir=[tap(i) for i in range(-96,97)]
headers=sdk/'include/dsp'
rc=(headers/'filter.hpp').read_text().split('namespace dsp {')[1].split('typedef TRCFilter')[0]
blep=(headers/'minblep.hpp').read_text().split('namespace dsp {')[1].split('} // namespace dsp')[0]
(out/'scalar.hpp').write_text(table('kernel',impulse)+table('fir',[x/sum(fir) for x in fir])+
    'namespace dsp {\n'+rc+blep+'\n}\n'+scalar)
os.environ['ZIG_GLOBAL_CACHE_DIR']=str(here/out/'zig-cache')
os.environ['ZIG_LOCAL_CACHE_DIR']=str(here/out/'local')
run(zig,'c++','-target','wasm32-freestanding','-std=c++17','-O3','-ffp-contract=off',
    '-fno-exceptions','-fno-rtti','-nostdlib','-c','engine.cpp','-o',out/'engine.o')
run(zig,'wasm-ld','--no-entry','--export-memory','--export=render','--export=check',
    '--allow-undefined',out/'engine.o','-o',out/'lab.wasm')
run('node','verify.cjs')
if Path('lab.html').exists():
    page=Path('lab.html').read_text(encoding='utf8')
    for key,file in [('WASM',out/'lab.wasm'),('FONT',here.parents[2]/'shared/kit/assets/brand/Oxanium-SemiBold.ttf')]:
        page=page.replace('@@'+key+'@@',base64.b64encode(file.read_bytes()).decode())
    page+='<!--'+(here.parents[2]/'shared/kit/assets/brand/Oxanium-OFL.txt').read_text(encoding='utf8')+'-->'
    (out/'Hertz.html').write_text(page,encoding='utf8')


