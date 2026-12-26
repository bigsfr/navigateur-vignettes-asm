# Atari ST : formats compressés

Le navigateur produit une vignette fixe, sans bibliothèque externe. Les palettes tournantes de Tiny sont affichées à leur état initial. Aucune animation n’est jouée.

| Famille | Noms acceptés | Variantes |
|---|---|---|
| Tiny Stuff | TNY, TN1, TN2, TN3, TN4, TN5, TN6 | 320×200 (16 couleurs), 640×200 (4), 640×400 (mono) ; flux à mots littéraux ou répétés, courts ou longs ; quatre colonnes entrelacées. TN4 à TN6 exigent un en-tête avec rotation. TNY accepte les six types. |
| STAD | PAC | Signature pM85 horizontale ou pM86 verticale ; 640×400 monochrome ; les autres PAC gardent le parcours existant. |
| Dali compressé | LPK, MPK, HPK | Trois résolutions ; tables de comptes en octets et de données en mots longs ; en-têtes décimaux LF ou CRLF, 0 représente 256 répétitions. |
| CrackArt compressé | CA1, CA2, CA3 | Trois résolutions ; littéraux, échappement doublé, répétitions courtes/longues, sauts delta, remplissage uniforme et arrêt explicite ; les formes non compressées restent inchangées. |

Le décodeur refuse les dépassements, les troncatures, les tailles incompatibles, les suffixes à données superflues et les extensions Tiny numérotées en conflit avec le mode. Il ne tente pas de deviner Dali sans extension. Des fichiers non standard avec du bourrage final peuvent être refusés. Les variantes sans corpus réel ne sont pas déclarées universelles. La vue 640×200 a ses dimensions natives, indépendamment du rapport d’affichage de l’Atari ST.

## Vérification

Depuis la racine du dépôt, avec NASM, GCC, GNU ld, Python :
- `ATARI_FIXTURES=/tmp/at76-fixtures python3 tests/test_atari76_packed.py`. 17 images synthétiques, oracle BGRA calculé par coordonnées et plans, comparaison de tous les pixels ; 170 mutations sous pages de garde, 102 troncatures et 34 tests de capacité de travail ; relecture exacte du cache après passage par le vrai DecodeThumb. En environnement Linux : harnais des appels Win32, pas de test graphique Windows.
- Facultatif : `python3 tests/compare_atari76_recoil.py /chemin/recoil2png /tmp/at76-fixtures` (Pillow). RECOIL 7.0.1 indépendant, paquet Debian x86-64 officiel (SHA-256 c5d41fde79e9143167fa95719575fd8e1e8be4d15d97887a3dc26e10c4fcd141, licence MIT). 17/17 images RGB identiques ; seules les lignes doublées de présentation sont normalisées, après vérification des deux lignes. Aucune dépendance RECOIL dans l’application.
- `python3 tests/test_atari73_raw.py` pour les anciens formats bruts et leurs vignettes.

Sources techniques : [David Baggett, ST Picture Formats](https://groups.google.com/g/comp.sys.atari.st.tech/c/HC6aFQbxWYU), [zView – STAD](https://github.com/th-otto/zview/tree/master/zview/plugins/stad), [zView – Dali](https://github.com/th-otto/zview/tree/master/zview/plugins/dali), [zView – CrackArt](https://github.com/th-otto/zview/tree/master/zview/plugins/crackart) et [formats RECOIL](https://recoil.sourceforge.net/formats.html). Code NASM écrit pour ce projet ; aucune source tierce intégrée ni image commerciale redistribuée.
