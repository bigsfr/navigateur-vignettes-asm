# V73 — formats VN supplémentaires
Candidat cloud sur V72 b8c1920, intégrant LGF, VSP, RCT clair, CRX2,
LFG et WCG. Sources NASM originales, pas de bibliothèque tierce runtime.
Format décrit d'après GARbro (morkt, MIT) pour LGF/RCT/CRX/LFG/WCG ;
VSP d'après [description PC98](https://haniwa.technology/tech/vsp.html)
et [convertisseur xsys35c](https://github.com/kichikuou/xsys35c/blob/master/tools/vsp.c).
Générateurs Python de pixels synthétiques, aucun fichier de jeu.

25 LGF/VSP, 50 RCT/CRX, 31 LFG/WCG matrices BGRA exactes.
2308 + 2342 + 2447 mutations/troncatures sous pages garde.
LGF opaque 9/24/32, VSP palette opaque toutes commandes avec références
bornées ; RCT TC00/TC01 clair uniquement sans base ; CRX compression 2
zlib strict, palette ou 24/32 bits filtres fixes 0–3, inversion alpha
des modes ; LFG modes 0/1, couleur transparente ; WCG deux sections
palette de mots, RLE, indexes longs, restauration alpha.

Non annoncés : CRX compression 1/3 et filtre 4 ; variantes RCT
protégées/overlay ; TLG6, GAL, ERI, AJP, G00 tuilé/HG3 autres slices.
Pas de clés, ni archive de jeu, ni ouverture de ressource voisine.
Cache normal v58 à cause des changements Amiga intégrés, JXDC inchangé.
