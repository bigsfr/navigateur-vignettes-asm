# V70-VN : validation native Windows du candidat

Test effectue sur Windows x64, Intel Haswell, uniquement sur donnees
synthetiques generees a partir des encodeurs de test V69/V70. Aucun
fichier personnel, ni jeu commercial. Test du vrai `DecodeThumb`, du
cache et du vrai GDI `GetDIBits`, sans lancer l'interface standard.

## Identite

- Base main `288acbe704146c189003587fb0c9159dcf298d92`, arbre `ae6b0efed61c278f15a8b2da1192cf92f533c452`.
- Candidat code `dce3b2436aae7708a8c534c711c1451bbb7071fb`, arbre `78b405e4d42c7482352bb4d255f8faf900415320` (exactement le candidat cloud).
- 116/116 blobs NASM/INC verifies par SHA-256, aucune source manquante.
- COFF Win64 SHA-256 `19376c4773ef7595dcaf6b028c85a9678ebb71a0a92d028316c29ba9a110f020` ; lie via MSVC x64, sans runtime de decodage externe.
- EXE de test SHA-256 `231877f31e557b1049526b5e0cdd3078532156a9719639c183e9ee82e6cd8bbb` ; imports Kernel32, User32, GDI32, Shell32, Comctl32, Ole32.
- Pour le banc uniquement, 18 symboles COFF statiques promus en externes;
  toutes les sections et octets de code restent identiques. Wrapper ABI
  Win64 et harnais C exclusivement pour les tests, pas dans l'EXE.

## Resultats

- 24 fichiers valides x 3 tailles (64, 160, 256) : **72/72** parcours
  reellement decodes a froid, stockes puis relus depuis le cache.
  Les dix familles VN (QNT, PMS, GGA, GGS, VRS, PDT, RC8, TLG5, HG2,
  HG3) et les regressions PNG, WebP lossless, BMP ont tous reussi.
- **24/24** oracles BGRA source-size 160 x 160 exacts, comparaison de
  tous les octets, plus GDI RGB/damier exact aux trois tailles.
- **13/13** variants corrompus ou non pris en charge refuses : Adler QNT,
  run PMS, taille GGA, saut GGS non aligne, reliquat VRS, alpha PDT11,
  magic RC8, TLG6, mode addalpha, HG3 multiframe/JPEG/slice, HG2 tronque.
  Aucun enregistrement de cache pour les refus ; 72 hits et 72 stores.
- Quelques temps cumules sur ce minuscule corpus : 672,531 ms froid,
  594,677 ms chaud. Ce n'est pas une mesure de gain, ni une campagne
  comparee, ni une mesure de fluidite. Pas de mesure de charge exploitable.
- Lors du premier passage, l'assertion du harnais sur le drapeau alpha
  BMP24 attendait 0 ; le chemin historique B pose deja 1 dans V67.
  Le harnais seuleument a ete corrige pour exiger alpha 255 si actif,
  puis l'oracle complet et affichage opaque ont reussi. Aucun changement
  de code runtime ni affaiblissement des garde-fous.

Pas de test de jeu reel, ni de l'interface graphique standard, ni de la
molette physique dans cette campagne. Les limites des decodeurs sont
celles de RAPPORT-VN-V70 et des rapports V69. Ce rapport ne constitue
ni une release ni une installation ni une preuve de compatibilite generale.
