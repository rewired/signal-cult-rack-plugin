"""Build the native listening fixture after build.py."""
import os
from pathlib import Path
import subprocess
import sys

here = Path(__file__).resolve().parent
os.chdir(here)
sdk = next(p/'tools/vector-sdk/Rack-SDK' for p in here.parents if (p/'tools/vector-sdk/Rack-SDK').exists())
os.environ['PATH'] = 'D:/msys64/mingw64/bin;' + os.environ['PATH']
coeff = next(s for s in Path('build/scalar.hpp').read_text().splitlines() if s.startswith('static constexpr float fir'))
Path('build/rack_fir.hpp').write_text(coeff+chr(10))
subprocess.run(['g++','-std=gnu++17','-O3','-msse4.2','-I'+str(sdk/'include'),'-I'+str(sdk/'dep/include'),
                '-I../../../shared/kit/cpp/include','-shared','-static-libstdc++','-static-libgcc',
                'rack_lab.cpp','-L'+str(sdk),'-lRack','-o','build/plugin.dll'],check=True)
for flags in [[],['--light']]:
    subprocess.run([sys.executable,'rack_profile.py',*flags],check=True)
