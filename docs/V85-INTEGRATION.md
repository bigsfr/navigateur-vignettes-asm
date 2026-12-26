# V85 : inventaire, WebP et variantes de fichiers

[Accueil](../README.md) · [Formats](FORMATS-IMAGES.md) · [Historique](HISTORIQUE-VERSIONS.md)

## Changements visibles

- Les dossiers remplis de SVG sont listés plus vite sur le SSD testé. Les extensions ordinaires (par exemple JPEG et PNG) n’entraînent toujours **aucune lecture de contenu à l’inventaire**. Pour les noms ambigus, les huit premières entrées restent immédiates ; les suites suivantes sont regroupées par lots de 64 au plus. À partir de huit éléments, le scanner et trois tâches Windows au maximum examinent les préfixes. La publication reste séquentielle dans l’ordre du parcours. Les contrôles d’identité du fichier, les exclusions, la gestion des liens et la vérification à chaque F5 sont conservés. Une erreur de lecture n’est pas assimilée à un document. Il n’y a pas de cache de classification.
- WebP VP8 intra : le calcul des 16 pixels d’un bloc 4 × 4 (prédiction, addition du résidu signé et saturation) exploite AVX2. Seuls quatre octets sont écrits par ligne. Le WebP sans perte (VP8L) n’est pas modifié.
- AVIF : l’identification accepte aussi une boîte `ftyp` à taille étendue sur 64 bits, avec marque AVIF principale ou compatible. Le décodeur AV1 et ses limites ne changent pas. Une marque seule ne garantit pas une vignette.
- JPEG XL Modular : si une séquence `jxlp` ordonnée contient un seul fragment non vide, le décodeur utilise directement ses octets. Les séquences réellement fragmentées sont toujours réassemblées. Les limites de 64 fragments non vides et la politique d’aperçu DC restent inchangées. Ce n’est pas un nouveau décodeur VarDCT.
- MSX2 SCREEN 6 : en plus du BSAVE validé, un fichier autonome **.sc6** peut contenir un dump VRAM d’exactement 24 576, 27 136, 30 368 ou 32 768 octets (512 × 192 ou 512 × 212, 2 bits/pixel, palette embarquée selon la taille). Sans en-tête, il n’existe pas de signature probante ; ceci n’est pas une détection générale. Pas de nouveau suffixe.

## Mesures comparables, Windows 10 x64

Core i5-12400F, 6 cœurs/12 threads, 32 Gio. Comparaison sur la même machine entre V84 et V85, 6 passages par version et par cas, ordre alterné, 4 voies de décodage. Corpus synthétiques ; cache applicatif neuf à chaque ouverture et cache du système **non purgé**. Aucun résultat de disque mécanique ou réseau, ni d’OS réellement froid.

| Cas | V84 médiane | V85 médiane | Mesure |
|---|---:|---:|---|
| 6 000 JPEG/PNG ordinaires | 5,591 ms | 4,399 ms | Inventaire |
| 6 000 noms mixtes, 5 400 reconnus | 69,209 ms | 66,519 ms | Inventaire |
| 6 000 SVG | 410,981 ms | 275,538 ms | Inventaire (−33 %) |
| VP8 1920 × 1080, 4 copies synthétiques | 146,373 ms | 139,217 ms | Décodage + aiguillage par vignette (−4,9 %) |

Le temps VP8 a baissé dans 5 paires sur 6. Les résultats dépendent du contenu et de la charge ; ils ne décrivent pas la vitesse de tous les dossiers. Données brutes : [inventaire](bench85-results/inventory.csv), [WebP](bench85-results/vp8.csv), [banc multiformat](bench85-results/windows.csv).

## Vérification

- **Sortie AVX2** : 16 777 216 combinaisons (tous les octets prédits × tous les résidus signés 16 bits) identiques à un calcul indépendant en 32 bits. 2 336 blocs à pas/alignements variés : mêmes pixels, octets de remplissage intacts. 32 WebP synthétiques (dimensions impaires et qualités différentes) : mêmes vignettes qu’en V84 ; comparaison également sur les 4 images 1080p à chaque répétition.
- **Conteneurs et rétro** : 12 paires de caches identiques (4 BSAVE/dump brut ; 4 AVIF original/taille étendue, y compris sous suffixe ambigu ; 4 JXL nu/conteneur, fragments vides et multiples compris). FFmpeg a validé séparément les pixels des AVIF à marque principale AVIF et de trois emballages JXL ; la variante AVIF à marque principale mif1 et le cas JXL avec fragments vides sont comparés à la référence native, pas déclarés validés par cet outil.
- **Interface** : molette 0 → 600 → 0, Ctrl+molette 160 → 144 → 160, F5 ; activation/désactivation des sous-dossiers dans la fenêtre. Une modification gardant taille et date change bien le nombre de fichiers reconnus après F5 : 96 → 97 à plat, 161 avec le sous-dossier, puis 97 à plat après une rafale de F5. Douze actualisations : 196–197 objets GDI.
- **Régression** : 176 images variées et 40 grandes, 4/6/12 voies, trois répétitions, cache applicatif froid/chaud ; 36 lancements de l’EXE, 3 888 vignettes cumulées. Contrôles sur clés, pixels, 63 références et 19 paires d’équivalence ; à chaud toutes les entrées proviennent du cache. Sur 16 noms à collision, les 7 images attendues donnent une vignette, pas les 8 documents ni le .scr. 20 cas non décodables refusés sans écrire de vignette. 88 contrôles du filtre d’ouverture et de la construction.
- **Livrable** : programme Win32 x64, NASM 2.16.01 et MSVC LINK, uniquement les six DLL système historiques. SHA-256 de l’EXE Windows soumis au banc : `10cf149a570171d4687b47cf41297c7f237fbac6aabccf6001bc57315e1cd9fb`. 514 extensions répertoriées (pas 514 décodeurs), cache normal 67 et cache JXDC inchangés.

### Refaire les essais ciblés

[Comparaison Windows et corpus](../tests/native_v85.py) : donner les deux exécutables, un petit AVIF synthétique déjà pris en charge en V84 (ftyp 32 octets comme le témoin QM V84) et un dossier de sortie neuf. [Test F5 et sous-dossiers](../tests/native_v85_rescan.py) : donner l’EXE V85. [Test du noyau AVX2](../tests/vp8_residual85.py) : Python, NumPy, NASM et MSVC LINK sur Windows ; variables `NASM` et `LINK85` facultatives. Pillow et FFmpeg/libjxl servent uniquement à produire ou comparer les données de test ; aucune de ces dépendances n’est nécessaire à l’application.
