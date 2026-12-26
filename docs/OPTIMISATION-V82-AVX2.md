# Copie de textures raw RGBA/BGRA en AVX2

Delta indépendant depuis V81 exacte, fichier unique modern_texture.inc.
L'ancien code traitait 1 pixel BGRA ou RGBA par itération. Le nouveau
traite 8 pixels complets par instruction vmovdqu et, pour RGBA, vpshufb
avec masque lane-local R/B. Les queues de 0 à 7 pixels utilisent
strictement le chemin scalaire existant. Les lectures vectorielles
non alignées restent dans le nombre de pixels validés ; aucun accès
au-delà de la fin de charge utile ni de la capacité de sortie.
vzeroupper en sortie du chemin vectoriel. AVX2 est déjà une exigence
du programme. Pas de changement de cache, budget, orientation,
alpha, dimensions, sélection mip ou routes. Le programme demeure
100 % NASM x64.

Base modern_texture.inc SHA-256 :
47d7cdb9c4daeec1622ef8be924e0ad8ec3de4209c51f8398f68c64e1ac83516.
Candidat SHA-256 :
716b90be824b4179194e8378bc8513c2f60e25c50968fd3d4b46885c21d72ba8.
Patch SHA-256 :
6df9bc45511e2248fe2fc6972b43dfae501106ddb00599ff7bd63924217b84c2.
git apply --check sur la V81 exacte réussi.

A/B/B/A cloud : 26 cas, 14 mesures par cas/version, 1456 échantillons
froid/chaud ; 26/26 médianes froides améliorées, ratios extrêmes
1,092–2,770×, moyenne géométrique 1,896× toutes tailles et 2,122×
sur 4K base seule. Empreintes BGRA identiques entre versions ;
memcmp at each cold/warm pair. Aucun résultat revendiqué sur le
i5-12400F/Windows de Jérôme ; la charge cloud et les shims rendent
les mesures non représentatives de son débit disque/GDI réel.

Sécurité et pixels : 594 cas de copie avec gardes (KTX1, KTX2, PVR,
RGBA/BGRA, 33 largeurs × 3 hauteurs, toutes les queues modulo 8).
594 capacités insuffisantes refusées sans modifier la sortie,
594 fichiers tronqués refusés sous gardes. Ce test isole le
décodeur modern_texture.inc avec stubs de budget ; la suite
complémentaire réelle V81 tests/texture78/mips.py vérifie 188 cas
de décodage/capacité, 368 bitmaps DecodeThumb froid/chaud exactes
et 484 refus sous pages de garde (y compris les variantes
compressées et orientations). Les mesures et preuves sont dans
results/ et proofs/.

Assemblage COFF Win64 x86-64 final réussi ; avertissements déjà présents dans le build V81 de référence. Aucun lien ni lancement sur le PC.
