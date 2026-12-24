# Intégration JP2 v46 dans main.asm — appliquée en v46

État : patch appliqué le 2026-12-24 dans la v46 (avec PR #3 GIF/docs
et PR #4 revue sécurité, `RENDER_VERSION` 42 → 43, fenêtre cache 43
seule). Le texte ci-dessous est le plan d'origine, conservé comme trace.
`jp2.inc` absent au moment de l'écriture : appliquer seulement quand
`python3 tests/jp2/test_jp2.py --samples --fuzz 600` passe.
Contrat supposé : `DecodeJp2Native(rcx=buf, rdx=len, r8d=thumb, r9=info)
-> eax 1/0/2/3/4`, `INF_*` de `decoders.inc`, `BudgetInit/BudgetCharge`
fournis par `decoders.inc` (jp2.inc ne les redéfinit pas), registres
Win64 préservés, BGRA `outW*outH*4`, `srcW/H` posés dès l'en-tête,
retour 2 = outW/outH posés, retour 3 = `workNeeded` posé, retour 4 =
variante non supportée (placeholder raison 7), detail = `70 | étape<<8`
(voir §6 ; si jp2.inc a choisi autre chose, adapter §6, pas le dispatch).

## 1. Version

Ligne 246 : `%define APP_VERSION "v45"` → `"v46"`.
Titre, log (`navigateur-v46.log`) et exe suivent (source unique).
Cache rendu gelé à 42 : inchangé.

## 2. Bannière `szVersion` (ligne 393)

Dans la longue chaîne, trois retouches :

- liste des décodeurs : `.../PCX/PSD-PDD-PSB/PSP/DXF,` →
  `.../PCX/PSD-PDD-PSB/PSP/DXF/JP2-J2K,`
- après `v45 capture molette ...` insérer en tête des nouveautés :
  `v46 decodeur JP2/J2K maison (jp2.inc, voie 2, conteneur JP2 +
  codestream brut, 5/3 lossless exact + 9/7 lossy, tuiles, progressions
  LRCP/RLCP/RPCL/PCRL/CPRL, couches, precincts, SOP/EPH, MCT, detail 70
  = echec decodeur JP2 | etape<<8, retour 4 = variante non supportee
  raison 7) + `
  (ne garder que ce que le corpus prouve au moment du build)
- `JP2/JXL placeholder raison7 detail70/71` →
  `JXL placeholder raison7 detail71`
- `log navigateur-v45.log` → `log navigateur-v46.log`

## 3. Dispatch `DecodeNativeAll` (`.v42ext`, ~lignes 6382-6420)

Remplacer le bloc JP2 placeholder par un routage `.whole` voie `'2'`
(même forme que `.formats`/`.psdd` ; `'2'` tombe dans `cntNative`/
`usRouteNative` de `DecodeThumb`, aucun compteur à ajouter) :

```asm
    mov rcx,[rbp-8]
    lea rdx,[szExtJp2]
    call IsExtIn
    test eax,eax
    jnz .jp2
    mov rax,[rbp-16]
    cmp dword [rax+4],0x2020506A  ; JP2 "jP  " box type +4
    je .jp2
    cmp dword [rax],0x4FFF51FF    ; codestream JPEG2000 FF4F FF51
    je .jp2
    ; ... bloc JXL inchange ...
.jp2:
    lea rax,[DecodeJp2Native]
    mov [rbp-32],rax
    mov qword [rbp-40],'2'        ; voie JP2/J2K
    jmp .whole
```

et supprimer l'ancien label :

```asm
.jp2nodecoder:                    ; SUPPRIMER (3 lignes)
    mov rcx,[rbp-8]
    mov dword [rcx+348],7
    mov dword [rcx+368],70
    jmp .closefail
```

Notes :

- L'extension seule route vers le décodeur même si la signature est
  autre chose ; les signatures JPEG/PNG/GIF/ANI/EPS/TIFF/PSD/PSP/PCX/
  formats1-2 sont testées avant `.v42ext`, donc un PNG déguisé `.jp2`
  part toujours en voie P. Un fichier `.jp2` illisible → rc 0/4 du
  décodeur, detail 70, raison 3 ou 7 (plus de placeholder aveugle).
