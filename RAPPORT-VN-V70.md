# V70-VN — TLG5, HG2 et HG3

Candidat cloud, basé sur V69 `c8ebd52f4512797be885602ee87ed45c3436f46c`
(arbre `23f6672e5bcced1493371d514e1f38f1b3136f07`), lui-même basé sur
V67 fusionnée. V68 non intégrée. Aucun accès PC ni publication.

## TLG5

- Signatures complètes 11 octets TLG5.0 raw et TLG0.0 SDS contenant
  exclusivement un flux TLG5 borné par longueur déclarée.
- BGR trois canaux, BGRA quatre canaux, plans bruts ou LZSS avec
  flags LSB 1=match, 12 bits offset, longueur courte/étendue, dictionnaire
  zéro de 4096 octets maintenu entre plans/blocs compressés seulement.
  Hauteur de bloc variable bornée ; tableau des tailles de blocs et
  longueurs de chaque plan contrôlés à l'octet ; pas de sortie partielle.
- Décorrélation chroma B/R+G et prédiction inverse 2D via VPADDB.
- SDS : longueur des chunks contrôlée, maximum 1 Mio/4096 chunks après
  le raw. Tags longueur:nom=longueur:valeur, interprétation uniquement
  de mode alpha/opaque ; mode addalpha ou inconnu refusé. Pas d'accès
  à une image référencée. Les autres métadonnées n'influencent pas
  l'aperçu autonome du raw (pas de composition de calques).
- TLG6, signatures modifiées/protégées et autres modes refusés ;
  aucune extension .tlg6 annoncée. .tlg et .tlg5 indexées.
- Références officielles [SaveTLG5.cpp](https://github.com/krkrz/krkrz/blob/master/visual/SaveTLG5.cpp),
  [LoadTLG.cpp](https://github.com/krkrz/krkrz/blob/master/visual/LoadTLG.cpp),
  W.Dee et contributeurs ([licences KiriKiri](https://github.com/krkrz/krkrz/blob/master/LICENSE)). [Doc officielle formats TLG](https://wamsoft.github.io/krkrz_dev/guide/TPC/).
  Code NASM original ; aucun code C++ repris. Encodeur synthétique Python
  indépendant construit depuis les faits du format, pas l'exécutable
  officiel complexe ni une bibliothèque tierce liée.

## HG2/HG3

- Deux signatures natives, zlib strict data/contrôle (Adler32 et
  consommation exacte), Elias gamma pour runs alternés, 4 plans de deux
  bits (BMI2 PDEP), inverse zigzag, delta horizontal première ligne
  puis vertical AVX2. Flux data vide valide pour données entièrement nulles.
- Taille attendue dérivée de géométrie : stride aligné 4 selon doc
  indépendante CatSystem. Stride serré accepté seulement quand la
  longueur totale l'identifie sans ambiguïté. BGRA brut droit.
- HG2 versions 0x10 (orientation haute, alpha inversé, RGB profondeur
  1–8 si champ documenté), 0x20/25 (orientation basse retournée, offsets
  des headers stricts, alpha BGRA sémantique). BGR24 ou BGRA32.
- HG3 : version 0x300, une seule frame, stdinfo et img0000, slice
  commençant à 0 et pleine hauteur, éventuels tags cptype/imgmode
  de 4 octets bornés ; autres tags/segments et frames multiples refusés.
  Pour 32 bits modernes déclarés opaques, une alpha non 255 est refusée,
  non remplacée silencieusement. La vignette représente le crop,
  pas le canevas avec placement de jeu.
- Pas de formats HG3 JPEG/WebP encapsulés, de slices partielles, ni
  d'archives. HG2 v0x10 documenté mais aucun fichier réel de cette version
  testé. Fixtures synthétiques uniquement, aucune édition de jeu validée.

Références : [GARbro HG2](https://github.com/morkt/GARbro/blob/master/ArcFormats/CatSystem/ImageHG2.cs),
[HG3](https://github.com/morkt/GARbro/blob/master/ArcFormats/CatSystem/ImageHG3.cs)
(morkt, MIT), [Spécification HG2](https://github.com/trigger-segfault/TriggersTools.CatSystem2/wiki/HG%E2%80%902-Image),
[HG3](https://github.com/trigger-segfault/TriggersTools.CatSystem2/wiki/HG%E2%80%903-Image),
[HG-X ProcessImage](https://github.com/trigger-segfault/TriggersTools.CatSystem2/wiki/HG%E2%80%90X-ProcessImage)
et [recherche encodeur/décodeur indépendante](https://gist.github.com/trigger-segfault/6872978a837aa64994b266b0eafdfdca).
Faits du format uniquement, implémentation NASM originale, réutilisation
du zlib interne existant (Adler32 vide corrigé, chemin QNT inchangé).

## Validation

- TLG5 : 50 fixtures synthétiques pixel-exactes, 392 plans bruts,
  2278 compressés, 2 fichiers mixtes, longueurs étendues et anneau
  wrap, TLG0 avec tags alpha/opaque. 1621 troncatures/mutations
  sous pages garde sans crash. Modes addalpha/inconnus, SDS invalide,
  TLG6 refusés.
- HG2/HG3 : 53 fixtures pixel-exactes, dont cinq flux de data vide,
  orientations, profondeur ancienne, stride aligné/serré, alpha et
  métadonnées. 1654 troncatures/mutations gardées sans crash.
  Refus explicites multi-frame, JPEG, slice partielle et alpha incohérent.
- Régression V69 : 170 fixtures BGRA exactes et 3282 cas malformés ;
  18 tests inflate strict/legacy exacts, 9 refus trailer. Au total
  273 fixtures exactes, 6557 troncatures/mutations sans crash.
- 21 fichiers synthétiques × 3 tailles (64,160,256) = 63 parcours du
  vrai DecodeThumb froid/chaud, avec shims Win32 POSIX : cache,
  pixels bruts, damier, sémantique alpha identiques et oracle BGRA
  intégral à 160×160. Pas d'exécution GDI Windows.
- 441 extensions uniques indexées (pas 441 décodeurs), 88 contrôles
  sécurité OK, aucun chevauchement avec extensions bloquées.
  Cache normal v57/JXDC inchangés : anciennes images inchangées,
  quatre nouvelles extensions jusque-là absentes.
- Assemblage Win64 COFF effectué, pas d'EXE lié ni de test natif Windows
  dans ce lot. Aucune mesure sur Haswell. Les anciennes limites de la
  suite historique V67/V69 restent documentées, sans les requalifier.

Les prochains formats G00, WIPF, TLG6 etc. restent à implémenter après
validation ; aucune promesse de support de jeu complet.
