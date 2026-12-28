# V94 - EMF/EMZ vectoriel

**Validation native Windows disponible :** [rapport V94](V94-WINDOWS.md). Les mesures cloud suivantes sont historiques et ne remplacent pas les mesures Windows.

## Support ajouté

- .emf : EMF classique version 1, en-têtes 88/108 octets, texte Unicode EMR_EXTTEXTOUTW, polices LOGFONTW non tournées, rectangles/ellipses/lignes, pinceaux/crayons solides ou nuls, couleurs, alignement, fenêtre/viewport, clipping et sauvegarde/restauration DC relative. Le rendu utilise le **GDI32 déjà présent dans Windows**, aucune bibliothèque de décodage tierce.
- .emz : un seul membre gzip strict, DEFLATE natif NASM déjà utilisé pour SVGZ, CRC32 IEEE et ISIZE vérifiés ; flags FTEXT/FNAME/FCOMMENT acceptés, FEXTRA/FHCRC et flags réservés refusés. Décompression et taille fichier chacune limitée à 2 Mio.
- EMF+ dual contenant exclusivement les commentaires d'état/objets/GetDC de la famille testée : commentaires contrôlés et retirés avant rendu classique. **Pas** de rendu des instructions graphiques EMF+ ni de prise en charge d'EMF+ seul.
- Fond blanc **opaque**, pas une promesse de transparence vectorielle alpha. Rapport physique du cadre, rendu jusqu'à quatre fois la boîte de vignette (1 024 pixels max par axe), puis redimensionnement habituel. Le texte finement condensé peut devenir illisible à 160 pixels ; la taille et la composition ne sont pas inventées.

## Contrôles de données

En-têtes, taille exacte, alignement et nombre de records (≤4 096), handles (≤256, uniquement établis), dimensions de source ≤65 536, rapport cadre/device borné, transformations limitées, profondeur DC ≤16, taille de police bornée, terminateur de nom, texte ≤4 096 unités UTF-16 par record/16 384 au total, paires de surrogates, offsets/longueurs/chevauchements du texte et du tableau Dx. Les polices sont réémises en records fixes de 332 octets, avec leur LOGFONTW et une partie étendue nulle. Aucune donnée inconnue de polices ou commentaire EMF+ n'est transmise à GDI32. Le flux est reconstruit dans un tampon séparé, puis SetEnhMetaFileBits et PlayEnhMetaFile le rendent dans une DIB 32 bits top-down neuve. GdiFlush précède la copie. Tous les handles acquis sont libérés aussi en cas d'échec. Pas d'EMR_ESCAPE, OpenGL, profils ICC externes, records raster, transforms arbitraires, WMF, EMF+ uniquement ou autres commandes inconnues.

C'est une **liste d'admission volontairement étroite**, pas un décodeur EMF complet ni une garantie contre les bugs de GDI du système. La vraie rastérisation des polices dépend des polices installées et de Windows. Le code n'ouvre pas le fichier dans une application externe. Il n'exécute ni script, ni programme, ni code EMF+ non admissible. Aucune modification du cache des formats déjà décodés : version de rendu 68 conservée, .emf auparavant sans rendu démontré et .emz nouveau suffixe. Les fichiers d'origine restent en lecture seule.

## Résultats cloud

- Parseur NASM pur avec pages de garde (entrée RO) : cinq variantes valides, deux placements, 61 refus nommés sur deux placements, 864 troncatures, 500 mutations de bits parser-only (261 valides structurellement acceptées, autres refusées). Aucun appel GDI ici.
- Oracle local indépendant Inkscape 1.4 : 593 600/593 600 pixels RGBA identiques, cinq EMF synthétiques originaux vs flux reconstruits. Cinq fixtures exclusivement synthetiques ; aucune image privee incluse.
- Vrai chemin NASM DecodeThumb → MakeThumb → cache sous ABI Win64 simulée avec GDI instrumenté et oracle local : 21 EMF/EMZ synthétiques froid/chaud identiques, raw/gzip et dual/classique mêmes pixels, 413 invalides refusés sans appel GDI ni nouveau cache, 6 échecs GDI injectés sans fuite de handle. Ce test ne constitue pas un essai du GDI Windows reel.
- Régression gzip partagé : 12 SVG/SVGZ froid/chaud, 9 paires gzip exactes, 153 SVGZ malformés refusés. Aucun changement de pixels SVGZ constaté. Le premier essai intégrant un pointeur de dispatch gzip chevauchant l'argument 5 Win64 a échoué ; cadre de pile corrigé et banc final intégralement repassé.
- Inventaire 516 extensions uniques référencées, pas 516 décodeurs.

## Rejouer

Dans les sources, sous Linux avec NASM, compilateur C/Python, Pillow et Inkscape pour les **bancs seulement** :

    python tests/emf94/test_sanitize.py
    python tests/emf94/test_oracle.py
    python tests/emf94/test_pipeline.py

Sous Windows, exécuter volontairement dans un dossier de test neuf et court :

    python .\tests\native_emf94.py "C:\chemin\Navigateur-Vignettes-V94-compile-cloud-non-teste.exe" "C:\nouveau-banc-emf94"

Le test ouvre le vrai executable avec un dossier uniquement synthetique, 6 voies, cache isole froid/chaud. Voir [resultats Windows et limites](V94-WINDOWS.md).

Spécifications utilisées : Microsoft [EMR_EXTCREATEFONTINDIRECTW](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-emf/7e266b6d-32e5-4201-b687-8ec40c24cd73), [EmrText](https://learn.microsoft.com/en-us/openspecs/windows_protocols/ms-emf/dd585d0a-5d7c-4034-963a-1141af836972), [SetEnhMetaFileBits](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/nf-wingdi-setenhmetafilebits), [PlayEnhMetaFile](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/nf-wingdi-playenhmetafile).
