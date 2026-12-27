# V89 – ouverture des dossiers sans bloquer la grille

[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Historique](HISTORIQUE-VERSIONS.md)

Avant : la notification TreeView `TVN_ITEMEXPANDING` énumérait les sous-dossiers avec FindFirst/FindNext et insérait tous les nœuds sur le thread interface. La V89 énumère en arrière-plan, par lots de 128 nœuds, et l'interface reste seule propriétaire du TreeView. Quatre énumérations simultanées maximum, huit lots publiés maximum. La taille du chemin reste bornée. Aucun changement de décodeur ni de version du cache normal (68).

Le numéro de requête est attaché au nœud : le repli, la nouvelle ouverture ou la destruction d'un nœud invalide les anciens résultats. Un numéro différent est rejeté même si Windows réutilise la poignée. Le thread d'énumération ne lit pas la mémoire du TreeView. Le numéro annulé est communiqué par un emplacement de worker sans pointeur vers la fenêtre : un ancien worker cesse de produire après l'appel système courant. L'interface suspend le redessin uniquement pendant l'insertion d'un lot, puis le réactive ; elle ne le suspend pas pendant l'attente de disque. Un message transmet l'indice d'un lot, pas une adresse. Si une insertion échoue ou une énumération est interrompue en erreur, le nœud présente une indication de reprise ; le compteur journalisé est celui des nœuds réellement insérés. Un dossier vide se termine normalement.

Limites : une opération FindFirst/FindNext bloquée dans Windows n'est pas interrompue de force ; les quatre workers bornent les ressources, replier/rouvrir permet de réessayer lorsque la capacité revient. En cas d'échec exceptionnel de publication, le nœud peut rester en chargement jusqu'à ce qu'on le replie. Supprimer des enfants déjà présents reste une opération UI. Aucun résultat de performance USB physique n'est annoncé.

## Banc simulé (Linux x64 / ABI Win64)

Délai forcé FindFirst 65 ms ; neuf scénarios : normal, repli, remplacement, réutilisation handle, plafond workers, échec de publication, échec d'insertion, dossier vide, erreur d'accès. Aucun objet alloué restant ; huit lots maximum. Le délai simulé n'est pas une mesure de disque USB réel.

## Validation native Windows 11 / Core i5-12400F

V88 contre V89 R3, même SSD SATA, 2 000 répertoires synthétiques. Cinq paires alternées dans chaque série, sans accéder à un dossier personnel ni à un autre lecteur.

| Mesure (médiane) | V88 synchrone | V89 asynchrone |
|---|---:|---:|
| Série 1 : retour message d'ouverture | 120,546 ms | 0,448 ms |
| Série 1 : tous les enfants insérés (journal) | 125,958 ms | 112,051 ms |
| Série 2 : retour message d'ouverture | 129,438 ms | 0,482 ms |
| Série 2 : tous les enfants insérés (journal) | 137,115 ms | 135,248 ms |

Les dix paires montrent une disponibilité initiale de l'interface nettement meilleure. La durée totale varie (7/10 paires gagnantes) ; ce n'est pas une accélération du disque. Pendant l'énumération, les sondes WM_NULL ont un p95 médian de 11,2–11,4 ms et un maximum observé de 28,85 ms. Les résultats des 2 000 noms sont vérifiés dans le vrai TreeView à chaque essai, sélection et expansion d'un sous-dossier incluses.

Visuellement V88 faisait défiler automatiquement le parent vers le haut lors d'une expansion synchrone ; pendant l'ajout progressif V89 garde la position existante. Avec le même premier nœud visible, le vrai PrintWindow du TreeView est pixel-identique 5/5. Réouverture clavier après ajout d'un nouveau sous-dossier, annulation/repli, remplacement et fermeture avant la fin passent. Une réouverture d'un arbre déjà rempli doit supprimer les enfants présents : retour 375 → 156 ms dans un essai, durée complète incluant vérification des noms ~503 → 507 ms. La réouverture n'est donc pas instantanée.

Le premier prototype à 32 enfants par message rendait la liste complète environ six fois plus lente malgré un bon retour initial ; il est écarté au profit des lots de 128 avec redessin groupé. Aucun résultat de performance USB physique n'est annoncé. La latitude du disque/du système d'exploitation reste une limite.

Banc simulé R3 répété trois fois : 1 279 insertions, 8 lots maximum et zéro allocation restante. Les 88 contrôles de garde double-clic sont inchangés.

Régressions natives : 14/14 paires GIF/PNG en cache v68, 28/28 hits chauds après remplacement du v67 ; 38/38 valides IAF/GIF/ICNS à froid/chaud et 19 paires exactes ; 8 régions de damier ICNS/PNG PrintWindow à chaque phase ; récursive/rafale F5, quatre F5 successifs + zoom et 168 résultats WebP froid/chaud bit-identiques entre V88/V89. Pas de nouveau gain de décodage revendiqué.

Binaire testé SHA-256 `fc7b415a15396b7da9ee056353d6955e86308808eb2f07473b0a2ee1545a8c2c`, NASM Win64 et six DLL système. Pas de changement du cache normal v68.

Reproduire avec `python tests/native_tree89.py V88.exe V89.exe C:/nouveau/test --allow-subst`. Le test crée une lettre SUBST libre et temporaire vers son dossier synthétique exclusivement, vérifie la cible et la retire même en cas d'échec. Ne sélectionne ni ne déplie aucun autre lecteur. Les autres bancs se trouvent dans [V87](V87-INTEGRATION.md) et [V88](V88-GIF.md).
