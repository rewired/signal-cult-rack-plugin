@echo off
setlocal
set "profile=%~dp0build\Rack-Hertz"
set "rack=D:\Program Files\VCV"
set "patch=%profile%\patches\Signal Cult\Audio\Hertz\Listening\Hertz AB.vcv"
if not exist "%patch%" exit /b 1
start "" /D "%rack%" "%rack%\Rack.exe" -u "%profile%" -s "%rack%" "%patch%"
