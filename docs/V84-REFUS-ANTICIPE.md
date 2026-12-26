# VP8 : refuser tôt seulement les vignettes impossibles

Option indépendante, **après** les correctifs V84 WebP, GDI et alpha. `V84-photo-early-refusal.patch` ne touche que `vp8.inc`. Il ne modifie ni le plafond de budget, ni le délai, ni le calcul des pixels. Aucun nouveau cache ou changement de numéro de cache n’est nécessaire pour **cette seule** optimisation.

## Pourquoi aucun fichier auparavant accepté ne peut être écarté
Pour une image VP8 valide, soient W et H les nombres de macroblocs horizontaux et verticaux (dimensions en pixels arrondies vers le haut par blocs de 16), B = W × H et L la taille **du seul chunk VP8**. Toute réussite du décodeur V84 consomme les trois coûts suivants, qu’il y ait ou non une transparence :
- modes : H × (1024 W + 4096) ;
- reconstruction : H × (12800 W + 4096) ;
- réserve du codeur entropique : min(32 L, 6656 B).

La somme est donc S = 13824 B + 8192 H + min(32 L, 6656 B). À l’instant du test, le parseur a déjà débité les en-têtes qu’il a lus. Si le budget **restant** R < S, le moteur précédent ne peut pas réussir. Le nouveau test renvoie immédiatement le détail 33 en appelant la même fonction de refus et de débit. Il ne fait **pas** de débit anticipé pour R ≥ S. En cas d’égalité on continue ; les contrôles par rangée et le délai sont maintenus. Le budget propre à l’alpha n'est jamais extrapolé : une transparence simple n'est pas refusée sur l'hypothèse d'une transparence coûteuse. Une image peut encore échouer plus tard (alpha, validation, délai ou mémoire).

Calcul signé de comparaison sur des opérandes positifs ; compteurs et multiplications en 64 bits. Les dimensions 14 bits, la limite de 64 mégapixels et la taille RIFF 32 bits bornent ces termes bien en dessous de la limite 64 bits. Le test vient après la validation de la clé VP8, des dimensions et de la taille de première partition, mais **avant** les demandes de gros tampons. Il ne modifie pas les dimensions rapportées en cas de refus. Un flux trop grand non viable peut donc être classé « budget » avant qu’un défaut de contenu plus profond ne soit rencontré ; aucune image n’est produite dans les deux cas.

## Vérification
- 27 fichiers de test WebP : VP8, VP8L non concerné par ce calcul, VP8X avec ALPH brut ou compressé, dimensions non multiples de 16 et images étroites jusqu’à 1×16 383 et 16 383×1. Un JPEG est chronométré séparément.
- Les décisions au plafond normal correspondent exactement à la version précédente. Pour chaque réussite, même empreinte sur l’intégralité du BGRA et même solde d’unités. Trente comparaisons supplémentaires aux budgets mesurés (−1 / exact / +1). Pour sept cas explicitement vérifiés, budget exact → succès, exact moins une unité → refus 33, plus une unité → succès, dont alpha comprimé 2048², alpha brut et image mince et haute.
- 2 337 × 2 336 opaque : reste admis, 298 370 432 unités ; 2 352² opaque : reste refusé, 300 411 712 unités ; 2 336² avec alpha compressé : reste refusé, 301 974 920 unités avec l’alpha (le test préalable n’est pas chargé de le prédire).
- Test des vignettes à 64, 160, 256 px, damier, cache et quatre échecs GDI artificiels rejoué après intégration du patch. Toutes les valeurs sont des mesures locales synthétiques, pas des durées Windows garanties.

## Mesures : quand le refus est inévitable
Médiane de sept invocations indépendantes (cache neuf, vignette 160 px) du point d’entrée de production, NASM / ABI Win64 sous Linux. Il s’agit du **temps avant refus**, pas du temps pour décoder une image admise.

|Image|Avant|Après|Tampons de pixels et de travail évités par worker|
|---|---:|---:|---:|
|2 352 × 2 352 opaque|14,35 ms|0,060 ms|18 Mio|
|3 072 × 3 072 opaque|86,66 ms|0,064 ms|32 Mio|
|4 096 × 4 096 opaque|18,65 ms|0,076 ms|71 Mio|

Les deux témoins de grande taille ne sont pas encodés avec les mêmes paramètres : leurs coûts de refus avant correction ne se comparent pas sur la seule largeur. L’image acceptée avec ALPH 2 048² réserve les mêmes tampons dans les deux versions (pixels 16 Mio, travail 56 Mio). Les variations de temps mesurées sur les images acceptées ne constituent pas une accélération démontrée.
