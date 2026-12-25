# V61 — profilage ciblé et PNG streaming exact

Candidat cloud, aucun test Windows réel de V61, aucune PR ni modification du PC. Base main GitHub vérifiée en lecture : 7f21c5fac9d7393d48422284c5d01bd49b1e9907 ; arbre exact ed5739158b2dd10c380a421938d9f1d87023b6d3 (commit local V60 ab480b3). Toujours NASM x64 Haswell, sans bibliothèque externe dans le runtime.

## PNG : mémoire brute réduite sans changer un pixel

V60 réduisait déjà la conversion BGRA des PNG vignettes, mais gardait l'intégralité des scanlines DEFLATE. V61 garde un tampon de données **filtrées** de 128 KiB + 1 KiB de garde de jeton, les derniers 32 KiB pour les backreferences DEFLATE, et deux lignes défiltrées. Il réutilise le même parseur DEFLATE et les mêmes filtres SIMD (fonction commune, pas de réimplémentation approximative), puis le même bilinéaire arrondi que V60. Aucune conversion de raster source ; alpha, palette, 8/16 bits et gris conservés selon la politique historique du bilinéaire. Le flux continue jusqu'au nombre exact d'octets attendu : pas de vignette « réussie » sur une ligne tardive invalide. Les tolérances historiques aux PNG dont l'intégralité du brut est présente mais dont la fin est tronquée restent inchangées ; pas de nouvelle promesse de validation CRC/Adler stricte. Les IDAT fragmentés et leurs CRC valides sont couverts par les tests.

Chemin réservé aux PNG strictement réduits, non-Adam7, source >128 px et limites V60, **seulement si brut + tables auraient fait croître le buffer de travail initial de 16 Mio**. Les PNG 1080p RGBA8 et les petits/détaillés PNG restent contigus pour éviter l'overhead inutile ; Adam7, embedded SVG/ICO/MNG, alias et autres décodeurs inchangés. Le seuil forcé 4 Mio n'existe que dans le banc de tests pour couvrir toutes les variantes et lignes très larges. Le bitmap/cache historique reste identique ; pas de nouvelle version du cache.

### Mesures cloud, comparaison V60 sélectif → V61 (CPU processus, médiane 3 appels dans deux exécutables NASM distincts, pas de temps UI ni Haswell)

| PNG RGBA | Travail requis V60 | V61 | CPU lisse | CPU détaillé |
|---|---:|---:|---:|---:|
| 1920×1080 | 8 361 016 o | 8 361 016 o (contigu) | 2,683→2,561 ms | 25,002→27,946 ms |
| 3840×2160 | 33 245 296 o | 228 354 o | 6,744→6,519 ms | 91,754→97,595 ms |
| 4096² | 67 178 496 o | 230 402 o | 12,512→10,430 ms | 193,624→197,657 ms |

Pas de gain CPU universel ; mesures variables, la voie streaming est principalement une réduction de mémoire. En 1080p détaillé, le seuil initial 4 Mio provoquait une régression CPU répétée sans baisse de capacité réellement allouée par worker : d'où conservation du contigu sous 16 Mio. En 4K/4096², requête de travail divisée par ~146/~292. Vraie entrée NASM `DecodeViaDecoder + MakeThumb` : 32→16 Mio et 65→16 Mio alloués par worker (buffer initial conservé), BGRA 4 Mio identique. Un worker qui a déjà grossi pour un autre format ne libère pas son high-water allocation. Le débit réel sous contention et le RSS Windows restent à mesurer.

### Contrôles
- 135 comparaisons exactes avec V60 en seuil test-only : 15 combinaisons type/profondeur, filtres 0–4, DEFLATE stored/fixed/dynamic, IDAT fragmentés, capacités exactes gardées. 6 scènes de production (1080p, 4K, 4096², lisse/détail) exactes.
- Lignes 20 000×64 RGBA8 et 65 535×9 RGBA16 traversant plusieurs compactages, exactes en seuil test-only, motif à longue distance LZ77. Dernière ligne filtre invalide : refus. 60 mutations/troncatures gardées : 26 récupérations pixel-exactes, 34 refus identiques. 12 comparaisons réelle entrée PNG, 64/128/192/256, metadata/génération/retry exacts.
- PNG historique plein : 95 pixel-exacts, 1 cas sémantique tRNS déjà connu, 0 échec/96. Cache async, publications 200k, file CAS, résidence/éviction, zoom 10k, molette 1010 et SVG budget passent.

