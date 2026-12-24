@echo off
rem Navigateur de vignettes v30 - assembleur x64 Haswell uniquement
rem Decodage 100% natif maison : aucun gdiplus.dll ni ole32.dll.
rem shell32 uniquement pour ShellExecute (double-clic), pas pour decoder.
rem v30 : SVG maison, PNG captures detail/src, WebP tronque raison=7,
rem journalisation echecs par raison + detail JPEG
nasm -f win64 main.asm -o main.obj
if errorlevel 1 goto :err
golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll
if errorlevel 1 goto :err
ren main.exe navigateur-vignettes-v30.exe
echo OK : navigateur-vignettes-v30.exe
goto :fin
:err
echo ECHEC de compilation, voir messages ci-dessus.
:fin
