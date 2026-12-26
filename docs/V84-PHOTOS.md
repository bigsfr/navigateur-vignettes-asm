# V84 : vignettes WebP de 2 048 px et diagnostic des échecs JPEG

## Effet visible
Quatre WebP synthétiques 2 048 × 2 048 jusque-là refusés produisent une vignette. Le rendu conserve les 256 niveaux possibles de transparence et les compose au-dessus du damier. Les images déjà acceptées dans ce banc conservent leurs pixels. Cette extension **n’est pas** une promesse de lire n’importe quel WebP : le budget, le délai et les limites mémoire restent en place, et les alpha hors du sous-ensemble supporté peuvent encore donner un aperçu dégradé (détail 35).

Un échec de création du bitmap après un JPEG décodé ne doit pas être pris pour un problème de flux JPEG. Ce correctif n'ajoute pas un décodeur JPEG ni de nouvelles variantes.

## 1. WebP VP8 : un débit de travail proportionné
Le coût fixe V83 par macrobloc était de 20 480 unités (modes + reconstruction) ; deux passages ajoutent 4 096 unités par rangée et par passage. 2 048² = 128 × 128 macroblocs, soit déjà 336 592 896 unités, même pour une couleur unie. Cette facturation excédait d’office le budget commun de 300 millions.

V84 conserve des charges par rangée pour les contrôles périodiques et par bloc pour le travail incompressible (1 024 pour modes, 12 800 pour reconstruction). En plus, une réserve de min(32 × octets VP8, 6 656 × nombre de macroblocs) représente la complexité du flux. Elle est prise après dimensionnement des buffers. Le plafond de facturation VP8 par bloc reste 20 480 ; les métadonnées ICC/EXIF et le chunk alpha ne gonflent pas artificiellement la réserve VP8. Surcoûts du parseur et éventuel budget de l’alpha comptés séparément. Délai absolu de 10 milliards de cycles TSC, budget commun de 300 millions et plafonds d’allocation inchangés. Le délai n’est pas un SLA en secondes.

## 2. Transparence ALPH : réutiliser la bonne mémoire
Dans un VP8X avec alpha compressé, le décodeur imbriqué VP8L se contentait du reste de l’espace de travail VP8. Un exemple valide manquait d’espace sans avoir atteint le plafond ; sa couleur était conservée, son alpha devenait intégralement opaque. Après le dernier filtre et la conversion YUV→BGRA, Y/U/V, modes et probabilités ne sont plus lus. Le tampon BGRA final est dans une allocation distincte. V84 réutilise donc tout le tampon de travail existant pour l’alpha : conteneur temporaire borné, sortie du décodeur enfant alignée, puis espace de travail enfant. Une demande de place supplémentaire remonte au gestionnaire borné ; un budget épuisé refuse l’image au lieu d’enlever sa transparence. Les unités consommées par l’enfant sont débitées sur le même fichier. Aucun nouveau tampon persistant ni lecteur externe.

L’oracle compare d’abord chaque pixel alpha au décodage libwebp indépendant, puis la vignette réellement présentée au GDI au résultat d'un redimensionnement et damier indépendants. Les calculs YUV peuvent diverger en arrondi sur quelques composantes RGB ; les valeurs alpha sources sont, elles, exactes. Les profils ICC synthétiques servent à tester l’enveloppe ; ce test ne valide pas une transformation de gestion de couleurs.

## 3. Windows GDI et JPEG
Le chemin commun obtenait `GetDC(NULL)` mais appelait `ReleaseDC(hdc,NULL)`. V84 utilise `ReleaseDC(NULL,hdc)` sur le chemin normal **et** en cas d’échec de CreateCompatibleBitmap. `SetDIBits` doit avoir chargé la totalité des lignes avant de retourner ou mettre en cache le bitmap. Une copie partielle est refusée et son bitmap détruit. Le code de raison reste 5 pour une génération de vignette impossible. Détails : 1 entrée/échelle invalide ; 2 dimensions/buffer de présentation ; 3 GetDC ; 4 CreateCompatibleBitmap ; 5 SetDIBits. Pour les étapes GDI, diag0 est la hauteur demandée, diag1 le nombre de lignes retournées (0 en amont du transfert). Un ancien détail de décodeur JPEG n’est donc plus présenté comme cause GDI.

Le banc simule quatre DC disponibles, **sans prétendre que ce soit la limite Windows**. Résultat après seize passages sur un JPEG déjà décodable : V83 réussit quatre fois, puis reproduit raison 5, détail 3221424149, diag0 longueur du JPEG et diag1 217. V84 réussit seize fois avec seize restitutions correctes. L'injection d’une panne GetDC, création bitmap, transfert nul, transfert incomplet produit le détail correspondant et ne laisse aucun bitmap en vie. Un JPEG qui passe seul ne prouve ni n'exclut un problème de ressources sur un scan long.

## Validation et limites
Les 16 fichiers sont synthétiques : cinq JPEG 720×1280 (baseline, progressif, codage optimisé, 4:2:2 et 4:4:4), des WebP VP8/VP8L, petits ou grands, deux VP8X avec alpha compressé non uniforme entre ICC et EXIF, quatre filtres ALPH bruts, et un exemple 3072² qui doit rester refusé. Le témoin ressemblant le plus au gabarit signalé est un vrai WebP produit avec libwebp, sans octets factices ajoutés pour atteindre la taille. Vignettes vérifiées à 64, 160 et 256 px ; sept passages alternés par version à 160 px avec répertoire de cache neuf ; la lecture chaude suit immédiatement le stockage.

Les courtes entrées et fichiers partiels sont refusés ; des sorties et espaces de travail insuffisants demandent une nouvelle allocation bornée ; un délai expiré, un budget insuffisant et un budget épuisé dans l’alpha sont tous refusés avec détail 33. Deux tests de bits réservés ALPH donnent le même BGRA. Le banc historique PNG valide ses chemins direct et complet sur trois tailles de sources et quatre tailles de vignette. Voir les mesures jointes dans [les résultats agrégés](bench84-results/photo/verified.json). Les temps de refus V83 ne représentent pas des décodages réussis ; il n’en découle aucun facteur d’accélération global.

Tests sous Linux x86-64 sur **les routines NASM de production**, appelées selon l’ABI Win64. Seules les primitives système et le GDI sont simulés. Le programme Windows n’intègre ni Python, ni Pillow, ni code C de test. L’attribution d’un échec particulier sur une vraie session GDI reste séparée de la reproduction synthétique ; le lot cloud ne contient et n’a lu aucune image d’origine.

### Mesure du candidat isolé (cloud)

Sept passages alternés par version, médiane en millisecondes, 160 px.

|Entrée synthétique|V83 froid|V84 froid|V84 cache chaud|
|---|---:|---:|---:|
|baseline.jpg|2.85|3.33|0.022|
|flat2048.webp|51.01 (refus)|220.98|0.046|
|photo2048.webp|129.93 (refus)|524.19|0.043|
|extended2048.webp|131.38 (refus)|622.36|0.070|
|replica2048.webp|133.90 (refus)|541.47|0.068|
|cap3072.webp|43.16 (refus)|90.21 (refus)|—|

V83 : 11/16 acceptés ; V84 : 15/16  avec un refus prévu au plafond. La sortie de chacun des onze fichiers acceptés par V83 est identique dans ce banc. Sur dix WebP  17 668 508 valeurs alpha sources sont identiques à libwebp  dont 8 388 608 sur les deux VP8X 2 048² à alpha compressé non uniforme.
