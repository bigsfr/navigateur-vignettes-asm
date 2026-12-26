# V72 — Candidat mémoire adaptative et comptage du cache

Base V71 **9d9d16e843aa09c798139c33060ff2b6c7b84b9d** (G00/WIPF) ;
réintégration de V68 sur cet arbre : **91a48a65a99f94dda3fb259b9b3dec03cfad214e**.
Pas de modification de la voie JPEG XL ni de ses budgets. Ce candidat local
n'est ni publié, ni lié/testé sur Windows. Le README restructuré demeure
un chantier documentaire indépendant.

## Mémoire et profilage

File d'écriture asynchrone de 128 slots, capacité payload ajustée par page.
Les huit premiers restent chauds ; les slots libres surnuméraires sont
libérés après 20 attentes de 100 ms. Aucun blocage de l'affichage, abandon
borné en cas de saturation. Mesures du banc synthétique 4 producteurs :
128 snapshots de 256x256, 34 078 720 octets avant trim, 2 129 920 après
(16x) ; 289 snapshots concurrents exacts, 7711 abandons bornés sous stress
volontaire, 127 obsolètes éliminés. Cette rafale n'est pas un taux
d'abandon représentatif d'un dossier réel.

L'instrumentation optionnelle NAV_PROFILE=1 mesure le premier vrai
BitBlt et la fin du viewport avec génération et taille figées. Test des
agrégats/quantiles et remise à zéro, pas mesure de peinture native Win32.

Banc cloud, vrais DecodeThumb, cache et file via shims POSIX, 2000 images
artificielles de huit formats (PNG, JPEG, WebP, GIF, BMP, ICO, SVG, JXL DC).
Même empreinte de pixels 775008c46d12ffb0 sur six passes, 1750 hits
ordinaires/250 DC au chaud, mêmes octets sur disque. Un seul appariement :

| | V71 | V72 | V72 profil ON |
|---|---:|---:|---:|
| Préparation premier bitmap, froid (pas peinture) | 0,524 ms | 0,321 ms | 0,741 ms |
| 2000, froid | 3602,724 ms | 3722,112 ms | 3706,535 ms |
| 2000, chaud | 195,263 ms | 196,408 ms | 200,982 ms |
| Payloads après utilisation/trim | fixe 128 x 270336 | 9 568 256 → 598 016 o | idem |

Pas de gain de débit démontré ici et pas de prétention à une mesure Haswell.
Gain mesuré : mémoire de payload libérée, non RSS total du logiciel.

## Remplacements du cache normal au plafond (correctif séparé)

L'ancien calcul additionnait tout le nouveau fichier même lorsque la
destination de même clé était remplacée. La migration de version pouvait
saturer artificiellement le compteur à disque inchangé. Le ledger de
taille comptabilisée par clé ajoute 1 Mio de table statique, sans changement
du format cache .v18/57, des pixels, du CRC ni de JXDC.

Sous bail d'écrivain commun, la taille enregistrée à l'inventaire ou
après une écriture réussie est utilisée seulement si la destination
existe, est ordinaire, non-répertoire/non-reparse, et sa taille correspond.
Après écriture du fichier temporaire, revérification des métadonnées
de création, modification et taille ; en cas d'incertitude aucune
soustraction. Le delta signé nouveau-ancien est appliqué seulement
après MoveFileExA réussi. Le plafond de 512 Mio concerne les enregistrements
commis ; le fichier temporaire réservé peut ajouter au plus un record
(262176 octets), sans relâcher les contrôles d'écriture. Une modification
externe hors bail simultanée à la dernière vérification/rename ne peut
pas être exclue absolument ; un calcul exact sur fichiers étrangers
n'est pas prétendu. Après divergence connue, facture entière conservatrice,
recomptage au prochain démarrage. Aucun accès aux originaux.

Banc réel NASM avec shims Win32 POSIX : cache v56 créé artificiellement,
CRC valide, refus version puis recomptage par PruneCache, remplacement v57
au plafond exact, rétrécissement/agrandissement et refus de croissance,
unknown index, taille divergente, reparse, échec rename/écriture courte,
changement de destination pendant écriture, génération périmée, reprise
de bail, corruption CRC et troncature. Le record existant reste inchangé
en cas de refus. JXL DC 160x90 : 200 mutations CRC et 352 troncatures,
contrôles identité/mtime/taille/cible et quota, relecture exacte. Médianes
cloud 11,991 ms décodage /0,009 ms cache (non PC).

Ancien test historique tests/ui_cache/check.py : extraction ASM échoue sur
les includes jxl_dc_cache_io.inc/cache_async.inc/thumb_job.inc, à l'identique
sur V71 et V72 ; le test PruneCache intégré ci-dessus exécute la vraie
routine et le véritable index. 88 contrôles de sécurité réussis.
Une validation Windows ciblée du ledger (fichiers synthétiques uniquement)
et du vrai paint/cache sous charge reste nécessaire avant publication.
