# V71-VN — RealLive G00 et Will WIPF

Base exacte V70 fusionnée dans main f166c58b17f39eec83fa09fb160589f58f0c8875.
Candidat local uniquement.

- G00 type 0 BGR24, type 1 palette BGRA avec alpha sémantique ;
  extension .g00 et longueur, géométrie, taille décompressée, indices et
  références contrôlés. Le type 2 tuilé est refusé.
- WIPF monoframe 8/24 bits, LZSS à anneau 4096 initialisé à zéro, palette
  RGBX opaque ou plans BGR. .wip/.wi0/.msk ; .mos n'est routé que
  par signature WIPF (aucun changement pour Leaf MOS). Pas de composition
  de plusieurs images, pas de lecture d'un masque externe.
- Références format : GARbro/morkt, ImageG00.cs et ImageWIP.cs, MIT.
  Code NASM original ; générateurs Python de pixels synthétiques, aucune
  image de jeu, aucun code externe incorporé. TLG6 reste différé faute
  de validation indépendante disponible pour cette étape ; AJP différé
  faute de variante transparente non protégée vérifiée.
- 26 + 15 fixtures pixels exacts, 2242 + 2500 troncatures/mutations
  protégées par pages garde. Caps mémoire et budget, compte palette,
  chevauchements et refus testés. 81 appels à DecodeThumb froid/chaud
  sur shims POSIX, oracle BGRA/alpha/damier exact à 160 px.
- 88 contrôles de sécurité réussis ; 445 extensions référencées,
  12 familles VN. Cache normal v57/JXDC inchangés : pas de changement
  des pixels déjà décodés. Les tests cloud ne sont pas un test GDI
  Windows, ni des mesures sur Haswell.
