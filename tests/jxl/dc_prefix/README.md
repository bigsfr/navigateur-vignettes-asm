# JPEG XL : paramètres DC d’une image VarDCT/XYB
Ce candidat NASM x64 lit le début de la section DC Global d’une image RVB VarDCT, sans les fonctions facultatives patch/bruit/splines. Il part de la table des sections du premier correctif. Il **ne produit pas encore une image**. Le navigateur n’appelle pas cette routine. Pas de modification de Modular ni de dépendance de décodage ajoutée au programme.

Le lecteur fournit les poids DC de trois canaux, le facteur global, le quantificateur DC, les seuils DC/quantification, la carte de contextes (y compris les cartes comprimées en réutilisant le code d’entropie existant) et les facteurs de corrélation des couleurs. Il indique le bit de départ de la suite. Les cas non standards pris en charge incluent des poids positifs en demi-précision, des seuils par canal et des facteurs de corrélation personnalisés. Les valeurs sont retournées en mémoire privée de l’appelant et ne doivent pas être utilisées si la routine signale une erreur.

## Vérification
Sur une copie Linux de la base avec le correctif d’en-tête appliqué, exécuter `tests/jxl/dc_prefix/run.sh` (NASM, compilateur C, Python 3, CPU AVX/F16C). Arguments optionnels : chemins de fichiers .jxl nus pris en charge. Ces tests appellent le nouveau chemin via le harnais, pas l’interface graphique. Ils compilent aussi l’objet Windows Win64 mais ne l’exécutent pas. Le harnais C/Python n'est pas lié au programme final.

Les 60 cas de syntaxe fabriqués par le test vérifient les valeurs et la position exacte de lecture. Huit lectures incomplètes et cinq paramètres invalides sont refusés. Les entrées JPEG XL complètes passent d’abord par la vérification d’en-tête et de la table des sections. Trois images produites séparément par cjxl (8, 10 et 12 bits) et un échantillon privé 320 × 200 atteignent le nouveau jalon. Dans ce dernier, le préfixe consomme 206 bits des 158 octets de DC Global. La carte compte 39 entrées et 15 contextes. Ces trois images encodées ont le même préfixe et ne sont donc pas trois essais de syntaxe différents. Aucune image utilisateur n’est incluse.

Il reste à décoder les coefficients des groupes DC/AC et leurs métadonnées, puis à vérifier les pixels reconstruits indépendamment avant de brancher le chemin dans le navigateur. Le préfixe seul n’autorise pas à annoncer une vignette décodée. Le support jxlc/jxlp du précédent lecteur ne constitue pas un test de bout en bout avec ces conteneurs ici.

Références : JPEG XL, ISO/IEC 18181-1 et implémentation officielle libjxl 0.11.1 :
- https://github.com/libjxl/libjxl/blob/v0.11.1/lib/jxl/dec_frame.cc
- https://github.com/libjxl/libjxl/blob/v0.11.1/lib/jxl/quant_weights.cc
- https://github.com/libjxl/libjxl/blob/v0.11.1/lib/jxl/quantizer.cc
- https://github.com/libjxl/libjxl/blob/v0.11.1/lib/jxl/entropy_coder.cc
- https://github.com/libjxl/libjxl/blob/v0.11.1/lib/jxl/chroma_from_luma.cc
