@echo off
rem Navigateur de vignettes v37 - assembleur x64 Haswell uniquement
rem Decodage 100% natif maison : aucun gdiplus.dll ni ole32.dll.
rem shell32 uniquement pour ShellExecute (double-clic), pas pour decoder.
rem v37 : fix contexte Y2 reset skip (corruption violet),
rem alpha ALPH brut/VP8L, budget dur detail33 conserve
nasm -f win64 main.asm -o main.obj
if errorlevel 1 goto :err
golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll
if errorlevel 1 goto :err
ren main.exe navigateur-vignettes-v37.exe
echo OK : navigateur-vignettes-v37.exe
goto :fin
:err
echo ECHEC de compilation, voir messages ci-dessus.
:fin
