# V78 — bilan du candidat cloud

V78 est un descendant du candidat V77 exact (ade5dbcb11a36cc1a20b247f311c8addc3f88285, arbre 7316f52fb296c170b3863cedb649aa3dd2d7c507). L'archive V77 lue depuis la Library est certifiée par SHA-256 f5c62a3937ecf8633b2c76bc5454ea802a0fc276ee9fa052ef0fea475c5fe252 et manifeste complet. Aucun PC, aucune publication ni fusion GitHub. Application NASM x64 exclusivement ; les autres langages sont réservés aux tests.

## Couverture
501 extensions uniques, et non 501 décodeurs. Cache normal rendu 61, JXDC inchangé. APF MAIN 320, ORA/KRA composite PNG ZIP STORED (archive au plus 64 Mio), FF/AAI/AVS/MTV, OTB mono, DCX première page PCX, INFO GlowIcons, KTX/KTX2 mipmaps non comprimés. [Formats et limites](FORMATS-IMAGES.md).

## Vérification
- 5 APF exacts et 150 mutations, refus de blocs inconnus et MULTIPAL ; Apple II 25 rasters source exacts et 20 bornes de taille via oracle mathématique indépendant. RECOIL externe indisponible après redémarrage ; aucune nouvelle affirmation de résultat externe pour ces lots.
- ORA/KRA 2 composites exacts vs Pillow, 12 refus ; 6 couples froid/chaud route/alpha/damier exacts ; 3-calques ORA exact et archivée >64 Mio rejetée (raison 6, buffer inchangé).
- Commodore 12 couples exacts après correction du test : oracle indépendant nearest centre-aligné et agrandissement entier (l'ancienne comparaison PNG bilinéaire était inadaptée), BGRA source exact, entrées malformées et capacités. Pas de tolérance ajoutée, pas de modification runtime.
- Atari CE1/TG1/COKE 3 couples exacts ; VN 138 couples route/alpha/damier exacts et 320 appels concurrents 4/6/8/10/12 voies ; fax 5 couples exacts, SGX 6 couples et six rasters source exacts ; photo 8 couples (TIFF exact, EXR <=1, DNG JPEG <=5 niveaux vs références).
- FF/AAI/AVS/MTV 20 rasters BGRA source exacts, ImageMagick indépendant (AAI RGB seul car alpha effacé par oracle), 240 mutations, 20 capacités, 20 budgets, 100 refus. 20 couples froid/chaud exacts.
- OTB/DCX 10 rasters ImageMagick exacts, 200 mutations, 73 refus, 10 capacités, 10 couples froid/chaud exacts.
- GlowIcons 128 rasters source exacts + guards et 6 couples route/alpha/damier ; amigainfo externe indisponible après reprise, ses tests avaient réussi dans le lot séparé.
- KTX mips : 32 cas raw et capacités exacts, 56 couples et 71 invalides gardés. Catalogue : 7 couples exacts aux pixels source et damier ; le contrôle initial de voie d'inventaire FF 'N' a été corrigé pour vérifier la vraie voie 'U', sans modifier le runtime.
- 88 contrôles de sécurité et 104 extensions interdites au double-clic. .scr toujours bloqué. Cache asynchrone, ledger, remplacement atomique, CRC, quota et JXDC mire 1080 passés. La première invocation JXDC sans argument a été relancée avec la vraie mire et le render 61.
- 37 images synthétiques multi-formats à froid/chaud pour chacune des 4/6/12 voies, toutes identiques à la référence séquentielle (222 vignettes vérifiées), RSS harnais environ 38.6 Mio ; capacités cumulées des buffers à froid 84/126/252 Mio. Ce n'est pas un benchmark matériel Windows. Aucun test GUI Windows physique.

Les archives de composants précédentes conservent leurs oracles externes ; les logs de ce lot distinguent les reprises hors ligne. Une couverture universelle des fichiers répertoriés n'est pas annoncée.
