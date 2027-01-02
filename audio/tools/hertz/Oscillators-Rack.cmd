@echo off
setlocal
set "profile=%~dp0..\..\..\build\Hertz-Rack"
set "rack=D:\Program Files\VCV"
set "patch=%profile%\patches\Signal Cult\Audio\Hertz\Listening\Lab Hertz + Double Hertz.vcv"
if not exist "%patch%" exit /b 1
start "" /D "%rack%" "%rack%\Rack.exe" -u "%profile%" -s "%rack%" "%patch%"
