# Vignettes visual novel : périmètre et tests
Les extensions n’indiquent pas à elles seules la prise en charge : voir [la matrice des variantes](FORMATS-IMAGES.md). L’application utilise uniquement les décodeurs NASM. Aucun fichier voisin n’est consulté.

- TLG6 : oracle de test indépendant KiriKiri, dépôt [krkrz_tools](https://github.com/wamsoft/krkrz_tools/tree/f0231dd967b3732237056a45a83942e53d40b4d6/libs/tlg), révision f0231dd967b3732237056a45a83942e53d40b4d6. Les pixels et les fichiers de test ont été produits par notre programme à partir de motifs synthétiques. Le C++ sert **uniquement aux tests** ; aucun objet de référence n’est lié au binaire Windows.
- Les tables de seuils et les matrices de corrélation sont les paramètres du flux TLG6. [Notice de référence](KIRIKIRI-NOTICE.txt).
- Le test de bout en bout utilise le fichier de référence inclus : 160×160 BGRA où B=G=R=A=x XOR y. L’encodeur écrit en mode alpha avec wrapper SDS. Le test vérifie les pixels avant le damier d’affichage, la mise en cache et la relecture.
- G00 type 2 : première région non vide d’un conteneur mono ou multi-région, un ou plusieurs rectangles BGRA (ordre de copie, fond transparent). WIPF et HG3 : aperçu de la première image d’un conteneur valide, pas de lecteur animé et pas d’assemblage de plusieurs images. Les autres trames ne sont pas décompressées.
- DRG/GGD/DGD : certaines éditions partagent le même flux d’image DRS standard. Aucun contenu chiffré n’est décodé. GAL : un seul calque visible avec alpha séparé facultatif ; aucun décodeur de blocs mélangés.

## Reproduire les essais TLG6

Construire le générateur à partir de la révision indiquée du projet de référence, puis lancer les tests depuis la racine du navigateur (NASM, C/C++, Python sur Linux) :

```sh
R=/chemin/vers/krkrz_tools/libs/tlg
g++ -std=c++17 -O2 -I"$R/include" tests/vn/tlg6_fixture.cpp "$R"/src/*.cpp -o /tmp/krt-tlg6-fixture
KRT_TLG_FIXTURE=/tmp/krt-tlg6-fixture python3 tests/vn/test_tlg6.py
python3 tests/vn/test_entry.py
```

Le générateur officiel encode puis relit chaque fichier. Son décodage doit déjà correspondre à l’entrée BGRA avant le contrôle du décodeur NASM. Les autres suites sont tests/vn/test_drs.py, test_gal.py, test_hg.py, test_wip.py et test_g00.py. Les tests de garde exécutent les décodeurs sur pages protégées ; ils ne constituent pas une preuve de couverture de toutes les éditions de jeux.
