@echo off
rem Navigateur de vignettes v42 - assembleur x64 Haswell uniquement
rem Decodage 100% natif maison : aucun gdiplus.dll.
rem shell32 uniquement pour ShellExecute (double-clic), pas pour decoder.
rem ole32 uniquement pour le drag and drop source (OleInitialize,
rem DoDragDrop), pas pour decoder : IDataObject/IDropSource maison,
rem CF_HDROP, effet copie uniquement.
rem v42 : nearest-neighbor pixelise (seuil 128, ani/ico/cur/gra/pi/iaf,
rem upscale facteur entier, COLORONCOLOR peinture, cache rendu 42).
rem v39 : IAF RLE bit31, ANI 1re frame, ICO/CUR, EPS DOS apercu TIFF,
rem TIFF nu (anieps.inc) ; GRA Pi/JAST fix allocation 1 page (v32),
rem 256 couleurs, .pi natif ; SVG linearGradient/clipPath/
rem feGaussianBlur maison. Log navigateur-v42.log
nasm -f win64 main.asm -o main.obj
if errorlevel 1 goto :err
golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll ole32.dll
if errorlevel 1 goto :err
ren main.exe navigateur-vignettes-v42.exe
echo OK : navigateur-vignettes-v42.exe
goto :fin
:err
echo ECHEC de compilation, voir messages ci-dessus.
:fin
