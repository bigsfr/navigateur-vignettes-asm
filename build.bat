@echo off
rem Navigateur de vignettes v35 - assembleur x64 Haswell uniquement
rem Decodage 100% natif maison : aucun gdiplus.dll ni ole32.dll.
rem shell32 uniquement pour ShellExecute (double-clic), pas pour decoder.
rem v35 : decodeur WebP lossy VP8 intra maison (vp8.inc + tables),
rem alpha ALPH brut/VP8L, budget dur detail33 conserve
where nasm >nul 2>&1
if errorlevel 1 (
 echo ECHEC : NASM introuvable dans PATH.
 goto :fin
)
where golink >nul 2>&1
if errorlevel 1 (
 echo ECHEC : GoLink introuvable dans PATH.
 goto :fin
)
del /q main.obj main.exe navigateur-vignettes-v35.exe 2>nul
nasm -f win64 main.asm -o main.obj
if errorlevel 1 goto :err
golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll
if errorlevel 1 goto :err
ren main.exe navigateur-vignettes-v35.exe
echo OK : navigateur-vignettes-v35.exe
goto :fin
:err
echo ECHEC de compilation, voir messages ci-dessus.
:fin