- `szExtJp2` (ligne 5633) : `"jp2","jpx","j2k","jpf"` ; ajouter
  `"j2c","jpc"` (codestream brut, déjà reconnus par signature ; l'ext
  couvre le fichier tronqué avant SIZ). Ne pas ajouter `jpm/mj2`
  (Part 6/motion : retour 4 si signature JP2, sinon placeholder).
  `formats.inc` route déjà jp2/j2k/jpf/jpx/jpm/mjp2/j2c/jpc en `S` :
  `DecodeNativeAll` envoie toute route ≠ `N` vers `.signature`, donc
  aucun changement `formats.inc` requis (343 formats inchangés).
- Signature conteneur : le test `dword [rax+4]=='jP  '` suppose tête
  ≥ 8 o (garanti : `cmp qword [rbp-24],8 / jb .closefail` en amont).
  Renforcer optionnellement avec les 12 octets
  `00 00 00 0C 6A 50 20 20 0D 0A 87 0A` si la tête fait ≥ 12 o —
  seulement si le décodeur ne valide pas lui-même la signature box.

## 4. JP2 déguisé en `.jpg` (`DecodeJpegEntry`, ~ligne 5985)

Aujourd'hui un JP2 renommé `.jpg` tombe en `.sigfail` (raison 2).
Après les tests ANI/ICO/EPS/TIFF et avant `.chkaconjpg`, ajouter
(même forme `.sigwhole`, buffers `[rbp-96]`/`[rbp-104]`) :

```asm
    cmp qword [rbp-24],8
    jb .notaniepsjpg
    cmp dword [rax+4],0x2020506A  ; JP2 deguise en .jpg
    je .isjp2jpg
    cmp dword [rax],0x4FFF51FF    ; J2K deguise en .jpg
    jne .notaniepsjpg
.isjp2jpg:
    lea rax,[DecodeJp2Native]
    mov [rbp-96],rax
    mov qword [rbp-104],'2'
    jmp .sigwhole
```

## 5. Retour 4 → raison 7 (`DecodeViaDecoder.nodecoder4`, ~ligne 5375)

Ajouter la voie `'2'` à la liste qui mappe rc=4 en raison 7
(variante JP2 non supportée = sans décodeur pour cette variante,
comme WebP animé / SVG / formats inconnus) :

```asm
    cmp qword [rbp-32],'1'      ; v42 formats1/2 inconnu -> raison 7
    je .nodecoder7
    cmp qword [rbp-32],'2'      ; v46 JP2 variante non supportee
    jne .refuse3
.nodecoder7:
```

(remplacer le `jne .refuse3` actuel après `'1'` par ce bloc).
rc=0 reste raison 3, detail 70|étape<<8, srcW/H copiés : déjà géré
par le chemin générique, rien d'autre à toucher. Les relances rc=2
(growpix depuis outW*outH*4) et rc=3 (growwork depuis workNeeded)
sont génériques : le décodeur doit poser ces champs, le harnais le
vérifie.

## 6. Bilan detail 70 redéfini (ligne 426)

Avant : `70 JP2 sans decodeur`. Après : 70 = échec décodeur JP2,
contexte = étape dans l'octet suivant (`detail = 70 | étape<<8`,
le bilan compte l'octet bas, plafond 79 inchangé, aucun tableau à
étendre). Remplacer `szFmtBilanDetail8` par :

```asm
szFmtBilanDetail8 db "bilan placeholders raison3 detail 64-71 : 64=%u 65=%u 66=%u 67=%u 68=%u 69=%u 70=%u 71=%u (70 JP2 decodeur etape<<8 : 1 boxes 2 SIZ 3 COD/QCD 4 tuile/SOT 5 tier2 paquets 6 MQ/EBCOT 7 DWT 8 MCT/couleur 9 non supporte ; 71 JXL sans decodeur)",13,10,0
```