## Profilage optionnel

Sur Windows, à activer uniquement le temps d'un diagnostic :
```powershell
$env:NAV_PROFILE='1'; & "C:\chemin\navigateur-vignettes.exe"
```
Fermer la fenêtre ou changer de dossier/zoom pour obtenir le bilan de génération après quiescence. Supprimer la variable pour la suite : `Remove-Item Env:NAV_PROFILE`. Pas d'option globale persistante ; désactivé par défaut. Les lignes `profile ...` sont agrégées, sans noms de fichiers (le journal historique continue à pouvoir contenir des chemins).

- 12 classes d'extensions fréquentes (PNG, JPEG, WebP, JXL, SVG, GIF, BMP, TIFF, AVIF, ICO, JP2, autres), distinguées cache hit/miss ; nb tentatives/échecs, moyennes et histogramme QPC de temps total de la demande, bornes supérieures p50/p95 (bins logarithmiques, 0 = overflow ≥1 048 576 µs), pas de quantile exact.
- Lecture/ouverture/alloc fichier, lookup cache (inclut bitmap sur hit), resize/copie, GDI création sur miss, enqueue cache asynchrone, decode+dispatch résiduel. Ce dernier inclut setup/réessaies, défiltrage et resize intégré aux décodeurs (PNG streaming, JXL DC, DCT JPEG). Service du writer séparé, moyenne des tentatives session, non confondu avec enqueue. Pas de faux temps de disque lorsque hit de cache OS.
- Peinture moyenne et coût moyen par cellule SelectObject/BitBlt/StretchBlt/restauration, compteur viewport et échantillons premier/complet, moyenne/max entre publication des bornes et peinture effective. Les vues non complétées ne produisent pas de timestamp complet, comptes exposés. Le débit historique par génération et premier affichage restent dans ligne `perf`.
- Snapshot de RAM/GDI : working set, pic, private commit via K32GetProcessMemoryInfo si disponible, GDI objects GetGuiResources, caps work/pix/file, arena et cache RAM comptable. Pas de DLL tierce ni nouvel import statique K32 (résolution dynamique). Pas de pic exact de chaque buffer par phase.
- Job local par worker (4 slots), agrégats atomiques, reset seulement après quiescence. 40 000 commits concurrents exacts et cas connus de quantiles/format/viewport/reset. Si fermeture avec workers bloqués, pas de snapshot final incohérent.

Banc complet NASM `DecodeThumb` avec API Win32 simulées POSIX, vrais fichiers synthétiques sur le cloud, fausses bitmaps vérifiées : 19 fixtures (PNG/JPEG/WebP/JXL/SVG/GIF/BMP), froid puis 19 hits dont 1 JDC, même digest pour les 6 exécutions profilage ON/OFF. Cache applicatif froid/chaud, OS pas vidé. Tests agrégats et temps phase mesurés. Les coûts GDI dans ce banc sont des copies mémoire simulées, pas Windows. Profile ON augmente le coût d'instrumentation et n'est pas recommandé pour l'usage normal. Le benchmark mixte montre que certains formats coûteux sont dominés par le décodage, mais ne permet pas une conclusion sur l'I/O, GDI ni le PC de Jérôme. Les 3 paires CPU OFF/ON finales : médiane processus 282,904→299,092 ms froid (5,7 % de plus mesurés), 1,452→1,495 ms chaud (3,0 % de plus mesurés), avec écritures de cache synchrones dans le banc, pas d'extrapolation au PC. L'instrumentation détaillée restera OFF hors diagnostic.

## Atlas GDI : décision après mesure, pas de changement runtime

Le navigateur garde des HBITMAP individuels, le vrai coût select/blit/restauration est maintenant mesurable via profilage. On ne peut pas trancher en shims Linux. Le banc autonome `tests/profile/bench_gdi_atlas_windows.py` produit uniquement des DIB synthétiques, compare les pixels, le nombre de SelectObject, les objets GDI et le coût complet de 25/64 tuiles 1:1 pour accès contigu ou aléatoire (512 résidents par défaut, 2048 possible). Aucun test réel Windows effectué ici ; script syntaxiquement vérifié. Atlas non implanté. Il faudra mesurer aussi allocation/page padding, zoom, invalidation, transparence, éviction et synchronisation UI avant de retenir cette architecture.

Tous les tests cloud n'utilisent que des fixtures synthétiques. Aucun fichier privé dans le patch ni l'archive.
