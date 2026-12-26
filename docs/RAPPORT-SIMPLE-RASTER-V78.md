# V78 — rasters autonomes (lot 1)
Base : archive V77 tests SHA-256 f5c62a3937ecf8633b2c76bc5454ea802a0fc276ee9fa052ef0fea475c5fe252. Aucun changement de PC/GitHub. Application 100% NASM x64.

| Format | Sous-ensemble vérifié |
|---|---|
| farbfeld (.ff/.farbfeld) | Signature farbfeld, dimensions BE32, RGBA BE16 non prémultiplié, réduction 8 bits par plancher v/257 |
| Dune AAI (.aai) | largeur et hauteur LE32, BGRA8, alpha 254 traité opaque conformément au lecteur de référence |
| AVS X (.avs) | largeur et hauteur BE32, ARGB8 |
| MTV (.mtv) | largeur/hauteur ASCII séparées par une espace, LF ou CRLF, RGB8 opaque |

Aucun format multi-images, fichier avec données résiduelles, dimension nulle/overflow, ou format compressé. Maximum 16 Mpx, 16 384 par axe, étendue binaire exacte, pas de sidecar/ressource externe, budgets existants. Pour ces formats bruts sans signature forte, seul le suffixe dédié déclenche un contrôle de layout et taille ; pas d'acceptation approximative. La route U active alpha sémantique pour FF/AAI/AVS ; MTV reste opaque.

Tests : 20/20 pixels exacts contre référence Python indépendante ; 15/15 BGRA ImageMagick, 5/5 RGB AAI (le lecteur ImageMagick 7 local efface l'alpha AAI, donc la validation alpha repose sur le layout documenté/code source du format). 240 mutations pages de garde, 20 capacités insuffisantes, 20 budgets, 100 cas de troncature/reliquat refusés. Vrai DecodeThumb froid 20/20 puis chaud 20/20, digest fdd3330b6edadc40 identique ; 6,682 ms→1,758 ms sur 20 petites images artificielles cloud. Il ne s'agit pas d'un benchmark Windows. Compilation du harnais ELF réel ; intégrateur vérifiera COFF. En cas d'ancien cache trompeur (format déguisé), invalider le cache au changement de version.
Sources :
- https://tools.suckless.org/farbfeld/
- https://imagemagick.org/formats/
- https://github.com/ImageMagick/ImageMagick/blob/main/coders/aai.c
- https://github.com/ImageMagick/ImageMagick/blob/main/coders/avs.c
- https://github.com/ImageMagick/ImageMagick/blob/main/coders/mtv.c
Code ASM écrit indépendamment ; tests uniquement utilisent ImageMagick comme oracle. Aucun extrait de code tiers.
