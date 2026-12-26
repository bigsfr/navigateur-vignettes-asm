# SVG : ce que la V84 affiche

Un .svg est du XML dont la racine est un élément svg. La seule extension ne suffit pas. Si la racine ou le DOCTYPE est HTML, le navigateur ne cherche pas un dessin SVG enfoui dans la page : il refuse le fichier. Cela vaut aussi pour un fichier de 78 592 octets. La taille n'est pas le critère.

## Encodages

Les SVG en UTF-8 passent par le parcours habituel. Les SVG en UTF-16LE et UTF-16BE sont acceptés avec marque d'ordre des octets (BOM). La conversion native contrôle les paires de surrogates, les caractères XML et les longueurs avant chaque écriture. Si la déclaration XML précise son encodage, elle doit correspondre au BOM (UTF-16 générique est accepté). La déclaration UTF-16 est bornée à 512 octets après conversion. Les entrées et les documents convertis sont limités à 16 Mio. Le conteneur SVGZ conserve ses propres limites, plus petites. Aucun fichier temporaire n'est créé par le décodeur.

## Feuilles de style internes

Exemple : `<style>.eau{fill:#389ad1;fill-opacity:.6}</style><rect class="eau" width="32" height="24"/>`. Le bord et l'intérieur non peints restent transparents. Le damier n'est composé que pour l'affichage.

- Feuille directement dans svg ou dans ses defs, en texte ou CDATA. Plusieurs classes par élément, sélecteurs séparés par des virgules et plusieurs feuilles sont possibles. Les noms de classe distinguent majuscules et minuscules.
- Priorités : attribut de présentation, puis classes dans l'ordre des règles, puis style en ligne.
- Propriétés en minuscules : fill, stroke, opacity, fill-opacity, stroke-opacity, stroke-width, fill-rule, clip-rule, stop-color, stop-opacity, stroke-linecap, stroke-linejoin. Couleurs simples nommées et hexadécimales, valeurs numériques sans unités selon la propriété. Ce n'est pas un moteur CSS général.
- Maximum : 16 feuilles ; 64 Kio par feuille ; 128 couples sélecteur/déclaration après expansion ; 8 sélecteurs par groupe ; 63 octets par sélecteur de classe ; 512 octets de liste de classes par élément.
- Une feuille avec @import, url(), !important, sélecteurs complexes, propriété inconnue ou valeurs hors sous-ensemble n'est pas rendue approximativement : le fichier est refusé avec détail 9. Aucun script exécuté, aucun accès réseau ni chargement de feuille externe. Les filtres et peintures SVG sortant du sous-ensemble précédent restent non gérés.

## Lire le journal

| Raison | Détail | Premier diagnostic | Signification |
|---|---|---|---|
| 3 | 2 | 1 | Aucune balise racine trouvée |
| 3 | 2 | 2 | Racine autre que SVG ou espace de noms incompatible |
| 3 | 2 | 3 | Dimensions de la racine invalides |
| 3 | 1 | 4 | Encodage UTF-16 invalide ou conflit avec le BOM |
| 3 | 2 | 5 | Racine HTML, DOCTYPE HTML ou racine SVG explicitement XHTML |
| 7 | 5 / 6 / 9 | 0 | Peinture / effet / CSS non pris en charge |

## Vérifier

Sur Linux : NASM x64, GCC, Python 3, NumPy et librsvg/cairo. Seuls les tests utilisent ces bibliothèques. Depuis la racine des sources :

```sh
python3 tests/svg/test_svg.py
python3 tests/svg/test_v84_static_svg.py --entry
```

Le deuxième test vérifie les pixels par rapport à librsvg, le refus des faux SVG et UTF-16 mal formés, les limites des tampons et la chaîne DecodeThumb → stockage → lecture du cache → damier. Les tests utilisent uniquement des fichiers synthétiques. Le harnais remplace les appels système Windows : il ne constitue pas un essai du bureau Windows ou du GPU physique.
