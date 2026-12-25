# V60 — éviction des vignettes résidentes et réveil des workers

Candidat local (aucune PR, fusion ou action Windows). Base PR17 HEAD 339f5f21c0f482336ceb59ed7f3f7bdff2175549, arbre d567f62174b89c56009ae08e4f35577d5f2d5815 (commit local identique 14acd1e). PR15–17 étaient encore ouvertes lors de la lecture GitHub.

## Éviction

L'ancien timer UI parcourt les entrées de 384 octets dans l'ordre de l'inventaire même lorsque les HBITMAP résidents sont très rares. Nouveau bitmap de résidence **128 Kio fixes** pour 1 048 576 emplacements ; en sautant les mots de bits vides, on ne consulte l'état et ne touche le HBITMAP que pour les résidents possibles. Aucun changement de seuil (2048 objets/256 Mio), d'ordre ascendant, de la seconde passe RAM, de protection visible, ni de politique de capacité. UI reste seule propriétaire du retrait/destruction des HBITMAP prêts ; publication worker sous état3, compteurs, bit atomique, état1 en dernier. Retrait UI : DeleteObject, compteurs, bit effacé atomiquement avant état0. Reset uniquement après quiescence. Publication concurrente tardive peut être visitée au timer suivant, comme avant. Bitmap non hiérarchique : balayage maximal de 128 Kio indépendamment du raster et du volume des entrées.

### Mesures reproductibles
Banc x86-64 cloud, **vraie routine NASM Win64 ABI** avant/après, ABI Win32 simulée (`DeleteObject` vérifie le handle, ne mesure pas GDI). Inventaire complètement touché en mémoire (métadonnées dans chaque entrée), 2048/2049 résidents à la fin, même viewport. Compteurs de candidats instrumentés séparément ; durées **moyenne de 6 appels alternés non instrumentés** par variante ; inclut logique de sélection et retrait simulé mais pas vraie latence GDI, GUI, ni Haswell. Cas :

| Inventaire | Pression nombre (1 éviction) | Pression RAM (1024 évictions) | Deux passes RAM (512 évictions, visible protégé) |
|---:|---:|---:|---:|
| 38 000 | 0,198 → <0,001 ms | 0,203 → 0,039 ms | 0,274 → 0,027 ms |
| 250 000 | 1,409 → 0,001 ms | 1,575 → 0,020 ms | 2,866 → 0,024 ms |
| 1 048 576 | 8,066 → 0,005 ms | 7,621 → 0,029 ms | 14,970 → 0,026 ms |

À 1 M : candidats (hors protégés) 1 046 528 → 1, 1 047 552 → 1024, 2 092 032 → 512. Identité/ordre des évictions, compte d'objets, octets restants et protection visible égaux dans les 12 scénarios ; aucun balayage sans pression. Deux répétitions antérieures même ordre et grandeur, mais machine cloud variable. La deuxième passe peut toujours laisser une pression RAM si le visible protégé lui-même exige plus que la limite ; ce comportement est inchangé. Pas de multiplicateur « vitesse application » extrapolé.

4 producteurs × 20 000 tentatives concurrentes + éviction/republication : vérification des handles fictifs, bits et compteurs exacts, aucune double destruction. Test aux limites des mots 0/63/64 et dernier index 1M-1, reset et quiescence. Banc historique publication/retrait 200 000 tours exacts avec nouveau bit.

## Workers

Quatre événements Win32 auto-reset indépendants, créés une fois, handles conservés jusqu'à ExitProcess (pas de fermeture pendant une attente). Publication du nouveau ticket pair puis signal à chacun ; signal conserve son état si le worker n'est pas encore entré en attente. Génération invalidée au changement dossier/zoom/F5 et fermeture, puis signal à tous. Timeout de 250 ms pour les bilans/fin de scan et secours si signal échoue. Si CreateEventA a échoué ou WaitForSingleObject retourne WAIT_FAILED, ancien Sleep(5) conservé pour ce worker (pas de spin). APIs Win32 déjà utilisées ; pas de nouvelle DLL/version OS requise.

Banc POSIX auto-reset simulé, NASM exact claim/publish/wait et 4 threads. 1 s idle, 24 publications après attente : 787 polls → 20 attentes ; CPU processus 12,614 → 1,549 ms sur cette seconde ; première revendication médiane 1,332 → 0,035 ms, p95 3,618 → 0,093 ms ; drainage de 100 claims médiane 1,386 → 0,133 ms. Variabilité scheduler importante, ni Win32 ni i5 : ce ne sont pas des gains de scroll GUI confirmés. Signal posé avant attente, réveil de quatre slots, fallback absence handle et WAIT_FAILED validés. Tests de queue CAS injectée (scroll avant CAS), bornes, quatre consommateurs, absence de doublons et génération remplacée passent.

## Régressions

- Inventaire (19k synthétiques, liens/longueur/Unicode refus explicite, alloc/annulation), progressif et vraie entrée PNG.
- Cache historique .v18 et JDC : identité/source/taille/mtime, CRC, troncatures, quota, réouverture et stale ; file async 8 slots et quatre producteurs, saturation sans perte du rendu. Buffers 20 000 appels et injections alloc/free.
- Zoom 10 000 ancres ; dernière entrée 1M ; molette 1010/1010.
- PNG `DecodeViaDecoder + MakeThumb` : 12 comparaisons exactes, tailles 64–256, metadata et génération ; JXL DC 11 vignettes + 22 contrôles capacités, refus grid au-delà, Modular **8 bits** 10/10 inchangé ; SVG budget/contours/implicit-explicit ; WebP 4096 gardes/tails, 12 nouvelles et 47 historiques exactes, 19 classifications inchangées.
- Ancien harnais `tests/ui_cache/check.py` non exécutable aussi sur V59 (extraction de trois includes sans chemin) ; non déclaré réussi. Les tests de cache dédiés ci-dessus passent.
- Assemblage NASM Win64 réussi sur cloud ; avertissements déjà présents dans les zones V59. Aucun nouveau code décodeur ; aucune perte de qualité supplémentaire. Aucun test GUI Windows du V60, pas de mesure GDI/scroll de bout en bout, pas d'évaluation atlas GDI en l'absence de mesure justifiant sa complexité. Prochaine étape sur autorisation : test Windows isolé avec vrais objets GDI, mesures sous pression, veille/réveil et scroll/zoom/ fermeture avant PR.

Les logs et le banc reproduisent les mesures sans fichier privé. `python tests/resident_wake/check.py [baseline-main.asm ou révision Git]`. Sur checkout du commit candidat le défaut est HEAD^.
