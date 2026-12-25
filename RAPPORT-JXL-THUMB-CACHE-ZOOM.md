# Candidat cache JXL DC et zoom sans réinventaire

Base distante vérifiée en lecture : PR12 ouverte, head
223061bff964208fe29e74fb02d5b1a5b9b1b6a5, base PR11
1ddea390403bf17ff023a39c5e66ab8914b5d217 ; main
b48e8d81a125377128aeeaf75fb2b28782bbff1b. Aucun push/merge.

## Cache persistant des aperçus (distinct, jamais rendu complet)
- Enregistrement .jdc, magic JXDC, version 1, tag diagnostique JXLD.
  En-tête 352 octets : chemin exact, taille source, FILETIME source,
  dimensions source et cible, taille de charge utile, réservé zéro.
  CRC32C SSE4.2 (Haswell) sur en-tête et pixels ; longueur exacte,
  géométrie VarDCT DC bornée, identité source et cible contrôlées avant
  conversion bitmap. CRC = détection de corruption, pas authentification.
- Le badge JXL DC reste visible au hit (route D) ; AC non validée.
  Cache normal .v18 v55 inchangé ; ni lecture ni écriture DC dans ce
  cache. Cache dédié seulement pour extension .jxl ; un conteneur
  déguisé peut encore être décodé mais n'est pas persisté par cette voie.
- Métadonnées effectives size/mtime contrôlées au hit avant/après lecture,
  et avant création/avant publication. Un fichier modifié avec taille
  et mtime délibérément restaurés n'est pas détectable par ce contrat.
  Pas de lecture intégrale source pour vérifier un cache.
- Bail exclusif dans le dossier du cache, pas de suivi de lien
  reparse sur dossier, source ou record ; autre instance se replie sur
  décodage. 128 Mio de budget dédié supplémentaire aux 512 Mio du
  cache normal, réservation atomique avant écriture ; comptabilité
  conservatrice lors d'un remplacement ou d'une suppression (recomptage
  au prochain démarrage). Purge approximative par ordre d'énumération.
  Temp .jdt créé exclusivement, supprimé au démarrage sous bail ;
  publication atomique MoveFileEx après contrôles de génération et
  identité. Un changement juste pendant le rename ne crée qu'un record
  de l'ancienne taille et identité valides, jamais un résultat courant
  erroné. Entrées corrompues supprimées à la lecture, taille invalide
  au démarrage. Anciennes identités évincées par le quota.
- Aucune nouvelle bibliothèque de décodage ; nouveaux appels Win32
  GetFileAttributesExA et MoveFileExA dans KERNEL32.

## Zoom : réutiliser l'inventaire complet
- Même dossier (chemin exact), inventaire terminé, pas de F5/folder
  refresh pending : nouveau job/génération, quiescence de l'ancien
  scan/peinture/workers comme PR12, libération bitmaps et remise à zéro
  des seuls champs mutables. Count, ordre, noms, identités, mtime,
  tailles, sélection conservés. Pas d'appel ScanDir/FindFirstFile
  pour cette demande (le cache effectue ses contrôles fichier).
- Ancre top row = premier index de fichier visible + fraction de row
  précédente. Conversion dans nouvelle grille et clamp UI ;
  sélection index conservé, plusieurs molettes rapides partagent
  l'ancre jusqu'au dernier achèvement. Les notifications partielles
  ou de générations périmées ne restaurent aucune ancienne ancre.
- F5 rafraîchit explicitement le dossier, même si prochaine molette
  arrive avant la fin ; inventaire incomplet ou dossier changé = scan
  normal. Nouveaux fichiers/suppressions détectés au F5 ou navigation,
  pas au simple zoom. En cas de fallback inventaire incomplet,
  sélection/ancre anciennes ne sont pas garanties.
