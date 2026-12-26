# V83 — candidat cloud, base V82 fusionnée

Base vérifiée : main `10331c684bdd7bc132746fab7dd065d5982b9295`, paquet V82 SHA256 `85813373e7e77e219793f181323ec0d15209c88995c82cafbd093cc1bddccdf8`. 514 extensions uniques indexées (pas 514 décodeurs), cache normal 66 pour les deux nouveaux décodeurs, cache JXDC inchangé. Runtime toujours NASM x64, AVX2 requis comme V82, six DLL système exclusivement.

## Gains mesurés dans le cloud (Linux EPYC)

| Format | V82 | V83 | Débit relatif |
|---|---:|---:|---:|
| TIFF LZW 1920×1080 → 160 | 80,776 ms | 62,370 ms | 1,295× |
| WebP VP8 lossy, même taille | 177,356 ms | 154,763 ms | 1,146× |
| WebP VP8L sans perte, même taille | 29,130 ms | 27,232 ms | 1,070× |
| BC7 mode 6, noyau par bloc | 287,91 ns | 99,24 ns | 2,90× |
| BC7 mélange uniforme 8 modes | 328,89 ns | 282,57 ns | 1,16× |

WebP/TIFF : temps CPU médian de huit paires alternées, cache applicatif vide, pages du système chaudes. 21 cas (six troncatures), 36 fichiers cache strictement identiques, 72 résultats froid/chaud. BC7 : deux séries, mode 6 2,50–2,90× ; mélange 1,08–1,16× ; mode 5 témoin stable. 5 392 blocs exacts contre Pillow ; neuf paires de pages protégées. Noyaux seulement, pas une accélération universelle du navigateur ni une mesure du Core i5 Windows. [WebP/TIFF](WEBP-TIFF-LZW-V83.md) · [BC7](BC7-V83.md).

## Nouveaux formats

[MSX2 SC6 et KaGuYa AP](RETRO-VN-V83.md) : 12 rasters synthétiques BGRA exacts et 60 refus non valides. 12 paires de vignettes/cache exactes. Pas de fichier de jeu commercial testé ; aucune extraction de jeux.

## Validation après intégration

- Programme complet assemblé NASM 2.16.03 et lié GNU ld 2.44 en PE32+ Windows GUI x64 ; ASLR, NX, HIGH_ENTROPY_VA. 6 DLL système : kernel32, user32, gdi32, shell32, comctl32, ole32. SHA256 EXE : `cf79f08c9856b280fd45ac6ab56d5155268a6d4c79e21f7f2eeb40b8e2692bd4`.
- 88 contrôles de sécurité réussis ; 104 extensions interdites au double-clic, `.scr` exclu. 514 suffixes distincts.
- 5 392 blocs BC7 exacts contre Pillow et préfixe réservé refusé, revalidés sur sources intégrées. SC6 4 + 20 refus, CGW 8 + 40 refus, revalidés sans tolérer un arrêt anormal du harnais.
- Test mixte DecodeThumb/CacheStore, 70 images synthétiques (dont les 12 nouveaux fichiers SC6/CGW et les variantes optimisées), 4, 6, 12 voies ; 420 résultats froid/chaud exacts, cache hits tous vérifiés. Harnais ABI Win64 sous Linux, pas la GUI Windows. `NO_EXTERNAL_AMIGAINFO=1 NO_EXTERNAL_RECOIL=1 python3 tests/bench83/mixed_v83.py` (génération des fixtures, pas d'oracle externe pour ce banc mixte).

**Pas encore testé sur le PC ni fusionné sur GitHub.** Les temps de ce banc mixte ne servent pas de comparaison V82/V83 et ne valident pas le rendu GDI réel. Les échecs AVIF/SVG et le dépassement de budget WebP observés dans un journal utilisateur V82 constituent un lot de diagnostic séparé, non résolu par les seules optimisations de cette version. Aucun journal, nom de fichier privé ou image personnelle n'est inclus.
