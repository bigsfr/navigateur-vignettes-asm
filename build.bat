@echo off
rem Navigateur de vignettes v45 - assembleur x64 Haswell uniquement
rem Decodage 100% natif maison : aucun gdiplus.dll.
rem shell32 uniquement pour ShellExecute (double-clic), pas pour decoder.
rem ole32 uniquement pour le drag and drop source (OleInitialize,
rem DoDragDrop), pas pour decoder : IDataObject/IDropSource maison,
rem CF_HDROP, effet copie uniquement.
rem v45 : nearest-neighbor pixelise (seuil 128, ani/ico/cur/gra/pi/iaf,
rem upscale facteur entier, COLORONCOLOR peinture, cache rendu 42).
rem v39 : IAF RLE bit31, ANI 1re frame, ICO/CUR, EPS DOS apercu TIFF,
rem TIFF nu (anieps.inc) ; GRA Pi/JAST fix allocation 1 page (v32),
rem 256 couleurs, .pi natif ; SVG linearGradient/clipPath/
rem feGaussianBlur maison. Log navigateur-v45.log
rem Prerequis : NASM et GoLink installes et presents dans le PATH
rem (where nasm / where golink doivent repondre). Voir README,
rem section Compilation.
where nasm >nul 2>nul
if errorlevel 1 goto :err_nasm
where golink >nul 2>nul
if errorlevel 1 goto :err_golink
rem Nettoyage avant build : aucun ancien objet/exe ne doit etre pris
rem pour le resultat du build courant si celui-ci echoue.
del /q main.obj main.exe navigateur-vignettes-v45.exe 2>nul
if exist navigateur-vignettes-v45.exe goto :err_verrouille
nasm -f win64 main.asm -o main.obj
if errorlevel 1 goto :err
golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll ole32.dll
if errorlevel 1 goto :err
ren main.exe navigateur-vignettes-v45.exe
if errorlevel 1 goto :err
echo OK : navigateur-vignettes-v45.exe
goto :fin
:err_nasm
echo ECHEC : nasm introuvable dans le PATH. Installer NASM, ajouter son dossier au PATH, rouvrir le terminal, puis relancer build.bat.
goto :fin
:err_golink
echo ECHEC : golink introuvable dans le PATH. Installer GoLink, ajouter son dossier au PATH, rouvrir le terminal, puis relancer build.bat.
goto :fin
:err_verrouille
echo ECHEC : navigateur-vignettes-v45.exe existe encore apres del (en cours d'execution ?). Fermer le navigateur puis relancer build.bat.
goto :fin
:err
echo ECHEC de compilation, voir messages ci-dessus.
:fin
