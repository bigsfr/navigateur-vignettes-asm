@echo off
rem Navigateur de vignettes v67 candidat - assembleur x64 Haswell uniquement
rem Voir README.md et RAPPORT-BMP-PARTIEL-V64.md pour etat courant; historique ci-dessous.
rem Decodage 100% natif maison : aucun gdiplus.dll.
rem shell32 uniquement pour ShellExecute (double-clic, garde
rem securite.inc anti-executable), pas pour decoder.
rem ole32 uniquement pour le drag and drop source (OleInitialize,
rem DoDragDrop), pas pour decoder : IDataObject/IDropSource maison,
rem CF_HDROP, effet copie uniquement.
rem v56 : JXL Modular maison (jxl.inc wrapper voie L detail 71 +
rem jxl_container.inc nu/jxlc/jxlp reassemble + jxl_modular.inc seuls
rem lies ; jxl_entropy.inc/jxl_vardct.inc sources prouvees NON liees,
rem VarDCT/XYB/animation/16 bits refus retour 4 raison 7), cache
rem rendu 52, log navigateur-v56.log. RAPPORT-JXL-V56.md
rem v55 : AVIF fusion SCT (palette + intra block copy) + film
rem grain synthesis 7.18 + matrice identite GBR conforme
rem (cp=1/tc=13/mc=0/plein/444), MAE=0 vs dav1d, corpus reel
rem 27/27, info 8192 o, etat tuile 1408, CDF 13048, cache rendu
rem 51, log navigateur-v55.log. RAPPORT-AVIF-V55.md
rem v54 : AVIF fusion 3 chantiers prouves - chroma 422/444 +
rem profondeur 10/12 bits (plans uint16), loop restoration 7.17
rem (Wiener/SGRPROJ/switchable) + delta_q/delta_lf, multi-tuiles
rem <=32 + SB128 + alpha compose + lossless ; ordre spec deblock
rem puis CDEF puis restoration, MAE=0 combinaisons croisees,
rem corpus reel 24/27, cache rendu 50. RAPPORT-AVIF-V51.md
rem (chantier v51 integre en v54 : v51=retro, v52=XCF, v53=PSP/SVG).
rem v53 : correctifs PSP reel v4 (plans=1, canaux WORD, RLE exact,
rem miniature JPEG dernier recours) + SVG image data PNG/JPEG/GIF,
rem extension .nc retiree (G-code CNC), cache rendu 49.
rem Log navigateur-v53.log
rem v52 : decodeur XCF GIMP maison (xcf.inc, voie G, detail 76,
rem composite calques, cache rendu 48). Log navigateur-v52.log
rem v51 : decodeurs retro Amiga/Atari/C64/MSX/CPC/Apple/MAG/CHR/GB/XGA detail73-75, cache rendu 47, log navigateur-v51.log
rem v51 : decodeurs retro detail 73/74/75.
rem v50 : AVIF deblocking 7.14 + CDEF 7.15 acceptes (fusion copies
rem prouvees, ordre spec deblock puis CDEF, delta_lf/restoration
rem refuses, voie A detail 72, MAE=0 corpus combine, reel 7/27,
rem cache rendu 46).
rem v49 : AVIF filter-intra + intra-edge-filter/upsample acceptes
rem (avif3.inc fusion, voie A detail 72, cache rendu 45).
rem v48 : AVIF pixels maison sous-ensemble prouve, cache rendu 44.
rem v47 : perf JPEG turbo bit-identique + socle AVIF phase2.
rem v46 : decodeur JP2/J2K maison (jp2.inc, voie 2,
rem detail 70) + GIF entrelace petite hauteur corrige + revue secu
rem (.scr retire, garde double-clic).
rem
rem Prerequis : NASM et GoLink dans le PATH (where nasm / where
rem golink doivent repondre, voir README section Compilation), ou
rem variables NASM/GOLINK pointant les executables :
rem   set NASM=C:\outils\nasm.exe puis build.bat
rem Chaque etape verifiee, aucun "OK" si une etape echoue (y
rem compris ren), code de sortie non nul en cas d'echec, cible
rem supprimee AVANT compilation pour ne jamais confondre un
rem ancien exe avec le nouveau.
setlocal
cd /d "%~dp0"
if not defined NASM set "NASM=nasm"
if not defined GOLINK set "GOLINK=golink"
set "TARGET=navigateur-vignettes-v67.exe"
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
