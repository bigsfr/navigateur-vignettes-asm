# V68 — File de cache adaptative et mesure du premier affichage

Candidat cloud non publié. Base source V67 d361d36 arbre ae6b0efe, identique au main consolidé par PR #23 (288acbe704146c189003587fb0c9159dcf298d92). Aucune nouvelle bibliothèque dans l'EXE ; NASM x64 Haswell.

## File d'écriture

Les 128 slots restent disponibles. Au lieu d'une BSS fixe de 33,05 Mio, chaque slot a une petite entrée de 448 octets et un tampon de pixels à la demande : taille pixels + 352 octets pour le header JXDC, arrondie à 4096. Jamais plus de 266240 octets par slot (32,5 Mio de pixels pour la file pleine au zoom maximal, plus 56 Kio de métadonnées). Allocation/growth sous propriété exclusive du slot ; panne d'allocation = abandon cache (la vignette reste publiée). Aucun délai disque imposé au décodeur. Le writer continue à vérifier génération, source et CRC ; JXDC reçoit la capacité réelle. Après 20 timeouts consécutifs de 100 ms, le writer tente de libérer les slots libres 8–127 uniquement avec CAS, ne touche jamais aux snapshots prêts/actifs. Huit slots restent chauds et réutilisables. Shutdown borné et libération du processus inchangés.

Le cache normal 512 Mio (format 57) et JXDC 128 Mio restent séparés et inchangés. Aucun changement de pixels, et aucun cache ancien invalidé par V68.

## Mesures cloud (pas des mesures de l'interface Windows)

Banc de 2000 entrées synthétiques distinctes : 250 PNG, JPEG, WebP lossless, GIF, BMP, ICO, SVG et JXL VarDCT DC. Cible 160 fixe, véritables DecodeThumb et écritures de snapshots de cache (drain déterministe par lots 128, pas de GUI ni de concurrence disque spécifique Windows). Dossiers temporaires distincts froid applicatif/chaud, aucune purge cache OS. Même source, mêmes fichiers, mêmes géométries, exactement le même digest de pixels dans 6 passes (V67 froid/chaud, V68 froid/chaud, V68 profil actif froid/chaud). 2000/2000 hits à chaud : 1750 normaux et 250 JDC. 131640000 octets normaux + 14488000 octets JDC, sous leurs quotas. Aucun drop dans ce banc à lots bornés.

| Mesure d'un passage | V67 | V68 |
|---|---:|---:|
| Première image préparée, application froide (pas peinture) | 0,891 ms | 0,303 ms |
| 2000 images froides, wall | 3501,849 ms | 3228,171 ms |
| 2000 images chaudes, wall | 301,395 ms | 181,001 ms |
| Premier bitmap chaud | 0,031 ms | 0,035 ms |
| Tampons pixels : fixe maximal / adaptatif pendant lot | 33,05 Mio de BSS réservée | 9,125 Mio alloués |
| Adaptatif après trim | non applicable | 0,570 Mio alloués |

Une seule comparaison séquentielle des versions ; la réouverture ne sollicite pas le writer et son gain apparent ne peut pas être attribué à V68. Temps de la première image préparée et débit cloud indicatifs, cache OS/charge non contrôlés ; pas de revendication d'accélération globale ni de réduction de délai peint réelle. Le bénéfice démontré est la mémoire de file adaptative et les pixels/cache exacts. Ces valeurs sont cap total alloué ou BSS, pas mesure de working set RSS Windows.

Cas maximum 128 × 256² : 34 078 720 octets alloués puis 2 129 920 après trim (16× moins). Banc 4 producteurs × 2000 snapshots à tailles variées contre writer ralenti (100 µs simulés), vérification de chaque snapshot accepté ; saturation volontaire importante (V67 324 acceptés/7676 drops, V68 306/7694, non comparable en performance absolue), stale séparés, trims concurrents sans corruption, échec alloc forcé et réouverture. Temps hot 256² sans I/O V67 2,326 µs/V68 2,270 µs, une mesure comparable sans gain général. Cache JDC/normal : CRC, identité, troncatures, quota, atomicité, stale et cleanup vérifiés.

## Premier vrai pixel et phases

Profilage optionnel NAV_PROFILE=1 : premier pixel compté seulement si SelectObject et transfert réel BitBlt/StretchBlt réussissent, intersection image avec client/région invalide, puis succès du BitBlt final. Ne regarde pas seulement HBITMAP ou firstThumbMs de publication. Les logs distinguent demande (dossier/F5 ou zoom), premier vrai pixel, première peinture complète couvrant le viewport (0 = non observé), temps scan acquisition/quiescence, reset et inventaire. Scroll sans scan conserve statistiques de viewport séparées. La réinitialisation de la génération ne détruit pas la date de la demande. Le test profile connu prouve le filtrage des générations, premier/incomplet/complet et reset ; mesure GDI réelle, scroll et temps de reset/scan Windows restent à faire (aucun gain de latence affirmé).

Assemblage Win64 COFF final réussi, avertissements historiques immédiats signés inchangés. Pas de nouveau test Windows/EXE V68, PR, fusion ou installation. Tests synthétiques et aucune photo privée.

Reproduction : `python tests/v68/mixed.py /chemin/source-V67 /chemin/fixture-synthétique-VarDCT-DC.jxl`; `python tests/performance/test_cache_async.py`; `python tests/jxl/dc_cache/test_cache.py fixture.jxl`. NASM, cc, Python/Pillow pour le banc. Pour profilage UI sur PC, lancer uniquement un binaire de test isolé sur dossier/cache synthétiques; ne pas mesurer les photos personnelles.
