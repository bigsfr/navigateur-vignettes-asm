# V66 — radialGradient, pattern rectangulaire et diagnostic

Base arbre V65 testé : 27609ff0d48dcaf64ef1754865f6473496fb6aa6. Candidat local, non publié. Aucun exécutable Windows lancé, aucun fichier privé inclus.

## Fonctionnalités et limites

Dégradé radial : coordonnées du centre, rayon et focus, pourcentages dans l'espace objet ou utilisateur, transformations affines, spread pad/repeat/reflect, héritage même type. Focus hors cercle rapproché de la frontière, rayon focal SVG2 non nul et héritage linéaire/radial croisé refusés. Calcul scalaire double en NASM, pas de décodeur externe.

Motif : userSpaceOnUse, patternContentUnits absent/userSpaceOnUse, dimensions numériques positives, origine 0, patternTransform affine, href local même type borné à 8. Un rectangle autofermant plein, sans bord/transform/coins arrondis, style restreint fill:couleur;stroke:none ou attributs fill/stroke. Les autres motifs, styles connus supplémentaires, origines non nulles, références externes/cycliques et viewBox sont refusés (détail 5, repli couleur existant si présent). Échantillons 4×4 conjoints masque de forme/clip et motif. Coût budgété, coefficients bornés ; format faisant varier les couleurs selon filtre AA, librsvg utilise son propre filtrage. À 64 px le témoin tourné peut avoir une MAE sur fond blanc de 4,19/255 ; aux tailles 160/256, les comparatifs synthétiques motifs sont <2/255, sans prétention de fidélité vectorielle universelle. Cas axe aligné exact par oracle analytique et librsvg. Les images externes/scripts restent non chargés/exécutés.

Diagnostic : le cadre de DecodeViaDecoder faisait chevaucher [rsp+32] (5e argument extension) avec info[0..7] (srcW/srcH). Si un décodeur refusait avant de poser ses dimensions, le journal affichait les morceaux d'un pointeur. Cadre 336 au lieu de 320 octets ; test synthétique de refus avant dimensions, argument intact et dimensions 0/0. Aucun masquage des dimensions valides.

Une version de rendu normal 56 est nécessaire car certains anciens replis couleur peuvent produire des pixels différents, même pour SVG détecté par signature sous une autre extension. Le cache normal 55 doit donc être recalculé une fois ; JXDC ne change pas. Aucun effacement de cache utilisateur dans ce travail.

## Contrôle des pièces fournies

Deux journaux de même taille et SHA-256 : doublons. Session relevée : 9261 écritures, 0 saturation. Un bilan de 429 tests contient 328 placeholders dont 290 signature (pas une preuve que les autres fichiers sont des images valides). Aucun autre fichier de ce journal ouvert.

Trois SVG testés, deux refus préalables détail 5 (radial et motif), un SVG déjà accepté. Tous acceptés après correctif, registres préservés, sorties 160×160/256×256 pour deux icônes et 160×96/256×154 pour plan. Comparaison en mémoire à librsvg, aucun lien externe, script, document original ou résultat image dans l'archive.

| Fixture | Taille | MAE RGBA /255 | Fraction pixels écart canal >32 | MAE fond blanc | MAE fond noir |
|---|---:|---:|---:|---:|---:|
| Icône radiale | 160 | 0,288 | 0,20 % | 0,112 | 0,132 |
| | 256 | 0,176 | 0,14 % | 0,060 | 0,064 |
| Icône déjà acceptée | 160 | 0,102 | 0,12 % | 0,407 | 0,000 |
| | 256 | 0,072 | 0,14 % | 0,288 | 0,000 |
| Plan à motifs | 160 | 8,148 | 9,98 % | 2,140 | 6,151 |
| | 256 | 7,445 | 6,48 % | 1,116 | 4,260 |

Le plan n'est pas pixel-exact, notamment sur fond sombre. À 160, un témoin avec le motif remplacé par remplissage uni a déjà une MAE de 2,44 sur fond blanc ; l'écart de la miniature complète ne vient donc pas uniquement du nouveau motif. Les PNG embarqués restent traités par les décodeurs maison. Le résultat SVG direct et l'entrée DecodeThumb sont distincts : une erreur d'alignement SSE sur une adresse du masque a été identifiée dans l'entrée, puis corrigée par lecture scalaire suivie d'un ANDPD registre.

## Tests

- 125 historiques, 59 références Python, pire MAE 0,647/255; 600 mutations sans crash; capacités/limites.
- 31 comparaisons historiques librsvg (gradients linéaires, clips/filtres/images, contenu ignoré).
- 36 nouvelles comparaisons, 11 refus explicites, témoin axe-aligné analytique et librsvg exacts.
- 240 mutations/troncatures gardées aux pages PROT_NONE, 86 rendus réussis et aucun crash.
- 19 formats historiques via DecodeThumb froid/chaud : digest identique eb8d712608e8fe0e, profil OFF/ON. Contrôle diagnostic extension+dimensions 0/0.
- Trois SVG fournis via DecodeThumb et cache froid/chaud : 3/3 rendus, 3/3 hits identiques, digest 7d7b65c96809a072. Entrée réelle NASM exécutée sous shims POSIX des API Win32 ; l'interface et les performances Haswell Windows ne sont pas vérifiées dans cette étape.
- COFF Win64 assemblé, liaisons/exécution natives Windows non effectuées.

Tests reproductibles avec NASM, Python/NumPy, C et librsvg pour le banc seulement; aucun de ces composants n'est embarqué comme bibliothèque de décodage dans l'application. Voir tests/svg/test_radial_pattern.py, test_radial_pattern_guard.py, test_entry.py.
