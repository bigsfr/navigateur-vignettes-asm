@echo off
rem Navigateur de vignettes v45 + revue securite - assembleur x64 Haswell
rem uniquement. Decodage 100% natif maison : aucun gdiplus.dll.
rem shell32 uniquement pour ShellExecute (double-clic, garde
rem securite.inc anti-executable), pas pour decoder.
rem ole32 uniquement pour le drag and drop source (OleInitialize,
rem DoDragDrop), pas pour decoder : IDataObject/IDropSource maison,
rem CF_HDROP, effet copie uniquement.
rem
rem Revue securite : chaque etape verifiee, aucun "OK" si une etape
rem echoue (y compris ren), code de sortie non nul en cas d'echec,
rem cible supprimee AVANT compilation pour ne jamais confondre un
rem ancien exe avec le nouveau. NASM/GOLINK surchargeables par
rem l'environnement : set NASM=C:\outils\nasm.exe puis build.bat
setlocal
cd /d "%~dp0"
if not defined NASM set "NASM=nasm"
if not defined GOLINK set "GOLINK=golink"
set "TARGET=navigateur-vignettes-v45.exe"

rem Supprimer les sorties precedentes : un exe perime ne doit jamais
rem passer pour le resultat du build. Si la suppression echoue
rem (exe en cours d'execution, verrou), on s'arrete tout de suite.
if exist "%TARGET%" del /q "%TARGET%"
if exist "%TARGET%" goto :errdel
if exist main.exe del /q main.exe
if exist main.exe goto :errdel
if exist main.obj del /q main.obj
if exist main.obj goto :errdel

"%NASM%" -f win64 main.asm -o main.obj
if errorlevel 1 goto :err
if not exist main.obj goto :err

"%GOLINK%" /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll ole32.dll
if errorlevel 1 goto :err
if not exist main.exe goto :err

ren main.exe "%TARGET%"
if errorlevel 1 goto :errren
if not exist "%TARGET%" goto :errren

echo OK : %TARGET%
endlocal
exit /b 0

:errdel
echo ECHEC : impossible de supprimer l'ancien %TARGET% / main.exe / main.obj (programme en cours d'execution ?). Aucun build lance.
endlocal
exit /b 1

:errren
echo ECHEC : renommage main.exe -^> %TARGET% impossible. Le build n'est PAS valide.
endlocal
exit /b 1

:err
echo ECHEC de compilation, voir messages ci-dessus. Aucun exe valide produit.
endlocal
exit /b 1
