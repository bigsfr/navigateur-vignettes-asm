## Rendu natif des aperçus ORA/KRA
Les extensions étaient déjà inventoriées mais sans décodeur dans V75. Le nouveau lecteur ZIP sélectionne uniquement l'entrée exacte mergedimage.png du répertoire central en présence du mimetype connu (image/openraster ou application/x-krita), contrôle les en-têtes central/local, le nom, les longueurs et CRC32 IEEE du PNG, refuse entrées chiffrées, ZIP64, multi-disques, données à descripteur différé ou compression autre que STORED. Aucune extraction sur disque, aucune ouverture de fichier lié. Le PNG est décodé par le décodeur natif existant, alpha transparent conservé, route P. Limite de 64 Mio du composite PNG, budget standard.
Références : https://wiki.freedesktop.org/www/Specifications/OpenRaster/Draft/FileLayout/ ; https://docs.krita.org/en/general_concepts/file_formats/file_kra.html . Le code du plugin d'export officiel GIMP 3.0.4 installé confirme ZIP_STORED et nom mergedimage.png. Lancement de l'export réel impossible (Gtk ne peut ouvrir l'affichage, même en mode headless, pas de Xvfb). Les deux archives de test sont donc synthétiques conformes pour la structure d'aperçu, pas des documents GIMP/Krita complets.
Résultats : deux images 160x160 RGBA comparées au pixel près à Pillow, 12 refus (troncature, nom absent, CRC), garde des pages et registres Win64. Six couples de vignettes à froid/chaud (tailles 64/160/256, 2 fichiers soit 6 paires), damier et relectures identiques via shim POSIX. Aucun test physique Windows, aucun merge. Limites : compression DEFLATED non admise pour le composite, aucun fallback preview/thumbnail et aucun décodage de calques KRA/ORA.
## Audit V75 des autres formats
* AFPHOTO : présent au catalogue, aucun lecteur natif des aperçus; format propriétaire, besoin de documentation d'entrée ou d'échantillon exporté avec une application officielle.
* XCF : décodeur natif v0–v12 selon en-tête, brut/RLE, RGB/gris/indexé avec ou sans alpha, plusieurs précisions et masques; tuiles zlib et fractal refusées. Mélanges non normaux et groupes approximés. Pas d'ajout dans ce lot.
* PSP/PSPIMAGE : décodeur natif couche, miniature composite, composite JPEG, variantes 8/24/32/48/64 selon canal; brut/RLE/zlib existent, types spéciaux ou couches non couvertes peuvent être refusés.
* PFI/PXM/PANO : absents du catalogue V75 d'après recherche de chaînes exactes. Pas de décodage/proposition de vignettes sans structure documentée ni corpus autorisé.
* DOP/PP3/COS : sidecars d'édition de photo, pas des rasters autonomes. Ne jamais afficher une fausse image ni dereferencer un chemin de photo dans un sidecar. Un futur panneau peut traiter métadonnées sur demande explicite, sans exposer de fichier associé.

### Limite d'intégration V78
Une archive ORA synthétique structurée en trois calques PNG (pile XML,
transparence vraie et composite indépendant) est acceptée. Son aperçu
alternatif blanc ne remplace pas le composite. Le damier et le cache
sont exacts. La variante de même rendu avec un membre PNG valide étendu
par une grosse extension privée atteint 68 160 597 octets et est refusée
par le vrai dispatcher (raison 6, détail 0), avant toute allocation
supplémentaire : buffer fichier inchangé à 1 Mio. Le plafond de fichier
entier de **64 Mio (archive entière, pas seulement le PNG)** est maintenu.
Un gros document à petite vignette n'est donc pas garanti. Le futur
lecteur ZIP ciblé ne fait pas partie de cette version.

V80 : le [lecteur sélectif ZIP32](../RAPPORT-ZIP-SELECTIF.md) étend uniquement ORA/KRA >64 Mio avec répertoire/membres bornés, contrôle identité source, sélection de mergedimage.png STORED et CRC. Le chemin des petites archives et le plafond global des autres formats restent inchangés. Le refus des grandes archives documenté ci-dessus est celui de V78, pas de V80.
