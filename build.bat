@echo off
rem Navigateur de vignettes v34 - assembleur x64 Haswell uniquement
rem Decodage 100% natif maison : aucun gdiplus.dll ni ole32.dll.
rem shell32 uniquement pour ShellExecute (double-clic), pas pour decoder.
rem v34 : budget dur tous decodeurs detail33, DHT Kraft, en cours
rem nom+phase, handler VEH, cache store diagnostic, noms 8.3
nasm -f win64 main.asm -o main.obj
if errorlevel 1 goto :err
golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll
if errorlevel 1 goto :err
ren main.exe navigateur-vignettes-v34.exe
echo OK : navigateur-vignettes-v34.exe
goto :fin
:err
echo ECHEC de compilation, voir messages ci-dessus.
:fin