Étapes proposées (à aligner sur l'en-tête réel de jp2.inc) :
1 boxes JP2, 2 SIZ, 3 COD/QCD/COC/QCC, 4 SOT/tuile, 5 tier-2
(paquets/progressions), 6 MQ/EBCOT, 7 DWT inverse, 8 MCT/conversion,
9 variante non supportée (avec rc=4). Budget dépassé : `BudgetCharge`
écrase l'octet bas en 33 (raison 3) — comportement commun, voulu.
Mettre aussi à jour le commentaire des sous-codes dans `decoders.inc`
(en-tête, liste detail) : ajouter `70 JP2 (etape<<8), 71 JXL`.

## 7. Include (après `formats2.inc`, ~ligne 6670)

```asm
%include "jp2.inc" ; v46 decodeur JP2/J2K maison (voie 2, detail 70)
```

Après `decoders.inc` (INF_*/Budget*) ; ordre vs webp/vp8/avif/svg
indifférent si jp2.inc n'utilise que BudgetInit/BudgetCharge.
Vérifier l'absence de collision de labels globaux (`Jp2*` préfixés).

## 8. build.bat v46

```bat
@echo off
rem Navigateur de vignettes v46 - assembleur x64 Haswell uniquement
rem Decodage 100% natif maison : aucun gdiplus.dll.
rem shell32 uniquement pour ShellExecute (double-clic), pas pour decoder.
rem ole32 uniquement pour le drag and drop source (OleInitialize,
rem DoDragDrop), pas pour decoder : IDataObject/IDropSource maison,
rem CF_HDROP, effet copie uniquement.
rem v46 : decodeur JP2/J2K maison (jp2.inc, voie 2, detail 70).
rem v45 : capture molette corrigee a la source + perf PNG.
nasm -f win64 main.asm -o main.obj
if errorlevel 1 goto :err
golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll shell32.dll comctl32.dll ole32.dll
if errorlevel 1 goto :err
ren main.exe navigateur-vignettes-v46.exe
echo OK : navigateur-vignettes-v46.exe
goto :fin
:err
echo ECHEC de compilation, voir messages ci-dessus.
:fin
```

Sauvegarder avant : `main-v45.asm.bak`, `build-v45.bat.bak`,
`README-v45.md.bak` (convention du projet).

## 9. README.md — section v46 à mettre en tête

```markdown
# Navigateur de vignettes — v46 (décodeur JP2/J2K maison)

Log : `navigateur-v46.log` (titre, log et exe en v46).
Cache rendu **gelé à 42**, inchangé.

**JP2/J2K** (`jp2.inc`, voie `2`) : conteneur JP2 et codestream brut
par signature ou extension, 5/3 lossless bit-exact et 9/7 lossy
(MAE/max vs oracle OpenJPEG : voir tests/jp2), tuiles multiples,
progressions LRCP/RLCP/RPCL/PCRL/CPRL, couches, précincts, SOP/EPH,
MCT. Échec = detail 70 | étape<<8 au bilan ; variante non supportée
= retour 4, placeholder raison 7. JXL reste placeholder detail 71.
Validation : `tests/jp2/test_jp2.py --samples --fuzz 600`
(corpus 94 fichiers + sample/sample1 de Jerome, pages de garde).
```

(Chiffres MAE/max et couverture à remplir depuis la sortie réelle du
test, pas depuis ce modèle.)

## 10. Vérification après intégration

1. `python3 tests/jp2/test_jp2.py --samples --fuzz 600` : 94/94 +
   samples + fuzz sans crash (guard).
2. Build Windows, dossier avec `sample.jp2`/`sample1.jp2` + un `.j2k`
   du corpus + un JP2 renommé `.jpg` : vignettes voie `2` au log,
   aucun placeholder raison 7 detail 70.
3. Un JP2 tronqué : placeholder raison 3, detail 70|étape<<8, bilan
   `detail 64-71` incrémente 70 ; un `.jxl` : raison 7 detail 71.
4. Non-régression : dossiers JPEG/PNG/WebP habituels, bilan detail
   0-79 inchangé hors 70.
