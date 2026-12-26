# Inventaire : distinguer une image d'un document homonyme

Le navigateur vérifie plus que le suffixe pour les extensions qui apparaissent souvent sur des fichiers non graphiques. Cette vérification agit dès l'énumération du dossier, **avant** l'ajout d'une entrée à la grille et avant le décodage. Aucun fichier utilisateur n'est modifié. Une signature convenable permet de tenter le décodage : elle ne garantit pas que toute l'image est lisible.

| Extension | Politique |
|---|---|
| RST, MAT, PDB, PS, RAW | Conserver les candidats qui présentent un en-tête d'image reconnu par le chemin de décodage générique. Écarter par exemple reStructuredText, les symboles de développement PDB, les données MATLAB, l'audio brut et le PostScript sans aperçu TIFF reconnaissable. Un EPS binaire avec une plage TIFF plausible est conservé. Un BMP à en-tête valide est confié à la route BMP native. Il ne s'agit pas de nouveaux décodeurs IDRISI, MATLAB, Palm, PostScript ou de capteurs RAW. |
| SVG | Retirer seulement un début de racine HTML ou un DOCTYPE HTML explicite, sans tenir compte de la casse. Ne pas chercher du HTML dans le contenu : un SVG peut légitimement contenir foreignObject. Garder les XML, BOM UTF-16, commentaires, préfixes incomplets et textes ambigus. Leur maintien dans la grille n'est pas une garantie de décodage. |
| TEX, MAP, RDC | Préserver les images reconnues et les cas indéterminés. Retirer seulement des motifs documentaires ciblés de LaTeX, de source map JSON version 3 et du sidecar IDRISI. Une simple accolade JSON ou l'absence de signature ne suffit pas à exclure le fichier. |
| Autres | Politique antérieure. Le parcours ne lit pas le contenu pour effectuer ce tri. Les fichiers SCR exécutables ne sont pas ajoutés. |

### Coût et limites

- Aucune association de suffixe supprimée. Aucune exécution par l'interpréteur ou le shell. Aucune écriture de cache pour les décisions, y compris les refus. Chaque sélection de dossier ou F5 réévalue les mêmes règles.
- Pour chaque candidat ambigu suffisamment long, au plus **32 octets** lus. Pas d'ouverture pour les autres extensions. L'ouverture est en lecture partagée et ne suit pas le dernier composant reparse. Un changement de taille/date détecté sur le handle réel ou une lecture impossible/incomplète garde le fichier comme indéterminé. Les points reparse ne sont pas parcourus ; on évite l'hydratation des fichiers hors ligne détectables. Un fichier extrêmement court et sans décodeur applicable peut être exclu directement d'après la taille annoncée.
- La taille et la dernière écriture sont revérifiées sur le même handle avant une exclusion fondée sur le contenu. La lecture ne constitue pas un instantané atomique de l'arborescence. Un préfixe contrefait ou un changement ultérieur reste possible ; le décodeur garde la responsabilité de la validation complète.
- Les compteurs de scan distinguent les exclusions et les incertitudes. Le journal n'a pas besoin de contenir les chemins concernés.
- Le coût dépend du nombre d'**ouvertures** et non seulement du nombre d'octets. Il peut être sensible pour une collection de SVG sur disque mécanique ou réseau, même si les PNG/JPEG ordinaires ne sont pas ouverts par ce filtre. Les chiffres ci-dessous mesurent uniquement l'inventaire, pas le décodage ni le temps réel sur Windows.

### Reproduire

Depuis la racine des sources, avec Python 3, Pillow, NASM, un compilateur C x64 et nm sur Linux :

    python3 tests/inventory_gate84/test_scan_gate84.py
    python3 tests/inventory_gate84/test_scan_gate84.py --bench --baseline /chemin/vers/sources-V83

Le banc appelle le vrai ScanDir puis le vrai DecodeThumb en ABI Windows x64, avec une couche de test des API fichier/bitmap. Il ne lance pas l'application graphique, n'accède à aucun dossier personnel et ne vérifie pas les performances sur un disque Windows. Il exerce l'inventaire plat/récursif, les résultats couleur, les cas en bord de page mémoire, les fichiers hors ligne, l'accès refusé, les changements pendant la lecture et les objets de redirection. Le second mode alterne les deux exécutables de banc, sur trois lots de 12 000 fichiers. La première mesure de chaque groupe de sept est écartée. La source portable GoLink utilise KERNEL32 déjà présent ; les éditions de liens par fichier .def doivent y déclarer GetFileInformationByHandle.

### Résultats cloud du 26 décembre 2026

Mesure comparative de la version complète de ce filtre, lots synthétiques en mémoire, 48 sous-dossiers chacun ; 12 mesures retenues par lot et version. L'OS du banc remplace l'API Windows. Les temps peuvent varier avec la charge. La différence sur les extensions ordinaires n'établit pas une accélération.

| 12 000 noms | V83 (ms) | V84 (ms) | Ouvertures du filtre | Bilan |
|---|---:|---:|---:|---|
| JPEG/PNG | 21,6 | 16,0 | 0 | 12 000 conservés |
| Mélange (PNG, SVG, reStructuredText) | 14,7 | 17,9 | 1 680 | 1 200 documents retirés ; 51 360 octets lus |
| SVG | 17,8 | 40,5 | 12 000 | 12 000 conservés ; 324 000 octets lus |

Scénario fonctionnel : 79 fichiers vus, 31 entrées finales, 45 exclusions motivées, 8 indéterminés conservés ; 2 objets de redirection ignorés. Les compteurs ne se somment pas : les indéterminés sont inclus dans les entrées finales et les fichiers sans suffixe pris en charge ne sont pas des exclusions du filtre. Les 13 fichiers préfixés ok- passent par le décodeur réel ; comparaison de chaque pixel RGB aux valeurs attendues (y compris les deux couleurs d'une texture et d'un EPS à aperçu TIFF). Les régressions d'inventaire plat jusqu'à 19 008, d'inventaire récursif à 19 009, d'annulation et d'affichage progressif ont passé dans le harnais existant.
