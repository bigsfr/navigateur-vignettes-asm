# V91 — preuve de peinture finale (candidat cloud, non validé Windows)

> Jalon de travail historique : composants repris dans V94. La validation cumulative ciblee sous Windows est decrite dans [V94-WINDOWS.md](V94-WINDOWS.md). Les chiffres ci-dessous restent des mesures cloud, sauf mention explicite.


Base stable : V90, main **051aa50d074c293e48fc21e8e5fc3a90245d41ad**. L'affichage, les décodeurs, le cache disque, les algorithmes de vignettes et la stratégie de défilement ne sont pas modifiés. Le journal de fin pouvait déclarer une génération simplement parce qu'aucun décodeur n'était actif à cet instant, même avant l'application UI de la nouvelle génération, ou après une peinture commencée trop tôt.

## Correctif ciblé

- `uiScanDoneGen` : seulement après réception du **WM_APP_SCAN_DONE complet** de la génération exacte, RecalcGrid et application de l'ancre de zoom. Aucun marqueur sur notification partielle.
- Snapshot de 64 octets **avant** la boucle de peinture complète, après publication des bornes de fenêtre. Refus si transition scan, inventaire non prêt, UI pas encore alignée, génération/taille obsolète, publication de file impaire, travail actif, bornes invalides, entrée visible non terminale ou bitmap prêt incohérent.
- Dossier ≤ 1024 : compteur total terminé au moins égal au nombre reconnu. Dossier > 1024 : fenêtre publiée terminale seulement ; aucun parcours global, aucun critère global de complétude. Les entrées refusées de la génération courante sont terminales. Les marges de précharge visibles dans la boucle ne sont pas des pixels effectivement affichés.
- Dimensions client revalidées par GetClientRect et snapshot identique **après** réussite du BitBlt complet et des transferts des miniatures (un échec, un placeholder inattendu, un fond non peint empêche la preuve). Si le nombre parcouru est différent des bornes publiées, aucune déclaration. Le journal conserve « peinture finale generation » et indique clairement « fenêtre (marges incluses) » plutôt que « prêtes » pour le dénominateur. Pas de modification des vignettes ou de leur transparence.
- Le filet timer 500 ms vérifie également une finale manquante lorsque les compteurs n'ont pas changé. Il protège `entries` avec `paintActive`, et ne réarme une peinture que si une finale est réellement admissible. Coût usuel après la finale : une comparaison de génération. Aucune attente supplémentaire sur les workers.
- Version du journal/exécutable v91 ; version et format de cache identiques à V90.

## Ce qui a été exécuté dans le cloud

NASM Debian 2.16.03 (SHA du paquet officiel `e5096e91356d643f54d46f3ede1d8d44e45c81a3995fb057c28ec51e3791818f`) ; Linux x86-64, harnais ABI Win64. `python tests/test_finalpaint91.py` :
- **50 267 contrôles**, dont 50 000 cas pseudoaléatoires, refus, changements avant/après, toutes les gardes, pages non lisibles et équilibre paintActive ;
- vérification spéciale : espace virtuel 1 048 576 entrées, seules les 8 dernières sont accessibles ; snapshot et timer acceptent uniquement cette fenêtre valide, sans lire les autres ;
- assertions statiques ordre pré/post, échec BitBlt, unique publication finalPaintGen, UI completion, timer et espace de noms de profilage ;
- assemblage COFF Win64 du harnais. Le module principal V90 et V91 (profilage activé par la source) assemble avec NASM ; les mêmes avertissements historiques sont présents (LOCK XCHG redondants et six immédiats dword dans des sections antérieures, aucun nouvel avertissement de ce correctif).

Lien PE x64 croisé GNU binutils 2.44, **les 115 fonctions importées des 6 DLL système sont strictement identiques à V90**. L'exécutable croisé est fourni comme candidat de compilation statique, pas comme version testée sur Windows ; le build de référence reste `build.bat` NASM+GoLink. Pas d'autre DLL, codec, runtime ou changement du langage.

## SAI : contrôle sans fichier privé

SAI1 (BM32) est **déjà implémenté depuis V53** (`sai1.inc`, chemin `.sai` dédié). V90 ne soumet pas cette extension au filtre ambigu V84 ; le buffer initial de 4 Mio couvre les miniatures 375×281 ou 128×128. Le décodeur existant a passé le banc synthétique (12 cas de base ; 3 tailles représentatives 375×281/128×128 avec chaînes non contiguës, données exactes, 160 fuzz guard), sans lire de document personnel. Aucun nouveau décodeur proposé. SAI1 sans miniature BM32 reste refusé ; composite des calques non pris en charge. La voie SAI1 ne déclare pas de mode alpha sémantique malgré les 4 octets BGRA copiés : ne pas modifier la composition/damier tant que la signification du quatrième octet n'est pas prouvée par un oracle. Un échec réel doit être vérifié par V90 ou V91, cache vierge, raison/detail du journal, pas par l'hypothèse que SAI1 est absent.

## À vérifier avant publication / fusion

**Aucun test Windows, Wine, GDI/PrintWindow ni PC i5-12400F n'a été exécuté pour V91.** Ce n'est pas une mesure de FPS, de pixels ou de performance native. Pas de publication GitHub, pas de fusion ; V90 reste stable et intacte.

- Sur Windows, build GoLink et `python tests/native_finalpaint91.py V91.exe C:/nouveau-dossier-synthetique` (petit inventaire valide+refus, F5 rafale et zoom, 2048+ fichiers et fenêtre bornée ; script fourni, non exécuté dans le cloud).
- Rejouer `tests/native_scroll90.py` et (si autorisé) tests de V87–V90 sur mêmes fixtures générées et même session : comparaison des captures, damier, sélection, scroll, F5/zoom/éviction, caches exacts et mesures de temps de peinture. Contrôler que la nouvelle finale ne précède pas un SCAN_DONE ou l'achèvement de la fenêtre.
- Banc GDI instrumenté : provoquer une seule fois un échec du BitBlt complet, puis restaurer l'appel normal ; aucun log final pour l'échec, nouvelle peinture et retour réel ensuite. Une divergence de pixels ou de performance, une finale manquante persistante ou répétée bloque la fusion.
- Si l'on souhaite vérifier des SAI privés, uniquement copies autorisées, cache séparé, diagnostic agrégé ; aucune image ou donnée privée à publier.