- La quiescence peut attendre un worker en cours ; anciens HBITMAP
  libérés, puis redécodage/relecture au nouveau zoom. Pas de promesse
  d'absence de saccades ou de latence mesurée GUI. Pas de changement
  du décodeur Modular ni du correctif molette PR12.

## Tests réels cloud
- Assemblage NASM complet Win64, objet 1 241 186 octets, avertissements
  historiques d'immédiats et LOCK XCHG. Aucun binaire lié ni exécuté sur PC.
- Véritable DecodeJxlNative, DCCachePack/Validate, DCCacheStartup/Store/
  Load, CacheKey et ThumbJobMatches assemblés x64 via shims Win32 ABI
  POSIX ; fichiers réels et bitmap simulé, pas GDI/Windows réel.
  Sur trois fixtures synthétiques : nouvel open/bail, retour BGRA
  exactement identique, tag JXLD, 600 mutations CRC rejetées,
  1056 troncatures header, identité chemin/taille/mtime/cible, changement
  mtime réel du fichier source fictif, stale store, quota, nettoyage
  temp/nom étranger, CRC32C connu. Aucun accès aux photos de l'utilisateur.
- 10 000 paires d'ancres, critères de réutilisation, conservation exacte
  des octets inventaire, effacement des champs mutables / stale. 100
  passages sur 16 384 entrées : 0,047 ms par reset mémoire dans
  la boucle (moyenne de 100 durées cumulées, sans GDI/attentes).
  Teste les routines NASM, pas un simulateur GUI ni la concurrence Win32.
- Régression molette PR12 : 1010/1010 calculs signés natifs, sites
  d'appel inspectés/assemblés. Wrapper réel JXL : 11 sorties JXLD,
  un refus 1080/256, 22 contrôles de capacité, sample petit identique
  PR11 et 10/10 Modular8 identiques. Aucun fichier privé dans le patch.
- Mesures en processus, 7 appels froids decode / 31 hits cache chaud
  (fichiers POSIX, OS cache chaud, CRC + métadonnées + copie bitmap
  simulée). Ne pas interpréter comme latence disque physique ou
  accélération interface Haswell :

| Fixture | Vignette | Froid NASM ms | Cache chaud local ms | Record octets |
|---|---:|---:|---:|---:|
| Dégradé 4K | 256x144 | 46,221 | 0,018 | 147808 |
| Contraste 4K | 256x144 | 56,986 | 0,019 | 147808 |
| Texte 1080p | 160x90 | 8,609 | 0,008 | 57952 |

## Reproduire et prochain test réel
Tests Linux : test_cache.py avec les trois fixtures déjà synthétisées,
test_zoom.py, test_wheel_linux.py du dossier tests/jxl/dc_cache ;
tests/jxl/thumb_dc/test_fast_policy.py (générateur synthétique si
aucun --fixtures). NASM, cc, Python/numpy, cjxl/ffmpeg.
Pour le futur PC autorisé : EXE de test isolé, même dossier fictif
qu'en PR12, mesurer réouverture (96 BMP + 24 JXL : hits dédiés attendus),
retester corruption d'un .jdc, vérifier badge, molette en cours de
décodage, scroll/ancre/sel avant/après, aucun nouveau scan pour un zoom
après inventaire complet, F5 pendant zoom force scan et rafraîchissement,
navigation simultanée ne reprend jamais l'inventaire d'un autre dossier.
Le banc UI PR12 est historique (il attendait que DC ne soit pas mis en
cache) ; ne pas le présenter comme validation de ce nouveau candidat.

Le correctif SVG distinct n'a pas été intégré. Aucun service GitHub,
PC, cache utilisateur ou binaire installé n'a été modifié.

## Validation Windows 10/11 sur le PC i5-4590 (25 décembre)

Assemblage Win64 NASM sur cloud, 102 blobs ASM/INC identiques au stage Git du clone PC, liaison MSVC locale. EXE standard non lancé (répertoire par défaut privé). Deux applications isolées, mêmes 24 JXL synthétiques, 96 BMP synthétiques et 80 sous-dossiers factices : une PR12, une candidate. Aucune photo personnelle ouverte ou publiée.

