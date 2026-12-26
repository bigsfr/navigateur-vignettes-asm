# Candidat V74 pour Core i5-12400F
Application Windows x64, NASM uniquement. Le code de test Python/C et l’éditeur de liens ne font pas partie du programme. Base V73 b5b90e6ece1af5638c1f4b45d76dda6f51189332 ; formats, qualité visuelle, version des caches et politique de quota conservés.
- Cible : 6 cœurs performants, 12 processeurs logiques. Le 12400F n’a pas de cœur efficace ni de GPU intégré. Les noyaux existants AVX2/FMA3/BMI restent utilisables. Contrôle au démarrage : extensions, état XMM/YMM activé par Windows ; FMA3, F16C et MOVBE désormais vérifiés. Aucune hypothèse AVX-512, aucune affinité forcée.
- La carte mère H610 et la RAM DDR4 ne nécessitent pas de nouvel encodage d’instructions. Les pixels restent calculés par le CPU et affichés via GDI ; le programme n’est pas devenu un moteur CUDA pour la RTX.
- 4 décodeurs par défaut. Régler la variable de processus VIGNETTES_WORKERS à 4, 6, 8, 10 ou 12, plafonnée aux processeurs logiques disponibles. Valeur absente ou incorrecte : 4. À 12, un décodeur par processeur logique est possible, sans retirer le temps CPU des autres tâches ; l’interface garde sa priorité. Concurrent ne veut pas dire plus rapide.
- Jusqu’à 12 buffers, budgets, minuteurs et emplacements de décodeur actifs. Événements et surveillance couvrent les 12 ; 16 emplacements statiques bornent les index binaires. Buffers variables alloués à la demande : plus de voies peut accroître fortement la mémoire, surtout sur de grosses images. Quotas des caches indépendants ; aucune garantie de temps réel. Calcul d’index de cache et assemblage sur NASM pur.
- Pour essayer, définir VIGNETTES_START vers un dossier synthétique existant et VIGNETTES_WORKERS vers le nombre de voies souhaité, puis lancer l’exécutable. Chaque profil a été testé sur une copie neuve, puis avec son cache applicatif. Le cache système Windows n’a pas été vidé.
- Pour compiler sous Windows : build.bat avec NASM et GoLink ; voir [instructions de compilation](COMPILER-ET-TESTER.md).

## Résultats Windows (Core i5-12400F)
# V74 : validation sur i5-12400F, Windows 10 19045

300 fichiers synthetiques : 100 JPEG, 100 PNG, 100 BMP, 1280x720 ou 1920x1080 ; vignettes 160 px. 3 repetitions dans un ordre variable, cache application neuf puis reouverture apres 3 s. Pas de purge du cache Windows. Tous les 30 parcours : 300 images, zero placeholder, aucun plantage. Les 15 caches finaux contenant 300 fichiers .v18 ont des noms et des SHA-256 identiques au cache de reference 4 voies (4500 fichiers verifies).

| Voies | Froid median (ms; min-max) | Chaud median (ms; min-max) | Cache hits chaud min-max | Premiere vignette (ms) | Pic WS froid (Mio) | Memoire privee froide (Mio) | CPU froid (ms y compris drainage) |
|---:|---:|---:|---:|---:|---:|---:|---:|
| 4 | 547 (531-547) | 390 (375-391) | 300-300 | 15-31 | 49.3 | 95.8 | 2609 |
| 6 | 406 (390-421) | 250 (250-282) | 300-300 | 15-32 | 57.8 | 136.1 | 2859 |
| 8 | 422 (313-516) | 234 (219-266) | 292-300 | 16-16 | 69.6 | 176.1 | 3062 |
| 10 | 312 (281-344) | 234 (203-281) | 268-292 | 15-31 | 82.6 | 216.2 | 3094 |
| 12 | 281 (281-282) | 219 (219-235) | 250-269 | 15-16 | 96.4 | 256.3 | 2891 |

Recommandation : Le profil recommandé sur ce PC est 12 voies. Il ne modifie pas le profil 4 par defaut dans le binaire (compatible avec les autres architectures AVX2). Choisir 6 voies sur un dossier de grandes images si la memoire ou la reactivite est plus importante. Les caches chauds 10/12 voies peuvent encore manquer des fichiers, en raison de la file asynchrone bornee ; comparaison non equivalente a 100% de hits. Les metriques de peinture finales signalaient 20/25 visibles pretes ; pas de validation visuelle complete de toute la grille ni de test manuel de molette. Aucun fichier personnel analyse. Aucun GPU calcule les pixels. Aucune affirmation universelle de vitesse.
