# V84 — Matrices de quantification AV1 (AVIF)
Le code de diagnostic 584 avec le masque 4096 signale un AVIF que le décodeur précédent refusait à cause de sa matrice de quantification. Le cas a été reproduit avec des images de synthèse. Le fichier réel de 134 402 octets n’est pas inclus et n’a pas été vérifié ici.

Le décodeur NASM traite les indices distincts Y/U/V, les coefficients DC et AC, le sens des matrices rectangulaires et les bornes propres à la profondeur 8/10/12 bits. Le niveau 15 est neutre. Seules les transformations pondérées utilisent AVX2. La segmentation reste explicitement refusée ; ce changement ne rend pas tous les AVIF lisibles.

## Intégration
Base : archive V83 privée SHA256 27ad2e2758daca159b12da9734f00c2a747226789fb9c09d63d7626ff35dfcca.
Depuis le répertoire des sources V83, appliquer AVIF-V84.patch avec git apply, ou copier le contenu de sources/. Le moteur ne modifie que avif2.inc et avif3.inc. Ne pas importer de fichiers personnels ni intégrer de décodeur externe au produit. Distribuer docs/LICENCE-TABLES-AV1-QM.txt avec les sources ET avec les binaires (dans les documents d’accompagnement) : avis de droits, conditions BSD-2-Clause, non-garantie. Cette licence concerne les tables ; aucun décodeur dav1d/libaom n’est embarqué.

## Reproduire sur Linux x86-64 doté d’AVX2
Dépendances de test : NASM, ld, Python 3, Pillow, FFmpeg avec libaom (encodage et décodage) et libdav1d (décodage). Se placer dans sources/. Aucune image personnelle requise.
1. python3 tests/avif/test_avif_qmatrix_v84.py --artifacts /tmp/qm84
2. python3 tests/avif/test_avif_qmatrix_portrait_v84.py /tmp/qm84
3. python3 tests/avif/test_avif_qmatrix_kernel_v84.py
4. python3 tests/avif/test_avif_v55_gbr.py et python3 tests/avif/test_avif2.py.
5. Pour contrôler indépendamment les constantes : python3 tests/avif/check_qmatrix_tables_v84.py /chemin/av1/common/quant_common.c (source officielle AOMedia, SHA-256 indiqué dans [bench84-results/avif/tables.txt](bench84-results/avif/tables.txt)).

## Étendue réelle de la validation
41 fichiers synthétiques dont 40 avec matrices, tous les niveaux 0 à 15, plans natifs et sortie BGRA exacts ; 5 130 797 échantillons de plans. Cinq portraits supplémentaires 875×1485 à motifs, couleurs et densités variés : concordance de libdav1d et libaom, et sortie BGRA du véritable point d’entrée DecodeAvifNative identique à la référence. Les tests de fichiers couvrent 15 des 19 tailles de transformation ; le noyau isolé couvre 19/19, 5 472 configurations et 3 912 192 coefficients. 100 320 poids comparés un à un aux tables AOMedia. 124 troncatures refusées, 100 mutations sans plantage (pas toutes invalides), trois contrôles de budget/borne. 27 anciens fichiers de régression et 300 mutations GBR contrôlés. Il s’agit du noyau et de l’entrée de décodage de l’application sous Linux, et non d’un test de l’interface Windows.
La comparaison du seul noyau pondéré AVX2 face au nouveau noyau scalaire équivalent donnait ×4,55 à ×13,31 selon la forme sur le CPU du cloud. Ce n’est pas le gain du navigateur. Sur l’ancien chemin sans matrice le banc complet montre des mesures variables, sans gain démontré (médianes du dernier essai : V83 275 ms, V84 315 ms) ; aucun gain en vitesse de bout en bout n’est revendiqué.
