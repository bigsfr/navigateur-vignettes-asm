# V73 — candidat intégré, 26 décembre 2026

Base code V70 f166c58b, candidats V71/V72 inclus. Documentation refondue
sur main 8702ede8 (code V70 identique), README 26 lignes repris à l’identique.
100 % NASM x64, Haswell AVX2, aucun décodeur externe. Candidat cloud,
objet Win64 NASM assemblé, pas de liaison Windows ni publication.

- 466 extensions d’inventaire, non 466 décodeurs. 18 familles VN
  avec sous-ensembles documentés ; six nouvelles VN (LGF/VSP/RCT/CRX/LFG/WCG).
- Oracles VN : 106 matrices BGRA exactes et 7097 troncatures/mutations
  sous pages garde. Véritable DecodeThumb sur 38 fichiers synthétiques aux
  cibles 64/160/256, 114 couples froid/chaud ; pixels BGRA 160 exacts.
- Atari : Doodle ST, Dali et CrackArt bruts, 11 oracles BGRA exacts ;
  12 extensions sur vrai DecodeThumb froid/chaud, digest 5a08eb6994bd8f68.
  5 extensions exposent un décodeur déjà présent. Ancien Atari/C64 :
  280 mutations/troncatures sans échec, suite historique réussie.
- Amiga : 20 ILBM24 brut/ByteRun1/masque BGRA exacts, 20 troncatures
  refusées, oracle FFmpeg RGB24. SHAM/CTBL ligne et PCHG brut RGB444/888
  exacts. 13 fichiers synthétiques sur vrai DecodeThumb aux cibles
  64/160/256, 39 couples froid/chaud ; masque indexé et index de palette
  transparent ajoutés au banc, comparaison BGRA à 160, damier vérifié
  et noir opaque conservé. Route R : alpha sémantique réservé à
  DecodeRetroAmigaNative détail 329 ; aucun opt-in global rétro.
  Historique Amiga 109 contrôles, 863 fuzz, aucun échec ; l’original
  privé loadscreen.ilbm absent est explicitement ignoré, non validé.
- Cache normal RENDER_VERSION 58 suite aux nouveaux pixels Amiga,
  JXDC inchangé. Ledger remplacement même clé proche de 512 Mio,
  variation nette, échecs write/rename, stale, reparse, sans lease,
  CRC et troncatures vérifiés. JXDC synthétique 1080p : identité,
  200 CRC mutations, 352 troncatures, réouverture et quotas vérifiés.
- 88 contrôles sécurité réussis ; extensions interdites au double-clic
  conservées. Aucune collision .art/.pac modifiée.

Les tests d’entrée appellent les vraies routines NASM avec shims Win32
sur Linux (pas un test de la GUI/GDI Windows réelle). Temps de ces bancs
non extrapolés au PC Haswell. Objet COFF vérifié, aucun EXE final livré
avant liaison et essais Windows. Aucun fichier de jeu privé/clé/archives.

Préparation d'une future PR : appliquer le patch code+tests sur main
8702ede8 uniquement après vérification des arbres, préserver le README
actuel, mettre à jour les pages de documentation fournies, tester puis
lier la source exacte. Ne pas publier sans accord. Les variantes TLG6,
GAL, ERI, AJP, G00 type2 et HG3 multi-slice ainsi que les variantes rétro
compressées non testées restent à faire.
