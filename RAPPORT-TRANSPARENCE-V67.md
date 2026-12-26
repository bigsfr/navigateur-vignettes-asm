# V67 — Damier sous la transparence réelle

Candidat local (non publié, non fusionné), basé sur V66 4edaf194. Exécution du produit exclusivement NASM x64. Intel Haswell AVX2, aucune nouvelle bibliothèque. L'assemblage Win64 COFF est fourni ; la liaison et l'affichage GDI réel sous Windows restent à vérifier.

## Fonctionnement

Damier gris 176/224 (8 pixels par carré), limité aux dimensions de la vignette. Composition de l'alpha droit à l'envoi du bitmap GDI, avec arrondi entier exact. Les pixels opaques restent inchangés (le noir opaque reste noir). Le BGRA source et le BGRA brut de la vignette ne sont pas modifiés par la composition. Un tampon de 256 Kio est réservé par worker (1 Mio au total) ; pour les pixels entièrement opaques, une lecture vectorisée de l'alpha évite la copie. Si le décodeur ne promet pas d'alpha sémantique, aucun damier n'est appliqué ; un octet réservé à zéro ne signifie pas transparent.

Le redimensionnement bilinéaire des pixels mixtes se fait en prémultiplié puis revient au BGRA droit : prévient notamment les halos noirs. Les chemins opaques conservent leur calcul à deux arrondis ; l'ancien plus-proche-voisin conserve les valeurs source. Le PNG streaming conserve l'alpha, y compris palette/tRNS, RGB/gris color-key, RGBA et gris+alpha 8/16. Ni raster plein, ni nouveau décodage PNG inutile. QOI RGB conserve l'alpha précédent.

Cache normal RENDER_VERSION 57 : le bit sémantique alpha est stocké avec le bit nearest dans le header protégé CRC. Les entrées plus anciennes ne sont pas interprétées comme v57 : régénération à la demande (ancienne perte alpha irréversible). Les anciens fichiers restent soumis aux mécanismes de quota existants. Le format JXDC et ses caches restent inchangés ; l'aperçu DC est opaque. La tâche de cache asynchrone copie l'entrée entière et les pixels BGRA avant écriture ; pas de stockage du damier ni de changement du protocole de génération.

Routes expressément testées : PNG, SVG, WebP lossless, ICO, GIF, BMP opaque, QOI RGBA (y compris changement RGB), TGA 32-bit octet réservé non-alpha. Routes opt-in d'après contrat du décodeur existant mais NON individuellement vérifiées ici : BMP bitfields avec masque alpha, JXL Modular 8 bits alpha droit, XCF, PSP (son comportement ancien pour masque entièrement nul reste), PSD, JP2 type 1, TGA 32 bits descriptor 8 bits d'attribut. Aucun canal nouveau inventé pour TIFF, AVIF ou formats historiques/ambigus ; leurs alpha éventuels restent hors garantie. Aucune extension du sous-ensemble des décodeurs, ni support Modular 10/12 bits.

## Tests réels en cloud

- 256 géométries, comparaison pixel à pixel de la composition à un oracle entier, source intacte, opaque sans copie ; 10 000 interpolations prémultipliées contre oracle 64 bits.
- 33 combinaisons (11 fichiers × cibles 64, 160, 256) : vrai DecodeThumb, Win64 ABI avec shims GDI/IO POSIX. 10 synthétiques et un SVG fourni par l'utilisateur, non inclus dans cette archive. Les pixels affichés, BGRA brut et drapeau sémantique sont identiques à froid et à chaud, damier vérifié pixel à pixel. PNG et WebP contrôlés dans zones noir opaque et rouge alpha128 ; QOI RGB conserve 128 ; canal TGA réservé non interprété.
- PNG : 75 combinaisons dimensions/type/profondeur et 3 cibles, filtres 0–4, 1080/4K/4096² ; chemin sélectif et plein + redimensionnement exacts. Fallback Adam7, mutations/troncatures et JPEG historique vérifiés. Vrai dispatch : 513×301, 3840×2160, 4096², cibles 64/128/192/256 ; cache scratch indépendant, métadonnées et stale generation.
- JXL DC cache : identité, taille/date/chemin/cible, 200 mutations CRC, 352 troncatures, réouverture, quota, nettoyage, écritures stale et erreur de renommage, cache normal séparé.
- Bilinéaire opaque : 206 géométries exactes versus V66 et oracle indépendant. Mesures CPU cloud de l'extraction boucle : 28,19→26,15 µs (1080p→160×90), 65,44→67,48 µs (4K→256×144), 146,89→154,11 µs (4096²→256²). Variations jusqu'à environ +5 %, aucun gain général revendiqué. Aucun test de rapidité Haswell réel ici.
- Damier 256×256, 2000 appels : moyenne opaque 2,450 µs (lecture, aucune copie), mélangé 26,227 µs. Cloud seulement. Le vrai coût GDI/zoom/chargement Windows n'est pas mesuré.
- Assemblage Win64 final réussi (avertissements historiques d'immédiats signés inchangés). Les 6 DLL système et l'EXE final seront à vérifier lors de la liaison Windows.

## Reproduction

Dans une copie source : PATH avec NASM, cc, Python/Pillow/NumPy. `mkdir -p ../v67-artifacts`; `python tests/alpha/test.py` (sans fichier privé). `python tests/png_thumbnail/compare.py`; `python tests/png_thumbnail/test_entry.py`; `NAV_BILINEAR_BASE=4edaf194e3fc6a060b9d9e7f765dc6874bfef7bd python tests/resize_bilinear/bench.py`. Le banc JXL cache prend en argument une fixture synthétique VarDCT DC compatible.

Illustration jointe : rendu exact des pixels NASM synthétiques ; avant = BGRA brut affiché sans alpha (même image), après = damier calculé, zoom identique 2× sans interpolation. Aucun document utilisateur inclus.
