# Candidat JPEG XL VarDCT SDR natif, 25 décembre 2026

Base v56 `b48e8d81a125377128aeeaf75fb2b28782bbff1b`. Candidat cloud,
non publié. Pas de binaire Windows lié/exécuté, pas de test sur le i5-4590.
Aucun changement du décodeur Modular ni du support 10/12 bits.

## Résultat

- Chaîne réelle : en-tête/TOC, DC Global, coefficients DC et métadonnées AC,
  histogrammes et permutations AC, coefficients AC, déquantification, LLF,
  inverse DCT, transformées spéciales prises en charge, Gaborish, EPF1,
  conversion XYB→sRGB BGRA opaque. Tout le chemin application est NASM x64,
  AVX2/FMA3 compatible Haswell, sans bibliothèque externe.
- Fichier utilisateur `sample.jxl`, 320×200, 3 635 octets : 64 000 pixels,
  256 000 octets BGRA, MAE 0,213042/255, erreur maximale 1/255, alpha exact,
  PSNR 54,846 dB vs FFmpeg/libjxl. Aucun original ou dérivé image dans ce lot.
- 30 encodages synthétiques (5 motifs × efforts 3/7 × distances 1/4/8,
  EPF1) : 13 succès, 17 refus explicites. Tous les succès correspondent
  à la référence avec erreur maximale 1/255, MAE 0,211406..0,287292.
- Entrée `DecodeJxlNative` du navigateur : 13 cas synthétiques concordants,
  fichier privé en nu, jxlc, jxlp segmenté. 12 vérifications de capacité
  et de relance. Les 3 types de conteneur réussissent après allocation.
- 4 tests de capacités isolés, 160 troncatures/modifications déterministes
  avec pages de garde et sentinelles : aucun crash, aucune écriture de pixel
  sur refus dans ce corpus. Ne constitue pas une preuve exhaustive.
- Modular 8 bits : 10/10 résultats identiques au wrapper sans VarDCT,
  dont 5 images décodées pixel-exactes ; les refus/limitations d'origine
  restent inchangés. Aucun test ni modification du chantier 10/12 bits.
- NASM Win64 : assemblage de main.asm et des harnais réussi (avertissements
  préexistants). Linux ELF64 avec convention d'appel Win64 : banc exécuté.
- Temps du décodeur isolé sur cloud : typiquement 10–38 ms à 320×200,
  mesures indicatives uniquement, sans mesure sur le PC de Jérôme.

## Périmètre strict

8 bits RGB XYB, une image fixe, une passe, dimensions multiples de huit
entre 8 et 512, un groupe DC, deux à quatre groupes AC, flag 0,
matrices/couleur standard, EPF 0/1, un ensemble d'histogrammes AC, pas de
LZ77 AC, stratégie 0,2,5,6,7,10,11,12,13,18,19,20, contextes DC et QF
simples, scratch borné de 48 Mio par décodeur. Les autres variantes ne
sont pas déclarées prises en charge. Dimensions plus grandes, petits
fichiers à groupe unique, poids/matrices spéciaux, EPF2/3, AFV et autres
transformées, alpha, HDR, progression, etc. restent à étendre.
Le corpus de conformité public complet n'a pas été testé.

## Reproduction

Depuis la racine du dépôt, sur Linux avec NASM, cc/gcc, cjxl 0.11.1,
FFmpeg avec libjxl et Python NumPy :

```
python3 tests/jxl/native_vardct/test_end_to_end.py
python3 tests/jxl/native_vardct/test_end_to_end.py --sample /chemin/prive/sample.jxl
nasm -f win64 -I./ main.asm -o navigateur-vardct.obj
```

Les fichiers de test sont générés dans des dossiers temporaires. La variante
`--sample` suppose ici le fichier 320×200 privé compatible. Le banc cible
l'entrée réelle et un oracle indépendant ; il ne charge aucune bibliothèque
dans l'exécutable application. Les nombres varient selon le réglage/version
encodeur. La publication/liaison EXE Windows et essai réel sur Haswell
nécessitent une étape distincte.

## Validation Windows x64 sur PC-BUREAU (25 décembre)

- NASM 2.16.01 et éditeur de liens Microsoft x64. Le banc Windows
  `tests/jxl/native_vardct/test_windows.py` compile les wrappers baseline et
  candidat en DLL de test sans entrée, puis appelle DecodeJxlNative avec
  pages de garde (Python ctypes et NumPy servent uniquement au banc).
- Fichier privé 320×200 : 64 000 pixels BGRA, erreur maximale 1/255,
  MAE locale 0,000083 (oracle FFmpeg/libjxl local). 20 appels chauds
  au wrapper, médiane 131,272 ms (78,529..309,435), PC chargé par une
  compilation simultanée : ce n'est pas une mesure isolée de performance.
- 12 contrôles conteneurs/capacité ; 4/30 VarDCT générés par FFmpeg
  local correspondent pixel à pixel à ±1, 26 refus explicites ;
  10/10 tests Modular 8 bits identiques au baseline, dont 6 pixel-exacts ;
  80 troncatures/modifications déterministes terminées sans plantage.
- Corpus public libjxl/conformance réduit (quatre fichiers téléchargés,
  empreintes Git vérifiées), comparaison au wrapper précédent : bike,
  bicycles et alpha_premultiplied refus 4 identiques ; progressive retour
  3 identique, besoin mémoire au-delà du plafond projet. Aucun support
  de ces variantes supplémentaires déclaré.
- Le lancement de l'interface standard n'a pas été effectué : le chemin
  initial codé en dur pointe vers un dossier personnel. Le banc exerce
  l'entrée de décodage réelle ; l'interface, le resize et le cache disque
  ne font pas partie des mesures ci-dessus.

Commande (outils MSVC/NASM installés ou portables, Python 3 + NumPy) :

```
python tests/jxl/native_vardct/test_windows.py --nasm <nasm.exe> --link <link.exe> --sample <sample.jxl> --conformance <dossier-test-public>
```
