# V65 — cache asynchrone borné
Base V64 fusionnée : 7d8d457d0a297975d4998a881205ddd26bc8604f, PR22. Candidat non publié.

## Contrat
128 snapshots indépendants, 270784 octets chacun (33,055 Mio réservés, pages touchées à la demande), contre 8 auparavant. États atomiques libre/remplissage/prêt/writer-owned ; le producteur ne bloque jamais sur le disque et ne prend pas de verrou pour un slot déjà occupé. Le writer unique tourne à priorité normale (auparavant la plus basse) ; les quatre décodeurs restent en dessous de la normale. Saturation : perte de persistance seulement, jamais du HBITMAP ou du résultat. Fermeture bornée : snapshots non traités abandonnés, aucune attente infinie. Pas de garantie de conserver chaque vignette en présence d'un disque lent ou d'une fermeture immédiate.

Cache normal .v18 avec clé et CRC1 existants (RENDER_VERSION 55), JXDC distinct et limite 128 Mio. Écriture normale en CREATE_NEW dans le fichier réservé 0000000000000000.nct, vérification de la source et de la génération avant MoveFileExA(REPLACE_EXISTING). Ancienne entrée valide préservée si écriture courte, mouvement échoué ou génération périmée. Quota normal 512 Mio par réservation conservatrice (y compris les remplacements, peut être surestimé jusqu'au redémarrage). Le fichier temporaire n'est jamais lu comme cache ; nettoyage au démarrage exclusivement sous le bail commun jxdc.lock et pour un fichier non reparse/non répertoire. Une seconde instance V65 sans bail peut lire le cache normal mais écrit ni ne purge ; le cache DC est désactivé dans celle-ci. Une ancienne version ne connaît pas ce bail commun.

## Tests
Banc des slots (NASM, 4 producteurs rapides, écrivain simulé), limites de capacité, ownership, 1000 corruptions CRC et génération changée : aucun snapshot accepté perdu ou altéré. Banc des caches sous substituts Win32 POSIX : normal et JXDC, réouverture, court write, failed rename, contenu divergent stale, nettoyage orphelin, quotas, refus sans bail, CRC normal et mutations/troncatures JXDC. Le banc de concurrence simule une I/O lente et n'est pas une mesure Windows. Voir journaux joints pour les mesures natives et les limites.

## Mesures natives Windows (i5-4590, SSD C:)

Banc réel DecodeThumb et writer Win64, 4 workers, 2 000 BMP 64×48 synthétiques uniques par chemin/couleur, cible 160. Chaque mode dans un processus neuf, cache applicatif vide pour le mode écriture; cache OS non vidé. SHA-256 des pixels des 2 000 sorties identique dans les six modes, 2 000 décodages réussis par mode.

| Mode | V64 (s) | V65 (s) | Charge système V64 / V65 |
|---|---:|---:|---:|
| Sans cache | 11,234 | 8,014 | 65,8 / 47,1 % |
| Cache initial | 7,956 | 9,311 | 64,1 / 76,0 % |
| Réouverture | 13,258 | 12,712 | 77,1 / 76,0 % |

Les deux versions ont écrit 2 000/2 000 et relu 2 000/2 000 dans ce scénario. Pas de gain de débit démontré à charge moyenne. Pour ces très petits BMP, le cache plus volumineux peut être plus lent que le décodage. Pas de ratio général de vitesse. Les mesures de premier résultat et 25 premiers résultats sont journalisées, distinctes de la peinture réelle.

Banc rafale déterministe : 120 décodages réels avant disponibilité du writer (indisponibilité simulée, aucune suspension de thread), puis writer Windows réel. V64 8/120 persistés et 112 abandons ; V65 120/120 persistés et 0 abandon. Réouverture réelle : 8/120 versus 120/120 hits, pixels et HBITMAP GDI identiques. Pic WS 17,17→23,24 Mio, commit 34,43→65,34 Mio. 128 est la puissance de deux minimale couvrant la rafale observée ; 64 ne peut pas conserver 120 snapshots.

Interface Win32 sur bureau isolé, 120 fichiers synthétiques mixtes, test depuis lancement jusqu'à ce que tous soient prêts et la zone visible peinte, 20 alternances rapides de défilement, zoom puis fermeture/réouverture. Même test, une exécution par version ; forte charge non contrôlée.

| Indicateur | V64 | V65 |
|---|---:|---:|
| Abandons à ouverture initiale | 100 | 0 |
| Hits à réouverture | 20 / 120 | 120 / 120 |
| Ouverture / tous prêts et visibles peints | 7,841 s | 7,647 s |
| Réouverture | 8,023 s | 6,480 s |
| Dernier écran peint après défilement | 62,314 ms | 33,329 ms |
| Zoom 144, tous prêts et visibles peints | 1,228 s | 1,203 s |
| WS ouverture initiale | 27,50 Mio | 58,37 Mio |
| Pic WS ouverture initiale | 107,75 Mio | 130,64 Mio |
| WS réouverture | 30,82 Mio | 21,44 Mio |

120/120 vignettes, handles GDI et bits résidents conformes, fermeture réussie, aucune régression observée du zoom/défilement. Les abandons évités et hits gagnés sont des faits mesurés ; les durées font l'objet d'une seule exécution et ne sont pas un benchmark statistique. Le coût mémoire supplémentaire à froid est réel (environ 31 Mio de WS dans ce test), en échange d'une persistance intégrale de la rafale. À réouverture, aucun buffer de décodage dans V65 (cache complet). Aucun autre disque ou dossier personnel utilisé.
