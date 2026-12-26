@echo off
rem NASM x64 Haswell, GoLink; see README.md for requirements and limits.
setlocal
cd /d "%~dp0"
if not defined NASM set "NASM=nasm"
if not defined GOLINK set "GOLINK=golink"
set "TARGET=navigateur-vignettes-v70-vn.exe"
if "%NASM%"=="nasm" where nasm >nul 2>nul
if errorlevel 1 goto :err_nasm
if "%GOLINK%"=="golink" where golink >nul 2>nul
if errorlevel 1 goto :err_golink
rem Nettoyage avant build : aucun ancien objet/exe ne doit etre pris
rem pour le resultat du build courant si celui-ci echoue.
del /q "%TARGET%" 2>nul
del /q main.exe main.obj 2>nul
if exist "%TARGET%" goto :err_verrouille
if exist main.exe goto :err_verrouille
if exist main.obj goto :err_verrouille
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
:err_nasm
echo ECHEC : nasm introuvable dans le PATH. Installer NASM, ajouter son dossier au PATH, rouvrir le terminal, puis relancer build.bat.
endlocal
exit /b 1
:err_golink
echo ECHEC : golink introuvable dans le PATH. Installer GoLink, ajouter son dossier au PATH, rouvrir le terminal, puis relancer build.bat.
endlocal
exit /b 1
:err_verrouille
echo ECHEC : ancien main.obj/main.exe/%TARGET% encore present apres del (en cours d'execution ?). Fermer le navigateur puis relancer build.bat. Aucun build lance.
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
