@echo off
rem Navigateur de vignettes v38 - assembleur x64 Haswell uniquement
rem Decodage 100% natif maison : aucun gdiplus.dll.
rem shell32 uniquement pour ShellExecute (double-clic), pas pour decoder.
rem ole32 uniquement pour le drag and drop source (OleInitialize,
rem DoDragDrop), pas pour decoder : IDataObject/IDropSource maison,
rem CF_HDROP, effet copie uniquement.
rem v38 : drag and drop des vignettes vers une autre application,
rem seuil 4 px, Echap annule, log navigateur-v38.log
nasm -f win64 main.asm -o main.obj
if errorlevel 1 goto :err
golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll ole32.dll
if errorlevel 1 goto :err
ren main.exe navigateur-vignettes-v38.exe
echo OK : navigateur-vignettes-v38.exe
goto :fin
:err
echo ECHEC de compilation, voir messages ci-dessus.
:fin
