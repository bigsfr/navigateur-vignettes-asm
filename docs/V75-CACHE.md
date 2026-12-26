# V75 : file de cache adaptée aux rafales Alder Lake

Base exacte V74 testée sur i5-12400F, archive SHA256 d3d05369a54868a0b972a297a42e604dcc0423d2b05c00bdc85c89caf3f2a0f7.
Le cache V74 n’a que 128 slots. Le producteur abandonne quand tous sont occupés. Sur le PC, le décodage à 12 voies est plus rapide que le débit du seul écrivain, et le cache est resté partiellement rempli après 3 secondes. Les résultats V74 sont récapitulés dans [le rapport Alder Lake](V74-ALDER-LAKE.md).

V75 : 512 slots de métadonnées (surcoût 172 032 octets), limite stricte d’allocation de payload inchangée 34 078 720 octets (32,5 Mio). La réservation atomique inclut les allocations en cours et est annulée en cas d’échec. File toujours non bloquante côté décodage, refus bornés en cas de plafond, mêmes contrôles de génération, CRC et remplacement cache, trim après inactivité inchangé. Pas de changement de version de format de cache ni de pixels. Nouveau compteur quota_drops pour distinguer la limite octets.

Banc cloud : routines NASM de production, 300 snapshots 160×90 ; un écrivain C synthétique écrit et relit le pixel brut, délai artificiel de 1,8 ms par écriture. Ce test représente un burst extrême sans décodage et ne mesure pas les performances sur le PC. Trois répétitions par profil. Temps médian de soumission de snapshots (ne comprend pas le drainage), puis nombre de relectures exactes.

| Voies | V74 soumission ms | V75 soumission ms | V74 cache min–max | V75 cache min–max | V75 drainage méd. ms |
|---:|---:|---:|---:|---:|---:|
| 4 | 2.13 | 2.93 | 128–129 | 300–300 | 573.72 |
| 6 | 1.65 | 2.21 | 128–128 | 300–300 | 584.69 |
| 8 | 2.04 | 1.78 | 128–128 | 300–300 | 599.20 |
| 10 | 2.03 | 1.97 | 128–128 | 300–300 | 586.40 |
| 12 | 1.88 | 1.74 | 128–128 | 300–300 | 579.52 |

Le drainage prend plus de temps parce que les 300 écritures sont réellement effectuées. Aucune promesse de 300/300 sur tous les dossiers : le plafond s’applique toujours ; ex. lots 256×256, capacité max 128 snapshots. Le cache reste opportuniste.
Les résultats Windows V75 figurent dans la section suivante.

## Validation native Windows
# V75 : comparaison native sur Core i5-12400F, 6 coeurs / 12 threads

Corpus synthetique de 300 fichiers (100 JPEG, PNG, BMP ; 1920x1080 ou 1280x720) et 600 fichiers (deux noms par image). Cache applicatif vierge, puis reouverture apres attente de drainage. Pas de purge du cache Windows. V74/V75 intercalees, 3 tours a 12 voies ; 1 par version a 6 et 10 ; 1 par version a 600. Total 24 passages, 8 400 vignettes affichees/calculées (dont hits cache), zero echec de decoder, zero erreur ecriture. 900 cles de cache comparees sur tous les passages : octets identiques quand la meme cle existe. Aucune photo personnelle examinee.

| Images | Voies | Phase | V74 mediane ms (min-max) | V75 mediane ms (min-max) | V74 cache final | V75 cache final | V74/V75 hits |
|---:|---:|---|---:|---:|---:|---:|---:|
| 300 | 12 | cold | 531 (421–594) | 531 (516–546) | 192–300 | 300 | 0/0 |
| 300 | 12 | warm | 63 (47–219) | 46 (46–47) | 300 | 300 | 192–300/300 |
| 300 | 6 | cold | 515 (515–515) | 532 (532–532) | 300 | 300 | 0/0 |
| 300 | 6 | warm | 47 (47–47) | 63 (63–63) | 300 | 300 | 300/300 |
| 300 | 10 | cold | 594 (594–594) | 469 (469–469) | 300 | 300 | 0/0 |
| 300 | 10 | warm | 47 (47–47) | 47 (47–47) | 300 | 300 | 300/300 |
| 600 | 12 | cold | 1156 (1156–1156) | 968 (968–968) | 476 | 600 | 0/0 |
| 600 | 12 | warm | 343 (343–343) | 125 (125–125) | 600 | 600 | 476/600 |

A 12 voies / 300 images, V75 garde 300/300 des le premier passage sur les trois tours ; V74 a perdu 108 snapshots dans un tour et aucun dans les deux autres. Decodage froid median identique (531 ms) ; reouverture mediane 63→46 ms. Pour 600 images, V74 conserve 476/600 au premier passage, V75 600/600 ; 1156→968 ms froid, 343→125 ms chaud (un seul tour). Cette mesure chaude n’est pas a taux de hits egal ; elle montre l’effet pratique du cache plus complet.

Memoire : le plafond des donnees transitoires n’a pas change. 300 images/12 voies : pic WS froid V74/V75 medians 95,7/93,7 Mio environ ; memoire privee mediane 284,2/285,6 Mio. Mesure CPU comprise dans le CSV ; temps de drainage observe seulement apres detection du bilan, pas une mesure de latence individuelle. Pas de regression native mesurable du premier affichage ; V75 15–16 ms sur les 3 tours.

Interface : V74 et V75, message roue Win32 sur le panneau grille synthétique : défilement 0→600→0, Ctrl+roulette 160→144→160, signe et restauration corrects. Le journal de peinture indique 20/25 visibles prêtes dans les deux versions ; contrôle visuel manuel de toute la grille non effectué. Pas de publication GitHub. Les résultats ne garantissent pas le même débit sur tout dossier.
