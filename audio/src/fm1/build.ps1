param(
    [string]$Sdk = "$PSScriptRoot\..\..\..\..\..\tools\vector-sdk\Rack-SDK",
    [string]$Mingw = 'D:\msys64\mingw64\bin',
    [string]$EmulatorRepo,
    [string]$OpenRepo,
    [switch]$Standalone,
    [string]$TestPackage
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..\..").Path
$Sdk = (Resolve-Path $Sdk).Path
$out = Join-Path $root 'build\fm1'
$dest = Join-Path $out 'profile\plugins-win-x64\SignalCult'
$entry = 'audio/src/fm1/probe.cpp'
if ($Standalone) {
    $dest = Join-Path $out 'standalone\plugins-win-x64\Pocketport'
    $entry = 'audio/src/fm1/standalone.cpp'
}
$rev = '80943d68cb508865701e057a755be468e51d8837'
$oldPath = $env:PATH
$oldTarget = $env:CARGO_TARGET_DIR
$oldPackage = $env:FM1_TEST_PACKAGE
function Assert-BuildStep($step) {
    if ($LASTEXITCODE -ne 0) { throw "$step failed ($LASTEXITCODE)" }
}
if ($TestPackage) { $env:FM1_TEST_PACKAGE = (Resolve-Path $TestPackage).Path }
Push-Location $root
try {
    New-Item -ItemType Directory -Force "$dest\res\brand" | Out-Null
    if (!$EmulatorRepo) {
        $EmulatorRepo = "$out\fm1-emu"
        if (!(Test-Path "$EmulatorRepo\.git")) {
            git clone --no-checkout https://github.com/joakimeriksson/fm1-emu.git $EmulatorRepo
            Assert-BuildStep 'Clone emulator'
        }
    }
    git -C $EmulatorRepo archive -o "$out\source.zip" $rev Cargo.toml LICENSE crates/fm1-isa crates/fm1-core crates/fm1-soc
    Assert-BuildStep 'Archive emulator'
    Expand-Archive "$out\source.zip" "$out\upstream" -Force
    Copy-Item "$out\upstream\LICENSE" "$dest\LICENSE-fm1-emu.txt"
    Copy-Item LICENSE "$dest\LICENSE"
    Copy-Item audio/res/FM1*.svg "$dest\res"
    Copy-Item shared/kit/assets/brand/* "$dest\res\brand"
    $manifest = Get-Content plugin.json -Raw | ConvertFrom-Json
    if ($Standalone) {
        $manifest = @{slug='Pocketport';name='Pocketport';author='Signal Cult';brand='Signal Cult'
                      version='2.0.0-beta3';license='GPL-3.0-only'}
    }
    $manifest.modules = @(@{slug='Pocketport';name='Pocketport';description='Experimental FM-1 firmware emulator';tags=@('Synth voice')})
    $manifest | ConvertTo-Json -Depth 10 | Set-Content "$dest\plugin.json" -Encoding ascii
    $env:PATH = "$Mingw;$oldPath"
    if (!$OpenRepo) {
        $OpenRepo = "$out\fm1-open"
        if (!(Test-Path "$OpenRepo\.git")) {
            git clone --no-checkout https://github.com/m-vave/fm1_open.git $OpenRepo
            Assert-BuildStep 'Clone FM1 Open'
        }
    }
    git -C $OpenRepo archive -o "$out\open.zip" b108106635303cba1303393f4bb7e387c41e5ded app sdk/include web third_party LICENSE.md THIRD_PARTY.md
    Assert-BuildStep 'Archive FM1 Open'
    Expand-Archive "$out\open.zip" "$out\open" -Force
    Push-Location "$out\open"
    try {
        $sources = Get-ChildItem app,web,third_party/synth -Filter *.c -Recurse | Where-Object FullName -NotMatch 'app\\board' | ForEach-Object FullName
        gcc -std=c11 -O2 -fwrapv -ffp-contract=off -DFM1_HOST_TEST -DFM1_OPEN_WEB -Iweb/engine -Iweb/synth -Ithird_party/synth -Isdk/include -Iapp/synth -Iapp -shared "$PSScriptRoot/open.c" @sources -o "$dest/open.dll" 2>compile.log
        Assert-BuildStep 'Compile FM1 Open simulator'
        Copy-Item LICENSE.md "$dest\FM1-Open-LICENSE.md"
        Copy-Item THIRD_PARTY.md "$dest\FM1-Open-THIRD_PARTY.md"
    } finally { Pop-Location }
    $env:CARGO_TARGET_DIR = "$out\target"
    $opts = @('--locked','--offline','--release','--target','x86_64-pc-windows-gnu','--manifest-path','audio/src/fm1/Cargo.toml')
    cargo build @opts
    Assert-BuildStep 'Compile emulator'
    if ($TestPackage) {
        cargo test @opts -- --nocapture
        Assert-BuildStep 'Firmware smoke test'
    }
    # The GNU linker reports LLVM symbol exclusion directives it does not understand.
    # Record the output, and check the DLL's exports after linking.
    g++ -std=gnu++17 -O2 -fno-finite-math-only "-I$Sdk/include" "-I$Sdk/dep/include" -Ishared/kit/cpp/include -shared $entry audio/src/fm1/host.cpp "$out/target/x86_64-pc-windows-gnu/release/libsc_fm1.a" "-L$Sdk" -lRack -static-libstdc++ -lws2_32 -luserenv -lntdll -lbcrypt -ladvapi32 -lopengl32 -o "$dest/plugin.dll" 2> "$out/link.log"
    Assert-BuildStep "Link (see $out/link.log)"
    if (!(objdump -p "$dest/plugin.dll" | Select-String '\] init$')) {throw 'Missing Rack entry point'}
    if (!$Standalone) {
        '{"version":"2.6.6","modules":[{"id":1,"plugin":"SignalCult","model":"Pocketport","pos":[0,0]}],"cables":[]}' | Set-Content "$out/probe.json" -Encoding ascii
    }
    Write-Output $dest
} finally {
    Pop-Location
    $env:PATH = $oldPath
    $env:CARGO_TARGET_DIR = $oldTarget
    $env:FM1_TEST_PACKAGE = $oldPackage
}
