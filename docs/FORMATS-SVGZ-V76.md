# SVGZ natif : supplément du lot textures V76

Le conteneur gzip est décodé par le moteur DEFLATE natif (PSP), avec une
entrée strictement raw, longueur de sortie exacte, octets consommés jusqu'à
la fin du flux, CRC32 IEEE et ISIZE vérifiés. Le résultat SVG est ensuite
passé au rasteriseur SVG déjà présent. Son alpha et ses limitations restent
inchangés. Limites : 2 Mio à l'entrée, 2 Mio décompressés, un seul membre
gzip, champ FNAME/FCOMMENT/FTEXT accepté, FHCRC/FEXTRA et flags réservés
refusés. Budget dur partagé, allocation dans l'espace de travail du
décodeur, aucune bibliothèque ajoutée.

Test du vrai DecodeThumb avec simulation Win32 : 9 paires SVG/SVGZ
comparées intégralement à froid et via le cache, niveaux gzip 0/1/9 ;
161 fichiers refusés (troncatures, CRC/ISIZE, concaténation, octets
supplémentaires). Régression PSP : 46 contrôles synthétiques réussis ;
le corpus réel chat.psp n'était pas disponible et n'a pas été testé.
Pas de validation graphique effective sur Windows.

Appliquer le patch après le patch V76-Textures-ICNS-DDS-candidat
(checkpoint local 56f61b6326ab181618c455a383d4ee1fdb7661a8).
Exécution : python3 tests/svgz/check.py (Python 3, NASM, gcc/cc, Linux
x86-64 AVX2). Les SVG et gzip sont générés par ce test.
