# JXL : vignettes rapides par défaut (candidat, non publié)

Base : PR 11, 1ddea390403bf17ff023a39c5e66ab8914b5d217.
Le rapport DC expérimental précédent décrit les origines et reste valable
pour les algorithmes et leurs limites.

## Politique
- Dans main.asm, la voie DC réduite est active sans option de compilation.
  Elle vise uniquement les vignettes, 64 à 256 pixels de grand côté.
- Pour un VarDCT SDR XYB compatible de grand côté >512 et dont la grille
  basse fréquence (source/8) peut couvrir la cible : aperçu JXLD, 32 Mio
  de scratch réservé, pas de BGRA pleine résolution.
- Petits JXL ou autres modes : voie entière PR11/Modular inchangée.
  VarDCT reconnu >512 dont la grille ne suffit pas : refus explicite
  contexte 79, sans demander un raster complet. Les autres variantes
  non supportées gardent leurs refus. Une demande de pleine résolution
  (thumb=0) ne sélectionne pas DC.
- Le badge visible « JXL DC » est indépendant de l'option noms de fichiers.
  Les AC ne sont pas décodés ni validés : ce n'est pas un décodeur JXL
  complet, ni une validation d'intégrité du fichier. Refus de grille :
  « JXL / Zoom trop / grand » ; autre échec JXL : « JXL / non pris / en charge ».
- Limites inchangées : dimensions multiples de 8, <=8192 de chaque côté,
  <=16M pixels, raw/jxlc contigu <=16 Mio, RGB XYB SDR 8 bits, sans alpha,
  1 passe, 1..16 groupes DC, 2..1024 groupes AC, sous-ensemble des
  métadonnées/entropie. Certains fichiers valides refusés. Aucun
  changement de Modular 10/12 bits, ni nouvelle bibliothèque runtime.

## Taille, génération, cache
- La taille de la demande est capturée sous reqLock dans StartScan,
  copiée dans ScanThread puis affectée au scan actif uniquement après
  quiescence. Chaque entrée revendiquée possède E_JOB_SIZE et E_JOB_GEN.
- DecodeViaDecoder, MakeThumb, EXIF et clé/en-tête de cache lisent cette
  taille immuable, et non les changements de zoom intervenus entre eux.
- Zoom effectif : nouvelle génération via la sérialisation existante.
  Les jobs périmés évitent le retry, le store et la publication ; bitmap
  abandonné détruit. PaintGrid exige publication E_STATE=1 et génération/
  taille courantes. Une écriture disque qui aurait commencé juste avant
  un changement reste correctement étiquetée avec l'ancienne taille.
- Les aperçus JXLD sont exclus du cache disque ordinaire, à deux niveaux
  (appelant et CacheStore) ; cache RAM uniquement de la génération.
  CacheLoad vérifie maintenant la vraie constante RENDER_VERSION=55,
  au lieu d'un littéral 52 historique ; ancien cache écarté.
- Coût : un zoom effectif relance l'inventaire du dossier et remet la
  position de défilement/selection à la normale. Pas de mesure de
  fluidité GUI ni de test disque Win32 réel dans ce jalon cloud.
  Les tests exécutent le véritable CacheKey et ThumbJobMatches/
  ThumbJobCacheable NASM, pas un modèle Python parallèle ; ils couvrent
  le changement de taille, le changement de génération, l'interdiction
  JXLD et le retour à l'ancienne taille (même clé). Sites d'appel
  inspectés et assemblés ; pas de test de course Windows réelle.

## Tests exécutés
- Assemblage complet NASM -f win64 du main.asm par défaut, objet
  1 231 967 octets ; les avertissements historiques LOCK XCHG et
  immédiats 32 bits restent. Pas de lien EXE/GUI Windows à ce stade.
- Harnais actual DecodeJxlNative assemblé ELF64 et Win64 :
  11 sorties JXLD (4 tailles 64/80/160/256, 3 fixtures) et un refus
  1080p à 256 ; couples de capacités (pas de rasters complets).
  Sample privé 320x200 identique à la voie entière PR11 ; 10/10
  cas Modular 8 bits strictement identiques au baseline. Aucun
  fichier privé emballé.
- 4K dégradé 256×144 : MAE 0,692/255, PSNR 43,66 dB.
  4K contraste 256×144 : 6,974/255, 29,03 dB.
  1080p texte 160×90 : 5,050/255, 28,69 dB.
  1080p texte 256×144 : refus, LF 240×135.
- Les autres qualités et variantes continuent à être mesurées dans
  test_dc_preview.py. Les synthétiques couvrent dégradés, fins motifs
  contrastés, texte et diagonales ; aucune photo réelle supplémentaire.
- Reproduction (cjxl 0.11.1, ffmpeg avec libjxl, NASM, cc, Python,
  numpy/Pillow, DejaVu Sans) :
  python tests/jxl/thumb_dc/test_fast_policy.py
  python tests/jxl/thumb_dc/test_dc_preview.py --text1080
  nasm -f win64 -I./ main.asm -o navigateur-jxl-rapide.obj

## Mesures cloud, 5 alternances
Mesure wall-clock par processus, incluant démarrage et sorties disque ;
RSS médiane processus (wait4). Oracle FFmpeg/libjxl plein + scale area.
Pas une comparaison Haswell ou GUI, ni une mesure de quota IA.

| Fixture | Vignette | NASM ms | Oracle ms | Gain | NASM RSS Mio | Oracle RSS Mio |
|---|---:|---:|---:|---:|---:|---:|
| Dégradé 4K | 256x144 | 55,41 | 295,65 | 5,34× | 9,01 | 101,91 |
| Contraste 4K | 256x144 | 65,29 | 318,73 | 4,88× | 9,12 | 107,49 |
| Texte 1080p | 160x90 | 12,52 | 109,58 | 8,75× | 9,01 | 63,67 |

Le baseline PR11 refuse ces grandes images en rendu entier : on
ne prétend pas avoir multiplié par cinq la vitesse d'une ancienne
vignette fonctionnelle du navigateur. Les gains sont comparés à
l'oracle complet. Les limites de qualité ont été acceptées pour
l'usage vignette, pas pour l'affichage pleine résolution.