Premier lancement : PR12 1485 ms (1125 ms bilan interne), candidat 2266 ms (1969 ms interne), 24 écritures JDC + 96 V18. Première réouverture candidat 313 ms (94 ms interne), 24 hits JDC + 96 V18, zéro échec. Trois réouvertures alternées (caches du système non vidés) :
- PR12 : 1172, 1140, 1172 ms mesurés lancement -> bilan complet ; interne 938, 938, 969 ms.
- candidat : 531, 313, 328 ms ; interne 234, 110, 110 ms.
- médianes de bout en bout 1172 -> 328 ms (3,57x), interne 938 -> 110 ms (8,53x). Premier affichage interne médian 94 -> 16 ms. Ne pas extrapoler à toutes images/disques ou à un cold boot.

Cache réel : 24 fichiers .jdc distincts et 96 .v18 (headers et longueurs validés), réouverture exacte, corruption d'un octet pixel, troncature du header, date source modifiée : 21 hits, 3 nouvelles écritures, 1 corruption détectée ; le temporaire de namespace a été nettoyé, le nom étranger laissé intact.
Quota : 520 faux records de taille maximale (136497920 octets) ramenés au démarrage à 134135456 octets, inférieur à 128 Mio. Fichiers fictifs ensuite supprimés.
Lease Win32 exclusive : temporaire de test intact lorsque le lease était tenu par un autre handle, nettoyage lors du démarrage suivant après libération. Test de fin de décodage sans cache sous forte charge NON concluant : watchdog et cinq dépassements de budget existant (0x5021) ; pas de modification de budget. Mesure initiale froid/chaud avant cette charge.
Routage molette testé via messages Win32 vers autre panneau : scroll grille puis arbre sans mouvement de l'autre. Zoom 160->144 pendant activité : scroll 600->552 px, première vignette 1875 ms ; huit sous-deltas négatifs ->128, scroll 336 px, première vignette 391 ms. Les deux journaux confirment inventaire réutilisé 120, sans scan du dossier. F5 retrouve 121e BMP ajouté puis retiré après fermeture. Sélection conservée par le chemin code et test mémoire, pas contrôlée visuellement ; molette physique non testée. Aucun test de lecture de photos privées.
Pas de modification de jxl.inc / jxl_vardct_native.inc / thumb_job.inc / wheel arithmétique depuis PR12 ; tests natifs privés sample, Modular et 1010 cas molette PR12 restent pertinents mais non répétés sur PC pour cette révision. Tests Linux de la candidate précédemment réussis (voir ci-dessus). Aucun support Modular 10/12 ajouté.

Harnais Windows : tests/ui/test_cache_zoom_windows.py assemble les étapes utilisées ci-dessus. Il faut préparer deux EXE isolés (szDefDir pointant uniquement vers des copies identiques synthétiques, TreeAddDrives remplacé par TreePopulate de ce dossier), pas le binaire standard. Les deux EXE doivent résider dans dossier-test/baseline-ui/navigateur-baseline-ui.exe et dossier-test/cache-ui/navigateur-cache-ui.exe ; dossier-test/ui-fixtures est la copie candidate ; JXL_PR12_FIXTURE est la copie baseline ; JXL_CACHE_ZOOM_TEST_WORKDIR est dossier-test. Cache vierge requis, sortie en cas d'échec. Script de regroupement syntaxiquement vérifié, les sous-tests individuels ont été exécutés avant regroupement. La mesure quota n'inclut ni les fichiers étrangers ni le cache V18 indépendant.
Contrôle additionnel : les 288 fichiers V18 aux tailles 160/144/128 correspondent exactement aux clés FNV des seuls BMP synthétiques (aucune clé JXL DC).
