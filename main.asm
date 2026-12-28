; ============================================================================
; Navigateur de vignettes - assembleur x86-64 NASM, Win32 natif, aucun runtime
 ; Cible de validation : i5-12400F Alder Lake, Windows x64, rendu GDI en RAM.
; Le profil AVX2 reste compatible Haswell. Pool selectionnable : 4, 6, 8, 10 ou 12 voies.
; Lecture seule : les fichiers ne sont JAMAIS modifies.
; v21 : gros dossiers bornes. Cause du plantage Camera (9315 images,
; log sans EXCEPTION ni perf) : la phase 2 decodait les 9315 vignettes
; et conservait 9315 HBITMAP sans aucune borne (~700 Mio, quota GDI
; ~10000 objets approche), cache disque ecrit sans borne en session.
; v21 : decodage limite a la fenetre visible + prechargement borne
; (decode integral seulement si <=1024 images), cache RAM vignettes
; borne avec eviction, workers persistants rearmes au scroll/resize,
; handler d'exception durci (buffer statique, formatage manuel, aucun
; verrou/allocation/wsprintf), watchdog log, scroll thumb 32 bits.
; v22 : BUG PEINTURE v21 (log Jerome : 0 peinture reussie, images
; decodees jamais affichees). PaintGrid appelait BeginPaint sans
; recharger rcx apres SendMessageA(hwndNames) : registre volatil relu
; apres un call, BeginPaint recevait un hwnd quelconque, hdc invalide,
; CreateCompatibleBitmap echouait a chaque peinture. v20 avait le meme
; defaut latent, masque par la valeur residuelle de rcx. Correctif :
; rcx=[rbp-8] avant BeginPaint, gardes hdc/dimensions, etat double
; buffer nettoye apres echec, retry par le timer 500 ms, log avec
; code erreur et dimensions. Echecs vignettes instrumentes (raison,
; erreur systeme, dimensions source, signature) et repli signature
; pour les .jpg qui sont en fait PNG/GIF.
; v23 : watchdog v22 bloque 10 s sur *.webp.jpg/*.webp (downloads).
; Signature RIFF/WEBP et ftyp AVIF/HEIC reconnue explicitement dans
; les deux dispatchs AVANT tout decodeur : placeholder immediat
; raison=7, jamais envoyee au decodeur JPEG/PNG/GIF. Bornes
; d'iteration anti-boucle ajoutees aux boucles de parsing.
; v24 : log v23 sain (downloads 551 decodees en 563 ms, Camera
; 2829/s) mais seulement 4 peintures sur downloads, 1 sur Camera, et
; Jerome voit quelques images puis un ecran fige. Cause prouvee dans
; le code : le message batch/fin de decodage (WM_APP_THUMB wParam=0,
; poste tous les 64 et a la fin par le worker) ne faisait que
; UpdateStatus, AUCUNE invalidation de la grille. Seules les cellules
; visibles au moment exact de leur fin de decodage invalidaient leur
; rect via dirtyRect ; tout le reste (cellules decodees avant le
; premier paint quand visEnd=0, placeholders devenus prets, fin de
; fenetre) n'etait jamais repeint. Correctif : drapeau needPaint pose
; par chaque worker, consomme par le timer grille 16 ms en
; invalidation complete coalescee ~96 ms, peinture finale complete
; sur message batch/fin, filet de securite timer principal 500 ms
; sur progression, compteurs visibles pretes/peintes journalises.
; v25 : GEOMETRIE DECALEE A DROITE (capture Jerome maximised 1920,
; Facebook 84/84 pretes, contenu colle au bord droit x>=1267, immense
; blanc a gauche, noms tronques a gauche). Cause prouvee : PaintGrid
; copiait rcPaint aux offsets +16/+20/+24/+28 de PAINTSTRUCT, alors
; que rcPaint commence a +12 (hdc 8 octets + fErase 4 octets).
; Rect lu decale d'un champ : left=top, top=right, right=bottom.
; Une invalidation complete 1599x963 etait lue 0,1599,963,garbage :
; classee "partielle", blit partiel a destination transposee/hors
; ecran, jamais de blit complet. Les cellules etaient dessinees au
; bon endroit dans le double buffer mais blittees aux mauvaises
; coordonnees. Correctif : offsets +12/+16/+20/+24, validation
; rcPaint dans le client sinon peinture complete, log coordonnees
; premiere/derniere cellule peinte + gridStartX.
; v26 : AVIF MAISON PHASE 1 (avif.inc, Jerome : "AVIF maison, on prend
; le temps", libdav1d refusee). Parseur ISOBMFF (ftyp/meta/pitm/iinf/
; iloc v0-2/iprp/ipco/ispe/av1C/ipma/iref alpha, extents contigus,
; construction idat) + parseur OBU AV1 (sequence header, frame header
; intra complet jusqu'au film grain, localisation des tuiles), 100%
; assembleur, aucune librairie. Aucun pixel decode a ce stade : les
; deux dispatchs reconnaissent le brand avif/avis, lisent le fichier
; entier borne, journalisent "avif : ..." (dimensions, profondeur,
; chroma, item, OBU, tuiles) puis placeholder raison=7 honnete.
; HEIC/autres ftyp : comportement v25 inchange (placeholder immediat,
; relecture complete seulement si major brand ambigu mif1/miaf/msf1).
; Prouve par harnais Linux tests/avif : corpus 47 fichiers (reels
; libaom + synthetiques), 36 corruptions, 300 fuzz, accord complet
; avec le parseur de reference Python. Phases restantes : entropie
; CDF, intra, transforms/coefficients, loop filters, couleur/alpha
; (voir PLAN-AVIF-WEBP.md).
; v27 (log v26 dossier Tmp : 145 reconnus, 45 decodees, 100
; placeholders, 8 echecs journalises seulement) :
; 1. Bilan placeholders par generation dans le log perf : total,
;    raisons 0-7, sous-codes raison 3, top 12 extensions + autres.
;    Agregation par scan des entrees etat=2 au moment du perf (aucun
;    cout chemin chaud, aucun atomique supplementaire).
; 2. PNG captures raison=3 : corpus 96 variants (tests/png) pixel-
;    exact 95/96 + 1 semantique tRNS ; bug reel trouve et corrige :
;    IDAT vide intercale rejete (PngNextByte relisait le CRC). Sans
;    les fichiers de Jerome, cause des captures NON prouvee : detail
;    PNG (sous-code/profondeur/type/entrelace) journalise en v27.
; 3. WebP lossy ajimg raison=3 : le dispatch ne testait que le
;    premier chunk ; VP8X+ALPH+VP8 partait au decodeur VP8L. Retour
;    decodeur 4 = sans decodeur -> raison=7 (VP8, VP8X+VP8, anime),
;    prouve tests/webp 9/9. VP8 lossy maison : plan chiffre dans
;    PLAN-AVIF-WEBP.md, pas de faux decodeur.
; 4. AVIF erreur=3 = bornes de boites : padding final <8 octets
;    tolere, diagnostic boite/pos/taille/fin journalise (30 cas
;    tests/avif/test_v27.py, accord reference).
; 5. Peinture moy 18 ms max 169 ms (Tmp) : invalidations completes
;    redondantes supprimees par signature visible (terminales
;    peintes + plage), finale unique garantie, compteurs
;    pleines/partielles/supprimees dans le log perf. Coalescence
;    96 ms et filet 500 ms conserves, rcPaint +12 inchange.
; v28 (crash v27 chez Jerome, log Tmp generation 3, mort apres 2 AVIF,
; aucune ligne EXCEPTION) : cause prouvee par revue du diff + binaire.
; DecodeViaDecoder : le zero de info etendu a 128 o a [rbp-160]
; couvrait [rbp-40] pointeur de fonction decodeur et [rbp-48] retry :
; premier cache-miss decodable = call 0. Les AVIF contournent cette
; voie, d'ou les 2 lignes avant la mort. Correctif : cadre 320 o,
; info 128 o a [rbp-288..rbp-161], disjoint des locaux et du shadow.
; Handler : le second worker fautif appelait ExitProcess avant que le
; premier ecrive sa ligne EXCEPTION (garde excOnce) : il attend
; maintenant excDone (borne ~2 s) ; ligne minimale ecrite avant
; VirtualQuery ; log ouvert en FILE_APPEND_DATA (append atomique).
; Toujours 100% assembleur, imports des memes DLL seulement.
; Correctifs post-v28 (log Tmp : .svg=77 .webp=9 .png=8 .avif=3 .jpg=1,
; raisons 2=77 3=10 7=11 ; sans bump de version, integration parent) :
; 1. PNG captures detail=395266 src=0x0 : sous-code 2 pose des IHDR
;    survivait a tout echec pre-zlib. Reproduit par harnais capacites
;    reelles (tests/png/test_captures_v28.py) : captures RGBA valides
;    1920/2560/3840 decodent en 2-3 essais, donc ni buffers ni grow ;
;    l'echec Jerome est pre-IDAT (chunk tronque ou dimensions, src
;    non pose). Correctifs : srcW/H poses des IHDR, sous-codes
;    distincts 1-17 par point d'echec, bornes chunks pre-IDAT,
;    limite dimension 16384 -> 65535 (plafond 64 Mpx conserve),
;    registres preserves PNG/JPEG repares (push r12 ecrase par buf,
;    rsi/rdi non sauves : appelant C corrompu au retry, prouve).
; 2. WebP ajimg raison=3 : classification robuste webp.inc (borne
;    RIFF, ALPH/EXIF/garbage tronque apres VP8 = retour 4 raison=7,
;    EXIF tronque apres VP8L = decode), detail 27-31 + canvas VP8X,
;    detail/src copies aussi sur raison=7 et buffer, detail WebP
;    immediat sur les deux voies (extension .webp route S signature
;    et .jpg deguise DecodeJpegEntry, voie 'W' dans les deux cas).
; 3. .jpg=1 raison=3 non journalise : limite globale 8 lignes
;    d'echec (2 AVIF + 1 WebP + 5 PNG = 8, jpg apres). Journalisation
;    par raison (16 lignes max par raison) + detail JPEG 18-25
;    (SOF arithmetique/lossless/precision designe avec marqueur,
;    precision, ncomp, dimensions) : le prochain log le designera.
; Bilan raison3 : sous-codes 0-31 en 4 lignes, legendes exactes.
; v29 : SVG MAISON (svg.inc, 8046 lignes, aucune librairie) : XML
; tolerant, svg/viewBox/preserveAspectRatio, g/a/use interne, rect/
; circle/ellipse/line/polyline/polygon/path MLHVC SQTAZ, fill/stroke
; couleurs+opacites, style="", heritage, transforms, AA 4x4 a la
; taille vignette (fit boite). Non supporte (texte, gradients,
; filtres, image, style en feuille, dasharray...) = retour 4 ->
; raison=7 + detail SVG 1-15 journalise. Routage : extension .svg
; forcee + signature XML (<...svg tete 32 o), voie 'V' (perf natif).
; Corpus tests/svg 81 cas, 59 compares reference Python, fuzz 600.
; Correctifs post-v29 (crash Tmp generation 3 confirme par Jerome : log
; coupe en plein decodage apres ~17 echecs journalises, aucune ligne
; EXCEPTION, aucun watchdog, aucun perf) : le watchdog v21 vivait dans
; le timer UI 500 ms avec heartbeat 5 s seulement - mort avant 5 s ou
; UI gelee = silence total, indiscernable d'un crash. Desormais :
; watchdog thread dedie (survit a un gel UI), ligne "en cours" toutes
; les 500 ms les 10 premieres secondes puis 5 s (index + duree par
; worker, chemins au blocage), debut SVG journalise borne 128/gen,
; bilan perf/placeholders PARTIEL a l'interruption (changement de
; dossier, fermeture, blocage watchdog), SetThreadStackGuarantee 64 Kio
; sur UI/workers/scan/watchdog (un stack overflow recursif SVG tue le
; handler faute de pile pour l'exception), ligne EXCEPTION minimale
; ecrite avant toute lecture de l'enregistrement, cap SVG 8 Mio cote
; main + retries voie V bornes a 2. Limite honnete : un fastfail
; Windows (0xC0000409) contourne toujours le handler ; les lignes
; "en cours"/"svg debut" sont alors la boite noire.
; Correctifs post-v30 (log Jerome Tmp generation 3-8, workers PNG
; bloques, "reste clignotter", sans bump de version, integration
; parent) :
; 1. Affichage "en cours" faux pour w1-w3 : le snapshot watchdog
;    ecrit idx[w] en [rbp-64+w*8] (-64,-56,-48,-40) et duree[w] en
;    [rbp-96+w*8] (-96,-88,-80,-72), mais l'appel LogFmt12 lisait
;    -64,-72,-80,-88 / -96,-104,-112,-120 (descendant) : w1=#duree w3,
;    w2=#duree w2, w3=#duree w1 (d'ou #5469, #5969... = duree du
;    worker 1 bloque, pas un index), durees lues hors tableau = 0.
;    Les lignes "watchdog thread" indexaient correctement (0:#34,
;    1:#28 dans le log). Appel corrige sur les offsets reels des
;    4 workers, duree 0 si index libre ou tick de debut absent/futur.
; 2. Voyant : clignote (orange/jaune) seulement si decodage actif ET
;    progres (done+fail) dans les 3 dernieres secondes (grace 3 s au
;    demarrage de generation) ; jaune fixe si actif/scan sans progres
;    recent ; rouge fixe si blocage declare par le watchdog ; vert
;    fixe si termine/inactif. Plus de clignotement indefini sur un
;    blocage, invalidation du voyant seulement sur changement d'etat
;    ou phase de clignotement.
; 3. Watchdog BLOQUE : declare une fois par episode (10 s sans
;    progres global), bilan partiel emis une fois (revendication
;    perfLogged, aucun rappel ne le reemet), statut explicite
;    "BLOQUE : ..." via message UI (jamais SetWindowText depuis le
;    watchdog), puis rappel espace a 60 s (ligne + fichiers) et
;    "en cours" espace a 60 s, heartbeat 5 s supprime pendant le
;    blocage. Avant : ~60 lignes/min indefiniment (en cours +
;    watchdog + BLOQUE + threads toutes les 5 s, threads en double
;    dans le meme cycle). Desormais ~6 lignes/min au pire (4 workers). Le
;    blocage se leve sur progres reel ou fin des decodages, un
;    nouvel episode peut alors etre declare apres 10 s sans progres.
; 4. Fermeture : closing pose avant tout log de fermeture, watchdog
;    s'arrete sans emettre (plus de "en cours generation=8" apres
;    "fermeture demandee"), attente bornee du watchdog (700 ms) et
;    grace bornee des workers sains (500 ms, aucune si blocage
;    declare), ligne finale avec workers restants, puis
;    ExitProcess dans la boucle de messages : les workers bloques
;    sont des threads du processus, ils meurent avec lui, aucun
;    TerminateThread, aucun decodage sain tue hors fermeture
;    demandee par l'utilisateur. Retour brut de WinMain (entree
;    directe golink) ne terminait que le thread principal et
;    laissait watchdog/workers bloques garder le processus vivant.
; Correctifs post-v44 (log Jerome v44 : 21 lignes "capture souris
; coincee liberee par watchdog UI" en grappes jusqu'a 10, 92 lignes
; "molette bloquee" ; sans bump de version, integration parent) :
; 1. Le watchdog UI du timer grille 16 ms liberait la capture des que
;    bouton relache + GetCapture==grille + dragCandidate==0, sans
;    pouvoir distinguer NOTRE capture de celle du SYSTEME : la grille
;    est WS_VSCROLL, le tracking scrollbar (thumb/fleches/piste) pose
;    la capture sur la grille, et la boucle modale OLE aussi. Liberer
;    cette capture casse le tracking en cours (scroll percu bloque) ;
;    le systeme la repose, le timer la relibere 16 ms plus tard :
;    grappes de lignes identiques. De plus la branche dragCandidate
;    !=0 liberait sans meme verifier GetCapture (capture d'un autre
;    controle du thread possible). Correctif a la source : plus
;    AUCUNE capture souris par l'application (SetCapture retire du
;    clic, ReleaseCapture/GetCapture/GetAsyncKeyState retires partout,
;    watchdog capture supprime du timer). Le seuil drag 4 px est
;    intra-fenetre : WM_MOUSEMOVE verifie deja MK_LBUTTON et desarme
;    si relache ; WM_MOUSELEAVE (TrackMouseEvent arme au clic)
;    desarme si le pointeur sort de la grille bouton enfonce, donc
;    aucun candidat perime ne peut demarrer un drag au retour avec
;    un autre appui. Desarmements : relache, sortie grille,
;    WM_CAPTURECHANGED, perte de focus, double-clic, Echap, nouveau
;    clic, changement de dossier (StartScan). Drag OLE copie, molette
;    scroll et Ctrl+molette zoom inchanges.
; 2. "molette bloquee" etait journalisee a chaque cran en butee
;    (92/92 dans le log : scrollY=0 delta>0 ou scrollY=maxScrollY
;    delta<0, dragCandidate=0) : fin de scroll normale, pas un
;    blocage. Butées silencieuses desormais ; seule une molette sans
;    effet HORS butee (pixels != 0, maxScrollY > 0, scrollY inchange
;    alors qu'il reste de la course dans le sens demande) est
;    journalisee, UNE fois par episode (wheelStuckLogged, rearme des
;    que scrollY bouge : ApplyScroll ou clamp UpdateScroll).
; Convention interne : push rbp / mov rbp,rsp / sub rsp,N (N multiple de 16)
; => rsp%16==0 avant tout call. Registres sauves en slots locaux, jamais de
; push asymetrique. Aucun registre volatil relu apres un call.
; Build : nasm -f win64 main.asm -o main.obj
;         golink /entry WinMain main.obj kernel32.dll user32.dll gdi32.dll
;                shell32.dll comctl32.dll
; ============================================================================
BITS 64
default rel

%define JXL_DC_PREVIEW_EXPERIMENT 1 ; default for thumbnails only
%define APP_VERSION "v94"
%define WORKER_LIMIT 12
%define WORKER_STORAGE 16
%define WORKER_MASK (WORKER_STORAGE-1)
%define RENDER_VERSION 68 ; V88 GIF first frame on logical canvas; normal cache only
; REGLE CACHE (revue secu, a appliquer a chaque changement) :
; bumper RENDER_VERSION des qu'un changement modifie les PIXELS
; produits pour un meme fichier (correction/ajout de decodeur,
; redimensionnement, placeholder, orientation EXIF...) ; ne pas
; bumper pour perf bit-identique, securite, log ou README.
; v46 : pixels modifies (decodeur JP2/J2K nouveau, GIF entrelace
; petite hauteur corrige) -> RENDER_VERSION 42 -> 43, ancien cache
; rejete a la lecture (fenetre 43 seule, voir CacheLoad).
; v47 : perf JPEG turbo bit-identique (RAPPORT-JPEG-TURBO.md)
; + socle AVIF phase2 sans pixel (avif2.inc, placeholder raison=7
; inchange) -> aucun pixel change, RENDER_VERSION reste 43.
; v48 : pixels AVIF nouveaux (avif3.inc decodeur tuile AV1 intra,
; sous-ensemble prouve MAE=0, voie A, detail 72 ; hors sous-ensemble
; placeholder raison=7 inchange) -> RENDER_VERSION 43 -> 44, ancien
; cache rejete (fenetre 44 seule). Voir RAPPORT-AVIF-V48.md.
; v49 : filter-intra AV1 accepte (syntaxe tuile + prediction
; recursive) ET intra-edge-filter + edge upsample acceptes
; (CDEF/deblock toujours refuses) -> pixels AVIF nouveaux,
; RENDER_VERSION 44 -> 45, fenetre 45 seule. RAPPORT-AVIF-V49.md.
; v50 : deblocking 7.14 ET CDEF 7.15 AV1 acceptes (fusion des
; copies prouvees avif-v50-deblock + avif-v50-cdef, ordre spec
; deblock puis CDEF, delta_lf/restoration refuses) -> pixels AVIF
; nouveaux, RENDER_VERSION 45 -> 46, fenetre 46 seule.
; RAPPORT-AVIF-V50.md.
; v51 : decodeurs retro (detail 73/74/75) -> RENDER_VERSION 47,
; mais fenetre CacheLoad restee a 46 (cache toujours en miss).
; v52 : decodeur XCF GIMP maison (xcf.inc, voie G, detail 76,
; composite calques) -> RENDER_VERSION 47 -> 48, fenetre 48 seule
; (corrige aussi l'incoherence v51). RAPPORT-XCF-V52.md.
; v53 : correctifs PSP reel v4 (psp.inc, plans=1, canaux deux WORD
; bitmap/canal R/V/B, RLE compte exact, miniature JPEG dernier
; recours, RAPPORT-PSP-V50.md) + SVG image data PNG/JPEG/GIF
; (svg.inc, script/animation/foreignObject ignores, switch premier
; enfant, RAPPORT-SVG-IMAGE.md) + extension .nc retiree (G-code CNC,
; pas une image ; NetCDF reste via .cdf, 342 formats, 429
; extensions) -> pixels PSP/SVG nouveaux, RENDER_VERSION 48 -> 49,
; fenetre 49 seule.
; v54 : AVIF fusion des 3 copies prouvees (chroma 422/444 +
; profondeur 10/12 bits plans uint16, loop restoration 7.17 +
; delta_q/delta_lf, multi-tuiles <=32 + SB128 + alpha compose +
; lossless, ordre spec deblock/CDEF/restoration, corpus reel
; 24/27) -> pixels AVIF nouveaux, RENDER_VERSION 49 -> 50,
; fenetre 50 seule. RAPPORT-AVIF-V51.md (chantier v51, integre
; en v54 car v51=retro, v52=XCF, v53=PSP/SVG).
; v55 : AVIF fusion SCT (palette + intra block copy) + film
; grain synthesis 7.18 (info 8192 o) + matrice identite GBR
; conforme, corpus reel 27/27 -> pixels AVIF nouveaux,
; RENDER_VERSION 50 -> 51, fenetre 51 seule.
; RAPPORT-AVIF-V55.md (+ rapports SCT/GRAIN/GBR).
; v56 : decodeur JXL maison sous-ensemble Modular (jxl.inc wrapper
; voie L detail 71 + jxl_container.inc + jxl_modular.inc seuls lies ;
; jxl_entropy.inc/jxl_vardct.inc sources prouvees non liees, VarDCT/
; XYB/animation/16 bits refus retour 4 raison 7) -> pixels JXL
; nouveaux, RENDER_VERSION 51 -> 52, fenetre 52 seule.
; RAPPORT-JXL-V56.md.
; Candidat VarDCT SDR : ajout borne via jxl_vardct_native.inc,
; cache rendu 53 ; rapport RAPPORT-JXL-VARDCT-NATIVE.md.
%define PROFILE_BUILD 1
%define MAXENT 1048576 ; pointer-stable inventory, explicit 1M safety ceiling
%define INVENTORY_BATCH 4096
%define INVENTORY_DEPTH 64
%define FILE_ATTRIBUTE_REPARSE_POINT 0x400
%define ENTRY_SIZE 384
%define E_STATE 0
%define E_ROUTE 4
%define E_THUMB 8
%define E_SIZE 16
%define E_PATH 32
%define E_JOB_SIZE 292 ; immutable for claimed job
%define E_JOB_GEN 296
%define E_ALPHA 300 ; 1 only when decoder contract confirms real straight alpha
%define WM_APP_SCAN_DONE 0x8001
%define WM_APP_THUMB 0x8002
%define WM_APP_BLOCKED 0x8003
%define WM_APP_TREE_BATCH88 0x8004
%define VOYANT_DONE 0           ; vert fixe : termine/inactif
%define VOYANT_BLINK 1          ; orange/jaune : actif + progres recent
%define VOYANT_WAIT 2           ; jaune fixe : actif/scan sans progres recent
%define VOYANT_BLOCKED 3        ; rouge fixe : blocage declare watchdog
%define BLOCKED_AFTER_MS 10000
%define BLOCKED_REMINDER_MS 60000
%define PROGRESS_BLINK_MS 3000
%define CLOSE_WATCHDOG_WAIT_MS 700
%define CLOSE_WORKER_GRACE_MS 500
%define WS_OVERLAPPEDWINDOW 0x00CF0000
%define WS_CHILD 0x40000000
%define WS_VISIBLE 0x10000000
%define WS_BORDER 0x00800000
%define WS_VSCROLL 0x00200000
%define WS_CLIPCHILDREN 0x02000000
%define WS_TABSTOP 0x00010000
%define WM_ERASEBKGND 0x0014
%define WM_KEYDOWN 0x0100
%define WM_MOUSEMOVE 0x0200
%define WM_LBUTTONUP 0x0202
%define MK_LBUTTON 0x0001
%define VK_ESCAPE 0x1B
%define WM_MOUSEWHEEL 0x020A
%define WM_MOUSELEAVE 0x02A3
%define WM_KILLFOCUS 0x0008
%define TME_LEAVE 0x00000002
%define WM_VSCROLL 0x0115
%define SB_VERT 1
%define SIF_RANGE 0x0001
%define SIF_PAGE 0x0002
%define SIF_POS 0x0004
%define VK_PRIOR 0x21
%define VK_NEXT 0x22
%define VK_END 0x23
%define VK_HOME 0x24
%define VK_LEFT 0x25
%define VK_UP 0x26
%define VK_RIGHT 0x27
%define VK_DOWN 0x28
%define TVS_HASBUTTONS 0x0001
%define TVS_HASLINES 0x0002
%define TVS_LINESATROOT 0x0004
%define TVS_SHOWSELALWAYS 0x0020
%define TVIF_TEXT 0x0001
%define TVIF_PARAM 0x0004
%define TVIF_CHILDREN 0x0040
%define TVM_INSERTITEMA 0x1100
%define TVM_DELETEITEM 0x1101
%define TVM_GETNEXTITEM 0x110A
%define TVGN_CHILD 4
%define TVN_DELETEITEMA (-409)
%define TVN_SELCHANGEDA 0xFFFFFE6E
%define TVN_ITEMEXPANDINGA 0xFFFFFE6B ; -405 (TVN_FIRST-5) ; v3 avait -403=GETDISPINFO, expansion jamais traitee
%define BS_AUTOCHECKBOX 0x0003
%define BM_GETCHECK 0x00F0
%define BM_SETCHECK 0x00F1
%define BST_CHECKED 1
%define INVALID_HANDLE_VALUE -1
%define FILE_ATTRIBUTE_DIRECTORY 0x10
%define GENERIC_READ 0x80000000
%define FILE_SHARE_READ 1
%define OPEN_EXISTING 3
%define MEM_COMMIT 0x1000
%define MEM_RESERVE 0x2000
%define MEM_RELEASE 0x8000
%define PAGE_READWRITE 4
%define HEAP_ZERO_MEMORY 8
%define SW_SHOW 5
%define CW_USEDEFAULT 0x80000000
%define IDC_ARROW 32512
%define IDI_APPLICATION 32512
%define SRCCOPY 0x00CC0020
%define HALFTONE 4
%define COLORONCOLOR 3 ; plus-proche-voisin GDI (pixel art, v40)
%define PIXEL_MAX 128 ; v40 seuil : max(w,h)<=128 => nearest, jamais de flou
%define TRANSPARENT_BK 1
%define DT_CENTER 0x00000001
%define DT_SINGLELINE 0x00000020
%define DT_NOPREFIX 0x00000800
%define DT_END_ELLIPSIS 0x00008000
%define GRID_MARGIN 8
%define CACHE_INDEX_SIZE 262144
%define CACHE_INDEX_MASK 262143
%define CELL_W_EXTRA 16
%define CELL_H_EXTRA 40
; v21 bornes gros dossiers
%define DECODE_ALL_MAX 1024
%define WINDOW_MAX 1536
%define MAXREADY 2048
%define CACHE_RAM_MAX 268435456
%define CACHE_DISK_MAX 536870912

extern GetModuleHandleA, ExitProcess, CreateFileA, ReadFile, WriteFile, SetFilePointerEx, GetFileTime
extern GetEnvironmentVariableA, GetProcAddress, GetCurrentProcess, GetGuiResources
extern CloseHandle, FindFirstFileA, FindNextFileA, FindClose
extern lstrlenA, lstrcpyA, lstrcatA, lstrcmpiA, lstrcpynA
extern GetTickCount64, GetLastError, SetUnhandledExceptionFilter
extern AddVectoredExceptionHandler
extern GetCurrentThreadId, VirtualQuery, SetThreadStackGuarantee
extern FlushFileBuffers, MoveFileA, MoveFileExA, GetFileAttributesA, GetFileAttributesExA, GetLogicalDrives
extern GetModuleFileNameA, VirtualAlloc, VirtualFree
extern GetProcessHeap, HeapAlloc, HeapFree
extern CreateEventA, SetEvent
extern CreateThread, WaitForSingleObject, Sleep, GetCurrentThread, SetThreadPriority, GetSystemInfo
extern RegisterClassExA, CreateWindowExA, DefWindowProcA, ShowWindow
extern UpdateWindow, GetMessageA, TranslateMessage, DispatchMessageA
extern PostQuitMessage, SendMessageA, PostMessageA, SetWindowTextA
extern InvalidateRect, RedrawWindow, LoadCursorA, LoadIconA, BeginPaint, EndPaint
extern GetClientRect, GetWindowRect, MessageBoxA, wsprintfA, MoveWindow, SetTimer
extern SetFocus, GetFocus, GetCapture, SetScrollInfo, SetScrollPos, GetScrollInfo
extern GetDC, ReleaseDC, CreateCompatibleDC, CreateCompatibleBitmap
extern DeleteDC, SelectObject, BitBlt, StretchBlt, DeleteObject
extern CreateSolidBrush, FillRect, SetBkMode, SetTextColor, TextOutA
extern DrawTextA, GetObjectA, FrameRect
extern SetStretchBltMode, SetBrushOrgEx, CreateBitmap, SetDIBits, GetSysColorBrush
extern SetEnhMetaFileBits, PlayEnhMetaFile, DeleteEnhMetaFile, CreateDIBSection, GdiFlush
extern GetFileSizeEx, GetDIBits
extern ShellExecuteA
extern OleInitialize, DoDragDrop
extern GlobalAlloc, GlobalLock, GlobalUnlock, GlobalFree
extern MultiByteToWideChar, TrackMouseEvent
extern QueryPerformanceCounter, QueryPerformanceFrequency
extern CreateDirectoryA, DeleteFileA
extern InitCommonControlsEx

section .data
szStartEnv db "VIGNETTES_START",0
szWorkerEnv db "VIGNETTES_WORKERS",0
szClass db "NavigateurVignettesAsm",0
szGridClass db "NavigateurGrilleAsm",0
szTitle db "Navigateur de vignettes ",APP_VERSION," (NASM x64 Alder Lake) - lecture seule",0
szTree db "SysTreeView32",0
szButton db "BUTTON",0
szStatic db "STATIC",0
szNoms db "Noms",0
szRecurse db "Inclure les sous-dossiers",0
szDefDir db "E:\pnperso",0
szReady db "Choisissez un dossier dans l'arbre a gauche.",0
szErrCpu db "CPU/Windows incompatible : AVX2, FMA3, F16C, BMI1/2, SSE4.2, POPCNT, LZCNT, MOVBE et etat XMM/YMM requis.",0
szErrTitle db "Navigateur de vignettes",0
szLogName db "navigateur-",APP_VERSION,".log",0
szLogOld db "navigateur-",APP_VERSION,".log.old",0
szVersion db "[navigateur-vignettes ",APP_VERSION,"] decodeurs NASM x64 Alder Lake / AVX2 ; cache normal ; cache JXDC separe ; VN QNT/PMS/GGA/GGS/VRS/PDT/RC8/TLG5/HG2/HG3 detail 80 ; voir README et rapports",13,10,0
szFmtScroll db "grille : %u lignes total, %u lignes visibles, scroll max %u px, colonnes %u",13,10,0
szFmtPaint db "peinture : client %ux%u, colonnes dessinees %u, double buffer %ux%u",13,10,0
szFmtGeom db "geometrie : fenetre %ux%u, grille client reelle %ux%u, colonnes %u",13,10,0
szFmtTreeRoots db "arbre : controle cree, %u lecteurs racines inseres",13,10,0
szFmtTreeErr db "arbre : ECHEC creation controle SysTreeView32 code=%u",13,10,0
szFmtExpand db "arbre expansion : %s -> %u sous-dossiers",13,10,0
szFmtStatus db "%u fichiers | %u vignettes pretes | %u echecs | scan %u ms | %u vignettes/s | dossier : %s",0
szFmtStatusScanning db "Inventaire en cours : %u fichiers | %u vignettes pretes | %u echecs",0
szFmtStatusLimit db "INVENTAIRE : %u fichiers, %u ignores (capacite) | alloc %u | chemins %u | Unicode %u | liens %u | erreurs dossiers %u | profondeur %u",0
szFmtInventoryIssues db "inventaire : allocation=%u chemins=%u Unicode=%u liens=%u erreurs dossiers=%u profondeur=%u",13,10,0
szFmtStatusBlocked db "BLOQUE : aucun progres, %u worker(s) coinces, voyant rouge fixe (voir le log navigateur-",APP_VERSION,".log) | %u fichiers | %u vignettes pretes | %u echecs | dossier : %s",0
szFmtFail db "echec vignette (placeholder) : %s route=%c taille=%u raison=%u erreur=%u src=%ux%u sig=%08X detail=%u/0x%08X diag=%u/%u (raisons 1=ouverture 2=signature 3=decodeur 4=buffer 5=vignette 6=lecture 7=sans decodeur ; detail=sous-code|contexte<<8, sous-codes au bilan raison3)",13,10,0
szCacheDirName db "cache-vignettes\",0
szFmtCacheFile db "%s%08X%08X.v18",0
szCacheExt db ".v18",0
szHexDigits db "0123456789ABCDEF",0
szFmtCachePattern db "%s*.v18",0
szDCCacheLease db "%sjxdc.lock",0
szDCCachePattern db "%s*.jd?",0
szDCCachePerf db "cache JXL DC : hits=%u stores=%u invalides=%u (apercu distinct)",13,10,0
szFmtCachePath db "%s%s",0
szFmtCacheLog db "cache disque : %s fichiers=%u taille=%u Mio purge=%u fichiers (borne 512 Mio)",13,10,0
szFmtCacheIndex db "cache index RAM v25 : %u cles presentes, table %u slots, complet=%u (miss RAM = aucun acces disque)",13,10,0
szFmtPerf2 db "perf phases us/vignette : cache=%u (hits=%u miss=%u stores=%u storeFails=%u) decode=%u resize-natif=%u copie-cache=%u",13,10,0
szFmtCacheAsync db "cache async cumul session : queued=%u saturations=%u termine=%u quota_drops=%u",13,10,0
szFmtPerf3 db "perf voies : cache=%u exif=%u jpeg=%u png=%u gif=%u natif=%u placeholders=%u",13,10,0
szFmtPerf4 db "perf decode us histo : <100:%u 100-500:%u 500-1k:%u 1-2.5k:%u 2.5-5k:%u 5-10k:%u 10-25k:%u >25k:%u",13,10,0
szFmtPerf5 db "perf peinture : %u peintures (pleines=%u partielles=%u supprimees=%u), moy %u us, max %u us",13,10,0
szFmtBilan db "bilan placeholders : total=%u raisons 0=%u 1=%u 2=%u 3=%u 4=%u 5=%u 6=%u 7=%u (1=ouverture 2=signature 3=decodeur 4=buffer 5=vignette 6=lecture 7=sans decodeur)",13,10,0
szFmtBilanDetail0 db "bilan placeholders raison3 detail 0-7 : 0=%u 1=%u 2=%u 3=%u 4=%u 5=%u 6=%u 7=%u (0 inconnu 1 PNG signature 2 PNG chunk pre-IDAT tronque 3 PNG IEND sans IDAT 4 PNG IHDR court 5 PNG dims zero 6 PNG dim>65535 7 PNG >64Mpx)",13,10,0
szFmtBilanDetail1 db "bilan placeholders raison3 detail 8-15 : 8=%u 9=%u 10=%u 11=%u 12=%u 13=%u 14=%u 15=%u (8 PNG entrelace 9 PNG type 10 PNG profondeur 11 PNG zlib 12 PNG inflate 13 PNG filtre 14 PNG EOF IDAT 15 PNG huffman)",13,10,0
szFmtBilanDetail2 db "bilan placeholders raison3 detail 16-23 : 16=%u 17=%u 18=%u 19=%u 20=%u 21=%u 22=%u 23=%u (16 outCap 17 workCap 18 JPEG marqueur/EOI 19 JPEG segment 20 JPEG SOF/precision 21 JPEG dims/ncomp/sampling 22 JPEG DQT/DHT 23 JPEG SOS)",13,10,0
szFmtBilanDetail3 db "bilan placeholders raison3 detail 24-31 : 24=%u 25=%u 26=%u 27=%u 28=%u 29=%u 30=%u 31=%u (24 JPEG scan 25 JPEG finition 26 GIF/autre 27 WebP sans decodeur 28 WebP conteneur 29 WebP chunk tronque 30 WebP VP8L en-tete 31 WebP VP8L decode)",13,10,0
szFmtBilanDetail4 db "bilan placeholders raison3 detail 32-39 : 32=%u 33=%u 34=%u 35=%u 36=%u 37=%u 38=%u 39=%u (32 PNG budget specifique 33 budget dur tous decodeurs 34 VP8 en-tete 35 VP8 alpha degrade 36 ANI/ICO/CUR 37 EPS/TIFF 38 IAF RLE 39 BMP)",13,10,0
szFmtBilanDetail5 db "bilan placeholders raison3 detail 40-47 : 40=%u 41=%u 42=%u 43=%u 44=%u 45=%u 46=%u 47=%u (40 DXF 41 PCX 42 PSD/PDD 43 PSP)",13,10,0
szFmtBilanDetail6 db "bilan placeholders raison3 detail 48-55 : 48=%u 49=%u 50=%u 51=%u 52=%u 53=%u 54=%u 55=%u (50 formats1 Netpbm/XBM/XPM/WBMP/RAS/SGI/XWD)",13,10,0
szFmtBilanDetail7 db "bilan placeholders raison3 detail 56-63 : 56=%u 57=%u 58=%u 59=%u 60=%u 61=%u 62=%u 63=%u (60 formats2 HDR/DDS/PCD/PES/MNG/PICT)",13,10,0
szFmtBilanDetail8 db "bilan placeholders raison3 detail 64-71 : 64=%u 65=%u 66=%u 67=%u 68=%u 69=%u 70=%u 71=%u (70 JP2 decodeur etape<<8 : 1 boxes 2 SIZ 3 COD/QCD 4 tuile/SOT 5 tier2 paquets 6 MQ/EBCOT 7 DWT 8 MCT/couleur 9 non supporte ; 71 JXL decodeur etape<<8 : 1-7 conteneur, 8 wrapper/budget, 16+detail Modular (17 work 18 outCap 19 LZ77 20 couleur) ; hors sous-ensemble VarDCT/XYB/animation/16bits raison7)",13,10,0
szFmtBilanDetail9 db "bilan placeholders raison3 detail 72-79 : 72=%u 73=%u 74=%u 75=%u 76=%u 77=%u 78=%u 79=%u (73 retro Amiga, 74 retro Atari/C64, 75 retro MSX/CPC/Apple/MAG/CHR/GB/XGA, 76 XCF, 77 SAI1, 78 SAI2, 79 GRP SZDD etape<<8 ; 72 AVIF decodeur etape<<8 : 1 parse diag=code 2 hors sous-ensemble raison7 diag=masque 3 tuile corrompue diag=code 4 matrice couleur raison7 ; budget=33)",13,10,0
szBilanDetailFmts dq szFmtBilanDetail0,szFmtBilanDetail1,szFmtBilanDetail2,szFmtBilanDetail3,szFmtBilanDetail4,szFmtBilanDetail5,szFmtBilanDetail6,szFmtBilanDetail7,szFmtBilanDetail8,szFmtBilanDetail9
szBilanExtHead db "bilan placeholders par extension : ",0
szFmtBilanExt db ".%s=%u ",0
szFmtBilanExtSans db "%s=%u ",0
szFmtBilanAutres db "autres=%u ",0
szFmtBilanDistinct db "(extensions distinctes>=%u)",13,10,0
szSansExt db "(sans)",0
szFmtTarget db "perf decode+cache+store : moyenne %u us/vignette (%u voies configurees)",13,10,0
szFmtWheelStuck db "molette sans effet hors butee (anomalie, 1 fois par episode) : delta=%d scrollY=%d maxScrollY=%d count=%d dragCandidate=%d",13,10,0
szFmtPerfRoute db "perf us/vignette par voie : cache=%u exif=%u jpeg=%u png=%u gif=%u natif=%u",13,10,0
szFmtPerfRate db "perf debit par voie vignettes/s : cache=%u exif=%u jpeg=%u png=%u gif=%u natif=%u (workers, hors peinture)",13,10,0
szFmtPerf db "perf : %u vignettes decodees, %u ms, %u vignettes/s, cache RAM ~%u Mio, premier affichage %u ms",13,10,0
szFmtScan db "scan dossier : %s",13,10,0
szFmtZoomReuse db "zoom : inventaire reutilise, %u fichiers (generation %u)",13,10,0
szFmtCount db "scan termine : %u reconnus, %u fichiers vus, %u dossiers, %u ms",13,10,0
szFmtFirst db "premier fichier reconnu : %s",13,10,0
szFmtRatio db "ratio premier fichier : %s source %ux%u vignette %ux%u route=%c",13,10,0
szFmtScanProbe84 db "inventaire collisions : sans apercu reconnu=%u | verification impossible, conserves=%u",13,10,0
szFmtScanErr db "scan erreur FindFirstFile code=%u motif=%s",13,10,0
szNoFile db "aucun fichier reconnu dans le perimetre choisi : verifier le dossier ou la case sous-dossiers",13,10,0
szFmtWorkerStart db "worker %u demarre generation %u",13,10,0
szFmtWorkerEnd db "worker %u termine generation %u",13,10,0
szFmtWatch db "watchdog : generation=%u count=%u decodees=%u echecs=%u pretes=%u actifs=%u vis=%u-%u",13,10,0
szFmtWatchBlocked db "watchdog BLOQUE : generation=%u aucun progres depuis %u ms, actifs=%u (fichiers ci-dessous, bilan partiel une fois par generation, rappel toutes les 60 s)",13,10,0
szFmtWatchBlockedReminder db "watchdog BLOQUE rappel (rapport %u) : generation=%u aucun progres depuis %u ms, actifs=%u (rappel toutes les 60 s, aucun bilan reemis, fichiers ci-dessous)",13,10,0
szFmtWatchThread db "watchdog thread %u index=%u depuis=%u ms phase=%s fichier=%s",13,10,0
szFmtCurrent db "en cours : generation=%u decodees=%u echecs=%u actifs=%u w0=#%d/%u ms w1=#%d/%u ms w2=#%d/%u ms w3=#%d/%u ms",13,10,0
szFmtCurrentFile db "en cours w%u phase=%s fichier=%s",13,10,0
szPhase0 db "libre",0
szPhase1 db "cache-load",0
szPhase2 db "lecture",0
szPhase3 db "decodage",0
szPhase4 db "vignette-GDI",0
szPhase5 db "cache-store",0
szPhase6 db "termine",0
szPhaseTable dq szPhase0,szPhase1,szPhase2,szPhase3,szPhase4,szPhase5,szPhase6
szFmtCacheStoreFail db "cache store ECHEC etape=%u erreur=%u fichier=%s (stores=0 v31 : cause journalisee, desactivation apres 8 echecs)",13,10,0
szCacheStoreDisabled db "cache store DESACTIVE pour la session apres echecs repetes (decodage continue, aucun store)",13,10,0
szCacheStartupIncomplete92 db "cache: inventaire incomplet, lecture directe seulement; ecriture et purge desactivees",13,10,0
szDCCacheStartupIncomplete92 db "cache JXL: inventaire incomplet, bail libere et ecriture desactivee",13,10,0
szFmtPerfPartial db "perf PARTIEL (%s) : %u decodees, %u echecs, sur %u reconnus, %u ms, %u vignettes/s (generation interrompue ou bloquee, bilan ci-dessous partiel)",13,10,0
szMotifScan db "changement de dossier",0
szMotifClose db "fermeture",0
szMotifWatch db "watchdog bloque",0
szFmtSvgStart db "svg debut : worker=%u index=%u taille=%u fichier=%s",13,10,0
szWatchdogFail db "watchdog : ECHEC CreateThread, surveillance degradee",13,10,0
szFmtEvict db "cache RAM : %u vignettes evincees, %u pretes, ~%u Mio (bornes %u vignettes / 160 Mio)",13,10,0
szFmtDropped db "scan : capacite %u atteinte, %u images ignorees (degradation propre)",13,10,0
szFmtLongPath db "scan : %u chemins >= 260 caracteres ignores (degradation propre)",13,10,0
szFmtCacheFull db "cache disque : borne 512 Mio atteinte en session, nouveaux stores bornes (remplacements possibles)",13,10,0
szFmtQuiesce db "scan : attente quiescence workers=%u peinture=%u avant reutilisation des entrees",13,10,0
szScanFail db "scan : ECHEC CreateThread ScanThread, dossier non charge",13,10,0
szWorkerFail db "scan : ECHEC CreateThread worker, decodage degrade",13,10,0
szFmtClose db "fermeture demandee : generation incrementee, watchdog arrete=%u, workers restants=%u, sortie processus bornee (ExitProcess), log ferme proprement",13,10,0
szFmtPaintFinal db "peinture finale generation %u : %u peintures, visibles peintes %u/%u fenetre (marges incluses), decodees %u echecs %u",13,10,0
szFmtPaintCells db "peinture cellules : premiere x=%u y=%u, derniere x=%u y=%u, gridStartX=%u, rcPaint %u,%u-%u,%u, partielle=%u",13,10,0
szFmtPaintFail db "peinture : echec double buffer GDI erreur=%u client=%ux%u hdc=%u, retry timer 500 ms",13,10,0
szCacheIndexVer db "v22"
szExcBegin db "EXCEPTION debut (handler entre, detail suit)",13,10,0
szExcBeginLen equ $-szExcBegin-1
szExcHead db "EXCEPTION code=",0
szExcAddr db " adresse=",0
szExcMod db " moduleBase=",0
szExcOff db " offset=",0
szExcAcc db " acces=",0
szExcThread db " thread=",0
szExcSlot db " slot=",0
szExcRip db " rip=",0
szExcRsp db " rsp=",0
szExcRax db " rax=",0
szExcRcx db " rcx=",0
szExcRdx db " rdx=",0
szExcFile db " fichier=",0
szExcTf db "EXCEPTION threadFile",0
szStar db "\*",0
szSlash db "\",0
szDot db ".",0
szJxlDCBadge db "JXL DC",0
szJxlZoomRefusal db "JXL",13,10,"Zoom trop",13,10,"grand",0
szJxlRefusal db "JXL",13,10,"non pris",13,10,"en charge",0
szDotDot db "..",0
szOpen db "open",0
szFmtBlockedOpen db "double-clic refuse (extension executable/script bloquee, ShellExecute non appele) : %s",13,10,0
szEmpty db 0
; IID_IShellItemImageFactory {bcc18b79-ba16-442f-80c4-8a59c30c463b}
iidShellImg dd 0xbcc18b79
 dw 0xba16,0x442f
 db 0x80,0xc4,0x8a,0x59,0xc3,0x0c,0x46,0x3b
%include "formats.inc"

section .bss
alignb 64
entries resq 1 ; reserved once, never relocated until process exit
entryCommitted resd 1
inventoryAllocFailed resd 1
alignb 64
hInst resq 1
hwndMain resq 1
hwndTree resq 1
hwndGrid resq 1
hwndStatus resq 1
hwndNames resq 1
hwndRecurse resq 1
recurseEnabled resd 1
alignb 8
hLog resq 1
gdiToken resq 1
count resd 1
doneCount resd 1
failCount resd 1
alignb 8
queueTicket resq 1             ; high: sequence (odd = publication), low: cursor
queueCount resd 1               ; frozen inventory count for this even ticket
visStart resd 1
visEnd resd 1
firstThumbMs resd 1
cacheBytes resq 1
decodeStart resq 1
generation resd 1
thumbSize resd 1
scrollY resd 1
selIndex resd 1
scanMs resd 1
voyantOn resd 1
working resd 1
voyantState resd 1              ; VOYANT_* calcule par le timer UI
lastVoyantState resd 1          ; dernier etat invalide (-1 au depart)
lastStatusBlocked resd 1        ; transition statut BLOQUE vue par l'UI
blockedGen resd 1               ; generation bloquee declaree, 0 = aucune
blockedReports resd 1           ; declarations+rappels de l'episode
closing resd 1                  ; fermeture demandee : plus aucun log watchdog/scan
watchdogStarted resd 1
watchdogDone resd 1
uiProgressVal resd 1            ; done+fail vus par le timer UI
alignb 8
uiProgressTick resq 1           ; dernier progres vu par l'UI
lastBlockedTick resq 1          ; derniere declaration/rappel BLOQUE
curDir resb 260
exeDir resb 260
logPath resb 300
logOldPath resb 300
threadFile resb WORKER_STORAGE*260
threadIdx resd WORKER_STORAGE                ; index en cours par worker, -1 = libre
threadPhase resd WORKER_STORAGE              ; v32 phase worker (en cours/BLOQUE)
alignb 8
threadBudgetUnits resq WORKER_STORAGE        ; v32 budget dur par fichier
threadBudgetDeadline resq WORKER_STORAGE
threadBlockedIdx resd WORKER_STORAGE         ; dernier index signale bloque par worker
alignb 8
threadStartTick resq WORKER_STORAGE          ; GetTickCount64 de prise du fichier
scanStart resq 1
seenCount resd 1
dirCount resd 1
firstName resb 260
gridRows resd 1
gridCols resd 1
gridStartX resd 1
gridPageRows resd 1
maxScrollY resd 1
wheelRem resd 1
zoomRem resd 1                  ; v38 reste Ctrl+molette (delta < 120)
wheelStuckLogged resd 1         ; post-v44 anomalie molette deja journalisee (episode)
backDC resq 1
backBmp resq 1
backOld resq 1
backW resd 1
backH resd 1
thumbDC resq 1
dirtyValid resd 1
dirtyRect resd 4
lastDone resd 1
lastFail resd 1
lastCount resd 1
paintedW resd 1
paintedH resd 1
paintedCols resd 1
logCols resd 1
logRows resd 1
logMax resd 1
failLogCount resd 1
failLogByReason resd 8 ; lignes echec journalisees par raison (max 16)
; v18 instrumentation + cache + buffers par thread
alignb 64
statsStart:
cntCache resd 1
cntExif resd 1
cntJpeg resd 1
cntPng resd 1
cntGif resd 1
cntNative resd 1
cacheHits resd 1
cacheMiss resd 1
cacheStores resd 1
cacheStoreFails resd 1
cacheStoreDisabled resd 1
cacheStoreLogDone resd 1
dcCacheHits resd 1
dcCacheStores resd 1
dcCacheInvalid resd 1
alignb 8
usCache resq 1
usDecode resq 1
usStore resq 1
usResize resq 1
resizeCount resq 1
paintCount resq 1
paintUs resq 1
paintMaxUs resq 1
paintFullCount resq 1
paintPartialCount resq 1
paintSuppressed resq 1
histo resq 8
usRouteCache resq 1
usRouteExif resq 1
usRouteJpeg resq 1
usRoutePng resq 1
usRouteGif resq 1
usRouteNative resq 1
statsEnd:
cacheReady resd 1
cacheDiskBytes resq 1
dcCacheReady resd 1
alignb 8
dcCacheBytes resq 1
dcCacheLease resq 1
cacheDir resb 300
; v20 serialisation generations + index cache RAM
cacheIndexReady resd 1
cacheIndexComplete resd 1
cacheIndexCount resd 1
scanLock resd 1
reqLock resd 1
workersActive resd 1
workerCount resd 1              ; v43 clamp(processeurs logiques,1,4)
paintActive resd 1
scanQuiesce resd 1
scanAppendActive resd 1          ; inventory can grow, no final perf until complete
scanGen resd 1
scanThumbSize resd 1
scanReqSize resd 1
scanReqReuse resd 1
scanReqRecursive resd 1
scanActiveRecursive resd 1
scanReqAnchorIndex resd 1
scanReqAnchorOffset resd 1
scanReqAnchorOldH resd 1
scanReqAnchorValid resd 1
scanInventoryReady resd 1
scanRefreshPending resd 1
scanActiveDir resb 260
zoomApplyGen resd 1
zoomApplyIndex resd 1
zoomApplyOffset resd 1
zoomApplyOldH resd 1
scanReqDir resb 260
qpcFreq resq 1
scanMtime resq 1
selBrush resq 1
alignb 64
scratch resb WORKER_STORAGE*270336
threadWorkPtr resq WORKER_STORAGE
threadWorkCap resq WORKER_STORAGE
threadPixPtr resq WORKER_STORAGE
threadPixCap resq WORKER_STORAGE
threadFileBufPtr resq WORKER_STORAGE
threadFileBufCap resq WORKER_STORAGE
cacheAsyncEvent resq 1
cacheAsyncThread resq 1
cacheAsyncDone resd 1
alignb 64
extHashPtr resq 1024
extHashVal resd 1024
extHashRoute resb 1024
extHashCheck84 resb 1024       ; signature preflight: ambiguous suffixes only
; v21 etat robustesse
logLock resd 1
excOnce resd 1
excMinOnce resd 1
excDone resd 1
mainThreadId resd 1
scanThreadId resd 1
workerThreadIds resd WORKER_STORAGE
readyCount resd 1
alignb 64
residentBits resq MAXENT/64      ; fixed 128 KiB, stable index, atomic publish/remove
workerWakeEvents resq WORKER_STORAGE          ; one auto-reset event per worker slot, process lifetime
activeDecode resd 1
windowGen resd 1
perfLogged resd 1
svgClaimLog resd 1              ; debuts SVG journalises cette generation
droppedCount resd 1
longPathCount resd 1
scanUnicodeCount resd 1
scanReparseCount resd 1
scanDirErrorCount resd 1
scanProbeSkip84 resd 1
scanProbeUnknown84 resd 1
scanDepthCount resd 1
cacheStoreFullLogged resd 1
paintFailLogged resd 1
paintRetry resd 1
needPaint resd 1
paintForce resd 1
visTerminalPainted resd 1
paintedVisStart resd 1
paintedVisEnd resd 1
paintTick resd 1
paintVisReady resd 1
paintVisTotal resd 1
finalPaintGen resd 1
uiScanDoneGen resd 1            ; UI accepted SCAN_DONE + RecalcGrid/zoom anchor
paintFirstX resd 1
paintFirstY resd 1
paintLastX resd 1
paintLastY resd 1
paintCellsLogged resd 1
lastProgressVal resd 1
alignb 8
lastProgressTick resq 1
lastWatchdogTick resq 1
lastCurrentTick resq 1
lastEvictLogTick resq 1
excCode resq 1
excAddr resq 1
excCtx resq 1
excLen resq 1
excBuf resb 4096
alignb 64
cacheIndexKeys resq CACHE_INDEX_SIZE
cacheIndexState resb CACHE_INDEX_SIZE
alignb 4
cacheIndexBytes resd CACHE_INDEX_SIZE ; committed byte charge, zero = unknown

section .text
global WinMain

; ---------------------------------------------------------------- log
; LogLine(rcx=texte) : ecriture directe non bufferisee, serialisee par
; spinlock (v21 : sans verrou, les WriteFile concurrents sur le meme
; handle se partageaient le pointeur de fichier et des lignes etaient
; ecrasees). Le handler d'exception ne prend JAMAIS ce verrou ; des
; qu'une exception est en cours (excOnce), les logs normaux sont
; abandonnes pour ne pas ecraser la ligne EXCEPTION.
LogLine:
    push rbp
    mov rbp,rsp
    sub rsp,112
    mov [rbp-8],rcx
    cmp qword [hLog],0
    je .done
    cmp dword [excOnce],0
    jne .done
    ; v32 verrou borne : spin court, puis Sleep(1) borne ~200 ms,
    ; puis abandon de la ligne. Avant : spin infini, un thread mort
    ; en tenant logLock gelait workers ET watchdog (piste gen24).
    mov qword [rbp-32],200000
    mov qword [rbp-40],200
.acquire:
    xor eax,eax
    mov edx,1
    lock cmpxchg [logLock],edx
    je .got
    dec qword [rbp-32]
    jnz .spin
    cmp qword [rbp-40],0
    je .done                    ; abandon : jamais de gel sur le log
    dec qword [rbp-40]
    mov qword [rbp-32],200000
    mov ecx,1
    call Sleep
    cmp dword [excOnce],0
    jne .done
.spin:
    pause
    jmp .acquire
.got:
    cmp dword [excOnce],0
    jne .release
    mov rcx,[rbp-8]
    call lstrlenA
    mov [rbp-16],rax
    mov rcx,[hLog]
    mov rdx,[rbp-8]
    mov r8,[rbp-16]
    lea r9,[rbp-24]
    mov qword [rsp+32],0
    call WriteFile
.release:
    mov dword [logLock],0
.done:
    leave
    ret

; ATTENTION v3 : le buffer de sortie doit etre AU-DESSUS du shadow space
; et des arguments pile (rsp+64 mini), sinon wsprintfA ecrase ses propres
; arguments avec le texte produit (bug v2 : compteurs = fragments ASCII).
; LogFmt2(rcx=format, rdx=val1, r8=val2) valeurs sauvees avant lea
LogFmt2:
    push rbp
    mov rbp,rsp
    sub rsp,672
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    lea rcx,[rbp-544]
    mov rdx,[rbp-8]
    mov r8,[rbp-16]
    mov r9,[rbp-24]
    call wsprintfA
    lea rcx,[rbp-544]
    call LogLine
    leave
    ret

; LogFmt4(rcx=format, rdx=v1, r8=v2, r9=v3, [rsp+32]=v4)
LogFmt4:
    push rbp
    mov rbp,rsp
    sub rsp,672
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
    lea rcx,[rbp-544]
    mov rdx,[rbp-8]
    mov r8,[rbp-16]
    mov r9,[rbp-24]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    mov rax,[rbp-40]
    mov [rsp+40],rax
    call wsprintfA
    lea rcx,[rbp-544]
    call LogLine
    leave
    ret

; LogFmt5(rcx=format, rdx=v1, r8=v2, r9=v3, [rsp+32]=v4, [rsp+40]=v5)
LogFmt5:
    push rbp
    mov rbp,rsp
    sub rsp,672
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
    mov rax,[rbp+56]
    mov [rbp-48],rax
    lea rcx,[rbp-544]
    mov rdx,[rbp-8]
    mov r8,[rbp-16]
    mov r9,[rbp-24]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    mov rax,[rbp-40]
    mov [rsp+40],rax
    mov rax,[rbp-48]
    mov [rsp+48],rax
    call wsprintfA
    lea rcx,[rbp-544]
    call LogLine
    leave
    ret

; LogFmt6(rcx=format, rdx=v1, r8=v2, r9=v3, [rsp+32]=v4,[rsp+40]=v5,[rsp+48]=v6,[rsp+56]=v7,[rsp+64]=v8,[rsp+72]=v9)
LogFmt6:
    push rbp
    mov rbp,rsp
    sub rsp,704
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
    mov rax,[rbp+56]
    mov [rbp-48],rax
    mov rax,[rbp+64]
    mov [rbp-56],rax
    mov rax,[rbp+72]
    mov [rbp-64],rax
    mov rax,[rbp+80]
    mov [rbp-72],rax
    mov rax,[rbp+88]
    mov [rbp-80],rax
    mov rax,[rbp+96]
    mov [rbp-88],rax
    lea rcx,[rbp-576]
    mov rdx,[rbp-8]
    mov r8,[rbp-16]
    mov r9,[rbp-24]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    mov rax,[rbp-40]
    mov [rsp+40],rax
    mov rax,[rbp-48]
    mov [rsp+48],rax
    mov rax,[rbp-56]
    mov [rsp+56],rax
    mov rax,[rbp-64]
    mov [rsp+64],rax
    mov rax,[rbp-72]
    mov [rsp+72],rax
    mov rax,[rbp-80]
    mov [rsp+80],rax
    mov rax,[rbp-88]
    mov [rsp+88],rax
    call wsprintfA
    lea rcx,[rbp-576]
    call LogLine
    leave
    ret


; LogFmt8(rcx=format, rdx=v1, r8=v2, r9=v3, [rsp+32..72]=v4..v8)
LogFmt8:
    push rbp
    mov rbp,rsp
    sub rsp,768
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
    mov rax,[rbp+56]
    mov [rbp-48],rax
    mov rax,[rbp+64]
    mov [rbp-56],rax
    mov rax,[rbp+72]
    mov [rbp-64],rax
    mov rax,[rbp+80]
    mov [rbp-72],rax
    lea rcx,[rbp-640]
    mov rdx,[rbp-8]
    mov r8,[rbp-16]
    mov r9,[rbp-24]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    mov rax,[rbp-40]
    mov [rsp+40],rax
    mov rax,[rbp-48]
    mov [rsp+48],rax
    mov rax,[rbp-56]
    mov [rsp+56],rax
    mov rax,[rbp-64]
    mov [rsp+64],rax
    mov rax,[rbp-72]
    mov [rsp+72],rax
    call wsprintfA
    lea rcx,[rbp-640]
    call LogLine
    leave
    ret

; LogFmt10(rcx=format, rdx=v1, r8=v2, r9=v3, [rsp+32..80]=v4..v10) v25
LogFmt10:
    push rbp
    mov rbp,rsp
    sub rsp,832
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
    mov rax,[rbp+56]
    mov [rbp-48],rax
    mov rax,[rbp+64]
    mov [rbp-56],rax
    mov rax,[rbp+72]
    mov [rbp-64],rax
    mov rax,[rbp+80]
    mov [rbp-72],rax
    mov rax,[rbp+88]
    mov [rbp-80],rax
    mov rax,[rbp+96]
    mov [rbp-88],rax
    lea rcx,[rbp-704]
    mov rdx,[rbp-8]
    mov r8,[rbp-16]
    mov r9,[rbp-24]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    mov rax,[rbp-40]
    mov [rsp+40],rax
    mov rax,[rbp-48]
    mov [rsp+48],rax
    mov rax,[rbp-56]
    mov [rsp+56],rax
    mov rax,[rbp-64]
    mov [rsp+64],rax
    mov rax,[rbp-72]
    mov [rsp+72],rax
    mov rax,[rbp-80]
    mov [rsp+80],rax
    mov rax,[rbp-88]
    mov [rsp+88],rax
    call wsprintfA
    lea rcx,[rbp-704]
    call LogLine
    leave
    ret

; LogFmt12(rcx=format, rdx=v1, r8=v2, r9=v3, [rsp+32..104]=v4..v12)
; post-v29 : ligne "en cours" du watchdog (12 valeurs).
LogFmt12:
    push rbp
    mov rbp,rsp
    sub rsp,896
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
    mov rax,[rbp+56]
    mov [rbp-48],rax
    mov rax,[rbp+64]
    mov [rbp-56],rax
    mov rax,[rbp+72]
    mov [rbp-64],rax
    mov rax,[rbp+80]
    mov [rbp-72],rax
    mov rax,[rbp+88]
    mov [rbp-80],rax
    mov rax,[rbp+96]
    mov [rbp-88],rax
    mov rax,[rbp+104]
    mov [rbp-96],rax
    mov rax,[rbp+112]
    mov [rbp-104],rax
    lea rcx,[rbp-768]
    mov rdx,[rbp-8]
    mov r8,[rbp-16]
    mov r9,[rbp-24]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    mov rax,[rbp-40]
    mov [rsp+40],rax
    mov rax,[rbp-48]
    mov [rsp+48],rax
    mov rax,[rbp-56]
    mov [rsp+56],rax
    mov rax,[rbp-64]
    mov [rsp+64],rax
    mov rax,[rbp-72]
    mov [rsp+72],rax
    mov rax,[rbp-80]
    mov [rsp+80],rax
    mov rax,[rbp-88]
    mov [rsp+88],rax
    mov rax,[rbp-96]
    mov [rsp+96],rax
    mov rax,[rbp-104]
    mov [rsp+104],rax
    call wsprintfA
    lea rcx,[rbp-768]
    call LogLine
    leave
    ret

; ExcHandler v21 durci. Faiblesses v20 : wsprintfA + lstrlenA sur pile
; (1152 o), toujours threadFile[0] quel que soit le thread fautif, aucun
; module/offset/acces, et un second defaut dans le handler (pile
; corrompue, debordement du buffer wsprintf par un %s non termine)
; tuait le processus sans aucune ligne - exactement le symptome Camera.
; v21 : buffer statique prealloue, formatage manuel borne, aucun verrou,
; aucune allocation, aucun wsprintf/lstrlen, cadre pile minimal (192 o,
; aide si stack overflow), garde de reentrance atomique, une seule
; WriteFile non bufferisee + FlushFileBuffers. Ligne : code, adresse,
; base module + offset (VirtualQuery), type/adresse d'acces si AV,
; thread fautif + slot worker, registres RIP/RSP/RAX/RCX/RDX du
; contexte, fichier courant du slot, puis les 4 threadFile.
; Limite honnete : un fastfail (corruption de tas 0xC0000409) contourne
; SetUnhandledExceptionFilter par construction Windows ; le watchdog
; (fichiers en cours toutes les 5 s) couvre alors la localisation.
; Helpers feuilles : registres volatils seulement, excLen borne a 2000.
ExcAppendChar:                  ; al = caractere
    mov rcx,[excLen]
    cmp rcx,4050
    jae .full
    lea rdx,[excBuf]
    mov [rdx+rcx],al
    inc rcx
    mov [excLen],rcx
.full:
    ret
ExcAppendStr:                   ; rsi = chaine terminee par 0, max 300
    xor ecx,ecx
.loop:
    cmp ecx,300
    jae .done
    movzx eax,byte [rsi+rcx]
    test eax,eax
    jz .done
    cmp eax,13
    je .done
    cmp eax,10
    je .done
    push rcx
    push rsi
    call ExcAppendChar
    pop rsi
    pop rcx
    inc rcx
    jmp .loop
.done:
    ret
ExcAppendHexVal:                ; rax = valeur, ecx = nombre de chiffres
    mov r9,rax                  ; valeur preservee (volatile, aucun call
    mov r8,rcx                  ; autre que ExcAppendChar qui garde r8/r9)
    dec r8
    shl r8,2                    ; decalage du chiffre de poids fort
.loop:
    mov rdx,r9
    mov rcx,r8
    shr rdx,cl
    and edx,15
    lea rcx,[szHexDigits]
    movzx eax,byte [rcx+rdx]
    call ExcAppendChar          ; ecrase rax/rcx/rdx seulement
    sub r8,4
    jns .loop
    ret
ExcAppendDec:                   ; rax = valeur non signee 32 bits
    sub rsp,40
    lea rsi,[rsp+32]
    mov byte [rsi],0
    mov ecx,10
    test rax,rax
    jnz .loop
    dec rsi
    mov byte [rsi],'0'
    jmp .emit
.loop:
    test rax,rax
    jz .emit
    xor edx,edx
    div rcx
    add edx,'0'
    dec rsi
    mov [rsi],dl
    jmp .loop
.emit:
    call ExcAppendStr
    add rsp,40
    ret
ExcWriteBuf:                    ; v28 WriteFile+Flush excBuf, sans verrou
    cmp qword [hLog],0
    je .done
    cmp qword [excLen],0
    je .done
    sub rsp,56
    mov rcx,[hLog]
    lea rdx,[excBuf]
    mov r8,[excLen]
    lea r9,[rsp+40]
    mov qword [rsp+32],0
    call WriteFile
    mov rcx,[hLog]
    call FlushFileBuffers
    add rsp,56
.done:
    ret
; v32 ExcVeh : Vectored Exception Handler, codes fatals seulement.
; Le filtre unhandled seul peut etre contourne ou laisse WER/dialogue
; suspendre le processus (log coupe sans EXCEPTION, gen24). Le VEH
; voit l'exception en premier ; codes non fatals = CONTINUE_SEARCH.
ExcVeh:
    mov rax,[rcx]               ; EXCEPTION_RECORD*
    test rax,rax
    jz .search
    mov eax,[rax]               ; ExceptionCode
    cmp eax,0xC0000005          ; access violation
    je ExcHandler
    cmp eax,0xC00000FD          ; stack overflow
    je ExcHandler
    cmp eax,0xC000001D          ; illegal instruction
    je ExcHandler
    cmp eax,0xC0000094          ; integer divide by zero
    je ExcHandler
    cmp eax,0xC0000095          ; integer overflow
    je ExcHandler
    cmp eax,0xC0000006          ; in-page error
    je ExcHandler
    cmp eax,0xC0000374          ; heap corruption
    je ExcHandler
    cmp eax,0xC0000409          ; stack buffer overrun / fastfail si livre
    je ExcHandler
    cmp eax,0xC0000025          ; noncontinuable exception
    je ExcHandler
.search:
    xor eax,eax                 ; EXCEPTION_CONTINUE_SEARCH
    ret

ExcHandler:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx             ; EXCEPTION_POINTERS*
    ; v32 ecriture minimale IMMEDIATE : chaine constante, longueur
    ; fixe, WriteFile direct, avant garde de reentrance et avant
    ; tout formatage/etat partage (excLen/excBuf). Une seule fois
    ; (excMinOnce) pour eviter la recursion si WriteFile fautif.
    xor eax,eax
    mov edx,1
    lock cmpxchg [excMinOnce],edx
    jne .minskip
    cmp qword [hLog],0
    je .minskip
    mov rcx,[hLog]
    lea rdx,[szExcBegin]
    mov r8,szExcBeginLen
    lea r9,[rbp-64]
    mov qword [rsp+32],0
    call WriteFile
    mov rcx,[hLog]
    call FlushFileBuffers
.minskip:
    ; garde de reentrance : un second defaut dans le handler sort
    ; immediatement (la premiere ligne, si ecrite, reste la reference)
    xor eax,eax
    mov edx,1
    lock cmpxchg [excOnce],edx
    je .first
    ; v28 : second defaut simultane : attendre que le premier thread
    ; ecrive sa ligne EXCEPTION (excDone), borne ~2 s, au lieu de
    ; ExitProcess immediat qui masquait la ligne (crash v27).
    mov qword [rbp-56],200
.waitfirst:
    cmp dword [excDone],0
    jne .giveup
    mov ecx,10
    call Sleep
    dec qword [rbp-56]
    jnz .waitfirst
.giveup:
    mov ecx,0xC0000005
    call ExitProcess
.first:
    ; post-v29 : ligne minimale AVANT toute lecture de
    ; EXCEPTION_POINTERS/RECORD : si le handler meurt ensuite
    ; (pile, VirtualQuery, WriteFile), au moins cette ligne reste.
    ; Le log est en FILE_APPEND_DATA + FILE_FLAG_WRITE_THROUGH :
    ; chaque WriteFile est synchrone disque, aucun buffer a perdre.
    mov qword [excLen],0
    mov rax,[rbp-8]
    test rax,rax
    jz .write
    mov rax,[rax]               ; EXCEPTION_RECORD*
    test rax,rax
    jz .write
    mov [rbp-16],rax
    mov eax,[rax]
    mov [excCode],rax
    mov rax,[rbp-16]
    mov rax,[rax+16]            ; ExceptionAddress
    mov [excAddr],rax
    mov rax,[rbp-8]
    mov rax,[rax+8]             ; CONTEXT*
    mov [excCtx],rax
    lea rsi,[szExcHead]
    call ExcAppendStr
    mov rax,[excCode]
    mov ecx,8
    call ExcAppendHexVal
    lea rsi,[szExcAddr]
    call ExcAppendStr
    mov rax,[excAddr]
    mov ecx,16
    call ExcAppendHexVal
    ; v28 ligne minimale durable avant VirtualQuery (peut bloquer)
    mov eax,13
    call ExcAppendChar
    mov eax,10
    call ExcAppendChar
    call ExcWriteBuf
    mov qword [excLen],0
    lea rsi,[szExcHead]
    call ExcAppendStr
    mov rax,[excCode]
    mov ecx,8
    call ExcAppendHexVal
    lea rsi,[szExcAddr]
    call ExcAppendStr
    mov rax,[excAddr]
    mov ecx,16
    call ExcAppendHexVal
    ; module : VirtualQuery(adresse) -> AllocationBase a +8
    mov qword [rbp-24],0
    mov rcx,[excAddr]
    lea rdx,[rbp-128]           ; MEMORY_BASIC_INFORMATION (48 o)
    mov r8,48
    call VirtualQuery
    test rax,rax
    jz .nomod
    mov rax,[rbp-128+8]
    mov [rbp-24],rax
.nomod:
    lea rsi,[szExcMod]
    call ExcAppendStr
    mov rax,[rbp-24]
    mov ecx,16
    call ExcAppendHexVal
    lea rsi,[szExcOff]
    call ExcAppendStr
    mov rax,[excAddr]
    sub rax,[rbp-24]
    mov ecx,16
    call ExcAppendHexVal
    ; acces fautif si NumberParameters >= 2 (AV : type + adresse)
    mov rax,[rbp-16]
    cmp dword [rax+24],2
    jb .noacc
    lea rsi,[szExcAcc]
    call ExcAppendStr
    mov rax,[rbp-16]
    mov rax,[rax+32]            ; 0 lecture, 1 ecriture, 8 execution
    cmp rax,1
    je .accw
    cmp rax,8
    je .accx
    mov eax,'R'
    jmp .accemit
.accw:
    mov eax,'W'
    jmp .accemit
.accx:
    mov eax,'X'
.accemit:
    call ExcAppendChar
    mov eax,'@'
    call ExcAppendChar
    mov rax,[rbp-16]
    mov rax,[rax+40]
    mov ecx,16
    call ExcAppendHexVal
.noacc:
    call GetCurrentThreadId
    mov [rbp-32],rax
    lea rsi,[szExcThread]
    call ExcAppendStr
    mov rax,[rbp-32]
    call ExcAppendDec
    ; slot : 0..3 worker, 8 scan, 9 principal, -1 inconnu
    mov qword [rbp-40],-1
    mov eax,[rbp-32]
    cmp eax,[mainThreadId]
    jne .notmain
    mov qword [rbp-40],17
.notmain:
    cmp eax,[scanThreadId]
    jne .notscan
    mov qword [rbp-40],16
.notscan:
    xor ecx,ecx
.slotloop:
    cmp ecx,WORKER_LIMIT
    jae .slotdone
    lea rax,[workerThreadIds]
    mov eax,[rax+rcx*4]
    cmp eax,[rbp-32]
    jne .slotnext
    mov [rbp-40],rcx
.slotnext:
    inc rcx
    jmp .slotloop
.slotdone:
    lea rsi,[szExcSlot]
    call ExcAppendStr
    mov rax,[rbp-40]
    cmp rax,0
    jge .slotpos
    mov eax,'-'
    call ExcAppendChar
    mov eax,'1'
    call ExcAppendChar
    jmp .regs
.slotpos:
    call ExcAppendDec
.regs:
    cmp qword [excCtx],0
    je .file
    lea rsi,[szExcRip]
    call ExcAppendStr
    mov rax,[excCtx]
    mov rax,[rax+0xF8]          ; CONTEXT.Rip
    mov ecx,16
    call ExcAppendHexVal
    lea rsi,[szExcRsp]
    call ExcAppendStr
    mov rax,[excCtx]
    mov rax,[rax+0x98]          ; Rsp
    mov ecx,16
    call ExcAppendHexVal
    lea rsi,[szExcRax]
    call ExcAppendStr
    mov rax,[excCtx]
    mov rax,[rax+0x78]          ; Rax
    mov ecx,16
    call ExcAppendHexVal
    lea rsi,[szExcRcx]
    call ExcAppendStr
    mov rax,[excCtx]
    mov rax,[rax+0x80]          ; Rcx
    mov ecx,16
    call ExcAppendHexVal
    lea rsi,[szExcRdx]
    call ExcAppendStr
    mov rax,[excCtx]
    mov rax,[rax+0x88]          ; Rdx
    mov ecx,16
    call ExcAppendHexVal
.file:
    lea rsi,[szExcFile]
    call ExcAppendStr
    mov rax,[rbp-40]
    cmp rax,0
    jl .nofile
    cmp rax,WORKER_LIMIT
    jae .nofile
    imul rax,260
    lea rsi,[threadFile]
    add rsi,rax
    call ExcAppendStr
    jmp .allfiles
.nofile:
    mov eax,'-'
    call ExcAppendChar
.allfiles:
    mov eax,13
    call ExcAppendChar
    mov eax,10
    call ExcAppendChar
    xor r10d,r10d
.tfloop:
    cmp r10d,WORKER_LIMIT
    jae .write
    lea rsi,[szExcTf]
    call ExcAppendStr
    mov eax,r10d
    call ExcAppendDec
    mov eax,'='
    call ExcAppendChar
    mov rax,r10
    imul rax,260
    lea rsi,[threadFile]
    add rsi,rax
    push r10
    call ExcAppendStr
    pop r10
    mov eax,13
    call ExcAppendChar
    mov eax,10
    call ExcAppendChar
    inc r10d
    jmp .tfloop
.write:
    call ExcWriteBuf
    mov dword [excDone],1
    ; v32 sortie franche apres rapport : CONTINUE_SEARCH laissait
    ; WER/dialogue/processus suspendu possibles (log coupe).
    mov ecx,[excCode]
    test ecx,ecx
    jnz .exitcode
    mov ecx,0xC0000005
.exitcode:
    call ExitProcess
.done:
    xor eax,eax
    leave
    ret

CpuCheck:
    push rbp
    mov rbp,rsp
    sub rsp,112
    mov [rbp-8],rbx
    xor eax,eax
    cpuid
    cmp eax,7
    jb .no
    mov eax,7
    xor ecx,ecx
    cpuid
    ; EBX: BMI1 bit3, AVX2 bit5, BMI2 bit8
    mov eax,ebx
    and eax,(1<<3)|(1<<5)|(1<<8)
    cmp eax,(1<<3)|(1<<5)|(1<<8)
    jne .no
    mov eax,1
    cpuid
    ; ECX: SSE4.2 bit20, POPCNT23, AES25, OSXSAVE27, AVX28, F16C29, RDRAND30
    mov eax,ecx
    and eax,(1<<12)|(1<<20)|(1<<22)|(1<<23)|(1<<27)|(1<<28)|(1<<29)
    cmp eax,(1<<12)|(1<<20)|(1<<22)|(1<<23)|(1<<27)|(1<<28)|(1<<29)
    jne .no
    xor ecx,ecx
    xgetbv
    and eax,6
    cmp eax,6
    jne .no
    mov eax,0x80000000
    cpuid
    cmp eax,0x80000001
    jb .no
    mov eax,0x80000001
    cpuid
    test ecx,1<<5
    jz .no
    mov rbx,[rbp-8]
    mov eax,1
    leave
    ret
.no:
    mov rbx,[rbp-8]
    xor eax,eax
    leave
    ret

; ------------------------------------------------------------ utilitaires
; StrCopyBounded(rcx=dst, rdx=src, r8=max)
StrCopyBounded:
    push rbp
    mov rbp,rsp
    sub rsp,112
    call lstrcpynA
    leave
    ret

; ---------------------------------------------------------------- v18 perf
; NowUs -> rax microsecondes (QueryPerformanceCounter)
NowUs:
    push rbp
    mov rbp,rsp
    sub rsp,64
    lea rcx,[rbp-16]
    call QueryPerformanceCounter
    cmp qword [qpcFreq],0
    je .zero
    mov rax,[rbp-16]
    xor edx,edx
    div qword [qpcFreq]
    mov [rbp-24],rax
    mov rax,rdx
    mov rcx,1000000
    mul rcx
    div qword [qpcFreq]
    mov rcx,[rbp-24]
    imul rcx,1000000
    add rax,rcx
    leave
    ret
.zero:
    xor eax,eax
    leave
    ret

%include "profile.inc"

; ScratchBuf(rcx=entree) -> rax buffer 256 Kio du thread (tid en +340)
ScratchBuf:
    mov eax,[rcx+340]
    and eax,WORKER_MASK
    imul rax,270336
    lea rcx,[scratch]
    add rax,rcx
    ret

; BuildExtHash : table de hachage des extensions (scan rapide)
BuildExtHash:
    push rbp
    mov rbp,rsp
    sub rsp,128
    lea rax,[fmtTable]
    mov [rbp-8],rax
.loop:
    mov rax,[rbp-8]
    lea rcx,[fmtTableEnd]
    cmp rax,rcx
    jae .done
    mov [rbp-16],rax
    ; longueur + hash FNV-1a 32
    mov eax,2166136261
    mov [rbp-24],rax
    xor r10d,r10d
.hashloop:
    mov rcx,[rbp-16]
    movzx eax,byte [rcx+r10]
    test eax,eax
    jz .hashdone
    xor [rbp-24],rax
    mov rax,[rbp-24]
    imul rax,16777619
    mov [rbp-24],rax
    inc r10
    jmp .hashloop
.hashdone:
    mov [rbp-32],r10
    mov rax,[rbp-24]
    and eax,1023
    mov [rbp-40],rax
.probe:
    lea rcx,[extHashPtr]
    mov rax,[rbp-40]
    cmp qword [rcx+rax*8],0
    je .insert
    inc qword [rbp-40]
    and qword [rbp-40],1023
    jmp .probe
.insert:
    lea rcx,[extHashPtr]
    mov rax,[rbp-40]
    mov rdx,[rbp-16]
    mov [rcx+rax*8],rdx
    lea rcx,[extHashVal]
    mov rdx,[rbp-24]
    mov [rcx+rax*4],edx
    mov rcx,[rbp-16]
    add rcx,[rbp-32]
    movzx edx,byte [rcx+1]
    lea rcx,[extHashRoute]
    mov [rcx+rax],dl
    mov rcx,[rbp-16]              ; classify once per format, not per filename
    mov edx,[rbp-32]
    call ScanAmbiguousExt84
    mov rcx,[rbp-40]
    lea rdx,[extHashCheck84]
    mov [rdx+rcx],al
    mov rax,[rbp-32]
    add rax,2
    add [rbp-8],rax
    jmp .loop
.done:
    leave
    ret


; ------------------------------------------------------------ index cache RAM v20
; Table de hachage ouverte (adressage ouvert, sondage lineaire) des cles
; presentes dans cache-vignettes\. Construite pendant l'enumeration unique
; de PruneCache au demarrage, mise a jour apres chaque CacheStore reussi,
; purge retire ses cles. Etats par slot : 0 vide, 1 occupe, 2 tombe
; (purge), 3 reserve en cours d'insertion (publication atomique).
; Consultation RAM avant tout acces disque : absent + index complet =>
; miss sans CreateFile. Si la table sature (complet=0), repli disque v19.
; Aucun nouvel import : instructions atomiques x86 uniquement.
; CacheIndexSlot(rcx=cle) -> rax slot (feuille, volatils seulement)
CacheIndexSlot:
    mov rax,rcx
    mov rdx,rcx
    shr rdx,33
    xor rax,rdx
    mov rdx,rax
    shr rdx,29
    xor rax,rdx
    and rax,CACHE_INDEX_MASK
    ret

; CacheIndexContains(rcx=cle) -> eax 1 present / 0 absent, edx charged bytes/0 unknown
CacheIndexContains:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    call CacheIndexSlot
    mov [rbp-16],rax
    mov qword [rbp-24],0
.loop:
    cmp qword [rbp-24],CACHE_INDEX_SIZE
    jae .absent
    lea rcx,[cacheIndexState]
    mov rax,[rbp-16]
    movzx eax,byte [rcx+rax]
    test eax,eax
    jz .absent
    cmp eax,1
    jne .next
    lea rcx,[cacheIndexKeys]
    mov rax,[rbp-16]
    mov rax,[rcx+rax*8]
    cmp rax,[rbp-8]
    je .present
.next:
    inc qword [rbp-16]
    and qword [rbp-16],CACHE_INDEX_MASK
    inc qword [rbp-24]
    jmp .loop
.present:
    lea rdx,[cacheIndexBytes]
    mov rax,[rbp-16]
    mov edx,[rdx+rax*4]
    mov eax,1
    leave
    ret
.absent:
    xor edx,edx
    xor eax,eax
    leave
    ret

; CacheIndexInsert(rcx=cle, edx=bytes charged/0 unknown) -> eax 1 nouveau / 0 deja present / -1 plein
; Sursaut concurrent : reservation du slot par lock cmpxchg (etat 3),
; ecriture de la cle, publication par lock xchg (etat 1). Un lecteur qui
; croise un etat 3 continue son sondage : au pire faux negatif transitoire
; (decodage refait), jamais faux positif.
CacheIndexInsert:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov [rbp-56],edx ; exact bytes charged by the only writer/startup
    mov qword [rbp-48],0        ; v21 : borne anti-livelock
.restart:
    inc qword [rbp-48]
    cmp qword [rbp-48],100000
    jae .full
    mov rcx,[rbp-8]
    call CacheIndexSlot
    mov [rbp-16],rax
    mov qword [rbp-24],0
    mov qword [rbp-32],-1
.loop:
    cmp qword [rbp-24],CACHE_INDEX_SIZE
    jae .exhausted
    lea rcx,[cacheIndexState]
    mov rax,[rbp-16]
    movzx eax,byte [rcx+rax]
    test eax,eax
    jz .claimempty
    cmp eax,2
    je .tomb
    cmp eax,3
    je .claimed
    lea rcx,[cacheIndexKeys]
    mov rax,[rbp-16]
    mov rax,[rcx+rax*8]
    cmp rax,[rbp-8]
    je .already
    jmp .next
.tomb:
    cmp qword [rbp-32],-1
    jne .next
    mov rax,[rbp-16]
    mov [rbp-32],rax
    jmp .next
.claimed:
    pause
    jmp .restart
.next:
    inc qword [rbp-16]
    and qword [rbp-16],CACHE_INDEX_MASK
    inc qword [rbp-24]
    jmp .loop
.claimempty:
    mov rax,[rbp-16]
    cmp qword [rbp-32],-1
    je .claim
    mov rax,[rbp-32]
    jmp .claim
.exhausted:
    cmp qword [rbp-32],-1
    je .full
    mov rax,[rbp-32]
.claim:
    mov [rbp-40],rax
    lea rcx,[cacheIndexState]
    add rcx,rax
    movzx eax,byte [rcx]
    mov dl,3
    lock cmpxchg [rcx],dl
    jne .restart
    lea rcx,[cacheIndexKeys]
    mov rax,[rbp-40]
    mov rdx,[rbp-8]
    mov [rcx+rax*8],rdx
    lea rcx,[cacheIndexBytes]
    mov edx,[rbp-56]
    mov [rcx+rax*4],edx
    lea rcx,[cacheIndexState]
    add rcx,rax
    mov al,1
    lock xchg [rcx],al
    lock inc dword [cacheIndexCount]
    mov eax,1
    leave
    ret
.already:
    lea rcx,[cacheIndexBytes]
    mov rax,[rbp-16]
    mov edx,[rbp-56]
    mov [rcx+rax*4],edx
    xor eax,eax
    leave
    ret
.full:
    mov dword [cacheIndexComplete],0
    mov eax,-1
    leave
    ret

; CacheIndexRemove(rcx=cle) -> eax 1 retire / 0 absent (purge demarrage)
CacheIndexRemove:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    call CacheIndexSlot
    mov [rbp-16],rax
    mov qword [rbp-24],0
.loop:
    cmp qword [rbp-24],CACHE_INDEX_SIZE
    jae .absent
    lea rcx,[cacheIndexState]
    mov rax,[rbp-16]
    movzx eax,byte [rcx+rax]
    test eax,eax
    jz .absent
    cmp eax,1
    jne .next
    lea rcx,[cacheIndexKeys]
    mov rax,[rbp-16]
    mov rax,[rcx+rax*8]
    cmp rax,[rbp-8]
    je .found
.next:
    inc qword [rbp-16]
    and qword [rbp-16],CACHE_INDEX_MASK
    inc qword [rbp-24]
    jmp .loop
.found:
    lea rcx,[cacheIndexState]
    mov rax,[rbp-16]
    add rcx,rax
    mov al,2
    lock xchg [rcx],al
    lock dec dword [cacheIndexCount]
    mov eax,1
    leave
    ret
.absent:
    xor eax,eax
    leave
    ret

; ParseCacheName(rcx=nom) -> rax cle, edx 1 si "16 hex .v18" exact sinon 0
; Feuille, registres volatils seulement.
ParseCacheName:
    xor r10d,r10d
    xor eax,eax
.loop:
    cmp r10d,16
    jae .ext
    movzx r8d,byte [rcx+r10]
    cmp r8d,'0'
    jb .bad
    cmp r8d,'9'
    jbe .digit
    cmp r8d,'A'
    jb .bad
    cmp r8d,'F'
    jbe .upper
    cmp r8d,'a'
    jb .bad
    cmp r8d,'f'
    ja .bad
    lea r9d,[r8-('a'-10)]
    jmp .mix
.digit:
    lea r9d,[r8-'0']
    jmp .mix
.upper:
    lea r9d,[r8-('A'-10)]
.mix:
    shl rax,4
    or rax,r9
    inc r10d
    jmp .loop
.ext:
    cmp dword [rcx+16],0x3831762E
    jne .bad
    cmp byte [rcx+20],0
    jne .bad
    mov edx,1
    ret
.bad:
    xor eax,eax
    xor edx,edx
    ret

; ------------------------------------------------------------ cache disque
; Cle FNV-1a 64 : chemin minuscule + taille + date + taille vignette.
; Fichier : en-tete 32 o (magic NV18, w, h, thumbSize) + BGRA brut.
; Validation stricte magic/dimensions/taille exacte : un fichier partiel
; ou perime est un miss, jamais une image fausse.
%include "thumb_job.inc"

; Current UI generation and size must match a claimed job.
ThumbJobCurrent:
    mov edx,[generation]
    mov r8d,[thumbSize]
    jmp ThumbJobMatches

CacheKey:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-8],rcx
    mov rax,14695981039346656037
    mov rcx,1099511628211
    mov [rbp-16],rcx
    mov r11,[rbp-8]
    add r11,E_PATH
    xor r10d,r10d
.pathloop:
    movzx edx,byte [r11+r10]
    test edx,edx
    jz .pathdone
    cmp edx,'A'
    jb .mix
    cmp edx,'Z'
    ja .mix
    add edx,32
.mix:
    xor rax,rdx
    imul rax,[rbp-16]
    inc r10
    jmp .pathloop
.pathdone:
    mov rdx,[rbp-8]
    mov rdx,[rdx+E_SIZE]
    mov ecx,8
.mixsize:
    xor al,dl
    imul rax,[rbp-16]
    shr rdx,8
    dec ecx
    jnz .mixsize
    mov rdx,[rbp-8]
    mov rdx,[rdx+24]
    mov ecx,8
.mixmtime:
    xor al,dl
    imul rax,[rbp-16]
    shr rdx,8
    dec ecx
    jnz .mixmtime
    mov rdx,[rbp-8]
    mov edx,[rdx+E_JOB_SIZE]
    mov ecx,4
.mixthumb:
    xor al,dl
    imul rax,[rbp-16]
    shr rdx,8
    dec ecx
    jnz .mixthumb
    leave
    ret

; CachePathKey(rcx=cle, rdx=buffer 320) v20 : hex manuel, aucun wsprintf
CachePathKey:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov [rbp-24],rcx
    mov [rbp-16],rdx
    mov [rbp-32],rsi
    mov [rbp-40],rdi
    mov rdi,[rbp-16]
    lea rsi,[cacheDir]
    xor ecx,ecx
.copy:
    movzx eax,byte [rsi+rcx]
    test eax,eax
    jz .copydone
    mov [rdi+rcx],al
    inc rcx
    jmp .copy
.copydone:
    lea rdi,[rdi+rcx]
    mov rax,[rbp-24]
    mov r10d,15
.hex:
    mov rdx,rax
    and edx,15
    lea rcx,[szHexDigits]
    movzx edx,byte [rcx+rdx]
    mov [rdi+r10],dl
    shr rax,4
    dec r10d
    jns .hex
    lea rsi,[szCacheExt]
    xor ecx,ecx
.ext:
    movzx eax,byte [rsi+rcx]
    mov [rdi+rcx+16],al
    test eax,eax
    jz .done
    inc rcx
    jmp .ext
.done:
    mov rsi,[rbp-32]
    mov rdi,[rbp-40]
    leave
    ret

%include "thumb_checker.inc"

; BgraToBitmap(rcx=buf, edx=w, r8d=h, r9=entry or 0) -> HBITMAP
BgraToBitmap:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-56],r9               ; caller entry for failure diagnostics
    test rcx,rcx
    jz .badsize
    cmp edx,1
    jb .badsize
    cmp edx,256
    ja .badsize
    cmp r8d,1
    jb .badsize
    cmp r8d,256
    ja .badsize
    test r9,r9
    jz .upload
    cmp dword [r9+E_ALPHA],1
    jne .upload
    ; bounded, per-worker buffer: raw scratch remains immutable for cache
    mov eax,[r9+340]
    and eax,WORKER_MASK
    shl eax,18
    lea r9,[checkerDisplay]
    add r9,rax
    call ThumbCheckerBgra
    mov [rbp-8],rax
.upload:
    lea rdi,[rbp-128]
    vpxor ymm0,ymm0,ymm0
    vmovdqu [rdi],ymm0
    vmovdqu [rdi+32],ymm0
    vzeroupper
    mov dword [rdi],40
    mov eax,[rbp-16]
    mov [rdi+4],eax
    mov eax,[rbp-24]
    neg eax
    mov [rdi+8],eax
    mov word [rdi+12],1
    mov word [rdi+14],32
    xor ecx,ecx
    call GetDC
    mov [rbp-32],rax
    test rax,rax
    jz .dcfailed
    mov rcx,rax
    mov edx,[rbp-16]
    mov r8d,[rbp-24]
    call CreateCompatibleBitmap
    mov [rbp-40],rax
    test rax,rax
    jz .relfail
    mov rcx,[rbp-32]
    mov rdx,[rbp-40]
    xor r8d,r8d
    mov r9d,[rbp-24]
    mov rax,[rbp-8]
    mov [rsp+32],rax
    lea rax,[rbp-128]
    mov [rsp+40],rax
    mov qword [rsp+48],0
    call SetDIBits
    mov [rbp-48],eax             ; Win32 returns a count of scanlines
    xor ecx,ecx                   ; ReleaseDC(NULL, hdc), same HWND as GetDC
    mov rdx,[rbp-32]
    call ReleaseDC
    mov eax,[rbp-48]
    cmp eax,[rbp-24]
    je .dibok
    mov rcx,[rbp-40]
    call DeleteObject             ; failed/partial bitmap must not enter cache
    mov eax,5                    ; reason 5 detail 5: SetDIBits short or failed
    mov edx,[rbp-48]
    jmp .record
.dibok:
    mov rax,[rbp-40]
    leave
    ret
.relfail:
    xor ecx,ecx                   ; ReleaseDC(NULL, hdc) also on failure
    mov rdx,[rbp-32]
    call ReleaseDC
    mov eax,4                    ; CreateCompatibleBitmap
    jmp .recordzero
.dcfailed:
    mov eax,3                    ; GetDC(NULL)
    jmp .recordzero
.badsize:
    mov eax,2                    ; incompatible upload input/dimensions
.recordzero:
    xor edx,edx
.record:
    mov rcx,[rbp-56]
    test rcx,rcx
    jz .fail
    mov [rcx+368],eax
    mov eax,[rbp-24]
    mov [rcx+372],eax             ; requested height in lines
    mov [rcx+376],edx             ; actual lines (only for SetDIBits)
.fail:
    xor eax,eax
    leave
    ret

; CacheLoad(rcx=entree) -> HBITMAP ou 0
; v19 : une seule ReadFile en-tete+pixels dans le scratch du thread.
CacheLoad:
    push rbp
    mov rbp,rsp
    sub rsp,640
    mov [rbp-8],rcx
    mov qword [rbp-16],0
    call ThumbJobCurrent
    test eax,eax
    jz .fail
    cmp dword [cacheReady],0
    je .fail
    mov rcx,[rbp-8]
    call CacheKey
    mov [rbp-80],rax
    cmp dword [cacheIndexReady],0
    je .disk
    cmp dword [cacheIndexComplete],0
    je .disk
    mov rcx,rax
    call CacheIndexContains
    test eax,eax
    jz .fail
.disk:
    mov rcx,[rbp-80]
    lea rdx,[rbp-400]
    call CachePathKey
    lea rcx,[rbp-400]
    mov edx,GENERIC_READ
    mov r8d,3
    xor r9d,r9d
    mov qword [rsp+32],OPEN_EXISTING
    mov qword [rsp+40],0x08000000  ; FILE_FLAG_SEQUENTIAL_SCAN
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .fail
    mov [rbp-16],rax
    mov rcx,rax
    lea rdx,[rbp-24]
    call GetFileSizeEx
    test eax,eax
    jz .closefail
    cmp qword [rbp-24],36
    jb .closefail
    cmp qword [rbp-24],262176
    ja .closefail
    mov rcx,[rbp-8]
    call ScratchBuf
    mov [rbp-64],rax
    mov rcx,[rbp-16]
    mov rdx,rax
    mov r8,[rbp-24]
    mov qword [rbp-48],0        ; v33 ReadFile ecrit un DWORD : zeroer le qword
    lea r9,[rbp-48]
    mov qword [rsp+32],0
    call ReadFile
    test eax,eax
    jz .closefail
    mov rax,[rbp-24]
    cmp [rbp-48],rax
    jne .closefail
    mov rcx,[rbp-16]
    call CloseHandle
    mov qword [rbp-16],0
    mov rax,[rbp-64]
    cmp dword [rax],0x3831564E
    jne .fail
    cmp dword [rax+16],RENDER_VERSION
    jne .fail
    mov eax,[rax+4]
    mov [rbp-32],rax
    mov rax,[rbp-64]
    mov eax,[rax+8]
    mov [rbp-40],rax
    cmp qword [rbp-32],1
    jb .fail
    cmp qword [rbp-32],256
    ja .fail
    cmp qword [rbp-40],1
    jb .fail
    cmp qword [rbp-40],256
    ja .fail
    mov rax,[rbp-64]
    mov eax,[rax+12]
    mov rcx,[rbp-8]
    cmp eax,[rcx+E_JOB_SIZE]
    jne .fail
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    shl rax,2
    add rax,32
    cmp rax,[rbp-24]
    jne .fail
    mov rcx,[rbp-64]
    mov rdx,rax
    call CacheNormalValidateCRC
    test eax,eax
    jz .fail
    mov rcx,[rbp-64]
    mov eax,[rcx+20]
    cmp eax,3
    ja .fail
    mov r9,[rbp-8]
    mov edx,eax
    and edx,1
    mov [r9+380],edx
    shr eax,1
    mov [r9+E_ALPHA],eax
    add rcx,32
    mov edx,[rbp-32]
    mov r8d,[rbp-40]
    call BgraToBitmap
    test rax,rax
    jz .fail
    mov [rbp-72],rax
    mov rcx,[rbp-8]
    mov eax,[rbp-32]
    mov [rcx+328],eax
    mov eax,[rbp-40]
    mov [rcx+332],eax
    lock inc dword [cacheHits]
    mov rax,[rbp-72]
    leave
    ret
.closefail:
    mov rcx,[rbp-16]
    call CloseHandle
.fail:
    xor eax,eax
    leave
    ret

; CacheStore(rcx=snapshot entree, rdx=scratch possede par writer)
; v19 : BGRA deja dans scratch+32 (MakeThumb), en-tete a scratch,
; un seul WriteFile, aucun GetDIBits/GetObject/GetDC.
CacheStore:
    push rbp
    mov rbp,rsp
    sub rsp,960
    mov [rbp-8],rcx
    mov [rbp-40],rdx            ; writer-owned scratch snapshot
    call ThumbJobCurrent
    test eax,eax
    jz .done
    mov rcx,[rbp-8]
    call ThumbJobCacheable
    test eax,eax
    jz .done
    cmp dword [cacheStoreDisabled],0
    jne .done
    cmp dword [cacheReady],0
    je .done
    cmp dword [dcCacheReady],0
    je .done
    mov rcx,[rbp-8]
    mov eax,[rcx+328]
    mov [rbp-24],rax
    mov eax,[rcx+332]
    mov [rbp-32],rax
    cmp qword [rbp-24],1
    jb .faildims
    cmp qword [rbp-24],256
    ja .faildims
    cmp qword [rbp-32],1
    jb .faildims
    cmp qword [rbp-32],256
    ja .faildims
    mov rax,[rbp-24]
    imul rax,[rbp-32]
    shl rax,2
    add rax,32
    mov [rbp-80],rax
    mov rcx,[rbp-8]
    call DCCacheSourceSame      ; reject changed/removed source before write
    test eax,eax
    jz .done
    mov rax,[rbp-40]
    mov dword [rax],0x3831564E
    mov ecx,[rbp-24]
    mov [rax+4],ecx
    mov ecx,[rbp-32]
    mov [rax+8],ecx
    mov rcx,[rbp-8]
    mov ecx,[rcx+E_JOB_SIZE]
    mov [rax+12],ecx
    mov dword [rax+16],RENDER_VERSION ; normal cache only
    mov rcx,[rbp-8]
    mov edx,[rcx+E_ALPHA]
    and edx,1
    shl edx,1
    mov ecx,[rcx+380]
    and ecx,1
    or ecx,edx
    mov [rax+20],ecx              ; v40 drapeau pixel
    mov rcx,rax
    mov rdx,[rbp-24]
    imul rdx,[rbp-32]
    shl rdx,2
    add rdx,32
    call CacheNormalPackCRC
    mov rcx,[rbp-8]
    call CacheKey
    mov [rbp-16],rax
    mov rcx,rax
    lea rdx,[rbp-400]
    call CachePathKey
    ; Under the exclusive cache writer lease. Subtract only a known
    ; counted key whose ordinary file still has exactly that size.
    mov qword [rbp-784],0
    mov rcx,[rbp-16]
    call CacheIndexContains
    test eax,eax
    jz .checkpath
    mov [rbp-784],rdx
.checkpath:
    lea rcx,[rbp-400]
    xor edx,edx
    lea r8,[rbp-832]
    call GetFileAttributesExA
    test eax,eax
    jz .unknownold
    test dword [rbp-832],FILE_ATTRIBUTE_DIRECTORY|0x400
    jnz .done                  ; never replace a directory or reparse point
    cmp dword [rbp-804],0      ; nFileSizeHigh
    jne .unknownold
    mov eax,[rbp-800]          ; nFileSizeLow
    cmp rax,[rbp-784]
    jne .unknownold
    cmp rax,[cacheDiskBytes]
    jbe .admission
.unknownold:
    mov qword [rbp-784],0      ; miss/changed/unknown: charge full record
.admission:
    mov rax,[cacheDiskBytes]
    sub rax,[rbp-784]
    add rax,[rbp-80]
    jc .full
    cmp rax,CACHE_DISK_MAX
    jbe .spacereserved
.full:
    xor eax,eax
    mov edx,1
    lock cmpxchg [cacheStoreFullLogged],edx
    jne .done
    lea rcx,[szFmtCacheFull]
    call LogLine
    jmp .done
.spacereserved:
    mov rcx,[rbp-8]
    call ThumbJobCurrent
    test eax,eax
    jz .done
    xor ecx,ecx
    lea rdx,[rbp-720]
    mov r8d,2                 ; normal shared writer temp, reserved name
    call DCCachePath
    lea rcx,[rbp-720]
    mov edx,0x40000000
    xor r8d,r8d
    xor r9d,r9d
    mov qword [rsp+32],1       ; CREATE_NEW; never truncate old record
    mov qword [rsp+40],0x00200180     ; FILE_ATTRIBUTE_TEMPORARY|NORMAL : cache differe, perte=miss valide
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .failopen
    mov [rbp-64],rax
    mov rax,[rbp-24]
    imul rax,[rbp-32]
    shl rax,2
    add rax,32
    mov [rbp-80],rax
    mov rcx,[rbp-64]
    mov rdx,[rbp-40]
    mov r8,rax
    mov qword [rbp-72],0        ; v33 WriteFile ecrit un DWORD
    lea r9,[rbp-72]
    mov qword [rsp+32],0
    call WriteFile
    mov [rbp-48],eax            ; v33 BOOL 32 bits, haut de rax indefini
    mov rcx,[rbp-64]
    call CloseHandle
    cmp dword [rbp-48],0
    je .failwrite
    mov rax,[rbp-72]
    cmp rax,[rbp-80]
    jne .failshort
    mov rcx,[rbp-8]
    call DCCacheSourceSame
    test eax,eax
    jz .discard
    mov rcx,[rbp-8]
    call ThumbJobCurrent
    test eax,eax
    jz .discard
    ; Recheck destination after writing temp. Lease excludes other app
    ; writers; external changes are not assumed to be accounted.
    lea rcx,[rbp-400]
    xor edx,edx
    lea r8,[rbp-880]
    call GetFileAttributesExA
    test eax,eax
    jz .beforeunknown
    test dword [rbp-880],FILE_ATTRIBUTE_DIRECTORY|0x400
    jnz .discard
    cmp qword [rbp-784],0
    je .beforequota
    mov eax,[rbp-876]           ; creation time low
    cmp eax,[rbp-828]
    jne .beforeunknown
    mov eax,[rbp-872]           ; creation time high
    cmp eax,[rbp-824]
    jne .beforeunknown
    mov rax,[rbp-860]           ; last write time
    cmp rax,[rbp-812]
    jne .beforeunknown
    mov rax,[rbp-852]           ; size high+low
    cmp rax,[rbp-804]
    je .beforequota
.beforeunknown:
    mov qword [rbp-784],0
.beforequota:
    mov rax,[cacheDiskBytes]
    sub rax,[rbp-784]
    add rax,[rbp-80]
    jc .discard
    cmp rax,CACHE_DISK_MAX
    ja .discard
    lea rcx,[rbp-720]
    lea rdx,[rbp-400]
    mov r8d,1
    call MoveFileExA
    test eax,eax
    jz .failmove
    mov rcx,[rbp-16]
    mov edx,[rbp-80]
    call CacheIndexInsert
    lock inc dword [cacheStores]
    mov rax,[rbp-80]
    sub rax,[rbp-784]          ; signed net delta, only after rename succeeds
    lock add [cacheDiskBytes],rax
    jmp .done
.discard:
    lea rcx,[rbp-720]
    call DeleteFileA
.done:
    leave
    ret
; v32 diagnostic stores (v31 stores=0 partout, echec silencieux) :
; etape 1 dims, 2 CreateFileA, 3 WriteFile, 4 ecriture courte.
; Premier echec journalise avec GetLastError, compteur storeFails
; au perf, desactivation session apres 8 echecs (log unique).
.faildims:
    mov qword [rbp-88],1
    xor eax,eax
    jmp .failog
.failopen:
    mov qword [rbp-88],2
    call GetLastError
    jmp .failog
.failwrite:
    mov qword [rbp-88],3
    call GetLastError
    jmp .failcleanup
.failshort:
    mov qword [rbp-88],4
    xor eax,eax
    jmp .failcleanup
.failmove:
    mov qword [rbp-88],5
    call GetLastError
.failcleanup:
    mov [rbp-96],rax
    lea rcx,[rbp-720]
    call DeleteFileA
    mov rax,[rbp-96]
.failog:
    mov [rbp-96],rax
    lock inc dword [cacheStoreFails]
    xor eax,eax
    mov edx,1
    lock cmpxchg [cacheStoreLogDone],edx
    jne .failcount
    mov rax,[rbp-8]
    lea rax,[rax+E_PATH]
    mov [rsp+32],rax
    lea rcx,[szFmtCacheStoreFail]
    mov rdx,[rbp-88]
    mov r8,[rbp-96]
    mov r9,[rsp+32]
    mov qword [rsp+32],0
    call LogFmt4
.failcount:
    cmp dword [cacheStoreFails],8
    jb .done
    xor eax,eax
    mov edx,1
    lock cmpxchg [cacheStoreDisabled],edx
    jne .done
    lea rcx,[szCacheStoreDisabled]
    call LogLine
    jmp .done

; PruneCache : borne 512 Mio, purge approximative ordre d'enumeration
PruneCache:
    push rbp
    mov rbp,rsp
    sub rsp,2048
    mov qword [rbp-8],0
    mov qword [rbp-16],0
    mov qword [rbp-24],0
    mov dword [cacheIndexComplete],1
    lea rcx,[rbp-1400]
    lea rdx,[szFmtCachePattern]
    lea r8,[cacheDir]
    call wsprintfA
    lea rcx,[rbp-1400]
    lea rdx,[rbp-1024]
    call FindFirstFileA
    cmp rax,INVALID_HANDLE_VALUE
    jne .countopen92
    call GetLastError
    cmp eax,2                   ; no matching normal record
    je .log
    cmp eax,18                  ; no more files
    je .log
    jmp .unknown_total92
.countopen92:
    mov [rbp-32],rax
.countloop:
    lea rax,[rbp-1024]
    test dword [rax],FILE_ATTRIBUTE_DIRECTORY|0x400
    jnz .countnext
    lea rcx,[rbp-1024+44]
    call ParseCacheName
    test edx,edx
    jz .countnext
    mov rcx,rax                 ; cache key (zero is valid)
    xor edx,edx
    cmp dword [rbp-1024+28],0
    jne .countinsert
    mov edx,[rbp-1024+32]
.countinsert:
    call CacheIndexInsert
    inc qword [rbp-16]
    mov eax,[rbp-1024+32]
    mov edx,[rbp-1024+28]
    shl rdx,32
    or rax,rdx
    add [rbp-8],rax
    jnc .countnext
    mov qword [rbp-8],-1           ; saturated/unknown, never prune or write
    mov rcx,[rbp-32]
    call FindClose
    jmp .unknown_total92
.countnext:
    mov rcx,[rbp-32]
    lea rdx,[rbp-1024]
    call FindNextFileA
    test eax,eax
    jnz .countloop
    call GetLastError
    mov [rbp-48],eax             ; FindClose may overwrite last error
    mov rcx,[rbp-32]
    call FindClose
    cmp dword [rbp-48],18
    jne .unknown_total92
    mov rax,[rbp-8]
    mov [cacheDiskBytes],rax
    cmp rax,536870912
    jbe .log
    lea rcx,[rbp-1400]
    lea rdx,[rbp-1024]
    call FindFirstFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .log
    mov [rbp-32],rax
.purgeloop:
    cmp qword [rbp-8],402653184
    jbe .purgedone
    lea rax,[rbp-1024]
    test dword [rax],FILE_ATTRIBUTE_DIRECTORY|0x400
    jnz .purgenext
    lea rcx,[rbp-1024+44]
    call ParseCacheName
    test edx,edx
    jz .purgenext
    mov [rbp-40],rax
    lea rcx,[rbp-1720]
    lea rdx,[szFmtCachePath]
    lea r8,[cacheDir]
    lea r9,[rbp-1024+44]
    call wsprintfA
    lea rcx,[rbp-1720]
    call DeleteFileA
    test eax,eax
    jz .purgenext
    mov rcx,[rbp-40]
    call CacheIndexRemove
    inc qword [rbp-24]
    lea rax,[rbp-1024]
    mov eax,[rax+32]
    mov edx,[rbp-1024+28]
    shl rdx,32
    or rax,rdx
    sub [rbp-8],rax
.purgenext:
    mov rcx,[rbp-32]
    lea rdx,[rbp-1024]
    call FindNextFileA
    test eax,eax
    jnz .purgeloop
.purgedone:
    mov rcx,[rbp-32]
    call FindClose
    mov rax,[rbp-8]
    mov [cacheDiskBytes],rax
    jmp .log
.unknown_total92:
    ; A failed enumeration proves neither an absent cache key nor a quota.
    ; Keep reads with file validation, disable session writes; no purge.
    mov dword [cacheIndexComplete],0
    mov dword [cacheStoreDisabled],1
    mov rax,[rbp-8]
    mov [cacheDiskBytes],rax
    lea rcx,[szCacheStartupIncomplete92]
    call LogLine
.log:
    mov rax,[rbp-8]
    mov [cacheDiskBytes],rax
    mov dword [cacheIndexReady],1
    lea rcx,[szFmtCacheLog]
    lea rdx,[cacheDir]
    mov r8,[rbp-16]
    mov rax,[rbp-8]
    shr rax,20
    mov r9,rax
    mov rax,[rbp-24]
    mov [rsp+32],rax
    call LogFmt5
    lea rcx,[szFmtCacheIndex]
    mov edx,[cacheIndexCount]
    mov r8d,CACHE_INDEX_SIZE
    mov r9d,[cacheIndexComplete]
    mov qword [rsp+32],0
    call LogFmt4
    leave
    ret

%include "jxl_dc_cache_io.inc"
%include "cache_async.inc"

; Dedicated writer starts only after cache startup/prune. On failure,
; no persistence for new thumbs; decoding and loading remain available.
CacheAsyncStart:
    push rbp
    mov rbp,rsp
    sub rsp,64
    cmp dword [dcCacheReady],0  ; common exclusive writer lease
    je .done
    xor ecx,ecx
    xor edx,edx             ; auto-reset
    xor r8d,r8d
    xor r9d,r9d
    call CreateEventA
    test rax,rax
    jz .done
    mov [cacheAsyncEvent],rax
    xor ecx,ecx
    xor edx,edx
    lea r8,[CacheAsyncWriter]
    xor r9d,r9d
    mov qword [rsp+32],0
    mov qword [rsp+40],0
    call CreateThread
    mov [cacheAsyncThread],rax
    test rax,rax
    jnz .done
    mov rcx,[cacheAsyncEvent]
    call CloseHandle
    mov qword [cacheAsyncEvent],0
.done:
    leave
    ret

CacheAsyncWriter:
    push rbp
    mov rbp,rsp
    sub rsp,80
    call GetCurrentThread
    mov rcx,rax
    xor edx,edx             ; normal priority: drain bursts under CPU contention
    call SetThreadPriority
    mov dword [rbp-24],0
.loop:
    cmp dword [closing],0
    jne .finish
    call CacheAsyncTake
    test rax,rax
    jz .wait
    mov [rbp-8],rax
    mov dword [rbp-24],0
%ifdef PROFILE_BUILD
    mov qword [rbp-16],0
%endif
    lea rcx,[rax+CA_ENTRY]
    call ThumbJobCurrent
    test eax,eax
    jz .release
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_writer_off
    call NowUs
    mov [rbp-16],rax
.profile_writer_off:
%endif
    mov rax,[rbp-8]
    lea rcx,[rax+CA_ENTRY]
    mov rdx,[rax+CA_PTR]
    mov r8,[rax+CA_CAP]
    cmp dword [rcx+376],DCCH_TAG
    je .dc
    call CacheStore
    jmp .release
.dc:
    call DCCacheStore
.release:
%ifdef PROFILE_BUILD
    cmp qword [rbp-16],0
    je .profile_writer_done
    call NowUs
    sub rax,[rbp-16]
    lock add [profileWriterUs],rax
    lock inc qword [profileWriterCount]
.profile_writer_done:
%endif
    mov rcx,[rbp-8]
    call CacheAsyncRelease
    lock inc dword [cacheAsyncCompleted]
    jmp .loop
.wait:
    mov rcx,[cacheAsyncEvent]
    mov edx,100            ; also bounds shutdown if signaling fails
    call WaitForSingleObject
    cmp eax,258
    jne .activity
    inc dword [rbp-24]
    cmp dword [rbp-24],20
    jne .loop
    call CacheAsyncTrim
    jmp .loop
.activity:
    mov dword [rbp-24],0
    jmp .loop
.finish:
    mov dword [cacheAsyncDone],1
    xor eax,eax
    leave
    ret


; RouteForName(rcx=nom) -> eax route 'N','G','S' ou 0 (hash, aucun appel
; par extension candidate ; verification exacte sur collision)
RouteForName:
    ; Volatile registers only. Exact ASCII compare on hash collisions.
    xor r8d,r8d
.scan:
    movzx eax,byte [rcx]
    inc rcx
    test eax,eax
    jz .ext
    cmp eax,'.'
    cmove r8,rcx
    jmp .scan
.ext:
    test r8,r8
    jz .none
    cmp byte [r8],0
    je .none
    mov ecx,2166136261
    xor edx,edx
.hash:
    movzx eax,byte [r8+rdx]
    test eax,eax
    jz .lookup
    cmp edx,15
    jae .none
    lea r9d,[rax-'A']
    cmp r9d,25
    ja .folded
    add eax,32
.folded:
    xor ecx,eax
    imul ecx,16777619
    inc edx
    jmp .hash
.lookup:
    mov r9d,ecx
    and r9d,1023
    mov r10d,1024
.probe:
    lea rax,[extHashPtr]
    mov r11,[rax+r9*8]
    test r11,r11
    jz .none
    lea rax,[extHashVal]
    cmp ecx,[rax+r9*4]
    jne .next
    xor edx,edx
.same:
    movzx eax,byte [r8+rdx]
    cmp al,'A'
    jb .exact
    cmp al,'Z'
    ja .exact
    add al,32
.exact:
    cmp al,[r11+rdx]
    jne .next
    inc edx
    test al,al
    jnz .same
    lea rcx,[extHashCheck84]
    movzx edx,byte [rcx+r9]
    lea rcx,[extHashRoute]
    movzx eax,byte [rcx+r9]
    ret
.next:
    inc r9d
    and r9d,1023
    dec r10d
    jnz .probe
.none:
    xor edx,edx
    xor eax,eax
    ret

%include "inventory_gate84.inc"
%include "inventory_pool85.inc"
%include "inventory.inc"

; AddFile(rcx=chemin complet, rdx=nom, r8d=route, r9=taille)
AddFile:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-56],r9
    mov [rbp-64],rsi
    mov eax,[generation]
    cmp eax,[scanGen]
    jne .done
    mov ecx,[count]
    call InventoryEnsureEntry
    test rax,rax
    jnz .room
    inc dword [droppedCount]
    jmp .done
.room:
    mov rcx,rax
    mov [rbp-40],rax
    ; zero entree AVX2 : 384 o = 12 stores 32 o
    vpxor ymm0,ymm0,ymm0
    xor edx,edx
.zero:
    vmovdqu [rcx+rdx],ymm0
    add rdx,32
    cmp rdx,ENTRY_SIZE
    jb .zero
    vzeroupper
    mov rcx,[rbp-40]
    mov dword [rcx+E_STATE],0
    mov eax,[rbp-24]
    mov [rcx+E_ROUTE],eax
    mov rax,[rbp-56]
    mov [rcx+E_SIZE],rax
    mov rcx,[rbp-40]
    mov rax,[scanMtime]
    mov [rcx+24],rax
    lea rcx,[rcx+E_PATH]
    mov rdx,[rbp-8]
    mov r8,260
    call lstrcpynA
    ; offset du nom de base (peinture sans scan par cellule)
    mov rcx,[rbp-40]
    lea rsi,[rcx+E_PATH]
    xor edx,edx
    xor r10d,r10d
.nameoff:
    movzx eax,byte [rsi+r10]
    test eax,eax
    jz .nameoffdone
    cmp eax,'\'
    jne .nameoffnext
    lea rdx,[r10+1]
.nameoffnext:
    inc r10
    jmp .nameoff
.nameoffdone:
    mov rcx,[rbp-40]
    mov [rcx+344],edx
    mov eax,[generation]
    cmp eax,[scanGen]
    jne .done
    lock inc dword [count] ; publish after every metadata byte is initialized
    mov eax,[count]
    cmp eax,1
    je .notify
    and eax,511
    jnz .done
.notify:
    mov rcx,[hwndMain]
    mov edx,WM_APP_SCAN_DONE
    mov r8d,[scanGen]
    xor r9d,r9d
    call PostMessageA
.done:
    mov rsi,[rbp-64]
    leave
    ret

; ScanDir(rcx=dossier, edx=recursif, r8d=profondeur)
; WIN32_FIND_DATAA = 592 o sur pile locale [rbp-1024]
ScanDir:
    push rbp
    mov rbp,rsp
    sub rsp,1632
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-80],rdi
    mov [rbp-88],rsi
    cmp r8d,INVENTORY_DEPTH
    jb .depthok
    inc dword [scanDepthCount]
    jmp .done
.depthok:
    mov eax,[generation]
    cmp eax,[scanGen]
    jne .done
    ; Reject a reparse directory again immediately before enumeration.
    mov rcx,[rbp-8]
    call GetFileAttributesA
    cmp eax,-1
    je .direrror
    test eax,FILE_ATTRIBUTE_REPARSE_POINT
    jnz .reparseRoot
    ; motif = dossier + \* (borne : longueur verifiee avant copie)
    mov rcx,[rbp-8]
    call lstrlenA
    test rax,rax
    jz .done
    cmp rax,256
    jb .dirlenok
    inc dword [longPathCount]
    jmp .done
.dirlenok:
    mov [rbp-56],rax            ; longueur dossier
    lea rcx,[rbp-320]
    mov rdx,[rbp-8]
    mov r8,260
    call lstrcpynA
    lea rcx,[rbp-320]
    mov rax,[rbp-56]
    cmp byte [rcx+rax-1],'\'
    je .star
    mov byte [rcx+rax],'\'
    inc rax
.star:
    mov byte [rcx+rax],'*'
    mov byte [rcx+rax+1],0
    ; V92: prefix is constant for this directory frame. Copy it once;
    ; recursion has its own frame. All name/path guards remain per file.
    mov [rbp-96],rax
    lea rsi,[rbp-320]
    lea rdi,[rbp-1300]
    mov rcx,rax
    rep movsb
    mov byte [rdi],0
    lea rcx,[rbp-320]
    lea rdx,[rbp-1024]
    call FindFirstFileA
    cmp rax,INVALID_HANDLE_VALUE
    jne .found
    call GetLastError
    cmp eax,2 ; ERROR_FILE_NOT_FOUND = empty directory
    je .done
    inc dword [scanDirErrorCount]
    cmp dword [scanDirErrorCount],16
    ja .done
    lea rcx,[szFmtScanErr]
    mov edx,eax
    lea r8,[rbp-320]
    call LogFmt2
    jmp .done
.direrror:
    inc dword [scanDirErrorCount]
    jmp .done
.reparseRoot:
    inc dword [scanReparseCount]
    jmp .done
.found:
    mov [rbp-32],rax
.loop:
    mov eax,[generation]
    cmp eax,[scanGen]
    jne .abortclose
    lea rax,[rbp-1024]
    lea rcx,[rax+44]
    mov [rbp-40],rcx
    ; DOS directory markers have exact ASCII spelling; no locale calls needed.
    cmp byte [rcx],'.'
    jne .notdots
    cmp byte [rcx+1],0
    je .next
    cmp word [rcx+1],'.'
    je .next
.notdots:
    ; v32 noms non-ANSI : FindFirstFileA rend '?' hors page de code,
    ; caractere interdit en ouverture (erreur 123, gen11). Si le nom
    ; contient '?' et qu'un nom court 8.3 existe (cAlternateFileName
    ; a +304), chemin construit avec le nom court. Route/extension
    ; lues sur le nom d'origine plus bas via [rbp-40] inchange...
    ; (l'affichage montrera le nom court : limite documentee).
    mov rax,[rbp-40]
    mov [rbp-72],rax            ; nom pour chemin = nom d'origine
    xor ecx,ecx
.qscan:
    mov rax,[rbp-40]
    movzx eax,byte [rax+rcx]
    test eax,eax
    jz .qknown92
    cmp eax,'?'
    je .qfound
    inc rcx
    cmp rcx,259
    jb .qscan
    ; cFileName has 260 bytes, including terminal NUL. Never read beyond it.
    mov rax,[rbp-40]
    cmp byte [rax+259],0
    jne .toolong
.qknown92:
    mov rax,rcx                 ; qscan already found the exact length
    jmp .namelen92
.qfound:
    lea rax,[rbp-1024]
    cmp byte [rax+304],0
    jne .shortname
    inc dword [scanUnicodeCount]
    jmp .next ; no lossy name without a valid alternate path
.shortname:
    lea rax,[rax+304]
    mov [rbp-72],rax
    ; cAlternateFileName is bounded to 14 bytes, including NUL.
    xor ecx,ecx
.shortlen92:
    cmp byte [rax+rcx],0
    je .qknown92
    inc rcx
    cmp ecx,14
    jb .shortlen92
    jmp .toolong
.namelen92:
    ; chemin complet [rbp-1300], borne stricte < 260 (v21)
    mov [rbp-64],rax
    add rax,[rbp-96]
    cmp rax,259
    ja .toolong
    lea rdi,[rbp-1300]
    add rdi,[rbp-96]
    mov rsi,[rbp-72]
    mov rcx,[rbp-64]
    inc rcx                     ; copy exact suffix plus terminal NUL
    rep movsb
    jmp .havepath
.toolong:
    inc dword [longPathCount]
    jmp .next
.havepath:
    lea rax,[rbp-1024]
    mov eax,[rax]
    test eax,FILE_ATTRIBUTE_REPARSE_POINT
    jz .notreparse
    inc dword [scanReparseCount]
    jmp .next
.notreparse:
    test eax,FILE_ATTRIBUTE_DIRECTORY
    jz .file
    inc dword [dirCount]
    cmp dword [rbp-16],0
    je .next
    call ScanFlush85
    lea rcx,[rbp-1300]
    mov edx,1
    mov r8d,[rbp-24]
    inc r8d
    call ScanDir
    jmp .next
.file:
    inc dword [seenCount]
    mov rcx,[rbp-40]             ; original long name provides suffix
    lea rdx,[rbp-1300]           ; verified path (possibly 8.3)
    lea r8,[rbp-1024]            ; WIN32_FIND_DATAA metadata
    call ScanStage85
.next:
    mov rcx,[rbp-32]
    lea rdx,[rbp-1024]
    call FindNextFileA
    test eax,eax
    jnz .loop
    call GetLastError
    cmp eax,18 ; ERROR_NO_MORE_FILES
    je .abortclose
    inc dword [scanDirErrorCount]
.abortclose:
    call ScanFlush85
    mov rcx,[rbp-32]
    call FindClose
.done:
    mov rdi,[rbp-80]
    mov rsi,[rbp-88]
    leave
    ret

; ------------------------------------------------------------ vignettes
%include "thumb_resize92.inc"
; MakeThumb(rcx=BGRA, edx=w, r8d=h, r9=entree ou 0) -> rax HBITMAP
; v17 : ratio strict, redimensionnement BILINEAIRE (plus de plus-proche-voisin)
MakeThumb:
    push rbp
    mov rbp,rsp
    sub rsp,4352
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-88],r9
%ifdef PROFILE_BUILD
    mov qword [rbp-272],0
%endif
    mov eax,[thumbSize]
    test r9,r9
    jz .jobsize
    mov eax,[r9+E_JOB_SIZE]
.jobsize:
    mov [rbp-112],eax
    test rcx,rcx
    jz .fail
    cmp eax,1
    jb .fail
    cmp eax,256                    ; fixed 256-entry X coordinate table
    ja .fail
    cmp edx,0
    jle .fail
    cmp r8d,0
    jle .fail
    ; v40 pixelise : plus-proche-voisin si petite image
    ; (max(w,h)<=PIXEL_MAX=128 : icones/curseurs/sprites) OU
    ; extension ani/ico/cur/gra/pi/iaf quelle que soit la taille
    ; (pixel art retro). Grandes photos : bilineaire inchange.
    mov qword [rbp-96],0          ; drapeau pixel
    mov qword [rbp-104],1         ; facteur entier upscale
    ; PNG pre-rendered thumbnail already has exact legacy pixels and size.
    ; Source was >128px; don't make a 64/80/128px result pixel-art.
    test r9,r9
    jz .not_png_thumb
    cmp dword [r9+380],0x504e4754
    je .pixdone
    cmp dword [r9+380],0x424d5054
    je .pixdone
.not_png_thumb:
%ifdef JXL_DC_PREVIEW_EXPERIMENT
    ; Reduced DC preview already has the requested size; not pixel art.
    test r9,r9
    jz .not_dc_preview
    cmp dword [r9+376],0x4a584c44
    je .pixdone
.not_dc_preview:
%endif
    mov eax,[rbp-16]
    cmp eax,[rbp-24]
    jae .pixmax
    mov eax,[rbp-24]
.pixmax:
    cmp eax,PIXEL_MAX
    jbe .pixyes
    cmp qword [rbp-88],0
    je .pixdone
    mov rcx,[rbp-88]            ; v51 retro : pixel art, nearest
    lea rdx,[szExtRetroAll]
    call IsExtIn
    test eax,eax
    jnz .pixyes
    mov rcx,[rbp-88]
    lea rsi,[rcx+E_PATH]
    xor edx,edx                   ; offset dernier point
    xor r10d,r10d
.pixscan:
    movzx eax,byte [rsi+r10]
    test eax,eax
    jz .pixext
    cmp eax,'\'
    jne .pixdot
    xor edx,edx
    jmp .pixnext
.pixdot:
    cmp eax,'.'
    jne .pixnext
    lea rdx,[r10+1]
.pixnext:
    inc r10
    cmp r10,259
    jb .pixscan
.pixext:
    test edx,edx
    jz .pixdone
    lea rsi,[rsi+rdx]             ; extension sans point
    ; minuscules des 3 premiers caracteres dans eax/ecx/edx
    movzx eax,byte [rsi]
    or eax,0x20
    movzx ecx,byte [rsi+1]
    or ecx,0x20
    movzx edx,byte [rsi+2]
    or edx,0x20
    cmp eax,'p'
    jne .pix3
    cmp ecx,'i'
    jne .pixdone
    cmp byte [rsi+2],0
    je .pixyes                    ; .pi (Pi/JAST)
    jmp .pixdone
.pix3:
    cmp byte [rsi+3],0
    jne .pixdone                  ; extensions visees : 3 lettres
    cmp eax,'a'
    jne .pixico
    cmp ecx,'n'
    jne .pixdone
    cmp edx,'i'
    je .pixyes
    jmp .pixdone
.pixico:
    cmp eax,'i'
    jne .pixcur
    cmp ecx,'c'
    jne .pixiaf
    cmp edx,'o'
    je .pixyes
    jmp .pixdone
.pixiaf:
    cmp ecx,'a'
    jne .pixdone
    cmp edx,'f'
    je .pixyes
    jmp .pixdone
.pixcur:
    cmp eax,'c'
    jne .pixgra
    cmp ecx,'u'
    jne .pixdone
    cmp edx,'r'
    je .pixyes
    jmp .pixdone
.pixgra:
    cmp eax,'g'
    jne .pixdone
    cmp ecx,'r'
    jne .pixdone
    cmp edx,'a'
    jne .pixdone
.pixyes:
    mov qword [rbp-96],1
.pixdone:
    cmp qword [rbp-88],0
    je .pixflagdone
    mov rcx,[rbp-88]
    mov eax,[rbp-96]
    mov [rcx+380],eax             ; v40 drapeau pixel (peinture/cache)
.pixflagdone:
    ; dimensions cible conserve ratio
    mov eax,[rbp-112]
    mov [rbp-32],rax
    mov [rbp-40],rax
    mov eax,[rbp-16]
    cmp eax,[rbp-24]
    jae .wide
    mov eax,[rbp-112]
    imul eax,[rbp-16]
    xor edx,edx
    div dword [rbp-24]
    test eax,eax
    jnz .setw
    mov eax,1
.setw:
    mov [rbp-32],rax
    jmp .alloc
.wide:
    mov eax,[rbp-112]
    imul eax,[rbp-24]
    xor edx,edx
    div dword [rbp-16]
    test eax,eax
    jnz .seth
    mov eax,1
.seth:
    mov [rbp-40],rax
.alloc:
    ; v40 upscale pixel : facteur entier maximal tenant dans
    ; thumbSize, cible = source*k (32x32 -> 160x160 a k=5,
    ; jamais 32->150 flou). Downscale pixel : cible ratio
    ; inchangee, echantillonnage nearest plus bas.
    cmp qword [rbp-96],0
    je .allocdims
    mov eax,[rbp-112]
    xor edx,edx
    div dword [rbp-16]
    mov [rbp-104],rax             ; k candidat horizontal
    mov eax,[rbp-112]
    xor edx,edx
    div dword [rbp-24]
    cmp rax,[rbp-104]
    jae .pixk
    mov [rbp-104],rax
.pixk:
    cmp qword [rbp-104],1
    jbe .allocdims                ; k<=1 : downscale ou 1:1
    mov rax,[rbp-16]
    imul rax,[rbp-104]
    mov [rbp-32],rax
    mov rax,[rbp-24]
    imul rax,[rbp-104]
    mov [rbp-40],rax
.allocdims:
    cmp qword [rbp-88],0
    je .nodims
    mov rcx,[rbp-88]
    mov eax,[rbp-16]
    mov [rcx+320],eax
    mov eax,[rbp-24]
    mov [rcx+324],eax
    mov eax,[rbp-32]
    mov [rcx+328],eax
    mov eax,[rbp-40]
    mov [rcx+332],eax
.nodims:
    call NowUs
    mov [rbp-264],rax
    cmp qword [rbp-88],0
    je .valloc
    mov rcx,[rbp-88]
    call ScratchBuf
    add rax,32                     ; v19 : place en-tete cache, store 1 WriteFile
    mov [rbp-56],rax
    jmp .resize
.valloc:
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    shl rax,2
    mov [rbp-48],rax
    xor ecx,ecx
    mov rdx,rax
    mov r8,MEM_COMMIT|MEM_RESERVE
    mov r9,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .fail
    mov [rbp-56],rax
.resize:
    ; v19 : identite = copie AVX2 ; sinon table X precalculee une fois
    ; (plus aucune division par pixel) + bilineaire SWAR B/R packes.
    ; Meme geometrie centres alignes et correction bandes v18 :
    ; ligne du bas ponderee fy, ligne du haut (256-fy).
    mov rax,[rbp-16]
    cmp rax,[rbp-32]
    jne .notident
    mov rax,[rbp-24]
    cmp rax,[rbp-40]
    jne .notident
    mov rsi,[rbp-8]
    mov rdi,[rbp-56]
    mov rcx,[rbp-32]
    imul rcx,[rbp-40]
    shl rcx,2
    xor eax,eax
.idcopy:
    lea rdx,[rax+32]
    cmp rdx,rcx
    ja .idtail
    vmovdqu ymm0,[rsi+rax]
    vmovdqu [rdi+rax],ymm0
    add rax,32
    jmp .idcopy
.idtail:
    cmp rax,rcx
    jae .iddone
    mov edx,[rsi+rax]
    mov [rdi+rax],edx
    add rax,4
    jmp .idtail
.iddone:
    vzeroupper
    jmp .ydone
.notident:
    cmp qword [rbp-96],0
    jne .nearest
    jmp .table
.nearest:
    ; v40 plus-proche-voisin pur : dst(x,y)=src(sx,sy),
    ; sx=((2x+1)*sw)/(2*tw) borne, idem y. Aucun melange :
    ; upscale entier = blocs kxk nets, downscale = aliasing
    ; assume pixel art. Alpha copie tel quel.
    ; Meme table X que le bilineaire : 256 dwords max.
    ; Precalcul des centres une seule fois (y reste independant).
    ; DDA entier exact : q,r pour (2*x+1)*sw/(2*tw),
    ; deux divisions initiales, puis ajout avec retenue.
    mov rdi,[rbp-32]
    shl rdi,1
    mov rax,[rbp-16]
    xor edx,edx
    div rdi
    mov r8,rax                   ; q initial
    mov r9,rdx                   ; r initial
    mov rax,[rbp-16]
    shl rax,1
    xor edx,edx
    div rdi
    mov r10,rax                  ; q du pas
    mov rsi,rdx                  ; r du pas
    lea rcx,[rbp-4096]
    xor r11d,r11d
.nnxtab:
    cmp r11,[rbp-32]
    jae .nnxtabdone
    mov [rcx+r11*4],r8d
    add r8,r10
    add r9,rsi
    cmp r9,rdi
    jb .nnxnocarry
    sub r9,rdi
    inc r8
.nnxnocarry:
    inc r11
    jmp .nnxtab
.nnxtabdone:
    xor r10d,r10d                 ; y dst
.nny:
    cmp r10,[rbp-40]
    jae .ydone
    mov rax,r10
    lea rax,[rax*2+1]
    imul rax,[rbp-24]
    mov rcx,[rbp-40]
    lea rcx,[rcx*2]
    xor edx,edx
    div rcx
    cmp rax,[rbp-24]
    jb .nnsy
    mov rax,[rbp-24]
    dec rax
.nnsy:
    imul rax,[rbp-16]
    mov rsi,[rbp-8]
    lea r8,[rsi+rax*4]            ; ligne src sy
    mov rax,r10
    imul rax,[rbp-32]
    mov rdi,[rbp-56]
    lea r9,[rdi+rax*4]            ; ligne dst
    xor r11d,r11d                 ; x dst
.nnx:
    cmp r11,[rbp-32]
    jae .nnxdone
    lea rdx,[rbp-4096]
    mov eax,[rdx+r11*4]
    mov eax,[r8+rax*4]
    mov [r9+r11*4],eax
    inc r11
    jmp .nnx
.nnxdone:
    inc r10
    jmp .nny
.table:
    ; table X a rbp-4096 : x0 dword[256], x1 dword[256] @+1024, fx dword[256] @+2048
    xor r11d,r11d
.xtab:
    cmp r11,[rbp-32]
    jae .xtabdone
    mov rax,r11
    lea rax,[rax*2+1]
    imul rax,[rbp-16]
    shl rax,7
    xor edx,edx
    div qword [rbp-32]
    sub rax,128
    jns .xtpos
    xor eax,eax
.xtpos:
    mov rcx,[rbp-16]
    dec rcx
    shl rcx,8
    cmp rax,rcx
    jbe .xtok
    mov rax,rcx
.xtok:
    mov rcx,rax
    shr rcx,8
    lea rdx,[rbp-4096]
    mov [rdx+r11*4],ecx
    and eax,255
    mov [rdx+r11*4+2048],eax
    lea rax,[rcx+1]
    cmp rax,[rbp-16]
    jb .xt1ok
    mov rax,[rbp-16]
    dec rax
.xt1ok:
    mov [rdx+r11*4+1024],eax
    inc r11
    jmp .xtab
.xtabdone:
    xor r10d,r10d                  ; y
.yloop:
    cmp r10,[rbp-40]
    jae .ydone
    mov rax,r10
    lea rax,[rax*2+1]
    imul rax,[rbp-24]
    shl rax,7
    xor edx,edx
    div qword [rbp-40]
    sub rax,128
    jns .ypos
    xor eax,eax
.ypos:
    mov rcx,[rbp-24]
    dec rcx
    shl rcx,8
    cmp rax,rcx
    jbe .yok
    mov rax,rcx
.yok:
    mov rcx,rax
    shr rcx,8
    mov [rbp-112],rcx              ; y0
    and eax,255
    mov [rbp-128],rax              ; fy
    lea rax,[rcx+1]
    cmp rax,[rbp-24]
    jb .y1ok
    mov rax,[rbp-24]
    dec rax
.y1ok:
    mov [rbp-120],rax              ; y1
    mov rsi,[rbp-8]
    mov rax,[rbp-112]
    imul rax,[rbp-16]
    lea r8,[rsi+rax*4]             ; ligne src y0
    mov rax,[rbp-120]
    imul rax,[rbp-16]
    lea r9,[rsi+rax*4]             ; ligne src y1
    mov rax,r10
    imul rax,[rbp-32]
    mov rdi,[rbp-56]
    lea rcx,[rdi+rax*4]            ; ligne dst
    mov [rbp-136],rcx
    ; V92: semantic-alpha paths retain the existing interpolation exactly.
    ; Opaque rows gain four independent destination pixels per vector.
    cmp qword [rbp-32],8
    jb .scalarrow92
    mov rax,[rbp-88]
    test rax,rax
    jz .opaquerow92
    cmp dword [rax+E_ALPHA],0
    jne .scalarrow92
.opaquerow92:
    mov [rbp-344],r10
    mov rcx,r8
    mov rdx,r9
    lea r8,[rbp-4096]
    mov r9,[rbp-136]
    mov eax,[rbp-32]
    mov [rsp+32],rax
    mov eax,[rbp-128]
    mov [rsp+40],rax
    call ThumbOpaqueRow92
    mov r10,[rbp-344]
    jmp .xdone
.scalarrow92:
    xor r11d,r11d                  ; x
    ; huit mots : 4 canaux de la ligne du haut, puis du bas.
    ; 255*256+128 <= 65535 : les produits/sommes 16 bits sont exacts.
    mov eax,128
    vmovd xmm4,eax
    vpbroadcastw xmm4,xmm4
    mov eax,[rbp-128]
    mov edx,256
    sub edx,eax
    vmovd xmm5,edx
    vpbroadcastw xmm5,xmm5
    vmovd xmm1,eax
    vpbroadcastw xmm1,xmm1
    vpunpcklqdq xmm5,xmm5,xmm1    ; poids verticaux [haut*4,bas*4]
.xloop:
    cmp r11,[rbp-32]
    jae .xdone
    lea rdx,[rbp-4096]
    mov eax,[rdx+r11*4]           ; x0
    mov esi,[rdx+r11*4+1024]      ; x1
    vpbroadcastw xmm2,[rdx+r11*4+2048]
    vpsllw xmm3,xmm4,1
    vpsubw xmm3,xmm3,xmm2         ; 256-fx
    vmovd xmm0,[r8+rax*4]         ; exact 4 octets meme aux bords
    vpinsrd xmm0,xmm0,[r9+rax*4],1
    vmovd xmm1,[r8+rsi*4]
    vpinsrd xmm1,xmm1,[r9+rsi*4],1
    mov rax,[rbp-88]
    test rax,rax
    jz .mixopaque
    cmp dword [rax+E_ALPHA],1
    jne .mixopaque
    vmovq rax,xmm0
    vmovq rdx,xmm1
    and rax,rdx
    mov rdx,0xff000000ff000000
    and rax,rdx
    cmp rax,rdx
    je .mixopaque
    vmovq [rbp-320],xmm0
    vmovq [rbp-312],xmm1
    mov [rbp-328],r8
    mov [rbp-336],r9
    mov [rbp-344],r10
    mov [rbp-352],r11
    vmovdqu [rbp-368],xmm4
    vmovdqu [rbp-384],xmm5
    lea rcx,[rbp-320]
    lea rax,[rbp-4096]
    mov edx,[rax+r11*4+2048]
    mov r8d,[rbp-128]
    call ThumbAlphaMix4
    mov r8,[rbp-328]
    mov r9,[rbp-336]
    mov r10,[rbp-344]
    mov r11,[rbp-352]
    vmovdqu xmm4,[rbp-368]
    vmovdqu xmm5,[rbp-384]
    jmp .resizealpha
.mixopaque:
    vpmovzxbw xmm0,xmm0
    vpmovzxbw xmm1,xmm1
    vpmullw xmm0,xmm0,xmm3
    vpmullw xmm1,xmm1,xmm2
    vpaddw xmm0,xmm0,xmm1
    vpaddw xmm0,xmm0,xmm4
    vpsrlw xmm0,xmm0,8            ; premier arrondi horizontal
    vpmullw xmm0,xmm0,xmm5
    vpsrldq xmm1,xmm0,8
    vpaddw xmm0,xmm0,xmm1
    vpaddw xmm0,xmm0,xmm4
    vpsrlw xmm0,xmm0,8            ; second arrondi vertical (identique)
    vpackuswb xmm0,xmm0,xmm0
    vmovd eax,xmm0
.resizeopaque:
    or eax,0xFF000000             ; legacy opaque path unchanged
.resizealpha:
    mov rcx,[rbp-136]
    mov [rcx+r11*4],eax
    inc r11
    jmp .xloop
.xdone:
    inc r10
    jmp .yloop
.ydone:
    vzeroupper
    call NowUs
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_resize_off
    mov [rbp-272],rax
.profile_resize_off:
%endif
    sub rax,[rbp-264]
    lock add [usResize],rax
%ifdef PROFILE_BUILD
    cmp qword [rbp-272],0
    je .profile_resize_done
    mov rcx,[rbp-88]
    mov edx,1
    mov r8,rax
    call ProfileAccumulate
.profile_resize_done:
%endif
    lock inc qword [resizeCount]
    mov rcx,[rbp-56]
    mov edx,[rbp-32]
    mov r8d,[rbp-40]
    mov r9,[rbp-88]
    call BgraToBitmap
    mov [rbp-80],rax
    cmp qword [rbp-88],0
    jne .noscratchfree
    mov rcx,[rbp-56]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
.noscratchfree:
    mov rax,[rbp-80]
    jmp .profile_thumb_return
.fail:
    mov rcx,[rbp-88]
    test rcx,rcx
    jz .no_diag
    mov dword [rcx+368],1         ; invalid MakeThumb input/target
    mov dword [rcx+372],0
    mov dword [rcx+376],0
.no_diag:
    xor eax,eax
    jmp .profile_thumb_return


.profile_thumb_return:
%ifdef PROFILE_BUILD
    cmp qword [rbp-272],0
    je .profile_thumb_done
    mov r9,rax
    mov rcx,[rbp-88]
    mov edx,2
    mov r8,[rbp-272]
    call ProfileEnd
.profile_thumb_done:
%endif
    leave
    ret

; ReadWhole(rcx=chemin, rdx=ptr taille) -> rax buffer ou 0
ReadWhole:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov [rbp-8],rcx
    mov [rbp-16],rdx
%ifdef PROFILE_BUILD
    mov [rbp-64],r8
    mov qword [rbp-72],0
    cmp dword [profileEnabled],0
    je .profile_io_started
    call NowUs
    mov [rbp-72],rax
.profile_io_started:
%endif

    mov rcx,[rbp-8]
    mov edx,GENERIC_READ
    mov r8,FILE_SHARE_READ
    xor r9d,r9d
    mov qword [rsp+32],OPEN_EXISTING
    mov qword [rsp+40],0
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .fail
    mov [rbp-24],rax
    mov rcx,rax
    lea rdx,[rbp-32]
    extern GetFileSizeEx
    call GetFileSizeEx
    test eax,eax
    jz .closefail
    mov rax,[rbp-32]
    cmp rax,67108864
    ja .closefail
    test rax,rax
    jz .closefail
    mov rcx,[rbp-16]
    mov [rcx],rax
    xor ecx,ecx
    mov rdx,[rbp-32]
    mov r8,MEM_COMMIT|MEM_RESERVE
    mov r9,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .closefail
    mov [rbp-40],rax
    mov rcx,[rbp-24]
    mov rdx,rax
    mov r8,[rbp-32]
    mov qword [rbp-48],0        ; v33 DWORD octets lus, jamais relu en qword sale
    lea r9,[rbp-48]
    mov qword [rsp+32],0
    call ReadFile
    mov [rbp-56],eax            ; v33 BOOL 32 bits
    mov rcx,[rbp-24]
    call CloseHandle
    cmp dword [rbp-56],0
    je .freefail
    mov rax,[rbp-48]
    cmp rax,[rbp-32]
    jne .freefail               ; v33 lecture courte = echec, pas de buffer partiel
    mov rax,[rbp-40]
    jmp .profile_io_return
.freefail:
    mov rcx,[rbp-40]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
.fail:
    xor eax,eax
    jmp .profile_io_return
.closefail:
    mov rcx,[rbp-24]
    call CloseHandle
    xor eax,eax
    jmp .profile_io_return


.profile_io_return:
%ifdef PROFILE_BUILD
    cmp qword [rbp-72],0
    je .profile_io_done
    mov r9,rax
    mov rcx,[rbp-64]
    xor edx,edx
    mov r8,[rbp-72]
    call ProfileEnd
.profile_io_done:
%endif
    leave
    ret

; DecodeNative(rcx=entree) -> rax HBITMAP ou 0 (BMP/PPM/PGM/TGA/QOI)
; BudgetChargeEntry(rcx=entree, rdx=unites) -> eax 1/0 (v32 natif)
; Preserve tout sauf rax,rcx,rdx. Depassement : raison=3 detail=33.
BudgetChargeEntry:
    push rdx
    mov eax,[rcx+340]
    and eax,WORKER_MASK
    mov rcx,rax
    pop rdx
    jmp MainBudgetCharge

DecodeNative:
    push rbp
    mov rbp,rsp
    sub rsp,256
    mov [rbp-8],rcx
    ; Large raw BMP on fast storage: bounded sampled scanline I/O. Any
    ; ineligible/slow/short read returns to unchanged ReadWhole path.
    cmp qword [rcx+E_SIZE],8388608
    jb .whole_file
    lea rdx,[szExtBmpOnly]
    call IsExtIn
    test eax,eax
    jz .whole_file
    mov rcx,[rbp-8]
    call BmpPartialDecode
    test edx,edx                 ; decode attempted (success or failure)
    jnz .partial_done
    mov rcx,[rbp-8]
    call ThumbJobCurrent
    test eax,eax
    jz .fail
    jmp .whole_file
.partial_done:
    leave
    ret
.whole_file:
    mov rcx,[rbp-8]
    lea rcx,[rcx+E_PATH]
    lea rdx,[rbp-16]
    mov r8,[rbp-8]              ; profiling owner
    call ReadWhole
    test rax,rax
    jz .fail
    mov [rbp-24],rax
    mov rax,[rbp-8]
    lea rcx,[rax+E_PATH]
    call RouteForName
    ; dispatch par signature, extension en secours pour .gra/.pi/.iaf
    ; (en-tete Pi a offset variable selon le commentaire)
    mov rax,[rbp-8]
    lea rcx,[rax+E_PATH]
    mov [rbp-104],rcx
    call lstrlenA
    cmp rax,3
    jb .extdone
    mov rcx,[rbp-104]
    lea rcx,[rcx+rax-3]
    cmp byte [rcx],'.'
    jne .ext4
    movzx eax,byte [rcx+1]
    or eax,0x20
    cmp eax,'p'
    jne .ext4len
    movzx eax,byte [rcx+2]
    or eax,0x20
    cmp eax,'i'
    je .gra
.ext4len:
    mov rcx,[rbp-104]
    call lstrlenA
.ext4:
    cmp rax,4
    jb .extdone
    mov rcx,[rbp-104]
    lea rcx,[rcx+rax-4]
    cmp byte [rcx],'.'
    jne .extdone
    movzx eax,byte [rcx+1]
    or eax,0x20
    cmp eax,'g'
    jne .extiaf
    movzx eax,byte [rcx+2]
    or eax,0x20
    cmp eax,'r'
    jne .extdone
    movzx eax,byte [rcx+3]
    or eax,0x20
    cmp eax,'a'
    je .gra
    jmp .extdone
.extiaf:
    cmp eax,'i'
    jne .extdone
    movzx eax,byte [rcx+2]
    or eax,0x20
    cmp eax,'a'
    jne .extdone
    movzx eax,byte [rcx+3]
    or eax,0x20
    cmp eax,'f'
    je .iafexplicit
.extdone:
    cmp qword [rbp-16],96
    jb .notti
    mov rax,[rbp-24]
    cmp dword [rax],0x49542A2A
    je .ti
.notti:
    ; Signature Pi/JAST a offset variable : 1a dans les 0x170 premiers
    ; octets, en-tete au premier 00 suivant, "JAST" a en-tete+5 et
    ; profondeur 4/8/ff a en-tete+4 (MARU1 en-tete 19, MS_CUR 27,
    ; SB/ST en-tete 29 : l'ancien controle fixe a +34 ratait les deux
    ; premiers si l'extension n'etait pas .gra).
    mov rsi,[rbp-24]
    mov rcx,[rbp-16]
    cmp rcx,0x170
    jbe .gra_sigscan
    mov rcx,0x170
.gra_sigscan:
    xor r10d,r10d
.gra_sig1a:
    cmp r10,rcx
    jae .notgra
    cmp byte [rsi+r10],0x1A
    je .gra_sigfound
    inc r10
    jmp .gra_sig1a
.gra_sigfound:
    inc r10
.gra_sig00:
    cmp r10,[rbp-16]
    jae .notgra
    cmp byte [rsi+r10],0
    je .gra_sighdr
    inc r10
    jmp .gra_sig00
.gra_sighdr:
    lea rax,[r10+11]
    cmp rax,[rbp-16]
    ja .notgra
    cmp dword [rsi+r10+5],0x5453414A
    jne .notgra
    movzx eax,byte [rsi+r10+4]
    cmp eax,4
    je .gra
    cmp eax,8
    je .gra
    cmp eax,0xFF
    je .gra
.notgra:
    xor r11d,r11d
    jmp .iafcheck
.iafexplicit:
    mov r11d,1
.iafcheck:
    cmp qword [rbp-16],12
    jb .notiaf
    mov rax,[rbp-24]
    cmp dword [rax],0
    jne .notiaf
    cmp dword [rax+4],1
    ja .notiaf                    ; v41 dword1 0 historique, 1 = IT020S/IT023S
    mov eax,[rax+8]
    mov [rbp-160],rax             ; dword brut : bit31 = variante RLE
    and eax,0x7FFFFFFF
    cmp eax,26
    jb .notiaf
    cmp rax,[rbp-16]
    ja .iafsizeok
    ; Only explicit .iaf RLE can store more bytes than its BMP payload.
    test r11d,r11d
    jz .notiaf
    test dword [rbp-160],0x80000000
    jz .notiaf
.iafsizeok:
    cmp eax,67108864
    ja .notiaf
    ; IAF : en-tete 12 octets (8 zeros + taille decompressee), contenu
    ; BMP. Bit31 absent : flux LZSS type Okumura (hiv007, README v9).
    ; Bit31 pose : paires RLE (valeur,compteur), "The Maid's Story"
    ; IT023/MDEV0204/tb0000 (anieps.inc IafRleExpand, somme exacte).
    mov [rbp-104],rax
    mov rcx,[rbp-8]
    mov rdx,rax
    shr rdx,2
    add rdx,4096
    call BudgetChargeEntry
    test eax,eax
    jz .budgetfailfree
    test dword [rbp-160],0x80000000
    jnz .iafrle
    mov rcx,[rbp-24]
    add rcx,12
    mov rdx,[rbp-16]
    sub rdx,12
    mov r8,[rbp-104]
    call LzssDecompress
    test rax,rax
    jz .failfree
    jmp .iafdone
.iafrle:
    xor ecx,ecx
    mov rdx,[rbp-104]
    mov r8,MEM_COMMIT|MEM_RESERVE
    mov r9,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .failfree
    mov [rbp-112],rax
    mov rcx,[rbp-24]
    add rcx,12
    mov rdx,[rbp-16]
    sub rdx,12
    mov r8,[rbp-112]
    mov r9,[rbp-104]
    call IafRleExpand
    test eax,eax
    jz .iafrlefail
    mov rax,[rbp-112]
    cmp word [rax],0x4D42
    je .iafrleok
.iafrlefail:
    mov rcx,[rbp-8]
    mov dword [rcx+368],38        ; detail IAF RLE refuse
    mov rcx,[rbp-112]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
    jmp .failfree
.iafrleok:
    mov rax,[rbp-112]
.iafdone:
    mov [rbp-112],rax
    mov rcx,[rbp-24]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
    mov rax,[rbp-112]
    mov [rbp-24],rax
    mov rax,[rbp-104]
    mov [rbp-16],rax
.notiaf:
    cmp qword [rbp-16],18
    jb .failfree
    mov rax,[rbp-24]
    cmp word [rax],0x4D42
    je .bmp
    cmp word [rax],0x3650
    je .ppm
    cmp word [rax],0x3550
    je .ppm
    cmp dword [rax],0x66696F71
    je .qoi
    jmp .tga
.bmp:
    ; v41 bmpfix.inc : BMP 1/4/8/16/24/32, RLE8/RLE4, bitfields,
    ; DIB12/40+, top-down (NEW-10/11 RLE8, IMAGE9 1bpp, Wallp0 RLE4)
    mov rcx,[rbp-24]
    mov rdx,[rbp-16]
    mov r8,[rbp-8]
    mov r9d,'B'
    lea rax,[DecodeBmpRleNative]
    mov [rsp+32],rax
    call DecodeViaDecoder
    mov [rbp-96],rax
    mov rcx,[rbp-24]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
    mov rax,[rbp-96]
    leave
    ret

.ppm:
    ; P6/P5 : entete texte, maxval 255 suppose
    mov rax,[rbp-24]
    movzx eax,word [rax]
    mov [rbp-56],rax
    lea rax,[rbp-24]
    ; parseur simple : 3 entiers apres magic
    mov rsi,[rbp-24]
    add rsi,2
    mov [rbp-88],rsi
    mov rax,[rbp-24]
    add rax,[rbp-16]
    mov [rbp-96],rax            ; fin fichier pour ParseInt borne
    call ParseInt
    mov [rbp-40],rax
    call ParseInt
    mov [rbp-48],rax
    call ParseInt
    mov rax,[rbp-88]
    inc rax
    mov [rbp-32],rax
    cmp rax,[rbp-96]
    ja .failfree
    cmp qword [rbp-40],0
    jle .failfree
    cmp qword [rbp-48],0
    jle .failfree
    mov rax,[rbp-40]
    imul rax,[rbp-48]
    cmp qword [rbp-56],0x3650
    jne .ppmsize
    lea rax,[rax+rax*2]
.ppmsize:
    mov rcx,[rbp-96]
    sub rcx,[rbp-32]
    cmp rax,rcx
    ja .failfree
    call AllocPixels
    test rax,rax
    jz .failfree
    mov [rbp-72],rax
    mov rax,[rbp-40]
    imul rax,[rbp-48]
    mov [rbp-80],rax
    xor r10d,r10d
.ppml:
    cmp r10,[rbp-80]
    jae .make
    mov rax,r10
    and rax,4095
    jnz .ppmgo
    mov rcx,[rbp-8]
    mov edx,16384
    call BudgetChargeEntry
    test eax,eax
    jz .budgetfailpix
.ppmgo:
    mov rsi,[rbp-32]
    cmp qword [rbp-56],0x3650
    je .ppmrgb
    movzx eax,byte [rsi+r10]
    mov ecx,eax
    shl ecx,8
    or ecx,eax
    shl ecx,8
    or ecx,eax
    or ecx,0xFF000000
    jmp .ppmstore
.ppmrgb:
    lea rax,[r10+r10*2]
    movzx ecx,byte [rsi+rax]
    shl ecx,16
    movzx edx,byte [rsi+rax+1]
    shl edx,8
    or ecx,edx
    movzx edx,byte [rsi+rax+2]
    or ecx,edx
    or ecx,0xFF000000
.ppmstore:
    mov rdi,[rbp-72]
    mov [rdi+r10*4],ecx
    inc r10
    jmp .ppml
.qoi:
    cmp qword [rbp-16],14
    jb .failfree
    mov rax,[rbp-24]
    mov eax,[rax+4]
    bswap eax
    mov [rbp-40],rax
    mov rax,[rbp-24]
    mov eax,[rax+8]
    bswap eax
    mov [rbp-48],rax
    call AllocPixels
    test rax,rax
    jz .failfree
    mov [rbp-72],rax
    call DecodeQoi
    test eax,eax
    jz .failpix
    mov rax,[rbp-24]
    cmp byte [rax+12],4
    jne .make
    mov rcx,[rbp-8]
    mov dword [rcx+E_ALPHA],1
    jmp .make
.tga:
    mov rax,[rbp-24]
    movzx eax,byte [rax+2]
    cmp eax,2
    je .tgaok
    cmp eax,3
    je .tgaok
    cmp eax,10
    je .tgaok
    jmp .failfree
.tgaok:
    mov [rbp-56],rax
    mov rax,[rbp-24]
    movzx eax,word [rax+12]
    mov [rbp-40],rax
    mov rax,[rbp-24]
    movzx eax,word [rax+14]
    mov [rbp-48],rax
    mov rax,[rbp-24]
    movzx eax,byte [rax+16]
    mov [rbp-64],rax
    cmp eax,24
    je .tgabpp
    cmp eax,32
    je .tgabpp
    cmp eax,8
    je .tgabpp
    jmp .failfree
.tgabpp:
    mov rax,[rbp-24]
    movzx eax,byte [rax]
    add rax,18
    add rax,[rbp-24]
    mov [rbp-32],rax
    call AllocPixels
    test rax,rax
    jz .failfree
    mov [rbp-72],rax
    call DecodeTga
    test eax,eax
    jz .failpix
    mov rax,[rbp-24]
    cmp byte [rax+16],32
    jne .make
    movzx eax,byte [rax+17]
    and eax,15
    cmp eax,8
    jne .make
    mov rcx,[rbp-8]
    mov dword [rcx+E_ALPHA],1
    jmp .make
.gra:
    ; Format Pi (JAST .GRA/.PI) : commentaire termine par 1a, bourrage,
    ; en-tete au premier 00 : +1 mode, +2 ratio, +4 profondeur
    ; (4 ou ff=16 couleurs, 8=256 couleurs), +5 nom compresseur,
    ; +9 longueur specifique BE, puis largeur BE, hauteur BE,
    ; palette couleurs*3 triplets RGB (nibble haut significatif,
    ; expansion n*17), flux Pi. [rbp-160]=couleurs (16 ou 256).
    mov rsi,[rbp-24]
    mov rcx,[rbp-16]
    cmp rcx,0x170
    jbe .gra_scan1
    mov rcx,0x170
.gra_scan1:
    xor r10d,r10d
.gra_find1a:
    cmp r10,rcx
    jae .failfree
    cmp byte [rsi+r10],0x1A
    je .gra_found1a
    inc r10
    jmp .gra_find1a
.gra_found1a:
    inc r10
.gra_find00:
    cmp r10,[rbp-16]
    jae .failfree
    cmp byte [rsi+r10],0
    je .gra_hdr
    inc r10
    jmp .gra_find00
.gra_hdr:
    mov [rbp-104],r10
    lea rax,[r10+11]
    cmp rax,[rbp-16]
    ja .failfree
    lea rax,[rsi+r10]
    movzx eax,byte [rax+4]
    cmp eax,8
    je .gra_depth256
    cmp eax,4
    je .gra_depth16
    cmp eax,0xFF
    jne .failfree
.gra_depth16:
    mov qword [rbp-160],16
    jmp .gra_depthok
.gra_depth256:
    mov qword [rbp-160],256
.gra_depthok:
    mov rax,[rbp-24]
    add rax,[rbp-104]
    movzx eax,word [rax+9]
    xchg al,ah
    movzx rax,ax
    mov [rbp-112],rax
    mov rcx,[rbp-104]
    add rcx,11
    add rcx,[rbp-112]
    mov [rbp-120],rcx
    lea rax,[rcx+4]
    cmp rax,[rbp-16]
    ja .failfree
    mov rax,[rbp-24]
    movzx eax,word [rax+rcx]
    xchg al,ah
    movzx rax,ax
    mov [rbp-40],rax
    mov rax,[rbp-24]
    mov rcx,[rbp-120]
    movzx eax,word [rax+rcx+2]
    xchg al,ah
    movzx rax,ax
    mov [rbp-48],rax
    cmp qword [rbp-40],0
    je .failfree
    cmp qword [rbp-48],0
    je .failfree
    cmp qword [rbp-40],8192
    ja .failfree
    cmp qword [rbp-48],8192
    ja .failfree
    mov rax,[rbp-120]
    add rax,4
    mov [rbp-128],rax
    mov rcx,[rbp-160]
    lea rcx,[rcx+rcx*2]
    add rax,rcx
    mov [rbp-136],rax
    cmp rax,[rbp-16]
    jae .failfree
    call AllocPixels
    test rax,rax
    jz .failfree
    mov [rbp-72],rax
    mov rax,[rbp-40]
    imul rax,[rbp-48]
    mov [rbp-144],rax
    mov rcx,[rbp-8]
    mov rdx,rax
    shr rdx,2
    add rdx,4096
    mov rax,[rbp-160]
    imul rax,rax
    shr rax,2
    add rdx,rax
    call BudgetChargeEntry
    test eax,eax
    jz .budgetfailpix
    ; Buffer indices + table delta : total + couleurs^2 octets.
    ; NE PAS reprendre rax ici : BudgetChargeEntry retourne 1, ce qui
    ; allouait une seule page depuis v32 (debordement si total>4096).
    xor ecx,ecx
    mov rdx,[rbp-144]
    mov rax,[rbp-160]
    imul rax,rax
    add rdx,rax
    mov r8,MEM_COMMIT|MEM_RESERVE
    mov r9,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .failpix
    mov [rbp-152],rax
    mov rcx,[rbp-24]
    add rcx,[rbp-136]
    mov rdx,[rbp-16]
    sub rdx,[rbp-136]
    mov r8,[rbp-40]
    mov r9,[rbp-48]
    mov rax,[rbp-152]
    mov [rsp+32],rax
    mov rax,[rbp-160]
    mov [rsp+40],rax
    mov rax,[rbp-152]
    add rax,[rbp-144]
    mov [rsp+48],rax
    call PiDecode
    test eax,eax
    jz .gra_failidx
    xor r10d,r10d
.gra_conv:
    cmp r10,[rbp-144]
    jae .gra_done
    mov rax,r10
    and rax,4095
    jnz .gra_go
    mov rcx,[rbp-8]
    mov edx,16384
    call BudgetChargeEntry
    test eax,eax
    jnz .gra_go
    mov rcx,[rbp-152]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
    jmp .budgetfailpix
.gra_go:
    mov rax,[rbp-152]
    movzx eax,byte [rax+r10]
    mov rcx,[rbp-160]
    dec rcx
    and rax,rcx
    lea rax,[rax+rax*2]
    mov rcx,[rbp-24]
    add rcx,[rbp-128]
    add rcx,rax
    movzx eax,byte [rcx]
    mov edx,eax
    and edx,0xF0
    shr eax,4
    or edx,eax
    shl edx,16
    movzx eax,byte [rcx+1]
    mov r8d,eax
    and r8d,0xF0
    shr eax,4
    or r8d,eax
    shl r8d,8
    or edx,r8d
    movzx eax,byte [rcx+2]
    mov r8d,eax
    and r8d,0xF0
    shr eax,4
    or r8d,eax
    or edx,r8d
    or edx,0xFF000000
    mov rax,[rbp-72]
    mov [rax+r10*4],edx
    inc r10
    jmp .gra_conv
.gra_done:
    mov rcx,[rbp-152]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
    jmp .make
.gra_failidx:
    mov rcx,[rbp-152]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
    jmp .failpix

.ti:
    ; Picture TI-89/92+/V200 (.89i/.9xi/.v2i) : signature **TI89** ou
    ; **TI92P*, type 0x10 a +72, A5 5A a +80, 4 zeros a +82, taille
    ; variable BE a +86, hauteur BE a +88, largeur BE a +90, bitmap
    ; 1 bit MSB d'abord, ceil(largeur/8) octets par ligne, tag 0xDF,
    ; checksum 2 octets en fin de fichier. Pas de plan de gris dans
    ; une variable PIC standard. Verifie sur IMAGE.9XI (234x113).
    mov rax,[rbp-24]
    cmp byte [rax+72],0x10
    jne .failfree
    cmp word [rax+80],0x5AA5
    jne .failfree
    movzx eax,word [rax+86]
    xchg al,ah
    movzx rax,ax
    mov [rbp-104],rax
    lea rcx,[rax+90]
    cmp rcx,[rbp-16]
    ja .failfree
    mov rax,[rbp-24]
    movzx eax,word [rax+88]
    xchg al,ah
    movzx rax,ax
    mov [rbp-48],rax
    mov rax,[rbp-24]
    movzx eax,word [rax+90]
    xchg al,ah
    movzx rax,ax
    mov [rbp-40],rax
    cmp qword [rbp-40],0
    je .failfree
    cmp qword [rbp-48],0
    je .failfree
    cmp qword [rbp-40],8192
    ja .failfree
    cmp qword [rbp-48],8192
    ja .failfree
    mov rax,[rbp-40]
    add rax,7
    shr rax,3
    mov [rbp-112],rax
    imul rax,[rbp-48]
    add rax,5
    cmp rax,[rbp-104]
    ja .failfree
    mov rcx,[rbp-24]
    lea rcx,[rcx+rax+87]
    cmp byte [rcx],0xDF
    jne .failfree
    call AllocPixels
    test rax,rax
    jz .failfree
    mov [rbp-72],rax
    xor r10d,r10d
.tiy:
    cmp r10,[rbp-48]
    jae .make
    mov rcx,[rbp-8]
    mov rdx,[rbp-40]
    shr rdx,2
    add rdx,64
    call BudgetChargeEntry
    test eax,eax
    jz .budgetfailpix
    mov rax,r10
    imul rax,[rbp-112]
    mov rcx,[rbp-24]
    lea rsi,[rcx+rax+92]
    mov rax,r10
    imul rax,[rbp-40]
    mov rdi,[rbp-72]
    lea rdi,[rdi+rax*4]
    xor r11d,r11d
.tix:
    cmp r11,[rbp-40]
    jae .tiynext
    mov rax,r11
    shr rax,3
    movzx eax,byte [rsi+rax]
    mov ecx,r11d
    and ecx,7
    mov edx,7
    sub edx,ecx
    mov ecx,edx
    shr eax,cl
    and eax,1
    mov edx,0xFFFFFFFF
    test eax,eax
    jz .tiput
    mov edx,0xFF000000
.tiput:
    mov [rdi+r11*4],edx
    inc r11
    jmp .tix
.tiynext:
    inc r10
    jmp .tiy
.make:
    mov rcx,[rbp-8]
    mov edx,4                   ; phase vignette-GDI
    call SetPhase
    mov rcx,[rbp-72]
    mov edx,[rbp-40]
    mov r8d,[rbp-48]
    mov r9,[rbp-8]
    call MakeThumb
    mov [rbp-96],rax
    mov rcx,[rbp-72]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
    mov rcx,[rbp-24]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
    mov rax,[rbp-96]
    leave
    ret
.budgetfailpix:
    mov rcx,[rbp-8]
    mov dword [rcx+348],3
    mov dword [rcx+368],33
    jmp .failpix
.budgetfailfree:
    mov rcx,[rbp-8]
    mov dword [rcx+348],3
    mov dword [rcx+368],33
    jmp .failfree
.failpix:
    mov rcx,[rbp-72]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
.failfree:
    mov rcx,[rbp-24]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
.fail:
    xor eax,eax
    leave
    ret

; LzssDecompress(rcx=src, rdx=srcLen, r8=outSize) -> rax buffer ou 0
; LZSS type Okumura (format .iaf) : anneau 4096 initialise a zero,
; r initial 4078, flags LSB->MSB, bit1=litteral, bit0=match 2 octets
; pos=a|((b&0xF0)<<4) absolue dans l'anneau, len=(b&0x0F)+3.
; Chaque octet emis est ecrit dans l'anneau. Sequentiel obligatoire.
; Si sortie = outSize-1 (dernier octet perdu par l'encodeur, cas
; hiv007.iaf), le dernier octet replique le precedent.
LzssDecompress:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    xor ecx,ecx
    mov rdx,[rbp-24]
    mov r8,MEM_COMMIT|MEM_RESERVE
    mov r9,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .fail
    mov [rbp-32],rax
    xor ecx,ecx
    mov edx,4096
    mov r8,MEM_COMMIT|MEM_RESERVE
    mov r9,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .failout
    mov [rbp-40],rax
    mov rsi,[rbp-8]
    mov rax,rsi
    add rax,[rbp-16]
    mov [rbp-48],rax
    mov rdi,[rbp-32]
    mov rax,rdi
    add rax,[rbp-24]
    mov [rbp-56],rax
    mov r10,[rbp-40]
    mov r11d,4078
.outer:
    cmp rsi,[rbp-48]
    jae .done
    cmp rdi,[rbp-56]
    jae .done
    movzx eax,byte [rsi]
    inc rsi
    mov [rbp-64],rax
    mov qword [rbp-72],8
.bit:
    cmp rdi,[rbp-56]
    jae .done
    mov rax,[rbp-64]
    mov rcx,rax
    shr rax,1
    mov [rbp-64],rax
    test ecx,1
    jnz .literal
    ; match : 2 octets
    mov rax,[rbp-48]
    sub rax,rsi
    cmp rax,2
    jb .done
    movzx eax,byte [rsi]
    movzx edx,byte [rsi+1]
    add rsi,2
    mov ecx,edx
    and ecx,0xF0
    shl ecx,4
    or eax,ecx
    mov [rbp-80],rax
    and edx,0x0F
    add edx,3
    mov [rbp-88],rdx
    mov qword [rbp-96],0
.mloop:
    mov rax,[rbp-96]
    cmp rax,[rbp-88]
    jae .nextbit
    cmp rdi,[rbp-56]
    jae .done
    add rax,[rbp-80]
    and eax,0xFFF
    movzx ecx,byte [r10+rax]
    mov [rdi],cl
    inc rdi
    mov [r10+r11],cl
    inc r11d
    and r11d,0xFFF
    inc qword [rbp-96]
    jmp .mloop
.literal:
    cmp rsi,[rbp-48]
    jae .done
    movzx ecx,byte [rsi]
    inc rsi
    mov [rdi],cl
    inc rdi
    mov [r10+r11],cl
    inc r11d
    and r11d,0xFFF
.nextbit:
    dec qword [rbp-72]
    jnz .bit
    jmp .outer
.done:
    mov rax,rdi
    sub rax,[rbp-32]
    mov [rbp-104],rax
    mov rcx,[rbp-40]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
    mov rax,[rbp-104]
    cmp rax,[rbp-24]
    je .ok
    mov rcx,[rbp-24]
    dec rcx
    cmp rax,rcx
    jne .failout
    test rax,rax
    jz .failout
    mov rcx,[rbp-32]
    movzx eax,byte [rcx+rax-1]
    mov rdx,[rbp-24]
    mov [rcx+rdx-1],al
.ok:
    mov rax,[rbp-32]
    leave
    ret
.failout:
    mov rcx,[rbp-32]
    xor edx,edx
    mov r8,MEM_RELEASE
    call VirtualFree
.fail:
    xor eax,eax
    leave
    ret

; PiDecode(rcx=flux, rdx=len, r8=w, r9=h, [rsp+32]=out indices W*H,
;          [rsp+40]=couleurs 16 ou 256, [rsp+48]=table delta couleurs^2)
; Format Pi (JAST .GRA/.PI, 16 ou 256 couleurs) : flux bit a bit MSB
; d'abord, codes delta (encodage 4 ou 8 bits selon couleurs) +
; move-to-front sur dtable[couleurs][couleurs], repetitions loc0..4.
; Algorithme decrit par SuperSakura (doc/gfx/jast-gra-brge-img.md et
; mooncore.eu/bunny/txt/pi-pic.htm), reimplemente ici.
; Retour eax=1 si W*H indices emis, 0 si parametres invalides.
; Lecture au-dela du flux = bits 0 (garde d'iterations bornee) ;
; longueurs de repetition bornees a la sortie restante.
PiDecode:
    push rbp
    mov rbp,rsp
    sub rsp,640
    mov [rbp-8],rcx
    mov rax,rcx
    add rax,rdx
    mov [rbp-16],rax
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
    mov rax,[rbp+56]
    mov [rbp-208],rax
    mov rax,[rbp+64]
    mov [rbp-216],rax
    cmp qword [rbp-208],16
    je .paramsok
    cmp qword [rbp-208],256
    jne .fail
.paramsok:
    cmp qword [rbp-24],1
    jb .fail
    cmp qword [rbp-24],8192
    ja .fail
    cmp qword [rbp-32],1
    jb .fail
    cmp qword [rbp-32],8192
    ja .fail
    cmp qword [rbp-40],0
    je .fail
    cmp qword [rbp-216],0
    je .fail
    mov rax,r8
    imul rax,r9
    mov [rbp-56],rax
    mov qword [rbp-48],0
    mov qword [rbp-64],0
    mov qword [rbp-72],0
    mov qword [rbp-80],0
    mov qword [rbp-88],255
    mov qword [rbp-96],1
    mov rax,[rbp-56]
    shl rax,2
    add rax,10000
    mov [rbp-184],rax
    xor r10d,r10d
.dt_i:
    cmp r10,[rbp-208]
    jae .dt_done
    xor r11d,r11d
.dt_j:
    cmp r11,[rbp-208]
    jae .dt_next
    mov rax,r10
    add rax,[rbp-208]
    sub rax,r11
    mov rcx,[rbp-208]
    dec rcx
    and rax,rcx
    mov rcx,r10
    imul rcx,[rbp-208]
    add rcx,r11
    mov rdx,[rbp-216]
    mov [rdx+rcx],al
    inc r11d
    jmp .dt_j
.dt_next:
    inc r10d
    jmp .dt_i
.dt_done:
    call .delta
    call .delta
    mov qword [rbp-128],1
    call .repetition
.main:
    mov rax,[rbp-48]
    cmp rax,[rbp-56]
    jae .ok
    dec qword [rbp-184]
    jz .fail
    cmp qword [rbp-96],0
    je .deltas
    mov qword [rbp-128],0
    call .repetition
    jmp .main
.deltas:
    call .delta
    call .delta
    call .readbit
    test eax,eax
    jnz .main
    mov qword [rbp-96],1
    mov qword [rbp-88],255
    jmp .main
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

.readbit:
    cmp qword [rbp-72],0
    jne .rb_have
    mov rax,[rbp-8]
    cmp rax,[rbp-16]
    jae .rb_zero
    movzx eax,byte [rax]
    inc qword [rbp-8]
    mov [rbp-64],rax
    jmp .rb_set
.rb_zero:
    mov qword [rbp-64],0
.rb_set:
    mov qword [rbp-72],8
.rb_have:
    mov rax,[rbp-64]
    shr rax,7
    and eax,1
    shl qword [rbp-64],1
    dec qword [rbp-72]
    ret

.readbits:
    mov [rbp-104],rcx
    mov qword [rbp-120],0
.rbs_loop:
    cmp qword [rbp-104],0
    je .rbs_done
    call .readbit
    mov rcx,[rbp-120]
    shl rcx,1
    or rcx,rax
    mov [rbp-120],rcx
    dec qword [rbp-104]
    jmp .rbs_loop
.rbs_done:
    mov rax,[rbp-120]
    ret

.delta:
    mov rax,[rbp-48]
    cmp rax,[rbp-56]
    jae .d_ret
    call .readbit
    test eax,eax
    jz .d_zero
    call .readbit
    mov [rbp-136],rax
    jmp .d_emit
.d_zero:
    call .readbit
    test eax,eax
    jnz .d_01
    call .readbit
    add eax,2
    mov [rbp-136],rax
    jmp .d_emit
.d_01:
    call .readbit
    test eax,eax
    jnz .d_011
    mov ecx,2
    call .readbits
    add eax,4
    mov [rbp-136],rax
    jmp .d_emit
.d_011:
    cmp qword [rbp-208],16
    je .d_011_16
    ; Encodage delta 8 bits (256 couleurs) :
    ; 0110xxx=8-15 01110xxxx=16-31 011110xxxxx=32-63
    ; 0111110xxxxxx=64-127 0111111xxxxxxx=128-255
    call .readbit
    test eax,eax
    jnz .d_0111
    mov ecx,3
    call .readbits
    add eax,8
    mov [rbp-136],rax
    jmp .d_emit
.d_0111:
    call .readbit
    test eax,eax
    jnz .d_01111
    mov ecx,4
    call .readbits
    add eax,16
    mov [rbp-136],rax
    jmp .d_emit
.d_01111:
    call .readbit
    test eax,eax
    jnz .d_011111
    mov ecx,5
    call .readbits
    add eax,32
    mov [rbp-136],rax
    jmp .d_emit
.d_011111:
    call .readbit
    test eax,eax
    jnz .d_0111111
    mov ecx,6
    call .readbits
    add eax,64
    mov [rbp-136],rax
    jmp .d_emit
.d_0111111:
    mov ecx,7
    call .readbits
    add eax,128
    mov [rbp-136],rax
    jmp .d_emit
.d_011_16:
    mov ecx,3
    call .readbits
    add eax,8
    mov [rbp-136],rax
.d_emit:
    mov rax,[rbp-80]
    imul rax,[rbp-208]
    mov rcx,[rbp-216]
    add rcx,rax
    mov [rbp-144],rcx
    mov rax,[rbp-136]
    movzx eax,byte [rcx+rax]
    mov [rbp-152],rax
    mov rax,[rbp-136]
.d_mtf:
    test rax,rax
    jz .d_mtf_done
    mov rcx,[rbp-144]
    movzx edx,byte [rcx+rax-1]
    mov [rcx+rax],dl
    dec rax
    jmp .d_mtf
.d_mtf_done:
    mov rcx,[rbp-144]
    mov rax,[rbp-152]
    mov [rcx],al
    mov rcx,[rbp-40]
    add rcx,[rbp-48]
    mov [rcx],al
    inc qword [rbp-48]
    mov [rbp-80],rax
.d_ret:
    ret

; .repetition : [rbp-128]=minus
.repetition:
    call .readbit
    mov [rbp-136],rax
    call .readbit
    mov rcx,[rbp-136]
    shl rcx,1
    or rcx,rax
    cmp rcx,3
    jne .r_type
    call .readbit
    add eax,3
    mov rcx,rax
.r_type:
    mov [rbp-144],rcx
    cmp rcx,[rbp-88]
    jne .r_new
    mov qword [rbp-96],0
    cmp qword [rbp-48],0
    je .r_ret
    mov rcx,[rbp-40]
    add rcx,[rbp-48]
    movzx eax,byte [rcx-1]
    mov [rbp-80],rax
.r_ret:
    ret
.r_new:
    mov [rbp-88],rcx
    mov qword [rbp-152],0
.r_gamma:
    call .readbit
    test eax,eax
    jz .r_gamma_done
    inc qword [rbp-152]
    cmp qword [rbp-152],24
    jb .r_gamma
.r_gamma_done:
    mov rcx,[rbp-152]
    call .readbits
    mov [rbp-160],rax
    mov eax,1
    mov rcx,[rbp-152]
    shl rax,cl
    add rax,[rbp-160]
    sub rax,[rbp-128]
    shl rax,1
    mov [rbp-168],rax
    ; borner a total-pos
    mov rcx,[rbp-56]
    sub rcx,[rbp-48]
    cmp rax,rcx
    jbe .r_lenok
    mov [rbp-168],rcx
.r_lenok:
    cmp qword [rbp-168],0
    jle .r_ret
    cmp qword [rbp-144],0
    je .r_loc0
    ; repofs selon type
    mov rax,[rbp-24]
    cmp qword [rbp-144],1
    je .r_ofs
    cmp qword [rbp-144],2
    jne .r_ofs34
    shl rax,1
    jmp .r_ofs
.r_ofs34:
    cmp qword [rbp-144],3
    jne .r_ofs4
    dec rax
    jmp .r_ofs
.r_ofs4:
    inc rax
.r_ofs:
    mov [rbp-176],rax
    cmp rax,[rbp-48]
    jbe .r_copy
    ; remplissage alterne out[0],out[1] (loc3/4 inverse)
    mov rax,[rbp-176]
    sub rax,[rbp-48]
    cmp rax,[rbp-168]
    jbe .r_filln
    mov rax,[rbp-168]
.r_filln:
    mov [rbp-192],rax
    mov qword [rbp-200],0
.r_fill:
    mov rax,[rbp-200]
    cmp rax,[rbp-192]
    jae .r_filldone
    mov rcx,[rbp-40]
    movzx eax,byte [rcx]
    movzx edx,byte [rcx+1]
    cmp qword [rbp-144],3
    jb .r_fillord
    xchg eax,edx
.r_fillord:
    test qword [rbp-200],1
    jz .r_fillpick
    mov eax,edx
.r_fillpick:
    mov rcx,[rbp-40]
    add rcx,[rbp-48]
    mov [rcx],al
    inc qword [rbp-48]
    inc qword [rbp-200]
    jmp .r_fill
.r_filldone:
    mov rax,[rbp-192]
    sub [rbp-168],rax
    cmp qword [rbp-168],0
    jle .r_ret
.r_copy:
    ; Garde : loc3 avec w=1 donne ofs=0 (copie depuis la position
    ; courante, jamais emis par un encodeur valide) ; ofs borne a
    ; [1,pos] pour ne jamais lire hors sortie sur flux hostile.
    cmp qword [rbp-176],0
    jne .r_ofspos
    mov qword [rbp-176],1
.r_ofspos:
    mov rax,[rbp-176]
    cmp rax,[rbp-48]
    jbe .r_copyok
    mov rax,[rbp-48]
    test rax,rax
    jz .r_ret
    mov [rbp-176],rax
.r_copyok:
    mov qword [rbp-200],0
.r_copyloop:
    mov rax,[rbp-200]
    cmp rax,[rbp-168]
    jae .r_ret
    mov rcx,[rbp-40]
    add rcx,[rbp-48]
    sub rcx,[rbp-176]
    movzx eax,byte [rcx]
    mov rcx,[rbp-40]
    add rcx,[rbp-48]
    mov [rcx],al
    inc qword [rbp-48]
    inc qword [rbp-200]
    jmp .r_copyloop
.r_loc0:
    mov qword [rbp-176],2
    cmp qword [rbp-48],4
    jb .r_copy
    mov rcx,[rbp-40]
    add rcx,[rbp-48]
    movzx eax,byte [rcx-1]
    movzx edx,byte [rcx-2]
    cmp eax,edx
    je .r_copy
    mov qword [rbp-176],4
    jmp .r_copy

; AllocPixels : utilise [rbp-40]=w [rbp-48]=h du cadre appelant DecodeNative
; ATTENTION : appele uniquement depuis DecodeNative, meme rbp logique via pile :
; on lit les slots de l'appelant a [rbp+...] apres push rbp : w=[rbp+16+... ]
; Implementation : l'appelant passe par un saut de cadre partage, voir ci-dessous.
AllocPixels:
    push rbp
    mov rbp,rsp
    sub rsp,112
    ; cadre DecodeNative : son rbp = [rbp+16] chaine : [rbp] ancien rbp
    mov rax,[rbp]
    mov rcx,[rax-40]
    mov rdx,[rax-48]
    cmp rcx,0
    jle .fail
    cmp rdx,0
    jle .fail
    cmp rcx,16384
    ja .fail
    cmp rdx,16384
    ja .fail
    imul rcx,rdx
    shl rcx,2
    cmp rcx,268435456
    ja .fail
    xor ecx,ecx
    mov rdx,rcx
    ; rcx ecrase : recalculer
    mov rax,[rbp]
    mov rcx,[rax-40]
    imul rcx,[rax-48]
    shl rcx,2
    mov rdx,rcx
    xor ecx,ecx
    mov r8,MEM_COMMIT|MEM_RESERVE
    mov r9,PAGE_READWRITE
    call VirtualAlloc
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; ParseInt : [rbp-88] curseur du cadre DecodeNative, retour rax
ParseInt:
    push rbp
    mov rbp,rsp
    sub rsp,112
    mov rax,[rbp]
    mov rsi,[rax-88]
.skip:
    mov rax,[rbp]
    cmp rsi,[rax-96]
    jae .eof
    movzx eax,byte [rsi]
    cmp al,'#'
    je .comment
    cmp al,' '
    je .skip1
    cmp al,10
    je .skip1
    cmp al,13
    je .skip1
    cmp al,9
    je .skip1
    jmp .digits
.comment:
    inc rsi
    mov rax,[rbp]
    cmp rsi,[rax-96]
    jae .eof
    cmp byte [rsi],10
    jne .comment
    jmp .skip
.skip1:
    inc rsi
    jmp .skip
.digits:
    xor eax,eax
.dloop:
    mov rax,[rbp]
    cmp rsi,[rax-96]
    jae .done
    movzx ecx,byte [rsi]
    cmp cl,'0'
    jb .done
    cmp cl,'9'
    ja .done
    imul rax,10
    movzx ecx,cl
    sub ecx,'0'
    add rax,rcx
    inc rsi
    jmp .dloop
.done:
    mov rcx,[rbp]
    mov [rcx-88],rsi
    leave
    ret
.eof:
    xor eax,eax
    mov rcx,[rbp]
    mov [rcx-88],rsi
    leave
    ret

; DecodeQoi : cadre DecodeNative, pixels [rbp-72], src [rbp-24]
DecodeQoi:
    push rbp
    mov rbp,rsp
    sub rsp,384
    mov rax,[rbp]
    mov rcx,[rax-40]
    imul rcx,[rax-48]
    mov [rbp-8],rcx
    mov rsi,[rax-24]
    add rsi,14
    mov [rbp-16],rsi
    mov rcx,[rax-24]
    add rcx,[rax-16]
    mov [rbp-64],rcx            ; fin fichier
    mov rdi,[rax-72]
    mov [rbp-24],rdi
    ; index 64 pixels zero [rbp-320]
    lea rdi,[rbp-320]
    vpxor ymm0,ymm0,ymm0
    xor ecx,ecx
.z:
    vmovdqu [rdi+rcx],ymm0
    add rcx,32
    cmp rcx,256
    jb .z
    vzeroupper
    mov dword [rbp-32],0xFF000000
    xor r10d,r10d
.loop:
    cmp r10,[rbp-8]
    jae .ok
    mov rax,r10
    and rax,4095
    jnz .qgo
    mov rax,[rbp]
    mov rcx,[rax-8]
    mov edx,16384
    call BudgetChargeEntry
    test eax,eax
    jz .budgetfail
.qgo:
    mov rsi,[rbp-16]
    cmp rsi,[rbp-64]
    jae .fail
    movzx eax,byte [rsi]
    inc qword [rbp-16]
    cmp al,0xFE
    je .rgb
    cmp al,0xFF
    je .rgba
    mov ecx,eax
    and ecx,0xC0
    cmp ecx,0x00
    je .index
    cmp ecx,0x40
    je .diff
    cmp ecx,0x80
    je .luma
    ; run
    and eax,0x3F
    inc eax
    mov [rbp-40],rax
.run:
    cmp qword [rbp-40],0
    je .loop
    cmp r10,[rbp-8]
    jae .ok
    mov eax,[rbp-32]
    mov rdi,[rbp-24]
    mov [rdi+r10*4],eax
    inc r10
    dec qword [rbp-40]
    jmp .run
.rgb:
    mov rsi,[rbp-16]
    lea rax,[rsi+3]
    cmp rax,[rbp-64]
    ja .fail
    movzx eax,byte [rsi]
    shl eax,16
    movzx ecx,byte [rsi+1]
    shl ecx,8
    or eax,ecx
    movzx ecx,byte [rsi+2]
    or eax,ecx
    mov ecx,[rbp-32]              ; QOI RGB keeps previous alpha
    and ecx,0xFF000000
    or eax,ecx
    add qword [rbp-16],3
    mov [rbp-32],eax
    jmp .store
.rgba:
    mov rsi,[rbp-16]
    lea rax,[rsi+4]
    cmp rax,[rbp-64]
    ja .fail
    movzx eax,byte [rsi+3]
    shl eax,24
    movzx ecx,byte [rsi]
    shl ecx,16
    or eax,ecx
    movzx ecx,byte [rsi+1]
    shl ecx,8
    or eax,ecx
    movzx ecx,byte [rsi+2]
    or eax,ecx
    add qword [rbp-16],4
    mov [rbp-32],eax
    jmp .store
.index:
    and eax,0x3F
    lea rsi,[rbp-320]
    mov eax,[rsi+rax*4]
    mov [rbp-32],eax
    jmp .store
.diff:
    mov [rbp-40],rax
    mov eax,[rbp-32]
    mov ecx,[rbp-40]
    shr ecx,4
    and ecx,3
    sub ecx,2
    shl ecx,16
    add eax,ecx
    mov ecx,[rbp-40]
    shr ecx,2
    and ecx,3
    sub ecx,2
    shl ecx,8
    add eax,ecx
    mov ecx,[rbp-40]
    and ecx,3
    sub ecx,2
    add eax,ecx
    mov [rbp-32],eax
    jmp .store
.luma:
    mov [rbp-40],rax
    mov rsi,[rbp-16]
    cmp rsi,[rbp-64]
    jae .fail
    movzx eax,byte [rsi]
    inc qword [rbp-16]
    mov [rbp-48],rax
    mov ecx,[rbp-40]
    and ecx,0x3F
    sub ecx,32
    mov [rbp-56],rcx
    mov eax,[rbp-32]
    mov ecx,[rbp-56]
    mov rdx,[rbp-48]
    shr rdx,4
    and edx,0xF
    sub edx,8
    add edx,ecx
    shl edx,16
    add eax,edx
    mov edx,ecx
    shl edx,8
    add eax,edx
    mov rdx,[rbp-48]
    and edx,0xF
    sub edx,8
    add edx,ecx
    add eax,edx
    mov [rbp-32],eax
.store:
    mov eax,[rbp-32]
    mov rdi,[rbp-24]
    mov [rdi+r10*4],eax
    ; index hash
    mov eax,[rbp-32]
    mov ecx,eax
    shr ecx,16
    and ecx,0xFF
    imul ecx,3
    mov edx,eax
    shr edx,8
    and edx,0xFF
    imul edx,5
    add ecx,edx
    mov edx,eax
    and edx,0xFF
    imul edx,7
    add ecx,edx
    mov edx,eax
    shr edx,24
    imul edx,11
    add ecx,edx
    and ecx,63
    lea rsi,[rbp-320]
    mov eax,[rbp-32]
    mov [rsi+rcx*4],eax
    inc r10
    jmp .loop
.ok:
    mov eax,1
    leave
    ret
.budgetfail:
    mov rax,[rbp]
    mov rcx,[rax-8]
    mov dword [rcx+348],3
    mov dword [rcx+368],33
.fail:
    xor eax,eax
    leave
    ret

; DecodeTga : cadre DecodeNative
DecodeTga:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov rax,[rbp]
    mov rcx,[rax-40]
    imul rcx,[rax-48]
    mov [rbp-8],rcx
    mov rcx,[rax-32]
    mov [rbp-16],rcx
    mov rcx,[rax-72]
    mov [rbp-24],rcx
    mov rcx,[rax-56]
    mov [rbp-32],rcx
    mov rcx,[rax-64]
    shr rcx,3
    mov [rbp-40],rcx
    mov rcx,[rax-24]
    add rcx,[rax-16]
    mov [rbp-72],rcx            ; fin fichier
    mov qword [rbp-80],0        ; erreur curseur/budget
    xor r10d,r10d
.loop:
    cmp r10,[rbp-8]
    jae .flip
    mov rax,r10
    and rax,4095
    jnz .tgo
    mov rax,[rbp]
    mov rcx,[rax-8]
    mov edx,16384
    call BudgetChargeEntry
    test eax,eax
    jz .budgetfail
.tgo:
    cmp qword [rbp-32],10
    je .rle
    call TgaPixel
    cmp qword [rbp-80],0
    jne .fail
    mov rdi,[rbp-24]
    mov [rdi+r10*4],eax
    inc r10
    jmp .loop
.rle:
    mov rsi,[rbp-16]
    cmp rsi,[rbp-72]
    jae .fail
    movzx eax,byte [rsi]
    inc qword [rbp-16]
    mov [rbp-48],rax
    and eax,0x7F
    inc eax
    mov [rbp-56],rax
    test qword [rbp-48],0x80
    jz .raw
    call TgaPixel
    cmp qword [rbp-80],0
    jne .fail
    mov [rbp-64],eax
.rlerun:
    cmp qword [rbp-56],0
    je .loop
    cmp r10,[rbp-8]
    jae .flip
    mov eax,[rbp-64]
    mov rdi,[rbp-24]
    mov [rdi+r10*4],eax
    inc r10
    dec qword [rbp-56]
    jmp .rlerun
.raw:
    cmp qword [rbp-56],0
    je .loop
    cmp r10,[rbp-8]
    jae .flip
    call TgaPixel
    cmp qword [rbp-80],0
    jne .fail
    mov rdi,[rbp-24]
    mov [rdi+r10*4],eax
    inc r10
    dec qword [rbp-56]
    jmp .raw
.flip:
    ; origine bas-gauche par defaut : retourner verticalement si bit5 = 0
    mov rax,[rbp]
    mov rax,[rax-24]
    movzx eax,byte [rax+17]
    test eax,0x20
    jnz .ok
    mov rax,[rbp]
    mov rcx,[rax-48]
    shr rcx,1
    xor r10d,r10d
.floop:
    cmp r10,rcx
    jae .ok
    mov rax,[rbp]
    mov rdx,[rax-48]
    dec rdx
    sub rdx,r10
    mov [rbp-48],rdx
    xor r11d,r11d
.fx:
    mov rax,[rbp]
    cmp r11,[rax-40]
    jae .fxdone
    mov rax,[rbp]
    mov rcx,r10
    imul rcx,[rax-40]
    add rcx,r11
    mov rdx,[rbp-48]
    imul rdx,[rax-40]
    add rdx,r11
    mov rdi,[rbp-24]
    mov eax,[rdi+rcx*4]
    mov esi,[rdi+rdx*4]
    mov [rdi+rcx*4],esi
    mov [rdi+rdx*4],eax
    inc r11
    jmp .fx
.fxdone:
    inc r10
    mov rax,[rbp]
    mov rcx,[rax-48]
    shr rcx,1
    jmp .floop
.ok:
    mov eax,1
    leave
    ret
.budgetfail:
    mov rax,[rbp]
    mov rcx,[rax-8]
    mov dword [rcx+348],3
    mov dword [rcx+368],33
.fail:
    xor eax,eax
    leave
    ret

; TgaPixel : curseur [rbp-16] du cadre DecodeTga (appelant direct)
TgaPixel:
    push rbp
    mov rbp,rsp
    sub rsp,112
    mov rax,[rbp]
    mov rsi,[rax-16]
    mov rcx,rsi
    add rcx,[rax-40]
    cmp rcx,[rax-72]
    ja .oob
    cmp qword [rax-40],1
    je .gray
    mov ecx,[rsi]
    cmp qword [rax-40],3
    jne .adv
    or ecx,0xFF000000
.adv:
    mov rax,[rbp]
    mov rdx,[rax-40]
    add [rax-16],rdx
    mov eax,ecx
    leave
    ret
.gray:
    movzx eax,byte [rsi]
    mov ecx,eax
    shl ecx,8
    or ecx,eax
    shl ecx,8
    or ecx,eax
    or ecx,0xFF000000
    mov rax,[rbp]
    inc qword [rax-16]
    mov eax,ecx
    leave
    ret
.oob:
    mov rax,[rbp]
    mov qword [rax-80],1
    xor eax,eax
    leave
    ret

; ------------------------------------------------------------ v18 natif
; Buffers reutilises par thread : work (plans/coefficients/inflate) et
; pixels, croissance a la demande seulement (retours 2/3 des decodeurs).
EnsureThreadBuffers:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx
    mov eax,[rcx+340]
    and eax,WORKER_MASK
    mov [rbp-16],rax
    lea rcx,[threadWorkPtr]
    cmp qword [rcx+rax*8],0
    jne .workok
    xor ecx,ecx
    mov edx,16777216
    mov r8d,MEM_COMMIT|MEM_RESERVE
    mov r9d,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .fail
    lea rcx,[threadWorkPtr]
    mov rdx,[rbp-16]
    mov [rcx+rdx*8],rax
    lea rcx,[threadWorkCap]
    mov qword [rcx+rdx*8],16777216
.workok:
    lea rcx,[threadPixPtr]
    mov rax,[rbp-16]
    cmp qword [rcx+rax*8],0
    jne .ok
    xor ecx,ecx
    mov edx,4194304
    mov r8d,MEM_COMMIT|MEM_RESERVE
    mov r9d,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .fail
    lea rcx,[threadPixPtr]
    mov rdx,[rbp-16]
    mov [rcx+rdx*8],rax
    lea rcx,[threadPixCap]
    mov qword [rcx+rdx*8],4194304
.ok:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

%define WORK_RETAIN_BYTES 16777216
%define PIX_RETAIN_BYTES 4194304
%define FILE_RETAIN_BYTES 1048576
%define WORKER_TRIM_IDLE_MS 2000

; rcx=slot, exclusively owned by an idle worker, no decoder or cache data
; refers to these allocations. Published GDI bitmaps and cache snapshots are
; independent. Release oversized allocations only; lazy reallocate next job.
; Failed VirtualFree leaves original ptr and cap intact. Never free another slot.
TrimWorkerBuffers:
    push rbp
    mov rbp,rsp
    sub rsp,80
    cmp ecx,WORKER_LIMIT
    jae .done
    mov [rbp-8],rcx
%macro TRIM_SLOT 3
    mov rax,[rbp-8]
    lea rdx,[%2]
    cmp qword [rdx+rax*8],%3
    jbe %%next
    lea rdx,[%1]
    mov rcx,[rdx+rax*8]
    test rcx,rcx
    jz %%next
    xor edx,edx
    mov r8d,MEM_RELEASE
    call VirtualFree
    test eax,eax
    jz %%next
    mov rax,[rbp-8]
    lea rdx,[%1]
    mov qword [rdx+rax*8],0
    lea rdx,[%2]
    mov qword [rdx+rax*8],0
%%next:
%endmacro
    TRIM_SLOT threadWorkPtr, threadWorkCap, WORK_RETAIN_BYTES
    TRIM_SLOT threadPixPtr, threadPixCap, PIX_RETAIN_BYTES
    TRIM_SLOT threadFileBufPtr, threadFileBufCap, FILE_RETAIN_BYTES
.done:
    leave
    ret

; rcx=slot, rdx=idle-start tick (zero sentinel), rax=next idle tick.
; Poll only if there are large allocations. Called between claims, never on
; hot decode path. After 2s of no claim, release once. If release fails, retry
; only after another grace interval. A successful claim clears the timer.
MaybeTrimWorkerBuffers:
    push rbp
    mov rbp,rsp
    sub rsp,64
    cmp ecx,WORKER_LIMIT
    jae .clear
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    lea rax,[threadWorkCap]
    cmp qword [rax+rcx*8],WORK_RETAIN_BYTES
    ja .large
    lea rax,[threadPixCap]
    cmp qword [rax+rcx*8],PIX_RETAIN_BYTES
    ja .large
    lea rax,[threadFileBufCap]
    cmp qword [rax+rcx*8],FILE_RETAIN_BYTES
    jbe .clear
.large:
    call GetTickCount64
    mov rdx,[rbp-16]
    test rdx,rdx
    jz .done
    sub rax,rdx
    cmp rax,WORKER_TRIM_IDLE_MS
    jb .keep
    mov rcx,[rbp-8]
    call TrimWorkerBuffers
.clear:
    xor eax,eax
    jmp .done
.keep:
    mov rax,[rbp-16]
.done:
    leave
    ret

; GrowBuffer(rcx=entree, edx=0 work/1 pix, r8=taille requise) -> eax
GrowBuffer:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    test r8,r8
    jz .fail
    cmp r8,536870912
    ja .fail
    mov rax,r8
    add rax,1048575
    and rax,-1048576
    mov [rbp-24],rax
    cmp rax,536870912
    ja .fail
    mov eax,[rcx+340]
    and eax,WORKER_MASK
    mov [rbp-32],rax
    cmp qword [rbp-16],0
    jne .pix
    lea rcx,[threadWorkPtr]
    lea rdx,[threadWorkCap]
    jmp .have
.pix:
    lea rcx,[threadPixPtr]
    lea rdx,[threadPixCap]
.have:
    mov [rbp-40],rcx
    mov [rbp-48],rdx
    mov rax,[rbp-32]
    mov r11,[rdx+rax*8]
    cmp r11,[rbp-24]
    jb .replace
    cmp qword [rcx+rax*8],0
    jne .success
.replace:
    mov rcx,[rcx+rax*8]
    test rcx,rcx
    jz .alloc
    xor edx,edx
    mov r8d,MEM_RELEASE
    call VirtualFree
    test eax,eax
    jz .fail
    mov rdx,[rbp-32]
    mov rcx,[rbp-40]
    mov qword [rcx+rdx*8],0
    mov rcx,[rbp-48]
    mov qword [rcx+rdx*8],0     ; allocation failure cannot leave dangling ptr
.alloc:
    xor ecx,ecx
    mov rdx,[rbp-24]
    mov r8d,MEM_COMMIT|MEM_RESERVE
    mov r9d,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .fail
    mov rcx,[rbp-40]
    mov rdx,[rbp-32]
    mov [rcx+rdx*8],rax
    mov rcx,[rbp-48]
    mov rax,[rbp-24]
    mov [rcx+rdx*8],rax
.success:
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; DecodeViaDecoder(rcx=buf, rdx=len, r8=entree, r9d=voie, [rsp+32]=fonction)
; -> HBITMAP ou 0. Redimensionne via MakeThumb (ratio strict).
DecodeViaDecoder:
    push rbp
    mov rbp,rsp
    sub rsp,336             ; keep outgoing arg5 [rsp+32] outside info
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
    ; Top-level PNG thumbnail only. Embedded PNG and retro/renamed
    ; files retain the legacy full raster decode/resize policy.
    lea rcx,[DecodePngNative]
    cmp rax,rcx
    jne .trybmpthumb
    mov rcx,[rbp-24]
    lea rdx,[szExtPngOnly]
    call IsExtIn
    test eax,eax
    jz .decoderchosen
    lea rax,[DecodePngThumbNative]
    mov [rbp-40],rax
    jmp .decoderchosen
.trybmpthumb:
    lea rcx,[DecodeBmpRleNative]
    cmp rax,rcx
    jne .decoderchosen
    mov rcx,[rbp-24]
    lea rdx,[szExtBmpOnly]
    call IsExtIn
    test eax,eax
    jz .decoderchosen
    lea rax,[DecodeBmpThumbNative]
    mov [rbp-40],rax
.decoderchosen:
    mov rcx,[rbp-24]
    call EnsureThreadBuffers
    test eax,eax
    jnz .ensured
    mov rcx,[rbp-24]
    mov dword [rcx+348],4
    jmp .fail
.ensured:
    mov qword [rbp-48],0
.retry:
    mov rcx,[rbp-24]
    call ThumbJobCurrent
    test eax,eax
    jz .fail
    ; post-v29 : voie V (SVG) bornee a 2 essais : chaque retry
    ; re-parse le fichier entier, un SVG pathologique ne doit pas
    ; etre reparse 4 fois. Buffers initiaux (pix 4 Mio, work 16 Mio)
    ; couvrent la boite vignette, un seul grow suffit en pratique.
    cmp qword [rbp-32],'V'
    jne .retrylim4
    cmp qword [rbp-48],2
    jae .retryexhausted
    jmp .retrygo
.retrylim4:
    cmp qword [rbp-48],4
    jae .retryexhausted            ; 4 essais sans succes : buffer
.retrygo:
    inc qword [rbp-48]
    ; info a [rbp-288] 128 o (detail +64) : disjoint locaux/shadow/outgoing arg5
    lea rdi,[rbp-288]
    vpxor ymm0,ymm0,ymm0
    vmovdqu [rdi],ymm0
    vmovdqu [rdi+32],ymm0
    vmovdqu [rdi+64],ymm0
    vmovdqu [rdi+96],ymm0
    vzeroupper
    mov rax,[rbp-24]
    mov eax,[rax+340]
    and eax,WORKER_MASK
    mov [rbp-56],rax
    lea rcx,[threadPixPtr]
    mov rax,[rcx+rax*8]
    lea rcx,[rbp-288]
    mov [rcx+16],rax
    lea rcx,[threadWorkPtr]
    mov rax,[rbp-56]
    mov rax,[rcx+rax*8]
    lea rcx,[rbp-288]
    mov [rcx+24],rax
    lea rcx,[threadWorkCap]
    mov rax,[rbp-56]
    mov rax,[rcx+rax*8]
    lea rcx,[rbp-288]
    mov [rcx+32],rax
    lea rcx,[threadPixCap]
    mov rax,[rbp-56]
    mov rax,[rcx+rax*8]
    lea rcx,[rbp-288]
    mov [rcx+48],rax
    ; v32 budget partage : info+72 unites, +80 deadline, +88/+96 diag
    lea rcx,[threadBudgetUnits]
    mov rax,[rbp-56]
    mov rax,[rcx+rax*8]
    lea rcx,[rbp-288]
    mov [rcx+72],rax
    lea rcx,[threadBudgetDeadline]
    mov rax,[rbp-56]
    mov rax,[rcx+rax*8]
    lea rcx,[rbp-288]
    mov [rcx+80],rax
    mov rcx,[rbp-24]
    mov edx,3                   ; phase decodage
    call SetPhase
    ; v51 : 5e argument = pointeur extension (retro par extension),
    ; calcule depuis le chemin de l'entree, ignore par les autres
    mov rax,[rbp-24]
    lea rax,[rax+E_PATH]
    xor ecx,ecx
    xor edx,edx
.extscan51:
    cmp byte [rax+rcx],0
    je .extdone51
    cmp byte [rax+rcx],'\'
    jne .extdot51
    xor edx,edx
    jmp .extnext51
.extdot51:
    cmp byte [rax+rcx],'.'
    jne .extnext51
    lea rdx,[rcx+1]
.extnext51:
    inc rcx
    cmp rcx,259
    jb .extscan51
.extdone51:
    lea rax,[rax+rdx]
    mov [rsp+32],rax
    mov r8,[rbp-24]
    mov r8d,[r8+E_JOB_SIZE]
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    lea r9,[rbp-288]
    call qword [rbp-40]
    mov [rbp-88],rax            ; v32 relecture budget + diag
    lea rax,[rbp-288]
    mov rax,[rax+72]
    lea rcx,[threadBudgetUnits]
    mov rdx,[rbp-56]
    mov [rcx+rdx*8],rax
    lea rax,[rbp-288]
    mov eax,[rax+88]
    mov rcx,[rbp-24]
    mov [rcx+372],eax
    lea rax,[rbp-288]
    mov eax,[rax+96]
    mov rcx,[rbp-24]
    mov [rcx+376],eax
    mov rax,[rbp-88]
    cmp eax,1
    je .decoded
    cmp eax,2
    je .growpix
    cmp eax,3
    je .growwork
    cmp eax,4
    je .nodecoder4
    ; decodeur refuse : dimensions source connues dans info si lues
    mov rcx,[rbp-24]
    mov dword [rcx+348],3
    lea rax,[rbp-288]
    mov eax,[rax+64]
    mov [rcx+368],eax           ; detail (PNG sous-code etc.)
    lea rax,[rbp-288]
    mov eax,[rax]
    mov [rcx+356],eax
    lea rax,[rbp-288]
    mov eax,[rax+4]
    mov [rcx+360],eax
    jmp .fail
.nodecoder4:
    ; retour 4 = sans decodeur (WebP lossy/anime) -> raison 7, jamais
    ; raison 3. Autre voie que 'W' : refus decodeur classique.
    ; detail/src copies dans les deux cas (avant : raison=7 log
    ; detail=0 src=0x0 meme quand le decodeur les connaissait).
    cmp qword [rbp-32],'W'
    je .nodecoder7
    cmp qword [rbp-32],'V'      ; v29 SVG non supporte -> raison 7
    je .nodecoder7
    cmp qword [rbp-32],'1'      ; v42 formats1/2 inconnu -> raison 7
    je .nodecoder7
    cmp qword [rbp-32],'2'      ; v46 JP2 variante non supportee -> raison 7
    je .nodecoder7
    cmp qword [rbp-32],'H'      ; HEIF JPEG primary item
    je .nodecoder7
    cmp qword [rbp-32],'A'      ; v48 AVIF hors sous-ensemble -> raison 7
    je .nodecoder7
    cmp qword [rbp-32],'R'      ; v51 retro variante non supportee -> raison 7
    je .nodecoder7
    cmp qword [rbp-32],'G'
    je .nodecoder7
    cmp qword [rbp-32],'S'      ; v53 SAI1 sans vignette -> raison 7
    je .nodecoder7
    cmp qword [rbp-32],'s'      ; v53 SAI2 dpcm/sans thum -> raison 7
    je .nodecoder7
    cmp qword [rbp-32],'Z'      ; v53 GRP non-BMP -> raison 7
    je .nodecoder7
    cmp qword [rbp-32],'v'      ; VN unsupported variant
    je .nodecoder7
    cmp qword [rbp-32],'L'      ; v56 JXL hors sous-ensemble -> raison 7
    jne .refuse3
.nodecoder7:
    mov rcx,[rbp-24]
    mov dword [rcx+348],7
    jmp .copydetail
.refuse3:
    mov rcx,[rbp-24]
    mov dword [rcx+348],3
    jmp .copydetail
.retryexhausted:
    ; info = dernier essai (pas encore re-zero) : raison buffer,
    ; detail 16/17 du decodeur. Avant : raison restait 0.
    mov rcx,[rbp-24]
    mov dword [rcx+348],4
    jmp .copydetail
.copydetail:
    lea rax,[rbp-288]
    mov eax,[rax+64]
    mov [rcx+368],eax           ; detail sous-code/contexte
    lea rax,[rbp-288]
    mov eax,[rax]
    mov [rcx+356],eax           ; srcW si connu
    lea rax,[rbp-288]
    mov eax,[rax+4]
    mov [rcx+360],eax           ; srcH si connu
    jmp .fail
.growpix:
    lea rax,[rbp-288]
    mov eax,[rax+8]
    mov [rbp-64],rax
    lea rax,[rbp-288]
    mov eax,[rax+12]
    imul rax,[rbp-64]
    shl rax,2
    mov rcx,[rbp-24]
    mov edx,1
    mov r8,rax
    call GrowBuffer
    test eax,eax
    jnz .grown1
    mov rcx,[rbp-24]
    mov dword [rcx+348],4
    jmp .copydetail
.grown1:
    jmp .retry
.growwork:
    lea rax,[rbp-288]
    mov r8,[rax+56]
    mov rcx,[rbp-24]
    xor edx,edx
    call GrowBuffer
    test eax,eax
    jnz .grown2
    mov rcx,[rbp-24]
    mov dword [rcx+348],4
    jmp .copydetail
.grown2:
    jmp .retry
.decoded:
    mov rcx,[rbp-24]
    mov dword [rcx+E_ALPHA],0
    mov eax,[rbp-32]
    cmp eax,'U'                 ; standalone straight-alpha raw raster
    je .semanticalpha
    cmp eax,'u'                 ; floating-point straight-alpha raster
    je .semanticalpha
    cmp eax,'V'
    je .semanticalpha
    cmp eax,'P'
    je .semanticalpha
    cmp eax,'F'
    je .semanticalpha
    cmp eax,'W'
    je .semanticalpha
    cmp eax,'I'
    je .semanticalpha
    cmp eax,'B'
    je .semanticalpha
    cmp eax,'L'
    je .semanticalpha
    cmp eax,'G'
    je .semanticalpha
    cmp eax,'p'
    je .semanticalpha
    cmp eax,'D'
    je .semanticalpha
    cmp eax,'2'
    je .semanticalpha
    cmp eax,'v'
    je .semanticalpha
    ; DDS DX10 straight-alpha BGRA8 and BC7 variants. DX10 alpha mode at
    ; offset 144 = 1 (straight); never mix unknown/premultiplied modes.
    cmp eax,'1'
    jne .notdx10alpha
    cmp qword [rbp-16],148
    jb .notdx10alpha
    mov rdx,[rbp-8]
    cmp dword [rdx],'DDS '
    jne .notdx10alpha
    cmp dword [rdx+84],'DX10'
    jne .notdx10alpha
    cmp dword [rdx+144],1
    jne .notdx10alpha
    cmp dword [rdx+128],87
    je .semanticalpha
    cmp dword [rdx+128],91
    je .semanticalpha
    cmp dword [rdx+128],98
    je .semanticalpha
    cmp dword [rdx+128],99
    je .semanticalpha
.notdx10alpha:
    cmp eax,'t'
    je .semanticalpha
    cmp eax,'X'
    jne .no_tiff_layout_alpha78
    mov edx,[rbp-288+64]
    and edx,0xffff0000
    cmp edx,0x00790000          ; tiled/planar TIFF straight extra sample
    je .semanticalpha
.no_tiff_layout_alpha78:
    ; Route R is shared: only the ILBM decoder (context 1) proves alpha.
    cmp eax,'R'
    jne .alphaknown
    lea rax,[DecodeRetroAmigaNative]
    cmp rax,[rbp-40]
    jne .alphaknown
    cmp dword [rbp-288+64],2377 ; INFO: transparent Workbench pen zero
    je .semanticalpha
    cmp dword [rbp-288+64],2121 ; DEEP: straight BGRA
    je .semanticalpha
    cmp dword [rbp-288+64],329
    je .semanticalpha
    jmp .alphaknown
.semanticalpha:
    mov dword [rcx+E_ALPHA],1
.alphaknown:
    mov edx,4                   ; phase vignette-GDI
    call SetPhase
    lea rax,[DecodePngThumbNative]
    cmp [rbp-40],rax
    jne .notexactpng
    mov rcx,[rbp-24]
    cmp dword [rcx+376],0x504e4754
    jne .notexactpng
    mov dword [rcx+380],0x504e4754 ; private handoff; MakeThumb replaces with final 0/1
.notexactpng:
    lea rax,[DecodeBmpThumbNative]
    cmp [rbp-40],rax
    je .exactbmpcheck
    lea rax,[DecodeBmpThumbRowsNative]
    cmp [rbp-40],rax
    jne .notexactbmp
.exactbmpcheck:
    mov rcx,[rbp-24]
    cmp dword [rcx+376],0x424d5054
    jne .notexactbmp
    mov dword [rcx+380],0x424d5054
.notexactbmp:
    lea rax,[rbp-288]
    mov eax,[rax]
    mov [rbp-64],rax
    lea rax,[rbp-288]
    mov eax,[rax+4]
    mov [rbp-72],rax
    lea rcx,[threadPixPtr]
    mov rax,[rbp-56]
    mov rcx,[rcx+rax*8]
    lea rax,[rbp-288]
    mov edx,[rax+8]
    mov r8d,[rax+12]
    mov r9,[rbp-24]
    call MakeThumb
    test rax,rax
    jnz .thumbok
    mov rcx,[rbp-24]
    mov dword [rcx+348],5
    ; Keep MakeThumb/GDI stage instead of stale decoder SOF or EOI context.
    mov eax,[rbp-64]
    mov [rcx+356],eax
    mov eax,[rbp-72]
    mov [rcx+360],eax
    jmp .fail
.thumbok:
    mov [rbp-80],rax
    mov rcx,[rbp-24]
    mov eax,[rbp-64]
    mov [rcx+320],eax
    mov eax,[rbp-72]
    mov [rcx+324],eax
    mov eax,[rbp-32]
    mov [rcx+336],eax
    mov rax,[rbp-80]
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; ReadHead(rcx=entree, rdx=buffer, r8=max, r9=ptr octets lus) -> eax
ReadHead:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    lea rcx,[rcx+E_PATH]
    mov edx,GENERIC_READ
    mov r8d,FILE_SHARE_READ
    xor r9d,r9d
    mov qword [rsp+32],OPEN_EXISTING
    mov qword [rsp+40],0
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .fail
    mov [rbp-40],rax
    mov rcx,rax
    mov rdx,[rbp-16]
    mov r8,[rbp-24]
    mov qword [rbp-48],0        ; v33 DWORD octets lus
    lea r9,[rbp-48]
    mov qword [rsp+32],0
    call ReadFile
    mov [rbp-56],eax            ; v33 BOOL 32 bits
    mov rcx,[rbp-40]
    call CloseHandle
    cmp dword [rbp-56],0
    je .fail
    mov rax,[rbp-32]
    mov ecx,[rbp-48]            ; v33 32 bits seulement, zero-etendu
    cmp rcx,[rbp-24]
    jbe .headclamp
    mov rcx,[rbp-24]            ; borne defensive : jamais plus que demande
.headclamp:
    mov [rax],rcx
    mov eax,1
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; IsJpegExt(rcx=entree) -> eax 1/0
IsJpegExt:
    push rbp
    mov rbp,rsp
    sub rsp,96
    lea rcx,[rcx+E_PATH]
    mov [rbp-8],rcx
    call lstrlenA
    mov [rbp-16],rax
    cmp rax,4
    jb .no
    mov rcx,[rbp-8]
    add rcx,rax
    ; .jpg / .jpe
    cmp byte [rcx-4],'.'
    jne .jpeg
    movzx eax,byte [rcx-3]
    or eax,0x20
    cmp eax,'j'
    jne .no
    movzx eax,byte [rcx-2]
    or eax,0x20
    cmp eax,'p'
    jne .no
    movzx eax,byte [rcx-1]
    or eax,0x20
    cmp eax,'g'
    je .yes
    cmp eax,'e'
    je .yes
    cmp eax,'s'                 ; .jps JPEG stereo v42
    je .yes
    jmp .no
.jpeg:
    cmp qword [rbp-16],5
    jb .no
    cmp byte [rcx-5],'.'
    jne .no
    movzx eax,byte [rcx-4]
    or eax,0x20
    cmp eax,'j'
    jne .no
    movzx eax,byte [rcx-3]
    or eax,0x20
    cmp eax,'p'
    jne .no
    movzx eax,byte [rcx-2]
    or eax,0x20
    cmp eax,'e'
    jne .no
    movzx eax,byte [rcx-1]
    or eax,0x20
    cmp eax,'g'
    je .yes
    cmp eax,'f'
    je .yes
.no:
    xor eax,eax
    leave
    ret
.yes:
    mov eax,1
    leave
    ret


; IsSvgExt(rcx=entree) -> eax 1/0 (.svg seulement, pas .svgz gzip)
IsSvgExt:
    push rbp
    mov rbp,rsp
    sub rsp,96
    lea rcx,[rcx+E_PATH]
    mov [rbp-8],rcx
    call lstrlenA
    cmp rax,4
    jb .no
    mov rcx,[rbp-8]
    add rcx,rax
    cmp byte [rcx-4],'.'
    jne .no
    movzx eax,byte [rcx-3]
    or eax,0x20
    cmp eax,'s'
    jne .no
    movzx eax,byte [rcx-2]
    or eax,0x20
    cmp eax,'v'
    jne .no
    movzx eax,byte [rcx-1]
    or eax,0x20
    cmp eax,'g'
    jne .no
    mov eax,1
    leave
    ret
.no:
    xor eax,eax
    leave
    ret


; v42 listes extensions formats1/2 + JP2/JXL (chaines zero, double zero final)
szExtOtb78 db "otb",0,0
szExtDcx78 db "dcx",0,0
szExtSvgzOnly db "svgz",0,0
szExtEmf94 db "emf",0,0
szExtEmz94 db "emz",0,0
szExtFormats db "pbm",0,"pgm",0,"ppm",0,"pam",0,"pnm",0,"xbm",0,"xpm",0
    db "picon",0,"wbmp",0,"ras",0,"sgi",0,"rgb",0,"xwd",0
    db "hdr",0,"dds",0,"pcd",0,"pes",0,"mng",0,"pict",0,"pct",0,0
szExtJp2 db "jp2",0,"jpx",0,"j2k",0,"jpf",0,"j2c",0,"jpc",0,0
szExtVnLfg db "lfg",0,0
szExtVnWcg db "wcg",0,0
szExtVnRct db "rct",0,0
szExtVnCrx db "crx",0,0
szExtVnLgf db "lgf",0,0
szExtVnVsp db "vsp",0,0
szExtPfm78 db "pfm",0,0
szExtFl3278 db "fl32",0,0
szExtFits78 db "fits",0,"fit",0,"fts",0,0
szExtVnGalPlain db "gal",0,0
szExtVnDrsPlain db "drg",0,"ggd",0,"dgd",0,0
szExtVnWip db "wip",0,"wi0",0,"msk",0,0
szExtVnG00 db "g00",0,0
szExtVn db "qnt",0,"pms",0,0
szExtVnHg db "hg2",0,"hg3",0,0
szExtVnTlg db "tlg",0,"tlg5",0,"tlg6",0,0
szExtVnMore db "gga",0,"ggs",0,"vrs",0,"pdt",0,"rc8",0,0
szExtDicom78 db "dcm",0,"dicom",0,"dic",0,0
szExtJxl db "jxl",0,0
szExtSai1 db "sai",0,0
szExtSai2 db "sai2",0,0
szExtGrp db "grp",0,0
szExtLayerZip db "ora",0,"kra",0,0
szExtRawPreview82 db "cr2",0,"nef",0,"nrw",0,"arw",0,"raf",0,"pef",0,"erf",0,"srw",0,0
; v51 retro : listes par groupe de decodeurs maison
szExtIlbmAliases db "ham6",0,"ham8",0,"256",0,0
szExtCommodore77 db "p4i",0,"p64",0,"hbm",0,"hir",0,"hpi",0,"fgs",0,"ami",0,"vbm",0,"bm",0,0
szExtRetroAmiga db "iff",0,"ilbm",0,"lbm",0,"ham",0,"sham",0,"acbm",0
    db "info",0,"deep",0,"rgb8",0,"rgbn",0,"cdxl",0,"anim",0,0
szExtStad db "pac",0,0
szExtRetroAtari db "ic1",0,"ic2",0,"ic3",0,"ce1",0,"tg1",0,"coke",0,"pi1",0,"pi2",0,"pi3",0,"pc1",0,"pc2",0,"pc3",0
    db "neo",0,"spc",0,"sps",0,"koa",0,"kla",0,"dd",0,"ddl",0,"aas",0
    db "spu",0,"ximg",0,"doo",0,"sd0",0,"sd1",0,"sd2",0,"ca1",0,"ca2",0,"ca3",0
    db "lpk",0,"mpk",0,"hpk",0
    db "tn4",0,"tn5",0,"tn6",0
    db "tny",0,"tn1",0,"tn2",0,"tn3",0
    db "fli",0,"flc",0,"macp",0,"mpnt",0,"img",0,0
szExtSgxOnly db "sgx",0,0
szExtKaguyaAp83 db "cgw",0,0
szExtFarbfeld78 db "ff",0,"farbfeld",0,0
szExtAai78 db "aai",0,0
szExtAvs78 db "avs",0,0
szExtMtv78 db "mtv",0,0
szExtKissCel92 db "cel",0,0
szExtRetroMisc db "arv",0,"kty",0,"kt4",0,"ebd",0,"nl3",0,"mki",0,"sc2",0,"sc5",0,"sc6",0,"sc7",0,"sc8",0,"ge5",0,"sgx",0,"cpc",0,"apf",0,"dhr",0,"dhgr",0,"3200",0,"sh3",0
    db "hgr",0,"shr",0,"mag",0,"chr",0,"gbt",0,"xga",0,0
szExtPngOnly db "png",0,0
szExtBmpOnly db "bmp",0,0
szExtRetroAll db "arv",0,"kty",0,"kt4",0,"ebd",0,"nl3",0,"mki",0,"ic1",0,"ic2",0,"ic3",0,"ce1",0,"tg1",0,"coke",0,"p4i",0,"p64",0,"hbm",0,"hir",0,"hpi",0,"fgs",0,"ami",0,"vbm",0,"bm",0,"ham6",0,"ham8",0,"256",0,"iff",0,"ilbm",0,"lbm",0,"ham",0,"sham",0,"acbm",0
    db "info",0,"deep",0,"rgb8",0,"rgbn",0,"cdxl",0,"anim",0,"pi1",0,"pi2",0,"pi3",0
    db "pc1",0,"pc2",0,"pc3",0,"neo",0,"spc",0,"sps",0,"koa",0,"kla",0
    db "dd",0,"ddl",0,"aas",0,"fli",0,"flc",0,"macp",0,"mpnt",0,"img",0
    db "spu",0,"ximg",0,"doo",0,"sd0",0,"sd1",0,"sd2",0,"ca1",0,"ca2",0,"ca3",0
    db "lpk",0,"mpk",0,"hpk",0
    db "tn4",0,"tn5",0,"tn6",0
    db "tny",0,"tn1",0,"tn2",0,"tn3",0
    db "sc2",0,"sc5",0,"sc6",0,"sc7",0,"sc8",0,"ge5",0,"sgx",0,"cpc",0,"apf",0,"dhr",0,"dhgr",0,"3200",0,"sh3",0,"hgr",0,"shr",0
    db "mag",0,"chr",0,"gbt",0,"xga",0,0

; IsExtIn(rcx=entree, rdx=liste) -> eax 1/0 (extension minuscules)
IsExtIn:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-16],rdx
    lea rcx,[rcx+E_PATH]
    mov [rbp-8],rcx
    call lstrlenA
    mov rcx,[rbp-8]
    lea rdx,[rcx+rax]           ; fin
    mov [rbp-24],rdx
    ; dernier '.' apres dernier '\'
    xor r8d,r8d                 ; ptr extension ou 0
.scan:
    cmp rcx,[rbp-24]
    jae .scandone
    cmp byte [rcx],'\'
    je .slash
    cmp byte [rcx],'.'
    jne .next
    lea r8,[rcx+1]
    jmp .next
.slash:
    xor r8d,r8d
.next:
    inc rcx
    jmp .scan
.scandone:
    test r8,r8
    jz .no
    cmp r8,[rbp-24]
    jae .no
    mov [rbp-32],r8
    mov rax,[rbp-24]
    sub rax,r8
    mov [rbp-40],rax            ; longueur extension
    mov rcx,[rbp-16]            ; candidat liste
.cand:
    cmp byte [rcx],0
    je .no
    mov [rbp-48],rcx
    call lstrlenA
    cmp rax,[rbp-40]
    jne .candnext
    xor edx,edx
.cmp:
    cmp rdx,[rbp-40]
    jae .yes
    mov rcx,[rbp-32]
    movzx eax,byte [rcx+rdx]
    or eax,0x20
    mov rcx,[rbp-48]
    cmp al,[rcx+rdx]
    jne .candnext
    inc rdx
    jmp .cmp
.candnext:
    mov rcx,[rbp-48]
    call lstrlenA
    mov rcx,[rbp-48]            ; RCX volatile according to Win64 ABI
    lea rcx,[rcx+rax+1]
    jmp .cand
.yes:
    mov eax,1
    leave
    ret
.no:
    xor eax,eax
    leave
    ret

; DecodeFormatsNative : wrapper formats1 puis formats2 (rc4 = inconnu,
; on essaie l'autre ; rc 0/1/2/3 definitifs, budget partage via info)
DecodeFormatsNative:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    call DecodeFormats1Native
    cmp eax,4
    jne .done
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call DecodeFormats2Native
.done:
    leave
    ret

; IsDxfExt(rcx=entree) -> eax 1 si .dxf (v41, pas de signature fiable)
IsDxfExt:
    push rbp
    mov rbp,rsp
    sub rsp,96
    lea rcx,[rcx+E_PATH]
    mov [rbp-8],rcx
    call lstrlenA
    cmp rax,4
    jb .no
    mov rcx,[rbp-8]
    add rcx,rax
    cmp byte [rcx-4],'.'
    jne .no
    movzx eax,byte [rcx-3]
    or eax,0x20
    cmp eax,'d'
    jne .no
    movzx eax,byte [rcx-2]
    or eax,0x20
    cmp eax,'x'
    jne .no
    movzx eax,byte [rcx-1]
    or eax,0x20
    cmp eax,'f'
    jne .no
    mov eax,1
    leave
    ret
.no:
    xor eax,eax
    leave
    ret

; FileBufEnsure(rcx=entree, rdx=taille) -> rax buffer fichier du thread
; v19 : reutilise, croissance geometrique, aucun VirtualAlloc par fichier.
FileBufEnsure:
    push rbp
    mov rbp,rsp
    sub rsp,96
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    test rdx,rdx
    jz .fail
    cmp rdx,67108864
    ja .fail
    mov eax,[rcx+340]
    and eax,WORKER_MASK
    mov [rbp-24],rax
    lea rcx,[threadFileBufCap]
    mov rax,[rcx+rax*8]
    cmp rax,[rbp-16]
    jb .grow
    lea rcx,[threadFileBufPtr]
    mov rax,[rbp-24]
    cmp qword [rcx+rax*8],0
    jne .have
.grow:
    mov rax,[rbp-16]
    add rax,1048575
    and rax,-1048576
    mov [rbp-32],rax
    lea rcx,[threadFileBufPtr]
    mov rax,[rbp-24]
    mov rcx,[rcx+rax*8]
    test rcx,rcx
    jz .alloc
    xor edx,edx
    mov r8d,MEM_RELEASE
    call VirtualFree
    test eax,eax
    jz .fail
    mov rdx,[rbp-24]
    lea rcx,[threadFileBufPtr]
    mov qword [rcx+rdx*8],0
    lea rcx,[threadFileBufCap]
    mov qword [rcx+rdx*8],0
.alloc:
    xor ecx,ecx
    mov rdx,[rbp-32]
    mov r8d,MEM_COMMIT|MEM_RESERVE
    mov r9d,PAGE_READWRITE
    call VirtualAlloc
    test rax,rax
    jz .fail
    lea rcx,[threadFileBufPtr]
    mov rdx,[rbp-24]
    mov [rcx+rdx*8],rax
    lea rcx,[threadFileBufCap]
    mov rax,[rbp-32]
    mov [rcx+rdx*8],rax
.have:
    lea rcx,[threadFileBufPtr]
    mov rax,[rbp-24]
    mov rax,[rcx+rax*8]
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; OpenHeadReuse(rcx=entree, rdx=maxHead, r8=ptr handle, r9=ptr taille,
;               [rsp+32]=ptr octets tete) -> rax buffer ou 0
; Une seule ouverture : tete lue, reste lisible ensuite par ReadRestReuse.
; Exception >64MiB ORA/KRA: rax=1 (pas un pointeur), handle/taille transmis.
OpenHeadReuse:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov rax,[rbp+48]
    mov [rbp-40],rax
%ifdef PROFILE_BUILD
    mov qword [rbp-88],0
    cmp dword [profileEnabled],0
    je .profile_io_started
    call NowUs
    mov [rbp-88],rax
    mov rcx,[rbp-8]
.profile_io_started:
%endif

    ; Avoid sequential read-ahead for selective layered archives.
    mov qword [rbp-96],0x08000000
    mov rcx,[rbp-8]
    cmp qword [rcx+E_SIZE],67108864
    jbe .openflags
    lea rdx,[szExtLayerZip]
    call IsExtIn
    test eax,eax
    jz .openflags
    mov qword [rbp-96],0x10000000 ; FILE_FLAG_RANDOM_ACCESS
.openflags:
    mov rcx,[rbp-8]
    lea rcx,[rcx+E_PATH]
    mov edx,GENERIC_READ
    mov r8d,FILE_SHARE_READ
    xor r9d,r9d
    mov qword [rsp+32],OPEN_EXISTING
    mov rax,[rbp-96]
    mov [rsp+40],rax
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    jne .opened
    call GetLastError
    mov rcx,[rbp-8]
    mov dword [rcx+348],1
    mov [rcx+352],eax
    jmp .fail
.opened:
    mov [rbp-48],rax
    mov rcx,rax
    lea rdx,[rbp-56]
    call GetFileSizeEx
    test eax,eax
    jz .closefail
    cmp qword [rbp-56],0
    je .closefail
    cmp qword [rbp-56],67108864
    ja .layerlarge
    mov rcx,[rbp-8]
    mov rdx,[rbp-56]
    call FileBufEnsure
    test rax,rax
    jz .closefail
    mov [rbp-64],rax
    mov rax,[rbp-56]
    cmp rax,[rbp-16]
    jbe .headok
    mov rax,[rbp-16]
.headok:
    mov [rbp-72],rax
    mov rcx,[rbp-48]
    mov rdx,[rbp-64]
    mov r8,rax
    mov qword [rbp-80],0        ; v33 CRASH v32 : ReadFile ecrit un DWORD,
    lea r9,[rbp-80]             ; relu en qword le haut de pile sale donnait
    mov qword [rsp+32],0        ; une longueur de tete astronomique, le scan
    call ReadFile               ; SVG lisait hors allocation (offset 5682)
    test eax,eax
    jz .closefail
    mov eax,[rbp-80]            ; 32 bits, zero-etendu
    cmp rax,[rbp-72]
    jbe .headclamp
    mov rax,[rbp-72]            ; borne defensive : jamais plus que demande
.headclamp:
    mov rcx,[rbp-40]
    mov [rcx],rax
    mov rax,[rbp-56]
    mov rcx,[rbp-32]
    mov [rcx],rax
    mov rax,[rbp-48]
    mov rcx,[rbp-24]
    mov [rcx],rax
    mov rax,[rbp-64]
    jmp .profile_io_return
.layerlarge:
    ; Sentinel 1 means unopened payload, large ORA/KRA only. The caller
    ; receives this SAME read-only handle and actual file size.
    mov rcx,[rbp-8]
    lea rdx,[szExtLayerZip]
    call IsExtIn
    test eax,eax
    jz .closefail
    mov rcx,[rbp-40]
    mov qword [rcx],0
    mov rcx,[rbp-32]
    mov rax,[rbp-56]
    mov [rcx],rax
    mov rcx,[rbp-24]
    mov rax,[rbp-48]
    mov [rcx],rax
    mov eax,1
    jmp .profile_io_return
.closefail:
    mov rcx,[rbp-8]
    cmp dword [rcx+348],0
    jne .cfclose
    mov dword [rcx+348],6
.cfclose:
    mov rcx,[rbp-48]
    call CloseHandle
.fail:
    xor eax,eax
    jmp .profile_io_return


.profile_io_return:
%ifdef PROFILE_BUILD
    cmp qword [rbp-88],0
    je .profile_io_done
    mov r9,rax
    mov rcx,[rbp-8]
    xor edx,edx
    mov r8,[rbp-88]
    call ProfileEnd
.profile_io_done:
%endif
    leave
    ret

; ReadRestReuse(rcx=entree, rdx=handle, r8=taille, r9=deja lu) -> eax
; Lit le reste dans le buffer fichier du thread, ferme toujours le handle.
ReadRestReuse:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov eax,[rcx+340]
    and eax,WORKER_MASK
    lea rcx,[threadFileBufPtr]
    mov rax,[rcx+rax*8]
    mov [rbp-40],rax
%ifdef PROFILE_BUILD
    mov qword [rbp-56],0
    cmp dword [profileEnabled],0
    je .profile_io_started
    call NowUs
    mov [rbp-56],rax
.profile_io_started:
%endif

.loop:
    mov rax,[rbp-32]
    cmp rax,[rbp-24]
    jae .done
    mov rcx,[rbp-16]
    mov rdx,[rbp-40]
    add rdx,rax
    mov r8,[rbp-24]
    sub r8,rax
    mov qword [rbp-48],0        ; v33 DWORD octets lus
    lea r9,[rbp-48]
    mov qword [rsp+32],0
    call ReadFile
    test eax,eax
    jz .fail
    cmp dword [rbp-48],0
    je .fail
    mov eax,[rbp-48]            ; 32 bits, zero-etendu
    add [rbp-32],rax
    jmp .loop
.done:
    mov rcx,[rbp-16]
    call CloseHandle
    mov eax,1
    jmp .profile_io_return
.fail:
    mov rcx,[rbp-8]
    mov dword [rcx+348],6
    mov rcx,[rbp-16]
    call CloseHandle
    xor eax,eax
    jmp .profile_io_return


.profile_io_return:
%ifdef PROFILE_BUILD
    cmp qword [rbp-56],0
    je .profile_io_done
    mov r9,rax
    mov rcx,[rbp-8]
    xor edx,edx
    mov r8,[rbp-56]
    call ProfileEnd
.profile_io_done:
%endif
    leave
    ret

; DecodeJpegEntry(rcx=entree) : EXIF embarque natif si suffisant, sinon
; JPEG complet natif DCT scaling. Aucun GDI+.
DecodeJpegEntry:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    mov edx,131072
    lea r8,[rbp-88]
    lea r9,[rbp-72]
    lea rax,[rbp-24]
    mov [rsp+32],rax
    call OpenHeadReuse
    test rax,rax
    jz .fail
    cmp rax,1
    jne .normalhead
    ; A selective handle is not an allocated header; never dereference.
    mov rcx,[rbp-88]
    call CloseHandle
    jmp .fail
.normalhead:
    mov [rbp-16],rax
    cmp qword [rbp-24],8
    jb .sigfail
    mov rax,[rbp-16]
    cmp word [rax],0xD8FF
    je .isjpeg
    cmp dword [rax],0x474E5089
    je .ispng
    cmp dword [rax],0x38464947
    je .isgif
    ; ANI/ICO/CUR/EPS/TIFF deguises en .jpg : decodeur maison anieps.inc
    cmp dword [rax],0xC6D3D0C5
    je .isepsx
    cmp dword [rax],0x002A4949
    je .isepsx
    cmp dword [rax],0x2A004D4D
    je .isepsx
    cmp word [rax],0
    jne .chkaconjpg
    cmp word [rax+2],1
    je .isiconi
    cmp word [rax+2],2
    je .isiconi
.chkaconjpg:
    cmp qword [rbp-24],12
    jb .notaniepsjpg
    cmp dword [rax],0x46464952
    jne .notaniepsjpg
    cmp dword [rax+8],0x4E4F4341
    jne .notaniepsjpg
.isiconi:
    lea rax,[DecodeAniEpsNative]
    mov [rbp-96],rax
    mov qword [rbp-104],'I'
    jmp .sigwhole
.isepsx:
    lea rax,[DecodeAniEpsNative]
    mov [rbp-96],rax
    mov qword [rbp-104],'X'
    jmp .sigwhole
.notaniepsjpg:
    mov rax,[rbp-16]
    ; v46 : JP2/J2K deguise en .jpg (tete >= 8 o garantie plus haut)
    cmp dword [rax+4],0x2020506A  ; JP2 "jP  " box type +4
    je .isjp2jpg
    cmp dword [rax],0x4FFF51FF    ; codestream JPEG2000 FF4F FF51
    jne .notjp2jpg
.isjp2jpg:
    lea rax,[DecodeJp2Native]
    mov [rbp-96],rax
    mov qword [rbp-104],'2'
    jmp .sigwhole
.notjp2jpg:
    ; v56 : conteneur JXL deguise en .jpg (signature 12 o complete,
    ; JxlContainerIsJxl == 2) -> decodeur JXL voie L. Le codestream
    ; nu FF 0A deguise n'est PAS route (2 octets, faux positifs).
    mov rcx,[rbp-16]
    mov rdx,[rbp-24]
    call JxlContainerIsJxl
    cmp eax,2
    jne .notjxljpg
    lea rax,[DecodeJxlNative]
    mov [rbp-96],rax
    mov qword [rbp-104],'L'
    jmp .sigwhole
.notjxljpg:
    mov rax,[rbp-16]
    ; v23 : WebP deguise en .jpg (RIFF....WEBP) et AVIF/HEIC (ftyp) :
    ; placeholder immediat raison=7, aucun decodeur ne les touche.
    cmp qword [rbp-24],12
    jb .sigfail
    cmp dword [rax],0x46464952      ; "RIFF"
    jne .chkftyp
    cmp dword [rax+8],0x50424557    ; "WEBP"
    jne .chkftyp
    ; v25 : WebP lossless decode maison ; chunk VP8 lossy = raison 7
    ; v27 : VP8X anime (flag 0x02 a +20) = raison 7 immediat ; VP8X
    ; lossy (ALPH+VP8) classe par le decodeur retour 4 -> raison 7
    cmp qword [rbp-24],16
    jb .webpnodecoder
    cmp dword [rax+12],0x20385056   ; "VP8 " lossy : decodeur v35
    je .webpl
    cmp dword [rax+12],0x58385056   ; "VP8X"
    jne .webpl
    cmp qword [rbp-24],21
    jb .webpl
    test byte [rax+20],2
    jnz .webpvp8xanim
.webpl:
    lea rax,[DecodeWebpNative]
    mov [rbp-96],rax
    mov qword [rbp-104],'W'
    jmp .sigwhole
.chkftyp:
    cmp dword [rax+4],0x70797466    ; "ftyp"
    jne .sigfail
    ; v26/v48 : AVIF (brand avif/avis) -> lecture complete bornee,
    ; decodeur maison voie A (v48 pixels sous-ensemble prouve,
    ; sinon placeholder raison=7 detail72). Major brand
    ; ambigu (mif1/miaf/msf1) : relecture puis recontrole des brands
    ; compatibles. HEIC/autres : placeholder immediat inchange.
    mov rcx,[rbp-16]
    mov rdx,[rbp-24]
    call AvifIsAvif
    test eax,eax
    jnz .avifwhole
    mov rax,[rbp-16]
    cmp dword [rax],0x01000000  ; extended ftyp: read brands, then validate
    je .avifwhole
    cmp dword [rax+8],'mif1'
    je .avifwhole
    cmp dword [rax+8],'jpeg'
    je .avifwhole
    cmp dword [rax+8],'heic'
    je .avifwhole
    cmp dword [rax+8],'heix'
    je .avifwhole
    cmp dword [rax+8],'miaf'
    je .avifwhole
    cmp dword [rax+8],'msf1'
    je .avifwhole
    mov rax,[rbp-16]
    jmp .nodecoder
.avifwhole:
    mov rcx,[rbp-8]
    mov rdx,[rbp-88]
    mov r8,[rbp-72]
    mov r9,[rbp-24]
    call ReadRestReuse
    test eax,eax
    jz .fail
    mov rcx,[rbp-16]
    mov rdx,[rbp-72]
    call AvifIsAvif
    test eax,eax
    jz .ftypother
    ; v48 : decodeur AVIF maison voie A (sous-ensemble prouve ;
    ; hors sous-ensemble retour 4 -> placeholder raison=7 detail72)
    mov rcx,[rbp-16]
    mov rdx,[rbp-72]
    mov r8,[rbp-8]
    mov r9d,'A'
    lea rax,[DecodeAvifNative]
    mov [rsp+32],rax
    call DecodeViaDecoder
    leave
    ret
.ftypother:
    mov rcx,[rbp-16]
    mov rdx,[rbp-72]
    mov r8,[rbp-8]
    mov r9d,'H'
    lea rax,[DecodeHeifStill82]
    mov [rsp+32],rax
    call DecodeViaDecoder
    leave
    ret
.webpnodecoder:
    ; RIFF/WEBP sans en-tete chunk lisible : detail 27 chunk inconnu
    mov rcx,[rbp-8]
    mov dword [rcx+368],27
    jmp .nodecoder
.webpvp8:
    ; detail 27 | code chunk VP8=1<<8
    mov rcx,[rbp-8]
    mov dword [rcx+368],27+(1<<8)
    jmp .nodecoder
.webpvp8xanim:
    ; detail 27 | VP8X=3<<8 | flags<<16 | (anim|vp8x)=9<<24, canvas
    ; src si tete >=30 octets. rax=buf preserve pour .nodecoder.
    movzx edx,byte [rax+20]
    shl edx,16
    or edx,27+(3<<8)+(9<<24)
    mov rcx,[rbp-8]
    mov [rcx+368],edx
    cmp qword [rbp-24],30
    jb .nodecoder
    movzx edx,byte [rax+24]
    movzx ecx,byte [rax+25]
    shl ecx,8
    or edx,ecx
    movzx ecx,byte [rax+26]
    shl ecx,16
    or edx,ecx
    inc edx
    mov rcx,[rbp-8]
    mov [rcx+356],edx
    movzx edx,byte [rax+27]
    movzx ecx,byte [rax+28]
    shl ecx,8
    or edx,ecx
    movzx ecx,byte [rax+29]
    shl ecx,16
    or edx,ecx
    inc edx
    mov rcx,[rbp-8]
    mov [rcx+360],edx
    jmp .nodecoder
.nodecoder:
    mov rcx,[rbp-8]
    mov dword [rcx+348],7
    mov eax,[rax]
    mov [rcx+364],eax
    mov rcx,[rbp-88]
    call CloseHandle
    jmp .fail
.sigfail:
    mov rcx,[rbp-8]
    mov dword [rcx+348],2
    mov rax,[rbp-16]
    mov eax,[rax]
    mov [rcx+364],eax
    mov rcx,[rbp-88]
    call CloseHandle
    jmp .fail
.ispng:
    lea rax,[DecodePngNative]
    mov [rbp-96],rax
    mov qword [rbp-104],'P'
    jmp .sigwhole
.isgif:
    lea rax,[DecodeGifNative]
    mov [rbp-96],rax
    mov qword [rbp-104],'F'
.sigwhole:
    mov rcx,[rbp-8]
    mov rdx,[rbp-88]
    mov r8,[rbp-72]
    mov r9,[rbp-24]
    call ReadRestReuse
    test eax,eax
    jz .fail
    mov rcx,[rbp-16]
    mov rdx,[rbp-72]
    mov r8,[rbp-8]
    mov r9,[rbp-104]
    mov rax,[rbp-96]
    mov [rsp+32],rax
    call DecodeViaDecoder
    leave
    ret
.isjpeg:
    mov rcx,[rbp-16]
    mov rdx,[rbp-24]
    lea r8,[rbp-40]
    call ExifFindThumb
    test eax,eax
    jz .full
    mov eax,[rbp-40]
    mov [rbp-48],rax
    mov eax,[rbp-36]
    mov [rbp-56],rax
    ; suffisance avant decodage si possible : SOF de la vignette EXIF
    ; cherche dans les premiers octets, sinon controle apres decodage.
    mov rcx,[rbp-16]
    add rcx,[rbp-48]
    mov rdx,[rbp-56]
    mov r8,[rbp-8]
    mov r9d,'E'
    lea rax,[DecodeJpegNative]
    mov [rsp+32],rax
    call DecodeViaDecoder
    test rax,rax
    jz .full
    mov [rbp-64],rax
    mov rcx,[rbp-8]
    mov eax,[rcx+320]
    cmp eax,[rcx+324]
    jae .longok
    mov eax,[rcx+324]
.longok:
    cmp eax,[rcx+E_JOB_SIZE]
    jae .exifok
    ; EXIF 160px acceptee jusqu'a thumb 256 : upscale MakeThumb deja fait,
    ; evite le decodage complet apres zoom (qualite vignette assumee).
    cmp eax,160
    jae .exifok
    mov rcx,[rbp-64]
    call DeleteObject
    jmp .full
.exifok:
    mov rcx,[rbp-88]
    call CloseHandle
    mov rax,[rbp-64]
    leave
    ret
.full:
    mov rcx,[rbp-8]
    mov rdx,[rbp-88]
    mov r8,[rbp-72]
    mov r9,[rbp-24]
    call ReadRestReuse
    test eax,eax
    jz .fail
    mov rcx,[rbp-16]
    mov rdx,[rbp-72]
    mov r8,[rbp-8]
    mov r9d,'J'
    lea rax,[DecodeJpegNative]
    mov [rsp+32],rax
    call DecodeViaDecoder
    leave
    ret
.fail:
    xor eax,eax
    leave
    ret

; DecodeNativeAll(rcx=entree) -> HBITMAP ou 0 (placeholder)
; Tout le decodage est natif maison. Formats reconnus mais sans decodeur
; natif (WebP/AVIF/HEIC/JXL/RAW/PSD/TIFF...) : placeholder discret.
DecodeNativeAll:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    lea rdx,[szExtRawPreview82]
    call IsExtIn
    test eax,eax
    jz .raw82normal
    mov rcx,[rbp-8]
    call DecodeRawPreview82
    leave
    ret
.raw82normal:
    mov rcx,[rbp-8]
    call IsJpegExt
    test eax,eax
    jnz .jpeg
    mov rcx,[rbp-8]
    call IsSvgExt
    test eax,eax
    jnz .signature              ; .svg : tete lue puis .svgchk force
    mov rax,[rbp-8]
    cmp dword [rax+E_ROUTE],'N'
    jne .signature
    mov rcx,[rbp-8]
    call DecodeNative
    test rax,rax
    jz .signature
    mov rcx,[rbp-8]
    mov dword [rcx+336],'N'
    leave
    ret
.jpeg:
    mov rcx,[rbp-8]
    call DecodeJpegEntry
    leave
    ret
.signature:
    mov rcx,[rbp-8]
    mov edx,32                  ; v27 tete 32 o : flags VP8X a +20 lisibles
    lea r8,[rbp-88]
    lea r9,[rbp-48]
    lea rax,[rbp-24]
    mov [rsp+32],rax
    call OpenHeadReuse
    test rax,rax
    jz .fail
    cmp rax,1
    je .layerlarge
    mov [rbp-16],rax
    ; V94 explicit EMF/EMZ extension, no string tests on other route families.
    mov rcx,[rbp-8]
    cmp dword [rcx+E_ROUTE],'G'
    jne .notemf94
    lea rdx,[szExtEmf94]
    call IsExtIn
    test eax,eax
    jnz .emf94
    mov rcx,[rbp-8]
    lea rdx,[szExtEmz94]
    call IsExtIn
    test eax,eax
    jnz .emz94
.notemf94:
    ; These exact layouts dispatch by extension, including 7-byte MTV.
    mov rcx,[rbp-8]
    lea rdx,[szExtKaguyaAp83]
    call IsExtIn
    test eax,eax
    jnz .ap83
    mov rcx,[rbp-8]
    lea rdx,[szExtFarbfeld78]
    call IsExtIn
    test eax,eax
    jnz .ff78
    mov rcx,[rbp-8]
    lea rdx,[szExtAai78]
    call IsExtIn
    test eax,eax
    jnz .aai78
    mov rcx,[rbp-8]
    lea rdx,[szExtAvs78]
    call IsExtIn
    test eax,eax
    jnz .avs78
    mov rcx,[rbp-8]
    lea rdx,[szExtMtv78]
    call IsExtIn
    test eax,eax
    jnz .mtv78
    mov rcx,[rbp-8]
    lea rdx,[szExtKissCel92]
    call IsExtIn
    test eax,eax
    jnz .kiss92
    cmp qword [rbp-24],8
    jae .normal_head
    mov rcx,[rbp-8]
    lea rdx,[szExtSgxOnly]
    call IsExtIn
    test eax,eax
    jnz .retromisc
    mov rcx,[rbp-8]
    lea rdx,[szExtOtb78]
    call IsExtIn
    test eax,eax
    jnz .otb78
    jmp .closefail
.normal_head:
    mov rcx,[rbp-8]
    lea rdx,[szExtOtb78]
    call IsExtIn
    test eax,eax
    jnz .otb78
    mov rcx,[rbp-8]
    lea rdx,[szExtDcx78]
    call IsExtIn
    test eax,eax
    jnz .dcx78

    mov rcx,[rbp-8]
    lea rdx,[szExtIlbmAliases]
    call IsExtIn
    test eax,eax
    jz .not_ilbm_alias
    mov rax,[rbp-16]
    cmp qword [rbp-24],12
    jb .sigunk
    cmp dword [rax],'FORM'
    jne .sigunk
    cmp dword [rax+8],'ILBM'
    jne .sigunk
    jmp .retroamiga
.not_ilbm_alias:
    mov rcx,[rbp-8]
    lea rdx,[szExtPfm78]
    call IsExtIn
    test eax,eax
    jnz .pfm78
    mov rcx,[rbp-8]
    lea rdx,[szExtFl3278]
    call IsExtIn
    test eax,eax
    jnz .fl3278
    mov rcx,[rbp-8]
    lea rdx,[szExtFits78]
    call IsExtIn
    test eax,eax
    jnz .fits78
    mov rax,[rbp-16]
    mov eax,[rax]
    and eax,0xffffff
    cmp eax,0xcb4d42
    je .commodore77
    mov rcx,[rbp-8]
    lea rdx,[szExtCommodore77]
    call IsExtIn
    test eax,eax
    jnz .commodore77
    mov rcx,[rbp-8]
    lea rdx,[szExtDicom78]
    call IsExtIn
    test eax,eax
    jnz .dicom78
    mov rcx,[rbp-8]
    lea rdx,[szExtVnLfg]
    call IsExtIn
    test eax,eax
    jnz .vnlfg
    mov rcx,[rbp-8]
    lea rdx,[szExtVnWcg]
    call IsExtIn
    test eax,eax
    jnz .vnwcg
    mov rcx,[rbp-8]
    lea rdx,[szExtVnRct]
    call IsExtIn
    test eax,eax
    jnz .vnrct
    mov rcx,[rbp-8]
    lea rdx,[szExtVnCrx]
    call IsExtIn
    test eax,eax
    jnz .vncrx
    mov rcx,[rbp-8]
    lea rdx,[szExtVnLgf]
    call IsExtIn
    test eax,eax
    jnz .vnlgf
    mov rcx,[rbp-8]
    lea rdx,[szExtVnVsp]
    call IsExtIn
    test eax,eax
    jnz .vnvsp
    mov rcx,[rbp-8]
    lea rdx,[szExtVnGalPlain]
    call IsExtIn
    test eax,eax
    jnz .vngal
    mov rcx,[rbp-8]
    lea rdx,[szExtVnDrsPlain]
    call IsExtIn
    test eax,eax
    jnz .vndrs
    mov rcx,[rbp-8]
    lea rdx,[szExtVnWip]
    call IsExtIn
    test eax,eax
    jnz .vnwip
    mov rax,[rbp-16]
    cmp dword [rax],'WIPF'
    je .vnwip
    mov rcx,[rbp-8]
    lea rdx,[szExtVnG00]
    call IsExtIn
    test eax,eax
    jnz .vng00
    mov rcx,[rbp-8]
    lea rdx,[szExtVnHg]
    call IsExtIn
    test eax,eax
    jnz .vnhg
    mov rcx,[rbp-8]
    lea rdx,[szExtVnTlg]
    call IsExtIn
    test eax,eax
    jnz .vntlg
    mov rcx,[rbp-8]
    lea rdx,[szExtVnMore]
    call IsExtIn
    test eax,eax
    jnz .vnmore
    mov rcx,[rbp-8]
    lea rdx,[szExtStad]
    call IsExtIn
    test eax,eax
    jz .notstad
    mov rax,[rbp-16]
    cmp dword [rax],'pM85'
    je .retroataric64
    cmp dword [rax],'pM86'
    je .retroataric64
.notstad:
    mov rax,[rbp-16]
    cmp word [rax],0xD8FF
    je .jpegclose
    cmp dword [rax],0x474E5089
    je .png
    cmp dword [rax],0x38464947
    je .gif
    ; ANI/ICO/CUR/EPS-DOS/TIFF natifs maison (anieps.inc) par signature,
    ; avant le scan SVG (tetes binaires). Voie 'I' icone/ANI, 'X' EPS/TIFF.
    cmp dword [rax],0x66666653   ; CAPI SFF
    je .nativesff77
    cmp dword [rax],20000630
    je .nativeexr76
    cmp dword [rax],0xC6D3D0C5    ; EPS DOS C5 D0 D3 C6
    je .epsx
    cmp dword [rax],0x002A4949    ; TIFF "II" + 42
    je .epsx
    cmp dword [rax],0x2A004D4D    ; TIFF "MM" + 42
    je .epsx
    cmp word [rax],0
    jne .chkacon
    cmp word [rax+2],1            ; ICO
    je .iconi
    cmp word [rax+2],2            ; CUR
    je .iconi
.chkacon:
    cmp qword [rbp-24],12
    jb .v41sig
    cmp dword [rax],0x46464952    ; "RIFF"
    jne .v41sig
    cmp dword [rax+8],0x4E4F4341  ; "ACON" ANI
    je .iconi
    jmp .v41sig
.iconi:
    lea rax,[DecodeAniEpsNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'I'
    jmp .whole
.epsx:
    lea rax,[DecodeAniEpsNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'X'
    jmp .whole
.v41sig:
    mov rcx,[rbp-8]
    lea rdx,[szExtLayerZip]
    call IsExtIn
    test eax,eax
    jnz .layerzip
    mov rcx,[rbp-8]
    lea rdx,[szExtVn]
    call IsExtIn
    test eax,eax
    jnz .vn
    ; v41 signatures PCX/PSD-PDD/PSP/DXF (chaine lineaire v42 :
    ; avant, .notanieps sautait ce bloc, PSD/PSP/PCX injoignables)
    mov rax,[rbp-16]
    cmp dword [rax],'SAI-'        ; SAI2 v53
    jne .notsaicanvas
    cmp dword [rax+4],'CANV'
    je .sai2d
.notsaicanvas:
    cmp dword [rax],'SZDD'        ; GRP SZDD v53
    je .grpd
    mov rcx,[rbp-8]
    lea rdx,[szExtSai1]
    call IsExtIn
    test eax,eax
    jnz .sai1d
    mov rcx,[rbp-8]
    lea rdx,[szExtSai2]
    call IsExtIn
    test eax,eax
    jnz .sai2d
    mov rcx,[rbp-8]
    lea rdx,[szExtGrp]
    call IsExtIn
    test eax,eax
    jnz .grpd
    mov rax,[rbp-16]
    cmp dword [rax],'gimp'        ; XCF GIMP v52
    jne .notxcf
    cmp dword [rax+4],' xcf'
    je .xcfg
.notxcf:
    cmp dword [rax],0x53504238    ; "8BPS" PSD/PDD/PSB
    je .psdd
    cmp dword [rax],0x6E696150    ; "Pain" PSP
    je .pspp
    cmp dword [rax],0x53502A25    ; "%!PS" EPS texte v42
    je .epsx
    cmp byte [rax],0x0A           ; PCX manuf 10
    jne .v42sig
    cmp byte [rax+1],5
    ja .v42sig
    cmp byte [rax+2],1
    ja .v42sig
    lea rax,[DecodePcxNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'C'
    jmp .whole
.layerlarge:
%ifdef PROFILE_BUILD
    mov qword [rbp-56],0
    cmp dword [profileEnabled],0
    je .layerio_started
    call NowUs
    mov [rbp-56],rax
.layerio_started:
%endif
    mov rcx,[rbp-8]
    mov rdx,[rbp-88]
    mov r8,[rbp-48]
    call LayerZipLarge
%ifdef PROFILE_BUILD
    mov [rbp-64],rdx
    cmp qword [rbp-56],0
    je .layerio_done
    mov r9,rax
    mov rcx,[rbp-8]
    xor edx,edx
    mov r8,[rbp-56]
    call ProfileEnd
.layerio_done:
    mov rdx,[rbp-64]
%endif
    test rax,rax
    jz .layerlargefail
    mov rcx,rax
    mov r8,[rbp-8]
    mov r9d,'P'
    lea rax,[DecodePngNative]
    mov [rsp+32],rax
    call DecodeViaDecoder
    mov [rbp-16],rax
    mov rcx,[rbp-88]
    call CloseHandle
    mov rax,[rbp-16]
    leave
    ret
.layerlargefail:
    mov rcx,[rbp-8]
    mov dword [rcx+348],7
    mov dword [rcx+368],95
    jmp .closefail
.layerzip:
    lea rax,[DecodeLayerZipNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'P'
    jmp .whole
.psdd:
    lea rax,[DecodePsdNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'D'
    jmp .whole
.pspp:
    lea rax,[DecodePspNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'p'
    jmp .whole
.xcfg:
    lea rax,[DecodeXcfNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'G'
    jmp .whole
.sai1d:
    lea rax,[DecodeSai1Native]
    mov [rbp-32],rax
    mov qword [rbp-40],'S'
    jmp .whole
.sai2d:
    lea rax,[DecodeSai2Native]
    mov [rbp-32],rax
    mov qword [rbp-40],'s'
    jmp .whole
.grpd:
    lea rax,[DecodeGrpNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'Z'
    jmp .whole
.v42sig:
    ; v42 signatures formats1/2 + JP2/JXL placeholder raison7
    mov rax,[rbp-16]
    cmp word [rax],0x8b1f
    jne .notgzip
    cmp byte [rax+2],8
    jne .notgzip
    mov rcx,[rbp-8]
    lea rdx,[szExtSvgzOnly]
    call IsExtIn
    test eax,eax
    jnz .svgz
.notgzip:
    mov rax,[rbp-16]
    cmp dword [rax],0x5ca1ab13
    je .moderntex
    cmp dword [rax],'icns'
    je .moderntex
    cmp dword [rax],0x03525650
    je .moderntex
    cmp dword [rax],0x58544bab
    je .moderntex
    mov rax,[rbp-16]
    cmp dword [rax],0x20534444    ; "DDS "
    je .formats
    cmp dword [rax],0x474E4D8A    ; MNG 8A 4D 4E 47
    je .formats
    cmp dword [rax],0x95A66A59    ; RAS magic BE
    je .formats
    cmp word [rax],0xDA01         ; SGI 01 DA
    je .formats
    cmp dword [rax],0x53455023    ; "#PES"
    je .formats
    cmp word [rax],0x3F23         ; "#?" HDR Radiance
    je .formats
    cmp byte [rax],'P'
    jne .v42ext
    cmp byte [rax+1],'1'
    jb .v42ext
    cmp byte [rax+1],'7'
    ja .v42ext
    cmp byte [rax+2],' '
    je .formats
    cmp byte [rax+2],10
    je .formats
    cmp byte [rax+2],13
    je .formats
    cmp byte [rax+2],9
    je .formats
    cmp byte [rax+2],'#'
    je .formats
.v42ext:
    mov rcx,[rbp-8]
    lea rdx,[szExtRetroAmiga]
    call IsExtIn
    test eax,eax
    jnz .retroamiga
    mov rcx,[rbp-8]
    lea rdx,[szExtRetroAtari]
    call IsExtIn
    test eax,eax
    jnz .retroataric64
    mov rcx,[rbp-8]
    lea rdx,[szExtRetroMisc]
    call IsExtIn
    test eax,eax
    jnz .retromisc
    mov rax,[rbp-16]
    cmp dword [rax],'FORM'      ; IFF deguise autre extension
    je .retroamiga
    mov rcx,[rbp-8]
    lea rdx,[szExtFormats]
    call IsExtIn
    test eax,eax
    jnz .formats
    mov rcx,[rbp-8]
    lea rdx,[szExtJp2]
    call IsExtIn
    test eax,eax
    jnz .jp2
    mov rax,[rbp-16]
    cmp dword [rax+4],0x2020506A  ; JP2 "jP  " box type +4
    je .jp2
    cmp dword [rax],0x4FFF51FF    ; codestream JPEG2000 FF4F FF51
    je .jp2
    mov rcx,[rbp-8]
    lea rdx,[szExtJxl]
    call IsExtIn
    test eax,eax
    jnz .jxl
    ; v56 : signature conteneur JXL complete (12 o) hors extension,
    ; deguise inclus ; le nu FF 0A hors .jxl n'est pas route.
    mov rcx,[rbp-16]
    mov rdx,[rbp-24]
    call JxlContainerIsJxl
    cmp eax,2
    je .jxl
    mov rcx,[rbp-8]
    call IsDxfExt
    test eax,eax
    jz .notanieps
    lea rax,[DecodeDxfNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'X'
    jmp .whole
.nativesff77:
    lea rax,[DecodeSff77]
    mov [rbp-32],rax
    mov qword [rbp-40],'f'
    jmp .whole
.nativeexr76:
    lea rax,[DecodeExrScan76]
    mov [rbp-32],rax
    mov qword [rbp-40],'E'
    jmp .whole
.ap83:
    lea rax,[DecodeKaguyaAp83]
    jmp .simple78
.ff78:
    lea rax,[DecodeFarbfeld78]
    jmp .simple78
.aai78:
    lea rax,[DecodeAai78]
    jmp .simple78
.avs78:
    lea rax,[DecodeAvs78]
    jmp .simple78
.mtv78:
    lea rax,[DecodeMtv78]
    jmp .simple78
.kiss92:
    lea rax,[DecodeKissCel92]
.simple78:
    mov [rbp-32],rax
    mov qword [rbp-40],'U'
    jmp .whole
.retroamiga:
    lea rax,[DecodeRetroAmigaNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'R'
    jmp .whole
.commodore77:
    lea rax,[DecodeCommodore77]
    mov [rbp-32],rax
    mov qword [rbp-40],'R'
    jmp .whole
.retroataric64:
    lea rax,[DecodeRetroExtNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'R'
    jmp .whole
.retromisc:
    lea rax,[DecodeRetroMiscExtNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'R'
    jmp .whole
.otb78:
    lea rax,[DecodeOtb78]
    jmp .container78
.dcx78:
    lea rax,[DecodeDcx78]
.container78:
    mov [rbp-32],rax
    mov qword [rbp-40],'R'
    jmp .whole
.vnlfg:
    lea rax,[DecodeVnLfgNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.pfm78:
    lea rax,[DecodePfm78]
    jmp .float78
.fl3278:
    lea rax,[DecodeFl3278]
    jmp .float78
.fits78:
    lea rax,[DecodeFits78]
.float78:
    mov [rbp-32],rax
    mov qword [rbp-40],'u'
    jmp .whole
.vnwcg:
    lea rax,[DecodeVnWcgNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vnrct:
    lea rax,[DecodeVnRctNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vncrx:
    lea rax,[DecodeVnCrxNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vnlgf:
    lea rax,[DecodeVnLgfNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vnvsp:
    lea rax,[DecodeVnVspNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vngal:
    lea rax,[DecodeVnGalPlain]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vndrs:
    lea rax,[DecodeVnDrsPlain]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vnwip:
    lea rax,[DecodeVnWipNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vng00:
    lea rax,[DecodeVnG00Native]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vnhg:
    lea rax,[DecodeVnHgNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vntlg:
    lea rax,[DecodeVnTlgNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.dicom78:
    lea rax,[DecodeDicom78]
    mov [rbp-32],rax
    mov qword [rbp-40],'R'
    jmp .whole
.vnmore:
    lea rax,[DecodeVnMoreNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.vn:
    lea rax,[DecodeVnNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'v'
    jmp .whole
.emf94:
    lea rax,[DecodeEmfNative]
    jmp .emf94route
.emz94:
    lea rax,[DecodeEmzNative]
.emf94route:
    mov [rbp-32],rax
    mov qword [rbp-40],'V'
    cmp qword [rbp-48],2097152
    jbe .whole
    mov rcx,[rbp-8]
    mov dword [rcx+348],7
    mov dword [rcx+368],94+(1<<8)
    jmp .closefail
.svgz:
    lea rax,[DecodeSvgzNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'V'
    jmp .svgcapchk
.moderntex:
    lea rax,[DecodeModernTexture]
    mov [rbp-32],rax
    mov qword [rbp-40],'t'
    jmp .whole
.formats:
    lea rax,[DecodeFormatsNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'1'
    jmp .whole
.jp2:
    lea rax,[DecodeJp2Native]   ; v46 decodeur JP2/J2K maison (jp2.inc)
    mov [rbp-32],rax
    mov qword [rbp-40],'2'      ; voie JP2/J2K (compteur natif)
    jmp .whole
.jxl:
    lea rax,[DecodeJxlNative]   ; v56 decodeur JXL Modular maison (jxl.inc)
    mov [rbp-32],rax
    mov qword [rbp-40],'L'      ; voie JXL (detail 71)
    jmp .whole
.notanieps:
    mov rax,[rbp-16]
    ; v29 SVG : extension .svg forcee, ou signature XML (<...svg
    ; dans la tete 32 o, BOM/espaces toleres par le scan)
    mov rcx,[rbp-8]
    call IsSvgExt
    test eax,eax
    jnz .svg
    mov rax,[rbp-16]
    xor ecx,ecx
    cmp qword [rbp-24],32       ; v33 borne dure tete 32 o, quoi qu'il arrive
    jbe .svgscan
    mov qword [rbp-24],32
.svgscan:
    cmp rcx,[rbp-24]
    jae .notsvg
    cmp byte [rax+rcx],'<'
    je .svglt
    inc rcx
    jmp .svgscan
.svglt:
    ; cherche "svg" dans les 24 octets suivants (prefixe ns tolere)
    lea rdx,[rcx+1]
    mov r8,[rbp-24]
    cmp r8,32
    jbe .svgcap
    mov r8,32
.svgcap:
    lea rax,[rdx+2]
    cmp rax,r8
    jae .notsvg
    mov rax,[rbp-16]
    cmp byte [rax+rdx],'s'
    jne .svgnext
    cmp byte [rax+rdx+1],'v'
    jne .svgnext
    cmp byte [rax+rdx+2],'g'
    je .svg
.svgnext:
    inc rdx
    jmp .svgcap
.notsvg:
    mov rax,[rbp-16]
    ; v23 : RIFF/WEBP et ftyp explicites -> placeholder raison=7
    cmp qword [rbp-24],12
    jb .sigunk
    cmp dword [rax],0x46464952
    jne .chkftyp2
    cmp dword [rax+8],0x50424557
    jne .chkftyp2
    cmp qword [rbp-24],16
    jb .webpnodecoder2
    cmp dword [rax+12],0x20385056   ; "VP8 " lossy : decodeur v35
    je .webpl2
    cmp dword [rax+12],0x58385056   ; "VP8X" anime : raison 7
    jne .webpl2
    cmp qword [rbp-24],21
    jb .webpl2
    test byte [rax+20],2
    jnz .webpvp8xanim2
.webpl2:
    lea rax,[DecodeWebpNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'W'
    jmp .whole
.chkftyp2:
    cmp dword [rax+4],0x70797466
    jne .sigunk
    ; v26 : meme routage AVIF que DecodeJpegEntry (tete 16 octets :
    ; major brand visible, compatibles relus si brand ambigu)
    mov rcx,[rbp-16]
    mov rdx,[rbp-24]
    call AvifIsAvif
    test eax,eax
    jnz .avifwhole2
    mov rax,[rbp-16]
    cmp dword [rax],0x01000000  ; extended ftyp: read brands, then validate
    je .avifwhole2
    cmp dword [rax+8],'mif1'
    je .avifwhole2
    cmp dword [rax+8],'jpeg'
    je .avifwhole2
    cmp dword [rax+8],'heic'
    je .avifwhole2
    cmp dword [rax+8],'heix'
    je .avifwhole2
    cmp dword [rax+8],'miaf'
    je .avifwhole2
    cmp dword [rax+8],'msf1'
    je .avifwhole2
    mov rax,[rbp-16]
    jmp .nodecoder2
.avifwhole2:
    mov rcx,[rbp-8]
    mov rdx,[rbp-88]
    mov r8,[rbp-48]
    mov r9,[rbp-24]
    call ReadRestReuse
    test eax,eax
    jz .fail
    mov rcx,[rbp-16]
    mov rdx,[rbp-48]
    call AvifIsAvif
    test eax,eax
    jz .ftypother2
    ; v48 : decodeur AVIF maison voie A (idem DecodeJpegEntry)
    mov rcx,[rbp-16]
    mov rdx,[rbp-48]
    mov r8,[rbp-8]
    mov r9d,'A'
    lea rax,[DecodeAvifNative]
    mov [rsp+32],rax
    call DecodeViaDecoder
    leave
    ret
.ftypother2:
    mov rcx,[rbp-16]
    mov rdx,[rbp-48]
    mov r8,[rbp-8]
    mov r9d,'H'
    lea rax,[DecodeHeifStill82]
    mov [rsp+32],rax
    call DecodeViaDecoder
    leave
    ret
.webpnodecoder2:
    mov rcx,[rbp-8]
    mov dword [rcx+368],27
    jmp .nodecoder2
.webpvp82:
    mov rcx,[rbp-8]
    mov dword [rcx+368],27+(1<<8)
    jmp .nodecoder2
.webpvp8xanim2:
    movzx edx,byte [rax+20]
    shl edx,16
    or edx,27+(3<<8)+(9<<24)
    mov rcx,[rbp-8]
    mov [rcx+368],edx
    cmp qword [rbp-24],30
    jb .nodecoder2
    movzx edx,byte [rax+24]
    movzx ecx,byte [rax+25]
    shl ecx,8
    or edx,ecx
    movzx ecx,byte [rax+26]
    shl ecx,16
    or edx,ecx
    inc edx
    mov rcx,[rbp-8]
    mov [rcx+356],edx
    movzx edx,byte [rax+27]
    movzx ecx,byte [rax+28]
    shl ecx,8
    or edx,ecx
    movzx ecx,byte [rax+29]
    shl ecx,16
    or edx,ecx
    inc edx
    mov rcx,[rbp-8]
    mov [rcx+360],edx
    jmp .nodecoder2
.nodecoder2:
    mov rcx,[rbp-8]
    mov dword [rcx+348],7
    mov eax,[rax]
    mov [rcx+364],eax
    jmp .closefail
.sigunk:
    mov rcx,[rbp-8]
    mov dword [rcx+348],2
    mov eax,[rax]
    mov [rcx+364],eax
    jmp .closefail
.jpegclose:
    mov rcx,[rbp-88]
    call CloseHandle
    jmp .jpeg
.png:
    lea rax,[DecodePngNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'P'
    jmp .whole
.gif:
    lea rax,[DecodeGifNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'F'
    jmp .whole
.svg:
    lea rax,[DecodeSvgNative]
    mov [rbp-32],rax
    mov qword [rbp-40],'V'
    ; post-v29 garde-fou main : debut SVG journalise (borne 128 par
    ; generation, write-through) AVANT lecture complete + decode :
    ; si le processus meurt dans le decodeur, la derniere ligne
    ; "svg debut" sans suite designe le fichier (boite noire, couvre
    ; aussi fastfail/stack overflow ou le handler reste muet).
    mov eax,1
    lock xadd [svgClaimLog],eax
    cmp eax,128
    jae .svgcapchk
    mov rax,[rbp-8]
    mov edx,[rax+340]           ; worker id
    and edx,WORKER_MASK
    mov [rbp-56],rdx
    lea rcx,[threadIdx]
    mov r8d,[rcx+rdx*4]         ; index en cours publie par le worker
    mov rdx,[rbp-56]
    mov r9,[rbp-48]             ; taille fichier
    mov rax,[rbp-8]
    lea rax,[rax+E_PATH]
    mov [rsp+32],rax
    lea rcx,[szFmtSvgStart]
    ; rdx=worker r8=index r9=taille [rsp+32]=chemin (ordre du format)
    call LogFmt4
.svgcapchk:
    ; cap main 8 Mio (svg.inc accepte 16 Mio, OpenHeadReuse 64 Mio) :
    ; au-dela placeholder raison=7 detail=3 (limite), aucun parse.
    cmp qword [rbp-48],8388608
    jbe .whole
    mov rcx,[rbp-8]
    mov dword [rcx+348],7
    mov dword [rcx+368],3
    jmp .closefail
.whole:
    mov rcx,[rbp-8]
    mov rdx,[rbp-88]
    mov r8,[rbp-48]
    mov r9,[rbp-24]
    call ReadRestReuse
    test eax,eax
    jz .fail
    mov rcx,[rbp-16]
    mov rdx,[rbp-48]
    mov r8,[rbp-8]
    mov r9,[rbp-40]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    call DecodeViaDecoder
    leave
    ret
.closefail:
    mov rcx,[rbp-88]
    call CloseHandle
.fail:
    xor eax,eax
    leave
    ret

%include "decoders.inc"
%include "jpeg-perf-v42.inc" ; v42 perf JPEG (apres decoders.inc)
%include "jpeg-perf-v43.inc" ; v43 multi-symbole baseline (apres v42)
%include "exr_scanline_v76.inc"
%include "anieps.inc" ; IAF RLE + ANI/ICO/CUR + EPS DOS apercu TIFF + TIFF maison
%include "bmpfix.inc" ; v41 BMP 1/4/8/16/24/32 + RLE8/RLE4 + bitfields
%include "bmp_partial.inc"
%include "pcxpsd.inc" ; v41 PCX + PSD/PDD/PSB composite maison
%include "vn_native.inc" ; QNT/PMS, native straight BGRA
%include "vn_more.inc" ; GGA/GGS/VRS/PDT/RC8, native BGRA
%include "vn_tlg.inc" ; TLG5 raw and TLG0 wrapper
%include "vn_lfg.inc"
%include "vn_wcg.inc"
%include "vn_rct.inc"
%include "vn_crx.inc"
%include "vn_lgf_vsp.inc"
%include "vn_wip.inc"
%include "vn_drs_plain.inc"
%include "vn_gal_plain.inc"
%include "vn_g00.inc"
%include "vn_hg.inc" ; HG2/HG3 sparse zlib/planes
%include "psp.inc" ; v41 Paint Shop Pro maison
%include "dxf.inc" ; v41 DXF ASCII/binaire rendu maison
%include "formats1.inc" ; v42 Netpbm/XBM/XPM/PICON/WBMP/RAS/SGI/XWD maison
%include "modern_texture.inc"
%include "formats2.inc" ; v42 HDR/DDS/PCD/PES/MNG/PICT maison
%include "retro_amiga.inc" ; v51 Amiga IFF ILBM/HAM/EHB/ACBM/RGB8/RGBN/ANIM/CDXL detail73
%include "commodore77.inc"
%include "retro_atari_c64.inc" ; v51 Atari DEGAS/NEO/Spectrum512 C64 Koala/Doodle/AAS FLI/FLC MacPaint GEM detail74
%include "retro_misc.inc" ; v51 MSX CPC Apple HGR/SHR MAG CHR GB XGA ZX-contenu detail75 ; v42 HDR/DDS/PCD/PES/MNG/PICT maison
%include "otbdcx78.inc"
%include "jp2.inc" ; v46 decodeur JP2/J2K maison (voie 2, detail 70)
%include "jxl_container.inc" ; v56 conteneur JXL nu/jxlc/jxlp (struct 1152)
%include "jxl_modular.inc" ; v56 decodeur JXL Modular (codestream nu -> BGRA)
%include "jxl_vardct_native.inc" ; bounded VarDCT SDR candidate
%include "jxl.inc" ; wrapper DecodeJxlNative voie L detail 71
%include "floatfits78.inc"
%include "webp.inc" ; v25 decodeur WebP lossless VP8L maison
%include "vp8.inc" ; v35 decodeur WebP lossy VP8 intra maison
%include "heif_jpeg_v81.inc"
%include "heic_thumb82.inc"
%include "raw_preview_v82.inc"
%include "avif.inc" ; v26 AVIF phase1 : conteneur ISOBMFF + OBU AV1 maison
%include "avif2.inc" ; v47/v48 AVIF socle : entropie CDF + intra DC/V/H/PAETH (bords/egalite spec corriges v48) + YUV->BGRA + porte couverture
%include "av1_tables.inc" ; v48 tables normatives AV1 generees (CDF par defaut, scans, quant ; provenance en-tete, RAPPORT-AVIF-V48.md)
%include "dicom78.inc"
%include "avif3.inc" ; v48 decodeur tuile AV1 intra maison (5973 lignes, MAE=0 sous-ensemble prouve, refus propre hors sous-ensemble)
%include "svgz.inc"
%include "emf94.inc"
%include "svg.inc" ; v29 decodeur SVG maison (formes/path/transforms, AA 4x4)
%include "dragdrop.inc" ; v38 drag and drop OLE source CF_HDROP
%include "layerzip.inc"
%include "layerzip_large.inc"
%include "xcf.inc" ; v52 decodeur GIMP XCF maison (voie G, detail 76)
%include "sai1.inc" ; v53 SAI1 thumbnail detail77
%include "sai2grp.inc" ; v53 SAI2 jssf detail78 + GRP SZDD detail79
%include "securite.inc" ; revue secu : garde double-clic anti-executable

; DecodeAvifNative(rcx=buf, rdx=len, r8d=thumb, r9=info128) -> eax
; v48 decodeur AVIF maison, voie 'A', detail 72 | etape<<8 :
;   1 ok BGRA pleine resolution dans INF_OUTPTR (MakeThumb reduit),
;     INF_SRCW/H = INF_OUTW/H = frame, INF_SCALE=1, INF_FMT='A'
;   4 hors sous-ensemble / parse / matrice -> placeholder raison=7
;     (diag0=code parse ou tuile, diag1=masque couverture)
;   0 tuile corrompue (raison=3) ou budget (detail bas 33)
;   2 outCap insuffisant (outW/H poses), 3 workCap (workNeed pose)
; Sous-ensemble MAE=0 (avif3.inc ; v51 fusion 3 chantiers + v55
; SCT/grain/GBR) : profils 0/1/2, 8/10/12 bits, mono/4:2:0/
; 4:2:2/4:4:4 selon profil (4:4:0 refuse ; matrice identite GBR
; acceptee cp=1/tc=13/mc=0/plein/4:4:4, plans G/B/R convertis
; sans matrice par Av1YuvToBgra16), keyframe intra
; primary_ref=7, superbloc 64/128, multi-tuiles <=32,
; deblocking 7.14, CDEF 7.15, loop restoration 7.17 et film
; grain 7.18 acceptes (ordre spec, grain en sortie apres
; restoration), SCT palette + intra block copy acceptes,
; delta_q/delta_lf acceptes, filter-intra et intra-edge-filter
; acceptes v49, lossless accepte, pas segmentation/qmatrix/
; superres, tx only4x4(lossless)/largest/select,
; dims <= 4096x4096, matrice identite GBR conforme / 601 / 709 /
; non-specifiee (2 -> 601, choix documente), ispe/render == frame.
; Alpha mono 8 bits compose dans le canal A (jamais ignore ;
; hors sous-ensemble alpha = refus ; grain alpha eventuel applique
; par le meme decodeur tuile a son plan, comme un decodeur AV1 de
; l'item alpha).
; Budget : parse charge len/16, decodage pre-charge 40 unites/pixel
; + 4/octet de fichier (avif3 sans crochet budget : l'estimation
; borne le temps, ~0,4 us/px mesure VM, max ~7,5 Mpx par fichier).
; Locaux : -8 buf -16 len -24 thumb -32 info -40 work -48 workcap
; -56 pix -64 pixcap -72 w -80 h -88 cw -96 ch -104 yuvbytes
; -112 workneed -120 micols -128 mirows -136 mono -144 tmp
; Pile : params tuile rsp+128 (80 o), params YUV rsp+256 (80 o),
; info AVIF phase1 (8192 o, v55 grain) a rsp+1024, alpha 8192 o
; a rsp+9216. Locaux rbp-8..-176 au-dessus.
DecodeAvifNative:
    push rbp
    mov rbp,rsp
    sub rsp,18944               ; v55 : infos 8192 o primaire rsp+1024 + alpha rsp+9216
    push rbx
    push r12
    push r13
    push r14
    push r15
    push rdi
    push rsi
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    mov qword [rbp-152],0       ; v51 has_alpha
    mov qword [rbp-168],0       ; v51 primary_crop_bytes
    test r9,r9
    jz .ret0
    mov rcx,r9
    call BudgetInit
    mov rax,[rbp-32]
    mov dword [rax+INF_SRCW],0
    mov dword [rax+INF_SRCH],0
    mov dword [rax+INF_OUTW],0
    mov dword [rax+INF_OUTH],0
    mov dword [rax+INF_SCALE],1
    mov dword [rax+INF_FMT],'A'
    mov qword [rax+INF_WORKNEED],0
    mov dword [rax+INF_DETAIL],72+(1<<8)
    mov dword [rax+INF_DIAG0],0
    mov dword [rax+INF_DIAG1],0
    cmp qword [rbp-8],0
    je .ret4
    cmp qword [rbp-16],16
    jb .ret4
    cmp qword [rbp-16],2147483647
    ja .ret4
    mov rax,[rbp-32]
    mov rcx,[rax+INF_WORKPTR]
    mov [rbp-40],rcx
    mov rcx,[rax+INF_WORKSIZE]
    mov [rbp-48],rcx
    mov rcx,[rax+INF_OUTPTR]
    mov [rbp-56],rcx
    mov rcx,[rax+INF_OUTCAP]
    mov [rbp-64],rcx
    ; budget parse : len/16 + 4096
    mov rdx,[rbp-16]
    shr rdx,4
    add rdx,4096
    mov rcx,[rbp-32]
    call BudgetCharge
    test eax,eax
    jz .budgetfail
    ; parse conteneur + en-tetes (info 8192 o sur pile)
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    lea r8,[rsp+1024]
    call AvifParse
    test eax,eax
    jnz .parsefail
    lea rbx,[rsp+1024]          ; info phase1
    mov eax,[rbx+AV_FRAME_W]
    mov [rbp-72],rax
    mov eax,[rbx+AV_FRAME_H]
    mov [rbp-80],rax
    mov rax,[rbp-32]
    mov ecx,[rbp-72]
    mov [rax+INF_SRCW],ecx
    mov ecx,[rbp-80]
    mov [rax+INF_SRCH],ecx
    ; porte couverture phase2 (17 blocages, alpha inclus)
    mov rcx,rbx
    call Avif2Coverage
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG1],eax     ; masque journalise en diag1
    test eax,eax
    jnz .unsupported
    ; porte renforcee avif3 (memes controles, ici pour retour 4)
    cmp dword [rbx+AV_SEQ_SEEN],0
    je .unsupported
    cmp dword [rbx+AV_FRAME_SEEN],0
    je .unsupported
    cmp dword [rbx+AV_PROFILE],2
    ja .unsupported             ; profils 0/1/2 (v51)
    cmp dword [rbx+AV_DEPTH],8
    je .depthok
    cmp dword [rbx+AV_DEPTH],10
    je .depthok
    cmp dword [rbx+AV_DEPTH],12
    jne .unsupported            ; 8/10/12 bits (v51)
.depthok:
    ; v51 fusion : SB128, lossless, delta_q/delta_lf et loop
    ; restoration acceptes (masque couverture diag1 bits
    ; 256/131072 jamais poses) ; alpha compose plus bas
    ; (jamais ignore : porte alpha complete).
    cmp dword [rbx+AV_PRIMARY_REF],7
    jne .unsupported
    cmp dword [rbx+AV_CODED_LOSSLESS],0
    je .txlossy
    cmp dword [rbx+AV_TX_MODE],0
    jne .unsupported
    cmp dword [rbx+AV_BASE_Q],0
    jne .unsupported
    jmp .txok
.txlossy:
    cmp dword [rbx+AV_TX_MODE],1
    je .txok
    cmp dword [rbx+AV_TX_MODE],2
    jne .unsupported
.txok:
    cmp dword [rbx+AV_CODED_LOSSLESS],0
    jne .qok
    cmp dword [rbx+AV_BASE_Q],1
    jb .unsupported
    cmp dword [rbx+AV_BASE_Q],255
    ja .unsupported
.qok:
    cmp qword [rbp-72],1
    jb .unsupported
    cmp qword [rbp-72],4096
    ja .unsupported
    cmp qword [rbp-80],1
    jb .unsupported
    cmp qword [rbp-80],4096
    ja .unsupported
    ; ispe/render doivent egaler frame (pas de crop/resize silencieux)
    mov eax,[rbx+AV_WIDTH]
    cmp rax,[rbp-72]
    jne .unsupported
    mov eax,[rbx+AV_HEIGHT]
    cmp rax,[rbp-80]
    jne .unsupported
    ; matrice couleur : 0=identite GBR conforme (v55), 6=601,
    ; 1=709, 2=non specifiee -> 601 ; autre = matrixfail raison 7
    mov eax,[rbx+AV_MC]
    cmp eax,0
    je .mcgbr
    cmp eax,6
    je .mcok
    cmp eax,1
    je .mcok
    cmp eax,2
    jne .matrixfail
    jmp .mcok
.mcgbr:                         ; defense apres Avif2Coverage
    cmp dword [rbx+AV_MONO],0
    jne .matrixfail             ; mono mc=0 : pas un GBR, refuse
    cmp dword [rbx+AV_CP],1
    jne .matrixfail
    cmp dword [rbx+AV_TC],13
    jne .matrixfail
    cmp dword [rbx+AV_FULL_RANGE],1
    jne .matrixfail
    cmp dword [rbx+AV_SUBSX],0
    jne .matrixfail
    cmp dword [rbx+AV_SUBSY],0
    jne .matrixfail
.mcok:
    mov eax,[rbx+AV_MONO]
    mov [rbp-136],rax
    test eax,eax
    jnz .dims
    cmp dword [rbx+AV_SUBSX],1
    ja .unsupported
    cmp dword [rbx+AV_SUBSY],1
    ja .unsupported
    cmp dword [rbx+AV_SUBSX],0
    jne .dims
    cmp dword [rbx+AV_SUBSY],0
    jne .unsupported            ; 4:4:0 refuse (v51)
.dims:
    mov rax,[rbp-72]            ; cw = subx ? ceil(w/2) : w (v51)
    cmp qword [rbp-136],0
    jne .cwok
    cmp dword [rbx+AV_SUBSX],0
    je .cwok
    inc rax
    shr rax,1
.cwok:
    mov [rbp-88],rax            ; cw
    mov rax,[rbp-80]            ; ch = suby ? ceil(h/2) : h
    cmp qword [rbp-136],0
    jne .chok
    cmp dword [rbx+AV_SUBSY],0
    je .chok
    inc rax
    shr rax,1
.chok:
    mov [rbp-96],rax            ; ch
    mov rax,[rbp-72]
    imul rax,[rbp-80]
    mov [rbp-144],rax           ; pixels
    mov rcx,[rbp-88]
    imul rcx,[rbp-96]
    lea rax,[rax+rcx*2]
    cmp qword [rbp-136],0
    je .yuvsz
    mov rax,[rbp-144]           ; mono : plan Y seul
.yuvsz:
    lea rax,[rax*2]             ; plans crops uint16 (v51)
    mov [rbp-104],rax           ; yuvbytes
    ; mi_cols/mi_rows comme avif3
    mov rax,[rbp-72]
    add rax,7
    shr rax,3
    lea rax,[rax*2]
    mov [rbp-120],rax
    mov rax,[rbp-80]
    add rax,7
    shr rax,3
    lea rax,[rax*2]
    mov [rbp-128],rax
    ; v51 alpha : parse + porte complete avant workneed (jamais ignore)
    mov rax,[rbp-104]
    mov [rbp-168],rax           ; primary_crop_bytes
    cmp dword [rbx+AV_ALPHA_ID],0
    je .noalpha
    mov qword [rbp-152],1       ; has_alpha
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,rbx
    lea r9,[rsp+9216]
    call AvifParseAlpha
    test eax,eax
    jnz .alphaparsefail
    lea r13,[rsp+9216]          ; info alpha
    mov rcx,r13
    call Avif2Coverage
    test eax,eax
    jz .alphacovok
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG1],eax     ; masque couverture alpha
    jmp .alpha_unsupported
.alphacovok:
    cmp dword [r13+AV_SEQ_SEEN],0
    je .alpha_unsupported
    cmp dword [r13+AV_FRAME_SEEN],0
    je .alpha_unsupported
    cmp dword [r13+AV_PROFILE],0
    jne .alpha_unsupported
    cmp dword [r13+AV_DEPTH],8
    jne .alpha_unsupported
    cmp dword [r13+AV_MONO],1  ; alpha mono exige
    jne .alpha_unsupported
    mov eax,[r13+AV_FRAME_W]
    cmp rax,[rbp-72]
    jne .alpha_unsupported
    mov eax,[r13+AV_FRAME_H]
    cmp rax,[rbp-80]
    jne .alpha_unsupported
    mov eax,[r13+AV_WIDTH]
    cmp rax,[rbp-72]
    jne .alpha_unsupported
    mov eax,[r13+AV_HEIGHT]
    cmp rax,[rbp-80]
    jne .alpha_unsupported
    ; v51 fusion : delta_q/delta_lf/restoration alpha acceptes
    ; (meme decodeur tuile), tuiles/SB128/lossless via couverture.
    cmp dword [r13+AV_PRIMARY_REF],7
    jne .alpha_unsupported
    cmp dword [r13+AV_CODED_LOSSLESS],0
    je .alphatxlossy
    cmp dword [r13+AV_TX_MODE],0
    jne .alpha_unsupported
    cmp dword [r13+AV_BASE_Q],0
    jne .alpha_unsupported
    jmp .alphaok
.alphatxlossy:
    cmp dword [r13+AV_TX_MODE],1
    je .alphaq
    cmp dword [r13+AV_TX_MODE],2
    jne .alpha_unsupported
.alphaq:
    cmp dword [r13+AV_BASE_Q],1
    jb .alpha_unsupported
    cmp dword [r13+AV_BASE_Q],255
    ja .alpha_unsupported
.alphaok:
    mov rax,[rbp-144]           ; plan alpha uint16 w*h*2 (v51 fusion)
    lea rax,[rax*2]
    add [rbp-104],rax           ; yuvbytes total
    jmp .noalpha
.alphaparsefail:
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG0],eax
    mov dword [rdx+INF_DETAIL],72+(2<<8)
    mov eax,4
    jmp .ret
.alpha_unsupported:
    mov rdx,[rbp-32]
    mov dword [rdx+INF_DIAG0],1
    jmp .unsupported
.noalpha:
    ; workneed = layout avif3 (voir en-tete) + plans YUV crops + marge
    ; v51 fusion : plans paddes uint16, chroma majore 4:4:4 ;
    ; v55 fusion SCT/grain/GBR : etat 1408 + CDF 13048
    ; (LR/delta + PART128 + CDF palette/intrabc/MV/var-tx).
    mov rax,1408+A3_CDF_TOTAL_BYTES ; etat + CDF copiees (v55)
    mov rcx,[rbp-120]
    lea rcx,[rcx*4+64]          ; stride0
    mov rdx,[rbp-128]
    lea rdx,[rdx*4+64]
    imul rcx,rdx
    lea rcx,[rcx*2]
    add rax,rcx                 ; plan Y padde uint16
    mov rcx,[rbp-120]
    lea rcx,[rcx*4+64]          ; stride1 majore 444
    mov rdx,[rbp-128]
    lea rdx,[rdx*4+64]
    imul rcx,rdx
    lea rcx,[rcx*2]
    lea rax,[rax+rcx*2]         ; plans U/V paddes uint16 (majores)
    mov rcx,[rbp-120]
    imul rcx,[rbp-128]
    mov rdx,rcx
    shl rcx,3
    sub rcx,rdx
    add rax,rcx                 ; tableaux MI
    mov rcx,[rbp-120]
    add rcx,[rbp-128]
    lea rcx,[rcx+rcx*2]
    lea rax,[rax+rcx*2]         ; contextes above/left lvl+dc
    add rax,3468+16+4096+16384+16384+1056+1056 ; BlockDecoded SB128 + bords edge u16 (v51 fusion)
    ; CDEF v50 : copies CurrFrame (memes tailles paddees) + grille idx
    ; (majoree par mi_cols*mi_rows, grille reelle /256)
    mov rcx,[rbp-120]
    lea rcx,[rcx*4+64]
    mov rdx,[rbp-128]
    lea rdx,[rdx*4+64]
    imul rcx,rdx
    lea rcx,[rcx*2]
    add rax,rcx                 ; copie plan Y padde uint16
    mov rcx,[rbp-120]
    lea rcx,[rcx*4+64]
    mov rdx,[rbp-128]
    lea rdx,[rdx*4+64]
    imul rcx,rdx
    lea rcx,[rcx*2]
    lea rax,[rax+rcx*2]         ; copies plans U/V paddes (majorees)
    mov rcx,[rbp-120]
    imul rcx,[rbp-128]
    add rax,rcx                 ; grille cdef_idx (majoration)
    ; LR v51 : copies CdefFrame (memes tailles paddees que les copies
    ; CurrFrame CDEF ci-dessus) + unites (majoration) + DeltaLFs par
    ; MI (4 o/MI) + scratch filtre 128 Kio
    mov rcx,[rbp-120]
    lea rcx,[rcx*4+64]
    mov rdx,[rbp-128]
    lea rdx,[rdx*4+64]
    imul rcx,rdx
    lea rcx,[rcx*2]
    add rax,rcx                 ; copie CdefFrame plan Y padde uint16
    mov rcx,[rbp-120]
    lea rcx,[rcx*4+64]          ; majore 444 (v51 fusion)
    mov rdx,[rbp-128]
    lea rdx,[rdx*4+64]
    imul rcx,rdx
    lea rcx,[rcx*2]
    lea rax,[rax+rcx*2]         ; copies CdefFrame plans U/V uint16
    mov rcx,[rbp-120]
    shr rcx,3
    add rcx,2
    mov rdx,[rbp-128]
    shr rdx,3
    add rdx,2
    imul rcx,rdx
    lea rcx,[rcx*2+rcx]         ; 3 plans
    shl rcx,5                   ; 32 o/unite
    add rax,rcx                 ; tableau unites LR (majoration)
    mov rcx,[rbp-120]
    imul rcx,[rbp-128]
    lea rax,[rax+rcx*4]         ; DeltaLFs 4 octets/MI
    add rax,131072              ; scratch LR (fenetre/A/B/F/interm.)
    ; v55 SCT : tableaux MI palette/is_inter/DV 43 o/MI + cartes
    ; d'indices palette Y/UV 64x64 (8192) + intermediaire IBC
    ; int32 129x128 (66048). Alloue toujours par avif3 (alpha
    ; mono SCT/IBC couvert par le meme workneed).
    mov rcx,[rbp-120]
    imul rcx,[rbp-128]
    imul rcx,43
    add rax,rcx
    add rax,8192+66048+16       ; cartes + intermediaire + align.
    add rax,[rbp-104]           ; plans YUV crops apres workspace tuile
    add rax,192                 ; params deblock 192 o (v50)
    ; v55 grain : workspace templates/LUT/stripes si primaire ou
    ; alpha apply_grain (majore cw=w : couvre alpha mono/444).
    ; 36752 + 2 jeux * 3 plans * 34 lignes * (w+96) * 2 o.
    cmp dword [rbx+AV_APPLY_GRAIN],0
    jne .grainws
    cmp qword [rbp-152],0
    je .nograinws
    lea rcx,[rsp+9216]
    cmp dword [rcx+AV_APPLY_GRAIN],0
    je .nograinws
.grainws:
    mov rcx,[rbp-72]
    add rcx,96
    imul rcx,408
    add rcx,36752
    add rax,rcx
.nograinws:
    add rax,65536               ; marge alignement/arrondis
    mov [rbp-112],rax
    cmp rax,[rbp-48]
    jbe .workok
.growwork:
    mov rdx,[rbp-32]
    mov rax,[rbp-112]
    mov [rdx+INF_WORKNEED],rax
    mov eax,3
    jmp .ret
.workok:
    cmp qword [rbp-40],0
    je .growwork
    ; out BGRA pleine resolution
    mov rax,[rbp-32]
    mov ecx,[rbp-72]
    mov [rax+INF_OUTW],ecx
    mov ecx,[rbp-80]
    mov [rax+INF_OUTH],ecx
    mov rax,[rbp-144]
    shl rax,2
    cmp rax,[rbp-64]
    jbe .pixok
    mov eax,2
    jmp .ret
.pixok:
    cmp qword [rbp-56],0
    je .ret2
    ; budget decodage pre-charge : 40/pixel (+40 si alpha,
    ; +40 si grain primaire/alpha v55) + 4/octet
    mov rdx,[rbp-144]
    imul rdx,40
    cmp qword [rbp-152],0
    je .budgetgrain
    mov rax,[rbp-144]
    imul rax,40
    add rdx,rax
.budgetgrain:
    lea rax,[rsp+1024]
    cmp dword [rax+AV_APPLY_GRAIN],0
    je .budgetgrain2
    mov rax,[rbp-144]
    imul rax,40
    add rdx,rax
.budgetgrain2:
    cmp qword [rbp-152],0
    je .budget1
    lea rax,[rsp+9216]
    cmp dword [rax+AV_APPLY_GRAIN],0
    je .budget1
    mov rax,[rbp-144]
    imul rax,40
    add rdx,rax
.budget1:
    mov rax,[rbp-16]
    lea rdx,[rdx+rax*4]
    mov rcx,[rbp-32]
    call BudgetCharge
    test eax,eax
    jz .budgetfail
    ; params tuile a rsp+128 ; workspace tuile = work, plans crops
    ; places apres le workspace avif3 estime (workneed - yuv - marge
    ; + 4096 de securite, toujours dans workcap verifie)
    mov rax,[rbp-112]
    sub rax,[rbp-104]
    sub rax,65536
    add rax,4096
    cmp rax,81920               ; minimum avif3 : 1408+13048+65536=79992 < 81920
    jae .offok
    mov rax,81920
.offok:
    mov [rbp-144],rax           ; offset plans crops dans work
    lea rdi,[rsp+128]
    lea rax,[rsp+1024]
    mov [rdi],rax               ; info
    mov rax,[rbp-8]
    mov [rdi+8],rax             ; fichier
    mov rax,[rbp-16]
    mov [rdi+16],rax            ; len
    mov rax,[rbp-40]
    mov [rdi+24],rax            ; work
    mov rax,[rbp-144]
    mov [rdi+32],rax            ; work_len = zone tuile seule
    mov rax,[rbp-40]
    add rax,[rbp-144]
    mov [rdi+40],rax            ; out_y uint16
    mov rcx,[rbp-72]
    imul rcx,[rbp-80]
    lea rcx,[rcx*2]
    add rax,rcx
    mov [rdi+48],rax            ; out_u
    mov rcx,[rbp-88]
    imul rcx,[rbp-96]
    lea rcx,[rcx*2]
    add rax,rcx
    mov [rdi+56],rax            ; out_v
    mov qword [rdi+64],0        ; trace desactivee
    mov dword [rdi+72],0
    mov dword [rdi+76],0
    lea rcx,[rsp+128]
    call Av1TileDecode
    test eax,eax
    jz .tileok
    cmp eax,1
    je .tileunsupported
    cmp eax,3
    je .tilework
    ; 2 corrompu (ou code inconnu) : raison=3, jamais de faux pixel
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG0],eax
    mov dword [rdx+INF_DETAIL],72+(3<<8)
    xor eax,eax
    jmp .ret
.tileunsupported:
    mov rdx,[rbp-32]
    mov dword [rdx+INF_DIAG0],1
    mov dword [rdx+INF_DETAIL],72+(2<<8)
    mov eax,4
    jmp .ret
.tilework:
    ; estimation workspace insuffisante (ne devrait pas arriver) :
    ; demander le double, borne par les retries de DecodeViaDecoder
    mov rdx,[rbp-32]
    mov dword [rdx+INF_DIAG0],3
    mov rax,[rbp-112]
    lea rax,[rax*2]
    mov [rdx+INF_WORKNEED],rax
    mov eax,3
    jmp .ret
.tileok:
    ; YUV uint16 -> BGRA (avif2 v51) : params rsp+256
    lea rdi,[rsp+256]
    mov rax,[rbp-40]
    add rax,[rbp-144]
    mov [rdi],rax               ; y
    mov eax,[rbp-72]
    mov [rdi+8],eax             ; ystride = w (echantillons)
    mov [rdi+12],eax            ; w
    mov eax,[rbp-80]
    mov [rdi+16],eax            ; h
    mov rax,[rdi]
    mov rcx,[rbp-72]
    imul rcx,[rbp-80]
    lea rcx,[rcx*2]
    add rax,rcx
    mov [rdi+24],rax            ; u
    mov rcx,[rbp-88]
    imul rcx,[rbp-96]
    lea rcx,[rcx*2]
    add rax,rcx
    mov [rdi+32],rax            ; v
    mov eax,[rbp-88]
    mov [rdi+40],eax            ; cstride = cw (echantillons)
    lea rax,[rsp+1024]
    mov eax,[rax+AV_MC]
    mov [rdi+44],eax            ; matrix (2 -> 601 dans avif2)
    lea rax,[rsp+1024]
    mov eax,[rax+AV_FULL_RANGE]
    mov [rdi+48],eax            ; full_range
    mov rax,[rbp-56]
    mov [rdi+56],rax            ; dst BGRA
    mov eax,[rbp-72]
    shl eax,2
    mov [rdi+64],eax            ; dststride octets
    mov eax,[rbp-136]
    mov [rdi+68],eax            ; mono
    lea rax,[rsp+1024]
    mov eax,[rax+AV_DEPTH]
    mov [rdi+72],eax            ; depth (v51)
    lea rax,[rsp+1024]
    mov eax,[rax+AV_SUBSX]
    cmp qword [rbp-136],0
    je .subxset
    xor eax,eax                 ; mono : subx=0 pour la conversion
.subxset:
    mov [rdi+76],eax            ; subx
    lea rax,[rsp+1024]
    mov eax,[rax+AV_SUBSY]
    cmp qword [rbp-136],0
    je .subyset
    xor eax,eax
.subyset:
    mov [rdi+80],eax            ; suby
    lea rcx,[rsp+256]
    call Av1YuvToBgra16
    test eax,eax
    jz .bgraok
    cmp eax,1
    je .matrixfail
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG0],eax
    mov dword [rdx+INF_DETAIL],72+(3<<8)
    xor eax,eax
    jmp .ret
.bgraok:
    cmp qword [rbp-152],0       ; v51 alpha a composer ?
    je .ok
    lea rdi,[rsp+128]           ; params tuile reutilises (alpha mono)
    lea rax,[rsp+9216]
    mov [rdi],rax               ; info alpha
    mov rax,[rbp-8]
    mov [rdi+8],rax
    mov rax,[rbp-16]
    mov [rdi+16],rax
    mov rax,[rbp-40]
    mov [rdi+24],rax            ; work
    mov rax,[rbp-144]
    mov [rdi+32],rax            ; work_len = zone tuile
    mov rax,[rbp-40]
    add rax,[rbp-144]
    add rax,[rbp-168]           ; apres crops primaires
    mov [rdi+40],rax            ; out_y = plan alpha
    mov qword [rdi+48],0        ; out_u (mono)
    mov qword [rdi+56],0        ; out_v (mono)
    mov qword [rdi+64],0
    mov dword [rdi+72],0
    mov dword [rdi+76],0
    lea rcx,[rsp+128]
    call Av1TileDecode
    test eax,eax
    jz .alphatileok
    cmp eax,1
    je .tileunsupported
    cmp eax,3
    je .tilework
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG0],eax
    mov dword [rdx+INF_DETAIL],72+(3<<8)
    xor eax,eax
    jmp .ret
.alphatileok:
    mov rsi,[rbp-40]
    add rsi,[rbp-144]
    add rsi,[rbp-168]           ; plan alpha
    mov rdi,[rbp-56]            ; BGRA
    mov rcx,[rbp-72]
    imul rcx,[rbp-80]           ; pixels
    xor edx,edx
.alphascatter:
    cmp rdx,rcx
    jae .ok
    movzx eax,word [rsi+rdx*2]  ; alpha uint16, profondeur 8 (v51 fusion)
    mov [rdi+rdx*4+3],al
    inc rdx
    jmp .alphascatter
.ok:
    mov rdx,[rbp-32]
    mov dword [rdx+INF_DETAIL],72
    mov eax,1
    jmp .ret
.parsefail:
    mov rdx,[rbp-32]
    mov [rdx+INF_DIAG0],eax     ; code parse AVIF
    cmp eax,33
    je .parsebudget
    mov dword [rdx+INF_DETAIL],72+(1<<8)
    mov eax,4                   ; placeholder raison=7 (comme v47)
    jmp .ret
.parsebudget:
    mov dword [rdx+INF_DETAIL],33+(1<<8)
    xor eax,eax
    jmp .ret
.unsupported:
    mov rdx,[rbp-32]
    mov dword [rdx+INF_DETAIL],72+(2<<8)
    mov eax,4
    jmp .ret
.matrixfail:
    mov rdx,[rbp-32]
    lea rax,[rsp+1024]
    mov eax,[rax+AV_MC]
    mov [rdx+INF_DIAG0],eax
    mov dword [rdx+INF_DETAIL],72+(4<<8)
    mov eax,4
    jmp .ret
.budgetfail:
    ; BudgetCharge a pose l'octet bas 33, contexte conserve
    xor eax,eax
    jmp .ret
.ret2:
    mov eax,2
    jmp .ret
.ret4:
    mov eax,4
    jmp .ret
.ret0:
    xor eax,eax
.ret:
    pop rsi
    pop rdi
    pop r15
    pop r14
    pop r13
    pop r12
    pop rbx
    leave
    ret


; v32 budget dur par fichier, partage par worker entre cache, lecture,
; EXIF/complet, retries, routes et decodeurs (info+72/+80).
; 300M unites + deadline rdtsc +10^10 (~3 s a 3,3 GHz). Depassement =
; placeholder raison=3 detail=33 journalise, jamais un worker coince.
; MainBudgetInit(rcx=worker) ; MainBudgetCharge(rcx=worker,rdx=unites)
; -> eax 1/0, preserve tout sauf rax ; SetPhase(rcx=entree,edx=phase).
MainBudgetInit:
    and ecx,WORKER_MASK
    lea rax,[threadBudgetUnits]
    mov qword [rax+rcx*8],300000000
    push rcx
    push rdx
    rdtsc
    shl rdx,32
    or rax,rdx
    mov rdx,10000000000
    add rax,rdx
    pop rdx
    pop rcx
    lea rdx,[threadBudgetDeadline]
    mov [rdx+rcx*8],rax
    ret
MainBudgetCharge:
    push rcx
    push rdx
    push r8
    push r9
    and ecx,WORKER_MASK
    lea r8,[threadBudgetUnits]
    mov rax,[r8+rcx*8]
    mov r9,rax
    sub rax,rdx
    mov [r8+rcx*8],rax
    test rax,rax
    js .over
    shr r9,20
    mov rdx,rax
    shr rdx,20
    cmp r9,rdx
    je .ok
    lea r8,[threadBudgetDeadline]
    cmp qword [r8+rcx*8],0
    je .ok
    push rcx
    rdtsc
    shl rdx,32
    or rax,rdx
    pop rcx
    lea r8,[threadBudgetDeadline]
    cmp rax,[r8+rcx*8]
    jae .over
.ok:
    mov eax,1
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret
.over:
    xor eax,eax
    pop r9
    pop r8
    pop rdx
    pop rcx
    ret
SetPhase:
    mov eax,[rcx+340]
    and eax,WORKER_MASK
    lea rcx,[threadPhase]
    mov [rcx+rax*4],edx
    ret

; DecodeThumb(rcx=entree, edx=thread id) -> HBITMAP ou 0
; v18 : cache disque d'abord, sinon decodage natif, puis store cache.
; Instrumentation QPC par phase + voies + histogramme.
DecodeThumb:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rcx+340],edx
%ifdef PROFILE_BUILD
    mov qword [rbp-64],0
    cmp dword [profileEnabled],0
    je .profile_job_off
    call ProfileJobReset
    mov rcx,[rbp-8]
    mov edx,[rbp-16]
.profile_job_off:
%endif
    mov dword [rcx+336],0
    mov dword [rcx+348],0       ; raison echec
    mov dword [rcx+352],0       ; erreur systeme
    mov dword [rcx+356],0       ; srcW si connu
    mov dword [rcx+360],0       ; srcH si connu
    mov dword [rcx+364],0       ; signature 4 octets
    mov dword [rcx+368],0       ; detail v27 (PNG sous-code / AVIF code)
    mov dword [rcx+E_ALPHA],0   ; decoder must opt in
    mov dword [rcx+380],0       ; v40 drapeau pixel nearest
    mov dword [rcx+372],0       ; v32 diag0 decodeur
    mov dword [rcx+376],0       ; v32 diag1 decodeur
    mov ecx,edx
    call MainBudgetInit
    mov rcx,[rbp-8]
    mov edx,1                   ; phase cache-load
    call SetPhase
    ; chemin courant deja publie par ThumbWorker (threadFile +
    ; threadIdx + threadStartTick) avant cet appel, dans cet ordre :
    ; le watchdog ne lit jamais un chemin a moitie copie avec un
    ; index deja valide.
    call NowUs
    mov [rbp-24],rax
    mov rcx,[rbp-8]
    call CacheLoad
    test rax,rax
    jnz .cachegot
    mov rcx,[rbp-8]
    call DCCacheLoad
.cachegot:
    mov [rbp-40],rax
    call NowUs
    mov [rbp-32],rax
    sub rax,[rbp-24]
    lock add [usCache],rax
    cmp qword [rbp-40],0
    je .miss
    mov rcx,[rbp-8]
    mov dword [rcx+336],'C'
    cmp dword [rcx+376],DCCH_TAG
    jne .normalhit
    mov dword [rcx+336],'D'
.normalhit:
    lock inc dword [cntCache]
    mov rax,[rbp-32]
    sub rax,[rbp-24]
    lock add [usRouteCache],rax
    mov rax,[rbp-32]
    sub rax,[rbp-24]
    call HistoAdd
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_hit_done
    mov rcx,[rbp-8]
    mov edx,1
    mov r8,[rbp-32]
    sub r8,[rbp-24]
    xor r9d,r9d
    mov qword [rsp+32],0
    call ProfileCommit
.profile_hit_done:
%endif
    mov rax,[rbp-40]
    leave
    ret
.miss:
    lock inc dword [cacheMiss]
    mov rcx,[rbp-8]
    mov edx,2                   ; phase lecture/decodage
    call SetPhase
    mov rcx,[rbp-8]
    call DecodeNativeAll
    mov [rbp-40],rax
    call NowUs
    mov [rbp-48],rax
    sub rax,[rbp-32]
    lock add [usDecode],rax
    mov rax,[rbp-48]
    sub rax,[rbp-32]
    call HistoAdd
    cmp qword [rbp-40],0
    je .done
    mov rax,[rbp-48]
    sub rax,[rbp-32]
    mov [rbp-56],rax
    ; compteur par voie
    mov rcx,[rbp-8]
    mov eax,[rcx+336]
    cmp eax,'E'
    je .cntE
    cmp eax,'J'
    je .cntJ
    cmp eax,'P'
    je .cntP
    cmp eax,'F'
    je .cntF
    lock inc dword [cntNative]
    mov rax,[rbp-56]
    lock add [usRouteNative],rax
    jmp .store
.cntE:
    lock inc dword [cntExif]
    mov rax,[rbp-56]
    lock add [usRouteExif],rax
    jmp .store
.cntJ:
    lock inc dword [cntJpeg]
    mov rax,[rbp-56]
    lock add [usRouteJpeg],rax
    jmp .store
.cntP:
    lock inc dword [cntPng]
    mov rax,[rbp-56]
    lock add [usRoutePng],rax
    jmp .store
.cntF:
    lock inc dword [cntGif]
    mov rax,[rbp-56]
    lock add [usRouteGif],rax
.store:
    mov rcx,[rbp-8]
    call ThumbJobCurrent
    test eax,eax
    jz .storedone
    mov rcx,[rbp-8]
    mov edx,5                   ; phase cache-store
    call SetPhase
    mov rax,[rbp-8]
    mov eax,[rax+340]
    and eax,WORKER_MASK
    lea rcx,[threadBudgetUnits]
    cmp qword [rcx+rax*8],0
    jl .storedone               ; budget depasse : pas de store
    cmp qword [cacheAsyncThread],0
    je .storedone
    cmp dword [closing],0
    jne .storedone
    mov rcx,[rbp-8]
    cmp dword [rcx+376],DCCH_TAG
    je .dc_capacity
    cmp dword [cacheReady],0
    je .storedone
    cmp dword [cacheStoreDisabled],0
    jne .storedone
    cmp qword [cacheDiskBytes],CACHE_DISK_MAX
    jb .snapshot
    call CacheKey
    mov rcx,rax
    call CacheIndexContains
    test eax,eax
    jz .storedone
    mov rcx,[rbp-8]
    jmp .snapshot
.dc_capacity:
    cmp dword [dcCacheReady],0
    je .storedone
    cmp qword [dcCacheBytes],DC_CACHE_MAX
    jae .storedone
.snapshot:
    call ScratchBuf
    mov rdx,rax
    mov rcx,[rbp-8]
    call CacheAsyncPush
    test eax,eax
    jz .storedone
    mov rcx,[cacheAsyncEvent]
    call SetEvent
.storedone:
    call NowUs
    sub rax,[rbp-48]
    lock add [usStore],rax
%ifdef PROFILE_BUILD
    mov [rbp-64],rax
%endif
.done:
    mov rcx,[rbp-8]
    mov edx,6
    call SetPhase
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_miss_done
    mov rcx,[rbp-8]
    xor edx,edx
    cmp qword [rbp-40],0
    setnz dl
    mov r8,[rbp-32]
    sub r8,[rbp-24]
    mov r9,[rbp-48]
    sub r9,[rbp-32]
    mov rax,[rbp-64]
    mov [rsp+32],rax
    call ProfileCommit
.profile_miss_done:
%endif
    mov rax,[rbp-40]
    leave
    ret

; HistoAdd(rax=microsecondes decode)
HistoAdd:
    push rbp
    mov rbp,rsp
    sub rsp,64
    xor ecx,ecx
    cmp rax,100
    jb .add
    inc ecx
    cmp rax,500
    jb .add
    inc ecx
    cmp rax,1000
    jb .add
    inc ecx
    cmp rax,2500
    jb .add
    inc ecx
    cmp rax,5000
    jb .add
    inc ecx
    cmp rax,10000
    jb .add
    inc ecx
    cmp rax,25000
    jb .add
    inc ecx
.add:
    lea rax,[histo]
    lock inc qword [rax+rcx*8]
    leave
    ret


; WindowBounds -> eax debut, edx fin (exclue) de la fenetre de decodage.
; v21 : dossier <= DECODE_ALL_MAX images = decodage integral (comportement
; v20 preserve, perf inchangee) ; au-dela, visible + prechargement borne
; a WINDOW_MAX entrees au total. Feuille, volatils seulement.
WindowBounds:
    mov eax,[visEnd]
    sub eax,[visStart]
    jns .pagepos
    xor eax,eax
.pagepos:
    cmp eax,64
    jae .pageok
    mov eax,64
.pageok:
    mov r8d,eax                 ; page effective
    cmp dword [queueCount],DECODE_ALL_MAX
    ja .windowed
    xor eax,eax
    mov edx,[queueCount]
    ret
.windowed:
    mov eax,r8d
    add eax,eax                 ; marge = 2 pages
    cmp r8d,WINDOW_MAX
    jae .margin0
    mov ecx,WINDOW_MAX
    sub ecx,r8d
    shr ecx,1                   ; marge max pour fenetre <= WINDOW_MAX
    cmp eax,ecx
    jbe .marginok
    mov eax,ecx
    jmp .marginok
.margin0:
    xor eax,eax
.marginok:
    mov r9d,eax                 ; marge
    mov eax,[visStart]
    sub eax,r9d
    jns .startok
    xor eax,eax
.startok:
    cmp eax,[queueCount]
    jbe .startclamp
    mov eax,[queueCount]
.startclamp:
    mov edx,[visEnd]
    add edx,r9d
    cmp edx,[queueCount]
    jbe .endok
    mov edx,[queueCount]
.endok:
    cmp edx,eax
    jae .done
    mov edx,eax
.done:
    ret

; ClaimQueueIndex -> eax = index or -1 (empty/retry).
; CAS verifies the same even generation and cursor used for WindowBounds.
; The publisher marks the ticket odd before changing bounds; CAS on an
; old ticket can never consume a cursor from the new window.
ClaimQueueIndex:
    push rbp
    mov rbp,rsp
    sub rsp,96
.retry:
    mov rax,[queueTicket]
    bt rax,32
    jc .empty
    mov [rbp-8],rax
    call WindowBounds
    mov [rbp-16],rax
    mov [rbp-24],rdx
    ; Clamp both ends to the same frozen window.
    mov ecx,[visStart]
    cmp rcx,rax
    cmovb rcx,rax
    cmp rcx,rdx
    cmova rcx,rdx
    mov r8d,[visEnd]
    cmp r8,rcx
    cmovb r8,rcx
    cmp r8,rdx
    cmova r8,rdx
    mov r10,rdx
    sub r10,rax
    mov r9d,[rbp-8]
    cmp r9,r10
    jae .empty
    mov r10,r8
    sub r10,rcx               ; visible count
    cmp r9,r10
    jae .preload
    add r9,rcx
    jmp .index
.preload:
    sub r9,r10
    ; Alternate nearest right/left neighbours. If one side is shorter,
    ; exhaust the remainder of the longer side, still nearest first.
    mov r10,rcx
    sub r10,rax              ; left count
    mov r11,rdx
    sub r11,r8               ; right count
    mov rdx,r10
    cmp rdx,r11
    cmova rdx,r11            ; paired count per side
    lea rax,[rdx*2]
    cmp r9,rax
    jae .unpaired
    test r9b,1
    jnz .leftpair
    shr r9,1
    add r9,r8
    jmp .index
.leftpair:
    shr r9,1
    sub rcx,r9
    lea r9,[rcx-1]
    jmp .index
.unpaired:
    sub r9,rax
    add r9,rdx
    cmp r10,r11
    ja .leftrest
    add r9,r8
    jmp .index
.leftrest:
    sub rcx,r9
    lea r9,[rcx-1]
.index:
    mov rax,[rbp-8]
    lea rdx,[rax+1]
    lock cmpxchg [queueTicket],rdx
    jne .retry
    mov edx,[rbp-4]          ; ticket epoch, reject already-replaced claims
    mov eax,r9d
    leave
    ret
.empty:
    mov eax,-1
    leave
    ret

; PublishQueueBounds(ecx=visible start, edx=visible end)
; Single UI writer; scanner resets only after paint/workers quiesce.
PublishQueueBounds:
    mov r8,[queueTicket]
    shr r8,32
    inc r8d
    shl r8,32
    mov rax,r8
    xchg [queueTicket],rax    ; odd; invalidate all previous tickets
    mov [visStart],ecx
    mov [visEnd],edx
    mov eax,[count]
    mov [queueCount],eax ; count and visible bounds covered by odd ticket
    mov rax,0x100000000
    add rax,r8
    xchg [queueTicket],rax    ; even, new cursor zero
    lock inc dword [windowGen]
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_window_off
    sub rsp,40
    call ProfileWindowStart
    add rsp,40
.profile_window_off:
%endif
    jmp WorkerWakeAll          ; tail call, preserve caller stack

%include "resident_wake.inc"
%include "inventory_release87.inc"

; EvictThumbs (thread UI uniquement, jamais concurrent de la peinture) :
; borne le cache RAM vignettes a MAXREADY HBITMAP / CACHE_RAM_MAX octets.
; Evince d'abord hors fenetre de decodage, puis (pression RAM seulement)
; hors visible+1 page. Entree evincee : HBITMAP libere, etat 0, elle
; sera re-decodee (cache disque) quand la fenetre la recouvrira.
; Surte vis-a-vis des workers : seule une entree etat 1 est evincee ;
; un worker ne revendique que etat 0 (cmpxchg) et ne stocke que dans
; une entree etat 3 qu'il detient. La peinture ne touche que le visible,
; toujours protege.
EvictThumbs:
    push rbp
    mov rbp,rsp
    sub rsp,192
    cmp dword [scanQuiesce],0
    jne .return
    lock inc dword [paintActive]
    cmp dword [scanQuiesce],0
    jne .done
    cmp dword [readyCount],MAXREADY
    ja .work
    cmp qword [cacheBytes],CACHE_RAM_MAX
    jbe .done
.work:
    mov qword [rbp-8],0         ; evincees
    call WindowBounds
    mov [rbp-16],rax            ; protege debut (fenetre)
    mov [rbp-24],rdx            ; protege fin
    mov qword [rbp-32],0        ; passe 0 fenetre, 1 visible+page
.pass:
    xor r10d,r10d
.loop:
    cmp r10d,[count]
    jae .passdone
    cmp dword [readyCount],MAXREADY
    ja .check
    cmp qword [cacheBytes],CACHE_RAM_MAX
    jbe .finish
.check:
    mov ecx,r10d
    call ResidentNext
    cmp eax,[count]
    jae .passdone
    mov r10d,eax
    cmp r10,[rbp-16]
    jb .candidate
    cmp r10,[rbp-24]
    jae .candidate
    jmp .next
.candidate:
    mov [rbp-40],r10
    mov rax,r10
    imul rax,ENTRY_SIZE
    mov rcx,[entries]
    add rcx,rax
    mov [rbp-48],rcx
    cmp dword [rcx+E_STATE],1
    jne .next
    cmp qword [rcx+E_THUMB],0
    je .next
    mov eax,[rcx+328]
    imul eax,[rcx+332]
    shl rax,2
    mov [rbp-56],rax
    mov rcx,[rbp-48]
    mov rcx,[rcx+E_THUMB]
    call DeleteObject
    mov rcx,[rbp-48]
    mov qword [rcx+E_THUMB],0
    lock dec dword [readyCount]
    mov rax,[rbp-56]
    lock sub [cacheBytes],rax
    lea rax,[residentBits]
    mov rdx,[rbp-40]
    lock btr [rax],rdx          ; before state0: no clearing a republished bit
    mov dword [rcx+E_STATE],0   ; revendicable apres retrait des compteurs
    inc qword [rbp-8]
    mov r10,[rbp-40]
.next:
    inc r10d
    jmp .loop
.passdone:
    cmp qword [rbp-32],0
    jne .finish
    cmp qword [cacheBytes],CACHE_RAM_MAX
    jbe .finish
    ; passe 2 : proteger seulement visible + 1 page
    mov qword [rbp-32],1
    mov eax,[visEnd]
    sub eax,[visStart]
    jns .p2page
    xor eax,eax
.p2page:
    cmp eax,64
    jae .p2ok
    mov eax,64
.p2ok:
    mov ecx,[visStart]
    sub ecx,eax
    jns .p2start
    xor ecx,ecx
.p2start:
    mov [rbp-16],rcx
    mov ecx,[visEnd]
    add ecx,eax
    cmp ecx,[count]
    jbe .p2end
    mov ecx,[count]
.p2end:
    mov [rbp-24],rcx
    jmp .pass
.finish:
    cmp qword [rbp-8],0
    je .done
    call GetTickCount64
    mov rcx,rax
    sub rcx,[lastEvictLogTick]
    cmp rcx,5000
    jb .done
    mov [lastEvictLogTick],rax
    lea rcx,[szFmtEvict]
    mov rdx,[rbp-8]
    mov r8d,[readyCount]
    mov rax,[cacheBytes]
    shr rax,20
    mov r9,rax
    mov qword [rsp+32],MAXREADY
    call LogFmt4
.done:
    lock dec dword [paintActive]
.return:
    leave
    ret

; ThumbWorker(rcx = id | generation<<8) v21 :
; Workers persistants par generation. Decodage limite a la fenetre
; WindowBounds (visible + prechargement borne ; integral si petit
; dossier), priorite aux visibles puis au prechargement. Fenetre
; epuisee = attente evenement par worker ; scroll/resize rearme la file.
; Timeout borne de secours (et bilan fin de scan), Sleep(5) si creation echoue.
; Sortie uniquement sur changement de generation (nouveau dossier /
; fermeture). v20 decodait les 9315 entrees en phase 2 sans borne :
; c'est le plantage Camera corrige ici.
ThumbWorker:
    push rbp
    mov rbp,rsp
    sub rsp,352
    mov rax,rcx
    and eax,255
    mov [rbp-8],rax             ; id
    mov qword [rbp-224],0       ; idle-start tick
    mov rax,rcx
    shr rax,8
    mov [rbp-72],rax            ; generation
    ; post-v29 : reserve 64 Kio de pile pour le handler d'exception.
    ; Sans ca, un stack overflow (recursion decodeur) ne laisse pas
    ; de pile pour executer ExcHandler : mort sans ligne EXCEPTION.
    mov dword [rbp-208],65536
    lea rcx,[rbp-208]
    call SetThreadStackGuarantee
    call GetCurrentThread
    mov rcx,rax
    mov edx,-1                    ; THREAD_PRIORITY_BELOW_NORMAL, UI prioritaire
    call SetThreadPriority
    lea rcx,[threadIdx]
    mov rdx,[rbp-8]
    mov eax,-1
    xchg [rcx+rdx*4],eax ; xchg memoire = atomique implicite
    call GetCurrentThreadId
    lea rcx,[workerThreadIds]
    mov rdx,[rbp-8]
    mov [rcx+rdx*4],eax
    mov eax,[windowGen]
    mov [rbp-120],rax           ; windowGen vu
    lea rcx,[szFmtWorkerStart]
    mov rdx,[rbp-8]
    mov r8,[rbp-72]
    call LogFmt2
.loop:
    mov eax,[generation]
    cmp rax,[rbp-72]
    jne .fin
    call ClaimQueueIndex
    cmp eax,-1
    je .idle
    cmp edx,[queueTicket+4]
    jne .loop                 ; never start an already superseded window claim
    cmp eax,[count]
    jae .loop
    mov [rbp-16],rax            ; index
    imul rax,ENTRY_SIZE
    mov rcx,[entries]
    add rcx,rax
    mov [rbp-32],rcx
    xor eax,eax
    mov edx,3
    lock cmpxchg [rcx+E_STATE],edx
    jne .loop
    mov qword [rbp-224],0       ; actual claim restarts the grace interval
    lock inc dword [activeDecode]
    ; post-v29 publication fichier en cours : index=-1, copie chemin,
    ; tick de debut, puis index valide en dernier (xchg atomique).
    ; Le watchdog lit index+duree+chemin coherents.
    lea rcx,[threadIdx]
    mov rdx,[rbp-8]
    mov eax,-1
    xchg [rcx+rdx*4],eax ; xchg memoire = atomique implicite
    mov rax,[rbp-8]
    imul rax,260
    lea rcx,[threadFile]
    add rcx,rax
    mov rax,[rbp-32]
    lea rdx,[rax+E_PATH]
    mov r8,260
    call lstrcpynA
    call GetTickCount64
    lea rcx,[threadStartTick]
    mov rdx,[rbp-8]
    mov [rcx+rdx*8],rax
    lea rcx,[threadIdx]
    mov rdx,[rbp-8]
    mov eax,[rbp-16]            ; index
    xchg [rcx+rdx*4],eax ; xchg memoire = atomique implicite
    mov rcx,[rbp-32]
    mov eax,[scanThumbSize]
    mov [rcx+E_JOB_SIZE],eax
    mov eax,[rbp-72]
    mov [rcx+E_JOB_GEN],eax
    call ThumbJobCurrent
    test eax,eax
    jz .stalenobitmap
    mov rcx,[rbp-32]
    mov edx,[rbp-8]
    call DecodeThumb
    mov [rbp-104],rax
    mov rcx,[rbp-32]
    call ThumbJobCurrent
    test eax,eax
    jz .stalejob
    mov rax,[rbp-104]
    mov rcx,[rbp-32]
    mov [rcx+E_THUMB],rax
    test rax,rax
    jz .failed
    cmp dword [rcx+328],0
    jne .dimsok
    cmp dword [rcx+332],0
    jne .dimsok
    mov [rbp-104],rcx
    mov rcx,rax
    mov edx,32
    lea r8,[rbp-192]
    call GetObjectA
    mov rcx,[rbp-104]
    test eax,eax
    jz .dimsok
    mov eax,[rbp-192+4]
    mov [rcx+328],eax
    mov eax,[rbp-192+8]
    mov [rcx+332],eax
.dimsok:
    cmp qword [rbp-16],0
    jne .firstdone
    mov rcx,[rbp-32]
    cmp dword [rcx+328],0
    je .firstdone
    lea rdx,[rcx+E_PATH]
    mov r8d,[rcx+320]
    mov r9d,[rcx+324]
    mov eax,[rcx+328]
    mov [rsp+32],rax
    mov eax,[rcx+332]
    mov [rsp+40],rax
    mov eax,[rcx+336]
    mov [rsp+48],rax
    lea rcx,[szFmtRatio]
    call LogFmt6
.firstdone:
    mov rcx,[rbp-32]
    lock inc dword [doneCount]
    lock inc dword [readyCount]
    mov eax,[rcx+328]
    imul eax,[rcx+332]
    shl rax,2
    lock add [cacheBytes],rax
    lea rax,[residentBits]
    mov rdx,[rbp-16]
    lock bts [rax],rdx          ; before state1: UI never misses a completed resident
    mov dword [rcx+E_STATE],1   ; publication apres compteurs et dernier acces a l'entree
    cmp dword [firstThumbMs],0
    jne .notify
    call GetTickCount64
    sub rax,[decodeStart]
    cmp rax,86400000
    ja .notify
    mov [firstThumbMs],eax
    jmp .notify
.stalejob:
    mov rcx,[rbp-104]
    test rcx,rcx
    jz .stalenobitmap
    call DeleteObject
.stalenobitmap:
    mov rcx,[rbp-32]
    mov dword [rcx+E_STATE],0
    jmp .notify
.failed:
    mov dword [rcx+E_STATE],2
    lock inc dword [failCount]
    lock inc dword [failLogCount]
    ; journalisation par raison, 16 lignes max par raison : avant,
    ; limite globale 8 lignes, le .jpg raison=3 du log v28 (apres
    ; 2 AVIF + 1 WebP + 5 PNG) n'etait jamais journalise.
    mov edx,[rcx+348]           ; raison
    cmp edx,7
    jbe .raisonlogok
    xor edx,edx
.raisonlogok:
    lea rcx,[failLogByReason]
    mov eax,1
    lock xadd [rcx+rdx*4],eax
    cmp eax,16
    jae .notify
    mov rcx,[rbp-32]
    lea rdx,[rcx+E_PATH]
    mov r8d,[rcx+E_ROUTE]
    mov r9,[rcx+E_SIZE]
    mov eax,[rcx+348]
    mov [rsp+32],rax
    mov eax,[rcx+352]
    mov [rsp+40],rax
    mov eax,[rcx+356]
    mov [rsp+48],rax
    mov eax,[rcx+360]
    mov [rsp+56],rax
    mov eax,[rcx+364]
    mov [rsp+64],rax
    mov eax,[rcx+368]
    mov [rsp+72],rax            ; detail decimal
    mov [rsp+80],rax            ; detail hexadecimal
    mov eax,[rcx+372]
    mov [rsp+88],rax            ; v32 diag0
    mov eax,[rcx+376]
    mov [rsp+96],rax            ; v32 diag1
    lea rcx,[szFmtFail]
    call LogFmt12
.notify:
    lea rcx,[threadIdx]
    mov rdx,[rbp-8]
    mov eax,-1
    xchg [rcx+rdx*4],eax ; xchg memoire = atomique implicite
    mov rax,[rbp-8]
    imul rax,260
    lea rcx,[threadFile]
    mov byte [rcx+rax],0
    mov dword [needPaint],1
    lock dec dword [activeDecode]
    mov rax,[rbp-16]
    cmp eax,[visStart]
    jb .batch
    cmp eax,[visEnd]
    jae .batch
    mov rcx,[hwndGrid]
    mov edx,WM_APP_THUMB
    mov r8,[rbp-16]
    inc r8
    xor r9d,r9d
    call PostMessageA
    jmp .loop
.batch:
    mov eax,[doneCount]
    add eax,[failCount]
    and eax,63
    jnz .loop
    mov rcx,[hwndGrid]
    mov edx,WM_APP_THUMB
    xor r8d,r8d
    xor r9d,r9d
    call PostMessageA
    jmp .loop
.idle:
    ; fenetre epuisee : fichier courant efface, perf une fois par
    ; generation au premier drainage complet, puis attente rearme
    lea rcx,[threadIdx]
    mov rdx,[rbp-8]
    mov eax,-1
    xchg [rcx+rdx*4],eax ; xchg memoire = atomique implicite
    mov rax,[rbp-8]
    imul rax,260
    lea rcx,[threadFile]
    mov byte [rcx+rax],0
    cmp dword [activeDecode],0
    jne .wait
    cmp dword [scanAppendActive],0
    jne .wait ; no premature final perf during enumeration
    mov eax,[queueCount]
    cmp eax,[count]
    jne .wait ; final count has not yet been published by UI
    cmp dword [perfLogged],0
    jne .wait
    cmp dword [count],0
    je .wait
    cmp dword [count],DECODE_ALL_MAX
    ja .bigperf
    mov eax,[doneCount]
    add eax,[failCount]
    cmp eax,[count]
    jb .wait
    jmp .perfclaim
.bigperf:
    mov eax,[doneCount]
    add eax,[failCount]
    test eax,eax
    jz .wait
.perfclaim:
    xor eax,eax
    mov edx,1
    lock cmpxchg [perfLogged],edx
    jne .wait
    call GetTickCount64
    sub rax,[decodeStart]
    cmp rax,86400000
    ja .wait
    mov [rbp-152],rax
    test rax,rax
    jnz .nz
    mov qword [rbp-152],1
.nz:
    mov eax,[doneCount]
    imul rax,1000
    xor edx,edx
    div qword [rbp-152]
    mov [rbp-160],rax
    lea rcx,[szFmtPerf]
    mov edx,[doneCount]
    mov r8,[rbp-152]
    mov r9,[rbp-160]
    mov rax,[cacheBytes]
    shr rax,20
    mov [rsp+32],rax
    mov eax,[firstThumbMs]
    mov [rsp+40],rax
    call LogFmt5
    mov eax,[doneCount]
    add eax,[failCount]
    test eax,eax
    jnz .pnz
    mov eax,1
.pnz:
    mov [rbp-168],rax
    mov rax,[usCache]
    xor edx,edx
    div qword [rbp-168]
    mov rdx,rax
    mov r8d,[cacheHits]
    mov r9d,[cacheMiss]
    mov eax,[cacheStores]
    mov [rsp+32],rax
    mov eax,[cacheStoreFails]
    mov [rsp+40],rax
    mov rax,[usDecode]
    xor edx,edx
    div qword [rbp-168]
    mov [rsp+48],rax
    mov rax,[usResize]
    xor edx,edx
    div qword [rbp-168]
    mov [rsp+56],rax
    mov rax,[usStore]
    xor edx,edx
    div qword [rbp-168]
    mov [rsp+64],rax
    mov rax,[usCache]
    xor edx,edx
    div qword [rbp-168]
    mov rdx,rax
    lea rcx,[szFmtPerf2]
    call LogFmt6
    lea rcx,[szDCCachePerf]
    mov edx,[dcCacheHits]
    mov r8d,[dcCacheStores]
    mov r9d,[dcCacheInvalid]
    mov qword [rsp+32],0
    call LogFmt4
    lea rcx,[szFmtCacheAsync]
    mov edx,[cacheAsyncQueued]
    mov r8d,[cacheAsyncDrops]
    mov r9d,[cacheAsyncCompleted]
    mov eax,[cacheAsyncBudgetDrops]
    mov [rsp+32],rax
    call LogFmt4
    lea rcx,[szFmtPerf3]
    mov edx,[cntCache]
    mov r8d,[cntExif]
    mov r9d,[cntJpeg]
    mov eax,[cntPng]
    mov [rsp+32],rax
    mov eax,[cntGif]
    mov [rsp+40],rax
    mov eax,[cntNative]
    mov [rsp+48],rax
    mov eax,[failCount]
    mov [rsp+56],rax
    call LogFmt6
    call LogRoutePerf
    lea rcx,[szFmtPerf4]
    lea rax,[histo]
    mov rdx,[rax]
    mov r8,[rax+8]
    mov r9,[rax+16]
    mov rax,[histo+24]
    mov [rsp+32],rax
    mov rax,[histo+32]
    mov [rsp+40],rax
    mov rax,[histo+40]
    mov [rsp+48],rax
    mov rax,[histo+48]
    mov [rsp+56],rax
    mov rax,[histo+56]
    mov [rsp+64],rax
    call LogFmt6
    mov rax,[paintCount]
    test rax,rax
    jnz .paintnz
    mov rax,1
.paintnz:
    mov [rbp-176],rax
    mov rax,[paintUs]
    xor edx,edx
    div qword [rbp-176]
    mov [rsp+40],rax            ; moy
    mov rax,[paintMaxUs]
    mov [rsp+48],rax            ; max
    mov rdx,[paintCount]
    mov r8,[paintFullCount]
    mov r9,[paintPartialCount]
    mov rax,[paintSuppressed]
    mov [rsp+32],rax
    lea rcx,[szFmtPerf5]
    call LogFmt6
    mov rax,[usCache]
    add rax,[usDecode]
    add rax,[usStore]
    xor edx,edx
    div qword [rbp-168]
    mov rdx,rax
    mov r8d,[workerCount]
    lea rcx,[szFmtTarget]
    call LogFmt2
    call LogPlaceholderBilan    ; v27 bilan placeholders generation
    mov rcx,[hwndGrid]
    mov edx,WM_APP_THUMB
    xor r8d,r8d
    xor r9d,r9d
    call PostMessageA
.wait:
    mov ecx,[rbp-8]
    mov rdx,[rbp-224]
    call MaybeTrimWorkerBuffers
    mov [rbp-224],rax
    mov ecx,[rbp-8]
    call WorkerWait
    mov eax,[generation]
    cmp rax,[rbp-72]
    jne .fin
    jmp .loop                   ; cursor never advances on an empty window
.fin:
    lea rcx,[threadIdx]
    mov rdx,[rbp-8]
    mov eax,-1
    xchg [rcx+rdx*4],eax ; xchg memoire = atomique implicite
    mov rax,[rbp-8]
    imul rax,260
    lea rcx,[threadFile]
    mov byte [rcx+rax],0
    lea rcx,[workerThreadIds]
    mov rdx,[rbp-8]
    mov dword [rcx+rdx*4],0
    lea rcx,[szFmtWorkerEnd]
    mov rdx,[rbp-8]
    mov r8,[rbp-72]
    call LogFmt2
    mov rcx,[hwndGrid]
    mov edx,WM_APP_THUMB
    xor r8d,r8d
    xor r9d,r9d
    call PostMessageA
    lock dec dword [workersActive]
    xor eax,eax
    leave
    ret


; LogPlaceholderBilan v27 : bilan des placeholders de la generation,
; journalise avec les perf (une fois par generation, par le worker qui
; a revendique perfLogged). Agregation par scan des entrees etat=2 :
; aucun cout sur le chemin chaud des workers, aucune course (a ce stade
; activeDecode=0 et, petit dossier, done+fail=count ; gros dossier :
; bilan des placeholders deja tentes dans la fenetre). Raisons 0-7,
; sous-codes raison 3 (detail PNG), top 12 extensions + autres.
; Table locale bornee : 64 extensions distinctes max, au-dela comptees
; en "autres". Aucun tri des fichiers : selection des plus frequentes
; pour l'affichage seulement, l'ordre de la grille est inchange.
LogPlaceholderBilan:
    push rbp
    mov rbp,rsp
    sub rsp,5120
    mov qword [rbp-8],0         ; total
    mov qword [rbp-16],0        ; extensions distinctes (table)
    mov qword [rbp-24],0        ; debordement table
    ; zero compteurs raisons (rbp-176, 8) + detail (rsp+128, 40
    ; sous-codes) + table extensions (rsp+512, 64 slots de 32 o)
    xor ecx,ecx
.zerocnt:
    cmp ecx,8
    jae .zerodetail
    lea rax,[rbp-176]
    mov qword [rax+rcx*8],0
    inc ecx
    jmp .zerocnt
.zerodetail:
    xor ecx,ecx
.zdloop:
    cmp ecx,80
    jae .zerotable
    lea rax,[rsp+128]
    mov qword [rax+rcx*8],0
    inc ecx
    jmp .zdloop
.zerotable:
    xor ecx,ecx
.ztloop:
    cmp ecx,256
    jae .scaninit
    lea rax,[rsp+768]
    mov qword [rax+rcx*8],0
    inc ecx
    jmp .ztloop
.scaninit:
    mov qword [rbp-32],0        ; i
.scanloop:
    mov rax,[rbp-32]
    cmp eax,[count]
    jae .lograisons
    imul rax,ENTRY_SIZE
    mov rcx,[entries]
    add rcx,rax
    mov [rbp-40],rcx            ; entree
    cmp dword [rcx+E_STATE],2
    jne .scannext
    inc qword [rbp-8]
    mov eax,[rcx+348]           ; raison
    cmp eax,7
    jbe .raisonok
    xor eax,eax
.raisonok:
    mov [rbp-80],rax
    lea rcx,[rbp-176]
    inc qword [rcx+rax*8]
    cmp qword [rbp-80],3
    jne .ext
    mov rcx,[rbp-40]
    mov eax,[rcx+368]           ; detail, sous-code = octet bas
    and eax,255
    cmp eax,79
    jbe .detailok
    xor eax,eax
.detailok:
    lea rcx,[rsp+128]
    inc qword [rcx+rax*8]
.ext:
    ; extension : dernier '.' apres dernier '\' dans le chemin
    mov qword [rbp-104],-1      ; lastSlash
    mov qword [rbp-112],-1      ; lastDot
    xor ecx,ecx
.pathscan:
    cmp ecx,259
    jae .pathdone
    mov rax,[rbp-40]
    movzx eax,byte [rax+E_PATH+rcx]
    test eax,eax
    jz .pathdone
    cmp eax,'\'
    jne .notslash
    mov [rbp-104],rcx
.notslash:
    cmp eax,'.'
    jne .notdot
    mov [rbp-112],rcx
.notdot:
    inc ecx
    jmp .pathscan
.pathdone:
    lea rax,[szSansExt]
    mov [rbp-264],rax           ; source extension par defaut
    mov rax,[rbp-112]
    cmp rax,[rbp-104]
    jle .candzero
    mov rcx,[rbp-40]
    lea rcx,[rcx+E_PATH]
    add rcx,rax
    cmp byte [rcx+1],0
    je .candzero
    lea rax,[rcx+1]
    mov [rbp-264],rax
.candzero:
    mov qword [rbp-256],0
    mov qword [rbp-248],0
    xor ecx,ecx
.candcopy:
    cmp ecx,15
    jae .slotsearch
    mov rax,[rbp-264]
    movzx eax,byte [rax+rcx]
    test eax,eax
    jz .slotsearch
    cmp eax,'A'
    jb .candstore
    cmp eax,'Z'
    ja .candstore
    add eax,32                  ; minuscules
.candstore:
    lea rdx,[rbp-256]
    mov [rdx+rcx],al
    inc ecx
    jmp .candcopy
.slotsearch:
    mov qword [rbp-48],0        ; slot idx
.slotloop:
    cmp qword [rbp-48],64
    jae .overflow
    mov rax,[rbp-48]
    shl rax,5                   ; slot 32 o
    lea rcx,[rsp+768]
    add rcx,rax
    mov [rbp-272],rcx           ; slot ptr
    cmp dword [rcx+16],0
    je .slotinsert
    mov rax,[rbp-256]
    cmp rax,[rcx]
    jne .slotnext
    mov rax,[rbp-248]
    cmp rax,[rcx+8]
    jne .slotnext
    inc dword [rcx+16]
    jmp .scannext
.slotnext:
    inc qword [rbp-48]
    jmp .slotloop
.slotinsert:
    mov rcx,[rbp-272]
    mov rax,[rbp-256]
    mov [rcx],rax
    mov rax,[rbp-248]
    mov [rcx+8],rax
    mov dword [rcx+16],1
    mov dword [rcx+24],0
    inc qword [rbp-16]
    jmp .scannext
.overflow:
    inc qword [rbp-24]
.scannext:
    inc qword [rbp-32]
    jmp .scanloop
.lograisons:
    mov rdx,[rbp-8]
    lea rax,[rbp-176]
    mov r8,[rax]
    mov r9,[rax+8]
    mov rcx,[rax+16]
    mov [rsp+32],rcx
    mov rcx,[rax+24]
    mov [rsp+40],rcx
    mov rcx,[rax+32]
    mov [rsp+48],rcx
    mov rcx,[rax+40]
    mov [rsp+56],rcx
    mov rcx,[rax+48]
    mov [rsp+64],rcx
    mov rcx,[rax+56]
    mov [rsp+72],rcx
    lea rcx,[szFmtBilan]
    call LogFmt10
    lea rax,[rbp-176]
    cmp qword [rax+24],0        ; raison 3 > 0 ?
    je .extlog
    mov qword [rbp-280],0       ; plage 0..9 (sous-codes 0-79)
.detailloop:
    cmp qword [rbp-280],10
    jae .extlog
    lea rax,[rsp+128]
    mov rcx,[rbp-280]
    shl rcx,6                   ; 8 compteurs * 8 o par plage
    add rax,rcx
    mov rdx,[rax]
    mov r8,[rax+8]
    mov r9,[rax+16]
    mov rcx,[rax+24]
    mov [rsp+32],rcx
    mov rcx,[rax+32]
    mov [rsp+40],rcx
    mov rcx,[rax+40]
    mov [rsp+48],rcx
    mov rcx,[rax+48]
    mov [rsp+56],rcx
    mov rcx,[rax+56]
    mov [rsp+64],rcx
    lea rax,[szBilanDetailFmts]
    mov rcx,[rbp-280]
    mov rcx,[rax+rcx*8]
    call LogFmt8
    inc qword [rbp-280]
    jmp .detailloop
.extlog:
    cmp qword [rbp-8],0
    je .done
    ; buffer ligne extensions a rsp+3072
    xor ecx,ecx
.headcopy:
    lea rax,[szBilanExtHead]
    movzx eax,byte [rax+rcx]
    test eax,eax
    jz .headdone
    lea rdx,[rsp+3072]
    mov [rdx+rcx],al
    inc ecx
    jmp .headcopy
.headdone:
    mov [rbp-72],rcx            ; buflen
    mov qword [rbp-56],0        ; emises
.emitloop:
    cmp qword [rbp-56],12
    jae .autres
    mov qword [rbp-88],-1       ; meilleur slot
    mov qword [rbp-96],0        ; meilleur compte
    mov qword [rbp-48],0
.bestloop:
    cmp qword [rbp-48],64
    jae .bestdone
    mov rax,[rbp-48]
    shl rax,5
    lea rcx,[rsp+768]
    add rcx,rax
    cmp dword [rcx+24],0
    jne .bestnext
    mov eax,[rcx+16]
    cmp rax,[rbp-96]
    jbe .bestnext
    mov [rbp-96],rax
    mov rax,[rbp-48]
    mov [rbp-88],rax
.bestnext:
    inc qword [rbp-48]
    jmp .bestloop
.bestdone:
    cmp qword [rbp-88],-1
    je .autres
    mov rax,[rbp-88]
    shl rax,5
    lea rcx,[rsp+768]
    add rcx,rax
    mov [rbp-272],rcx
    mov dword [rcx+24],1        ; emis
    inc qword [rbp-56]
    lea rcx,[rsp+3072]
    add rcx,[rbp-72]
    lea rdx,[szFmtBilanExt]
    mov rax,[rbp-272]
    cmp byte [rax],'('
    jne .fmtok
    lea rdx,[szFmtBilanExtSans]
.fmtok:
    mov r8,[rbp-272]            ; extension
    mov rax,[rbp-272]
    mov r9d,[rax+16]            ; compte
    call wsprintfA
    add [rbp-72],rax
    jmp .emitloop
.autres:
    mov rax,[rbp-24]
    mov [rbp-64],rax            ; autres = debordement + non emises
    mov qword [rbp-48],0
.autresloop:
    cmp qword [rbp-48],64
    jae .autresdone
    mov rax,[rbp-48]
    shl rax,5
    lea rcx,[rsp+768]
    add rcx,rax
    cmp dword [rcx+24],0
    jne .autresnext
    mov eax,[rcx+16]
    add [rbp-64],rax
.autresnext:
    inc qword [rbp-48]
    jmp .autresloop
.autresdone:
    cmp qword [rbp-64],0
    je .distinct
    lea rcx,[rsp+3072]
    add rcx,[rbp-72]
    lea rdx,[szFmtBilanAutres]
    mov r8,[rbp-64]
    call wsprintfA
    add [rbp-72],rax
.distinct:
    lea rcx,[rsp+3072]
    add rcx,[rbp-72]
    lea rdx,[szFmtBilanDistinct]
    mov r8,[rbp-16]             ; distinctes dans la table (>= si debordement)
    call wsprintfA
    lea rcx,[rsp+3072]
    call LogLine
.done:
    leave
    ret

; LogRoutePerf : us/vignette et vignettes/s par voie (4 threads)
LogRoutePerf:
    push rbp
    mov rbp,rsp
    sub rsp,256
    ; moyennes a rbp-64.. , debits a rbp-128..
    lea rsi,[cntCache]
    lea rdi,[usRouteCache]
    xor r10d,r10d
.loop:
    cmp r10d,6
    jae .log
    mov eax,[rsi+r10*4]
    mov [rbp-160],rax
    mov rax,[rdi+r10*8]
    mov [rbp-168],rax
    cmp qword [rbp-160],0
    je .zeroavg
    xor edx,edx
    div qword [rbp-160]
    jmp .avgok
.zeroavg:
    xor eax,eax
.avgok:
    lea rcx,[rbp-64]
    mov [rcx+r10*8],rax
    cmp qword [rbp-168],0
    je .zerorate
    mov rax,[rbp-160]
    mov ecx,[workerCount]
    imul rcx,1000000
    imul rax,rcx
    xor edx,edx
    div qword [rbp-168]
    jmp .rateok
.zerorate:
    xor eax,eax
.rateok:
    lea rcx,[rbp-128]
    mov [rcx+r10*8],rax
    inc r10d
    jmp .loop
.log:
    lea rcx,[szFmtPerfRoute]
    mov rdx,[rbp-64]
    mov r8,[rbp-56]
    mov r9,[rbp-48]
    mov rax,[rbp-40]
    mov [rsp+32],rax
    mov rax,[rbp-32]
    mov [rsp+40],rax
    mov rax,[rbp-24]
    mov [rsp+48],rax
    call LogFmt6
    lea rcx,[szFmtPerfRate]
    mov rdx,[rbp-128]
    mov r8,[rbp-120]
    mov r9,[rbp-112]
    mov rax,[rbp-104]
    mov [rsp+32],rax
    mov rax,[rbp-96]
    mov [rsp+40],rax
    mov rax,[rbp-88]
    mov [rsp+48],rax
    call LogFmt6
    leave
    ret


; LogPartialPerf(rcx=motif) post-v29 : perf + bilan placeholders
; PARTIELS quand une generation est interrompue avant le drainage
; complet (changement de dossier, fermeture, blocage watchdog).
; Revendique perfLogged par cmpxchg : une seule emission par
; generation, normale OU partielle, jamais les deux, jamais zero si
; au moins une vignette a ete tentee. Appele depuis UI (StartScan,
; fermeture) ou watchdog pendant que des workers decodent encore :
; LogPlaceholderBilan ne fait que lire les entrees (boucles bornees,
; chemins immuables pendant la generation, raison posee avant
; etat=2), lecture coherente au pire a une entree pres.
LogPartialPerf:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx             ; motif
    cmp dword [count],0
    je .done
    mov eax,[doneCount]
    add eax,[failCount]
    test eax,eax
    jz .done
    mov [rbp-32],rax
    xor eax,eax
    mov edx,1
    lock cmpxchg [perfLogged],edx
    jne .done                   ; perf normal ou partiel deja emis
    call GetTickCount64
    sub rax,[decodeStart]
    cmp rax,86400000
    jbe .elapsedok
    mov rax,1
.elapsedok:
    test rax,rax
    jnz .elapsednz
    mov rax,1
.elapsednz:
    mov [rbp-16],rax
    mov eax,[doneCount]
    imul rax,1000
    xor edx,edx
    div qword [rbp-16]
    mov [rbp-24],rax
    lea rcx,[szFmtPerfPartial]
    mov rdx,[rbp-8]
    mov r8d,[doneCount]
    mov r9d,[failCount]
    mov eax,[count]
    mov [rsp+32],rax
    mov rax,[rbp-16]
    mov [rsp+40],rax
    mov rax,[rbp-24]
    mov [rsp+48],rax
    call LogFmt6
    lea rcx,[szFmtPerf3]
    mov edx,[cntCache]
    mov r8d,[cntExif]
    mov r9d,[cntJpeg]
    mov eax,[cntPng]
    mov [rsp+32],rax
    mov eax,[cntGif]
    mov [rsp+40],rax
    mov eax,[cntNative]
    mov [rsp+48],rax
    mov eax,[failCount]
    mov [rsp+56],rax
    call LogFmt6
    call LogRoutePerf
    call LogPlaceholderBilan
.done:
    leave
    ret

; PostBlockedStatus : demande a l'UI de rafraichir le statut (et le
; voyant au prochain timer 500 ms). Jamais SetWindowText depuis le
; watchdog : il enverrait WM_SETTEXT et se bloquerait sur une UI gelee,
; exactement le cas que le watchdog doit survivre.
PostBlockedStatus:
    push rbp
    mov rbp,rsp
    sub rsp,64
    cmp qword [hwndMain],0
    je .done
    cmp dword [closing],0
    jne .done
    mov rcx,[hwndMain]
    mov edx,WM_APP_BLOCKED
    xor r8d,r8d
    xor r9d,r9d
    call PostMessageA
.done:
    leave
    ret

; WatchdogThread post-v29 : thread dedie, remplace le watchdog du
; timer UI (mort v29 : heartbeat 5 s dans le timer UI seulement,
; donc silence si mort avant 5 s ou si l'UI est gelee - les deux
; indiscernables dans le log). Ici : reveil 500 ms, ligne "en cours"
; (index + duree par worker) toutes les 500 ms pendant les 10
; premieres secondes de generation puis toutes les 5 s, heartbeat
; 5 s conserve hors blocage, blocage global 10 s sans progres ET
; blocage par worker 10 s sur le meme fichier (les autres peuvent
; progresser), chemins journalises au blocage, bilan partiel emis
; une fois. Aucune ligne quand aucun decodage actif.
; Post-v30 : declaration BLOQUE une fois par episode puis rappel
; 60 s, "en cours" 60 s et heartbeat supprime pendant le blocage,
; statut BLOQUE via PostBlockedStatus, arret propre sur closing
; avant toute emission (aucune ligne apres la fermeture).
; Snapshot : idx[w] en [rbp-64+w*8] (-64,-56,-48,-40), duree[w] en
; [rbp-96+w*8] (-96,-88,-80,-72). Tout acces ci-dessous utilise ces
; offsets reels, y compris l'appel LogFmt12 (bug post-v30 : lecture
; descendante -72/-80/-88 et durees hors tableau).
WatchdogThread:
    push rbp
    mov rbp,rsp
    sub rsp,640                 ; args pile rsp+32..96 sous les locaux
    mov dword [rbp-208],65536
    lea rcx,[rbp-208]
    call SetThreadStackGuarantee
.loop:
    mov ecx,500
    call Sleep
    cmp dword [closing],0
    jne .exit
    call GetTickCount64
    mov [rbp-8],rax             ; now
    mov eax,[doneCount]
    add eax,[failCount]
    mov [rbp-16],rax            ; progres
    cmp eax,[lastProgressVal]
    je .progresssame
    mov [lastProgressVal],eax
    mov rax,[rbp-8]
    mov [lastProgressTick],rax
    cmp dword [blockedGen],0
    je .progresssame
    ; progres reel : l'episode de blocage est termine, le voyant et
    ; le statut se levent, un futur blocage pourra etre redeclare.
    mov dword [blockedGen],0
    mov dword [blockedReports],0
    call PostBlockedStatus
.progresssame:
    cmp dword [closing],0
    jne .exit
    cmp dword [workersActive],0
    je .inactive
    cmp dword [activeDecode],0
    jne .active
.inactive:
    cmp dword [blockedGen],0
    je .loop
    mov dword [blockedGen],0
    mov dword [blockedReports],0
    call PostBlockedStatus
    jmp .loop
.active:
    cmp qword [lastProgressTick],0
    jne .snapshot
    mov rax,[rbp-8]
    mov [lastProgressTick],rax
.snapshot:
    xor r10d,r10d
.snaploop:
    cmp r10d,WORKER_LIMIT
    jae .current
    lea rcx,[threadIdx]
    mov eax,[rcx+r10*4]
    movsxd rax,eax
    lea rcx,[rbp-320]
    mov [rcx+r10*8],rax         ; idx[w] : -64,-56,-48,-40
    cmp rax,0
    jl .snapzero
    lea rcx,[threadStartTick]
    mov rax,[rcx+r10*8]
    test rax,rax
    jz .snapzero                ; tick absent : duree 0, pas un tick brut
    cmp rax,[rbp-8]
    ja .snapzero                ; tick futur (course) : duree 0
    mov rax,[rbp-8]
    lea rcx,[threadStartTick]
    sub rax,[rcx+r10*8]
    cmp rax,999999999
    jbe .snapstore
    mov rax,999999999
    jmp .snapstore
.snapzero:
    xor eax,eax
.snapstore:
    lea rcx,[rbp-416]
    mov [rcx+r10*8],rax         ; duree[w] : -96,-88,-80,-72
    inc r10d
    jmp .snaploop
.current:
    cmp dword [blockedGen],0
    jne .intervalblocked
    cmp qword [decodeStart],0
    je .interval5s
    mov rax,[rbp-8]
    sub rax,[decodeStart]
    cmp rax,10000
    jae .interval5s
    mov qword [rbp-128],500
    jmp .intervalok
.intervalblocked:
    mov qword [rbp-128],BLOCKED_REMINDER_MS
    jmp .intervalok
.interval5s:
    mov qword [rbp-128],5000
.intervalok:
    mov rax,[rbp-8]
    sub rax,[lastCurrentTick]
    cmp rax,[rbp-128]
    jb .blockedcheck
    cmp dword [closing],0
    jne .exit
    mov rax,[rbp-8]
    mov [lastCurrentTick],rax
    lea rcx,[szFmtCurrent]
    mov edx,[scanGen]           ; generation des workers, pas la demandee
    mov r8d,[doneCount]
    mov r9d,[failCount]
    mov eax,[activeDecode]
    mov [rsp+32],rax
    mov rax,[rbp-320]            ; w0 index
    mov [rsp+40],rax
    mov rax,[rbp-416]            ; w0 duree
    mov [rsp+48],rax
    mov rax,[rbp-312]            ; w1 index (pas -72 : duree w3)
    mov [rsp+56],rax
    mov rax,[rbp-408]            ; w1 duree (pas -104 : hors tableau)
    mov [rsp+64],rax
    mov rax,[rbp-304]            ; w2 index (pas -80 : duree w2)
    mov [rsp+72],rax
    mov rax,[rbp-400]            ; w2 duree (pas -112 : hors tableau)
    mov [rsp+80],rax
    mov rax,[rbp-296]            ; w3 index (pas -88 : duree w1)
    mov [rsp+88],rax
    mov rax,[rbp-392]            ; w3 duree (pas -120 : hors tableau)
    mov [rsp+96],rax
    call LogFmt12
    ; v32 nom + phase par worker actif (gen24 : indices/durees seuls
    ; ne disaient ni quel fichier ni quelle phase coincait)
    mov qword [rbp-168],0
.currentfileloop:
    cmp qword [rbp-168],WORKER_LIMIT
    jae .blockedcheck
    mov rax,[rbp-168]
    lea rcx,[rbp-320]
    mov rax,[rcx+rax*8]
    cmp rax,0
    jl .currentfilenext
    lea rcx,[threadPhase]
    mov rax,[rbp-168]
    mov eax,[rcx+rax*4]
    cmp eax,6
    jbe .phaseok
    xor eax,eax
.phaseok:
    lea rcx,[szPhaseTable]
    mov r8,[rcx+rax*8]
    mov rax,[rbp-168]
    imul rax,260
    lea rcx,[threadFile]
    add rax,rcx
    mov r9,rax
    mov rdx,[rbp-168]
    lea rcx,[szFmtCurrentFile]
    mov qword [rsp+32],0
    call LogFmt4
.currentfilenext:
    inc qword [rbp-168]
    jmp .currentfileloop
.blockedcheck:
    cmp qword [lastProgressTick],0
    je .perworker
    mov rax,[rbp-8]
    sub rax,[lastProgressTick]
    cmp rax,BLOCKED_AFTER_MS
    jb .perworker
    mov [rbp-152],rax           ; aucun progres depuis (ms)
    cmp dword [closing],0
    jne .exit
    cmp dword [blockedGen],0
    jne .remindercheck
    ; declaration unique de l'episode : generation marquee bloquee
    ; (voyant rouge fixe + statut BLOQUE), bilan partiel une fois.
    mov eax,[scanGen]           ; generation des workers coinces
    test eax,eax
    jnz .genok
    mov eax,[generation]
    test eax,eax
    jnz .genok
    mov eax,1                   ; sentinelle si generation encore 0
.genok:
    mov [blockedGen],eax
    mov dword [blockedReports],1
    mov rax,[rbp-8]
    mov [lastBlockedTick],rax
    mov qword [rbp-160],1       ; 1 = declaration (bilan), 0 = rappel
    lea rcx,[szFmtWatchBlocked]
    mov edx,[blockedGen]
    mov r8,[rbp-152]
    mov r9d,[activeDecode]
    mov qword [rsp+32],0
    call LogFmt4
    jmp .threadlines
.remindercheck:
    mov rax,[rbp-8]
    sub rax,[lastBlockedTick]
    cmp rax,BLOCKED_REMINDER_MS
    jb .heartbeat
    inc dword [blockedReports]
    mov rax,[rbp-8]
    mov [lastBlockedTick],rax
    mov qword [rbp-160],0       ; rappel : aucun bilan reemis
    lea rcx,[szFmtWatchBlockedReminder]
    mov edx,[blockedReports]
    mov r8d,[blockedGen]
    mov r9,[rbp-152]
    mov eax,[activeDecode]
    mov [rsp+32],rax
    call LogFmt4
.threadlines:
    mov qword [rbp-24],0
.threadloop:
    cmp qword [rbp-24],WORKER_LIMIT
    jae .threaddone
    mov rax,[rbp-24]
    lea rcx,[rbp-320]
    mov rax,[rcx+rax*8]         ; idx[w]
    cmp rax,0
    jl .threadnext
    mov [rbp-136],rax
    mov rax,[rbp-24]
    lea rcx,[rbp-416]
    mov rax,[rcx+rax*8]         ; duree[w]
    mov [rbp-144],rax
    ; marquer signale : le controle par worker ne redoublera pas la
    ; meme ligne dans le meme cycle (double du log post-v30).
    lea rcx,[threadBlockedIdx]
    mov rax,[rbp-24]
    mov edx,[rbp-136]
    mov [rcx+rax*4],edx
    mov rax,[rbp-24]
    imul rax,260
    lea rcx,[threadFile]
    add rax,rcx
    mov [rsp+40],rax
    lea rcx,[threadPhase]
    mov rax,[rbp-24]
    mov eax,[rcx+rax*4]
    cmp eax,6
    jbe .phaseok1
    xor eax,eax
.phaseok1:
    lea rcx,[szPhaseTable]
    mov rax,[rcx+rax*8]
    mov [rsp+32],rax
    lea rcx,[szFmtWatchThread]
    mov rdx,[rbp-24]
    mov r8,[rbp-136]
    mov r9,[rbp-144]
    call LogFmt5
.threadnext:
    inc qword [rbp-24]
    jmp .threadloop
.threaddone:
    cmp qword [rbp-160],0
    je .statusrefresh
    lea rcx,[szMotifWatch]
    call LogPartialPerf         ; revendication perfLogged : une fois
.statusrefresh:
    call PostBlockedStatus
    jmp .heartbeat
.perworker:
    ; un worker coinces >= 10 s pendant que les autres progressent :
    ; ligne une fois par fichier, bilan partiel revendique une fois,
    ; mais pas de declaration globale (le voyant clignote encore sur
    ; le progres reel des autres).
    mov qword [rbp-24],0        ; w
.perworkerloop:
    cmp qword [rbp-24],WORKER_LIMIT
    jae .heartbeat
    mov rax,[rbp-24]
    lea rcx,[rbp-320]
    mov rax,[rcx+rax*8]         ; idx[w]
    cmp rax,0
    jl .perworkernext
    mov [rbp-136],rax
    mov rax,[rbp-24]
    lea rcx,[rbp-416]
    mov rax,[rcx+rax*8]         ; duree[w]
    cmp rax,BLOCKED_AFTER_MS
    jb .perworkernext
    mov [rbp-144],rax
    lea rcx,[threadBlockedIdx]
    mov rax,[rbp-24]
    mov eax,[rcx+rax*4]
    cmp rax,[rbp-136]
    je .perworkernext           ; deja signale pour ce fichier
    lea rcx,[threadBlockedIdx]
    mov rax,[rbp-24]
    mov edx,[rbp-136]
    mov [rcx+rax*4],edx
    cmp dword [closing],0
    jne .exit
    mov rax,[rbp-24]
    imul rax,260
    lea rcx,[threadFile]
    add rax,rcx
    mov [rsp+40],rax
    lea rcx,[threadPhase]
    mov rax,[rbp-24]
    mov eax,[rcx+rax*4]
    cmp eax,6
    jbe .phaseok2
    xor eax,eax
.phaseok2:
    lea rcx,[szPhaseTable]
    mov rax,[rcx+rax*8]
    mov [rsp+32],rax
    lea rcx,[szFmtWatchThread]
    mov rdx,[rbp-24]
    mov r8,[rbp-136]
    mov r9,[rbp-144]
    call LogFmt5
    lea rcx,[szMotifWatch]
    call LogPartialPerf
.perworkernext:
    inc qword [rbp-24]
    jmp .perworkerloop
.heartbeat:
    cmp dword [blockedGen],0
    je .heartbeatdue
    ; pendant un blocage declare : pas de heartbeat 5 s, le rappel
    ; BLOQUE et la ligne "en cours" toutes les 60 s suffisent.
    mov rax,[rbp-8]
    mov [lastWatchdogTick],rax
    jmp .loop
.heartbeatdue:
    mov rax,[rbp-8]
    sub rax,[lastWatchdogTick]
    cmp rax,5000
    jb .loop
    cmp dword [closing],0
    jne .exit
    mov rax,[rbp-8]
    mov [lastWatchdogTick],rax
    lea rcx,[szFmtWatch]
    mov edx,[scanGen]
    mov r8d,[count]
    mov r9d,[doneCount]
    mov eax,[failCount]
    mov [rsp+32],rax
    mov eax,[readyCount]
    mov [rsp+40],rax
    mov eax,[activeDecode]
    mov [rsp+48],rax
    mov eax,[visStart]
    mov [rsp+56],rax
    mov eax,[visEnd]
    mov [rsp+64],rax
    call LogFmt8
    jmp .loop
.exit:
    mov dword [watchdogDone],1
    xor eax,eax
    leave
    ret

%include "thumb_zoom.inc"

; ScanThread(rcx=generation demandee) v20 : serialisation stricte.
; Cause du crash v19 : StartScan lancait un ScanThread par changement de
; dossier sans attendre ni l'ancien scan ni les workers. Deux scans
; concurrents liberaient les memes HBITMAP (double DeleteObject),
; remettaient count a zero et reecrivaient entries pendant que les
; workers de l'ancienne generation decodaient encore dedans (le test de
; generation n'avait lieu qu'en tete de boucle) puis y stockaient leur
; resultat ; deux generations partageaient en outre scratch/threadFile/
; buffers du meme tid 0..3. La peinture lisait aussi entries pendant la
; liberation.
; Correctif v20, sans aucun nouvel import (atomiques x86 + Sleep) :
;  - scanLock : un seul ScanThread touche entries a la fois, les demandes
;    perimees (generation != generation courante) sortent sans rien toucher ;
;  - snapshot du dossier demande sous reqLock (curDir peut changer) ;
;  - scanQuiesce + attente paintActive==0 et workersActive==0 avant de
;    liberer/reutiliser la moindre entree : aucun worker, aucune peinture
;    ne touche une entree liberee ou reutilisee ;
;  - workersActive incremente avant CreateThread, decremente en sortie
;    de ThumbWorker ; abandon rapide du scan si generation perimee.
ScanThread:
    push rbp
    mov rbp,rsp
    sub rsp,576
    mov [rbp-40],rcx
%ifdef PROFILE_BUILD
    mov qword [rbp-480],0
    cmp dword [profileEnabled],0
    je .profile_scan_begin_off
    call NowUs
    mov [rbp-480],rax
.profile_scan_begin_off:
%endif
    mov dword [rbp-472],65536
    lea rcx,[rbp-472]
    call SetThreadStackGuarantee
    call GetCurrentThreadId
    mov [scanThreadId],eax
.scanacq:
    xor eax,eax
    mov edx,1
    lock cmpxchg [scanLock],edx
    je .scangot
    mov ecx,1
    call Sleep
    jmp .scanacq
.scangot:
    ; snapshot demande sous reqLock
.reqacq:
    xor eax,eax
    mov edx,1
    lock cmpxchg [reqLock],edx
    je .reqgot
    pause
    jmp .reqacq
.reqgot:
    mov eax,[generation]
    cmp rax,[rbp-40]
    jne .stale
    lea r10,[scanReqDir]
    lea r11,[rbp-400]
    xor ecx,ecx
.copyreq:
    movzx eax,byte [r10+rcx]
    mov [r11+rcx],al
    inc rcx
    cmp rcx,260
    jb .copyreq
    mov eax,[scanReqSize]
    mov [rbp-56],eax
    mov eax,[scanReqReuse]
    mov [rbp-60],eax
    mov eax,[scanReqRecursive]
    mov [rbp-80],eax
    mov eax,[scanReqAnchorIndex]
    mov [rbp-68],eax
    mov eax,[scanReqAnchorOffset]
    mov [rbp-72],eax
    mov eax,[scanReqAnchorOldH]
    mov [rbp-76],eax
    mov dword [reqLock],0
    ; quiescence : plus de peinture, plus de worker, avant tout contact
    cmp dword [workersActive],0
    jne .logquiesce
    cmp dword [paintActive],0
    je .noquiescelog
.logquiesce:
    lea rcx,[szFmtQuiesce]
    mov edx,[workersActive]
    mov r8d,[paintActive]
    call LogFmt2
.noquiescelog:
    mov eax,1
    lock xchg [scanQuiesce],eax
.waitquiet:
    cmp dword [closing],0
    jne .stalequiet             ; fermeture : ne pas attendre des workers bloques
    cmp dword [paintActive],0
    jne .waitmore
    cmp dword [workersActive],0
    je .quiet
.waitmore:
    mov ecx,1
    call Sleep
    jmp .waitquiet
.quiet:
    mov eax,[generation]
    cmp rax,[rbp-40]
    jne .stalequiet
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_scan_off
    call NowUs
    mov [rbp-488],rax
    call ProfileLog
    call ProfileReset
.profile_scan_off:
%endif
    call GetTickCount64
    mov [rbp-32],rax
    mov [scanStart],rax
    mov dword [rbp-64],0        ; default: real scan
    mov eax,[rbp-80]
    cmp eax,[scanActiveRecursive]
    jne .fullscan
    mov ecx,[rbp-60]
    mov edx,[scanInventoryReady]
    lea r8,[scanActiveDir]
    lea r9,[rbp-400]
    call ThumbZoomCanReuse
    test eax,eax
    jz .fullscan
    mov dword [rbp-64],1        ; stable complete inventory, same directory
    lea rcx,[szFmtZoomReuse]
    mov edx,[count]
    mov r8d,[rbp-40]
    call LogFmt2
    jmp .freeall
.fullscan:
    mov dword [scanInventoryReady],0
    lea rcx,[szFmtScan]
    lea rdx,[rbp-400]
    xor r8d,r8d
    call LogFmt2
.freeall:
    cmp dword [rbp-64],1
    je .retain_inventory87
    call InventoryRelease87
    jmp .freedone
.retain_inventory87:
    ; liberer les vignettes du dossier precedent (cache RAM borne)
    xor r10d,r10d
.freeold:
    cmp r10d,[count]
    jae .freedone
    mov [rbp-48],r10
    mov rax,r10
    imul rax,ENTRY_SIZE
    mov rcx,[entries]
    mov rcx,[rcx+rax+E_THUMB]
    test rcx,rcx
    jz .freenext
    call DeleteObject
.freenext:
    mov rax,[rbp-48]
    imul rax,ENTRY_SIZE
    mov rcx,[entries]
    add rcx,rax
    call ThumbZoomResetEntry
    mov r10,[rbp-48]
    inc r10d
    jmp .freeold
.freedone:
    cmp dword [rbp-64],1
    je .keepcount
    mov dword [count],0
.keepcount:
    mov dword [doneCount],0
    mov dword [failCount],0
    mov dword [failLogCount],0
    xor ecx,ecx
.rstfaillog:
    cmp ecx,8
    jae .rstfaillogdone
    lea rax,[failLogByReason]
    mov dword [rax+rcx*4],0
    inc ecx
    jmp .rstfaillog
.rstfaillogdone:
    call ResidentReset         ; scanner has quiesced workers and UI
    mov dword [readyCount],0
    mov dword [activeDecode],0
    mov dword [perfLogged],0
    mov dword [svgClaimLog],0
    xor ecx,ecx
.rstthreadidx:
    cmp ecx,WORKER_LIMIT
    jae .rstthreadidxdone
    lea rax,[threadIdx]
    mov dword [rax+rcx*4],-1
    lea rax,[threadBlockedIdx]
    mov dword [rax+rcx*4],-1
    lea rax,[threadStartTick]
    mov qword [rax+rcx*8],0     ; aucun tick perime pour la nouvelle generation
    inc ecx
    jmp .rstthreadidx
.rstthreadidxdone:
    ; quiescence atteinte : l'ancien blocage est reellement termine,
    ; seulement ici on leve l'etat bloque (pas au changement de
    ; dossier, ou les anciens workers coinces doivent rester rouges).
    mov dword [blockedGen],0
    mov dword [blockedReports],0
    mov qword [lastBlockedTick],0
    cmp dword [rbp-64],1
    je .keepscanstats
    mov dword [droppedCount],0
    mov dword [longPathCount],0
    mov dword [inventoryAllocFailed],0
    mov dword [scanUnicodeCount],0
    mov dword [scanReparseCount],0
    mov dword [scanDirErrorCount],0
    mov dword [scanProbeSkip84],0
    mov dword [scanProbeUnknown84],0
    mov dword [scanDepthCount],0
.keepscanstats:
    mov qword [queueTicket],0
    mov dword [queueCount],0
    mov dword [visStart],0
    mov dword [visEnd],0
    mov dword [needPaint],0
    mov dword [paintForce],0
    mov dword [visTerminalPainted],-1
    mov dword [paintedVisStart],-1
    mov dword [paintedVisEnd],-1
    mov dword [dirtyValid],0
    mov dword [paintVisReady],0
    mov dword [paintVisTotal],0
    lock inc dword [windowGen]
    ; v23 : watchdog reinitialise a chaque generation. Sans ca, le
    ; tick de progression de l'ancien dossier survivait au reset des
    ; compteurs et declenchait un faux BLOQUE (log v22 downloads :
    ; 527 decodees en 1484 ms, aucun worker reellement gele).
    mov dword [lastProgressVal],0
    call GetTickCount64
    mov [lastProgressTick],rax
    mov [lastWatchdogTick],rax
    mov [lastCurrentTick],rax
    mov dword [firstThumbMs],0
    mov qword [cacheBytes],0
    lea rdi,[statsStart]
    lea rcx,[statsEnd]
    sub rcx,rdi
    shr rcx,3
    vpxor ymm0,ymm0,ymm0
.statsclr:
    cmp rcx,4
    jb .statstail
    vmovdqu [rdi],ymm0
    add rdi,32
    sub rcx,4
    jmp .statsclr
.statstail:
    test rcx,rcx
    jz .statsdone
    mov qword [rdi],0
    add rdi,8
    dec rcx
    jmp .statstail
.statsdone:
    vzeroupper
    cmp dword [rbp-64],1
    je .keepviewport
    mov dword [scrollY],0
    mov dword [selIndex],-1
    mov dword [seenCount],0
    mov dword [dirCount],0
    mov byte [firstName],0
.keepviewport:
%ifdef PROFILE_BUILD
    cmp qword [rbp-480],0
    je .profile_reset_done_off
    call NowUs
    mov [rbp-496],rax
.profile_reset_done_off:
%endif
    mov eax,[rbp-40]
    mov [scanGen],eax
    mov eax,[rbp-56]
    mov [scanThumbSize],eax
    cmp dword [rbp-64],1
    je .orddone
    ; Append-only publication: previous generation is quiescent/reset.
    ; Workers and paint can now consume only fully published entries.
    mov dword [scanAppendActive],1
    mov rcx,[rbp-40]
    call SpawnInventoryWorkers
    mov dword [scanQuiesce],0
    lea rcx,[rbp-400]
    mov edx,[rbp-80]
    xor r8d,r8d
    call ScanDir
%ifidn __OUTPUT_FORMAT__,win64
    mov rcx,[s85Work]
    test rcx,rcx
    jz .s85closed
    call CloseThreadpoolWork
    mov qword [s85Work],0
.s85closed:
%endif
    mov dword [scanAppendActive],0
    ; entry index is the enumeration order (old order[] was identity and unused).
.orddone:
    mov eax,[generation]
    cmp rax,[rbp-40]
    jne .stalequiet
    cmp dword [rbp-64],1
    je .inventorydone
    lea rcx,[scanActiveDir]
    lea rdx,[rbp-400]
    mov r8,260
    call lstrcpynA
    mov eax,[rbp-80]
    mov [scanActiveRecursive],eax
    cmp dword [inventoryAllocFailed],0
    jne .incompletealloc
    mov dword [scanInventoryReady],1
.incompletealloc:
    ; A newer explicit refresh must not be erased by this scan finishing.
.clearrefreshlock:
    xor eax,eax
    mov edx,1
    lock cmpxchg [reqLock],edx
    je .clearrefreshgot
    pause
    jmp .clearrefreshlock
.clearrefreshgot:
    mov eax,[generation]
    cmp rax,[rbp-40]
    jne .clearrefreshdone
    mov dword [scanRefreshPending],0
.clearrefreshdone:
    mov dword [reqLock],0
.inventorydone:
%ifdef PROFILE_BUILD
    cmp qword [rbp-480],0
    je .profile_inventory_off
    call NowUs
    sub rax,[rbp-496]
    mov [rsp+40],rax
    mov rax,[rbp-496]
    sub rax,[rbp-488]
    mov [rsp+32],rax
    mov r9,[rbp-488]
    sub r9,[rbp-480]
    lea rcx,[profileScanPhasesFmt]
    mov edx,[rbp-40]
    mov r8d,[rbp-64]
    ; fmt: generation, reuse, quiescence wait, reset, enumeration us
    call LogFmt5
.profile_inventory_off:
%endif
    call GetTickCount64
    sub rax,[rbp-32]
    cmp rax,86400000
    jbe .msok
    xor eax,eax
.msok:
    mov [scanMs],eax
    lea rcx,[szFmtCount]
    mov edx,[count]
    mov r8d,[seenCount]
    mov r9d,[dirCount]
    mov eax,[scanMs]
    mov [rsp+32],rax
    call LogFmt4
    cmp dword [droppedCount],0
    je .nodropped
    lea rcx,[szFmtDropped]
    mov edx,MAXENT
    mov r8d,[droppedCount]
    call LogFmt2
.nodropped:
    cmp dword [longPathCount],0
    je .nolong
    lea rcx,[szFmtLongPath]
    mov edx,[longPathCount]
    xor r8d,r8d
    call LogFmt2
.nolong:
    mov edx,[scanProbeSkip84]
    mov r8d,[scanProbeUnknown84]
    mov eax,edx
    or eax,r8d
    jz .noambiguous
    lea rcx,[szFmtScanProbe84]
    call LogFmt2
.noambiguous:
    lea rcx,[szFmtInventoryIssues]
    mov edx,[inventoryAllocFailed]
    mov r8d,[longPathCount]
    mov r9d,[scanUnicodeCount]
    mov eax,[scanReparseCount]
    mov [rsp+32],rax
    mov eax,[scanDirErrorCount]
    mov [rsp+40],rax
    mov eax,[scanDepthCount]
    mov [rsp+48],rax
    call LogFmt6
    cmp dword [count],0
    je .nofile
    lea rcx,[szFmtFirst]
    lea rdx,[firstName]
    xor r8d,r8d
    call LogFmt2
    jmp .logdone
.nofile:
    lea rcx,[szNoFile]
    call LogLine
.logdone:
    cmp dword [closing],0
    jne .stalequiet
    mov eax,[generation]
    cmp rax,[rbp-40]
    jne .stalequiet
    ; Apply anchor only in UI thread and only for this exact generation.
    mov dword [zoomApplyGen],0
    cmp dword [rbp-64],1
    jne .releasepaint
    mov eax,[rbp-68]
    mov [zoomApplyIndex],eax
    mov eax,[rbp-72]
    mov [zoomApplyOffset],eax
    mov eax,[rbp-76]
    mov [zoomApplyOldH],eax
    mov eax,[rbp-40]
    mov [zoomApplyGen],eax
.releasepaint:
    mov dword [scanQuiesce],0
    mov rcx,[hwndMain]
    mov edx,WM_APP_SCAN_DONE
    mov r8,[rbp-40]             ; completion tagged with generation
    mov r9d,1
    call PostMessageA
    cmp dword [rbp-64],1
    jne .fin                   ; full scan already started workers before enumeration
    mov rcx,[rbp-40]
    call SpawnInventoryWorkers
.fin:
    mov dword [scanLock],0
    xor eax,eax
    leave
    ret
.stale:
    mov dword [reqLock],0
    mov dword [scanLock],0
    xor eax,eax
    leave
    ret
.stalequiet:
    mov dword [scanAppendActive],0
    mov dword [scanQuiesce],0
    mov dword [scanLock],0
    xor eax,eax
    leave
    ret

; rcx generation. Scanner owns spawn, one set per generation.
%include "worker_policy.inc"

SpawnInventoryWorkers:
    push rbp
    mov rbp,rsp
    sub rsp,160
    mov [rbp-8],rcx
    call GetTickCount64
    mov [decodeStart],rax
    ; v43 workers = clamp(processeurs logiques,1,4), jamais > slots
    lea rcx,[rbp-128]
    call GetSystemInfo
    lea rcx,[szWorkerEnv]
    lea rdx,[rbp-68]            ; separate from SYSTEM_INFO (-128..-81)
    mov r8d,4
    call GetEnvironmentVariableA
    mov ecx,[rbp-96]
    lea rdx,[rbp-68]
    mov r8d,eax
    call SelectWorkers
    mov [workerCount],eax
    xor r10d,r10d
.spawn:
    cmp r10d,[workerCount]
    jae .fin
    mov [rbp-16],r10
    lock inc dword [workersActive]
    xor ecx,ecx
    xor edx,edx
    lea r8,[ThumbWorker]
    mov r9,[rbp-8]
    shl r9,8
    or r9,r10
    mov qword [rsp+32],0
    lea rax,[rbp-24]
    mov [rsp+40],rax
    call CreateThread
    test rax,rax
    jz .spawnfail
    mov rcx,rax
    call CloseHandle
    jmp .next
.spawnfail:
    lock dec dword [workersActive]
    lea rcx,[szWorkerFail]
    call LogLine
.next:
    mov r10,[rbp-16]
    inc r10d
    jmp .spawn
.fin:
    leave
    ret

; StartScan v20 : demande atomique (dossier + generation sous reqLock),
; le ScanThread serialise ensuite scans, workers et peinture.
StartScan:
    xor ecx,ecx
    xor edx,edx
    jmp StartScanRequest
StartZoomScan:
    mov edx,ecx
    mov ecx,1
StartScanRequest:
    push rbp
    mov rbp,rsp
    sub rsp,128
    mov [rbp-24],ecx
    mov [rbp-32],edx
    cmp dword [closing],0
    jne .done                   ; aucun nouveau scan pendant la fermeture
%ifdef PROFILE_BUILD
    mov qword [rbp-40],0
    cmp dword [profileEnabled],0
    je .profile_request_off
    call NowUs
    mov [rbp-40],rax
.profile_request_off:
%endif
    mov dword [dragCandidate],0 ; post-v44 changement de dossier : candidat drag de l'ancien dossier desarme
    ; post-v29 : bilan partiel de la generation interrompue avant
    ; d'incrementer generation (compteurs encore ceux de l'ancien
    ; dossier ; revendication perfLogged, aucun doublon si le perf
    ; normal a deja ete emis ou si rien n'a ete tente).
    lea rcx,[szMotifScan]
    call LogPartialPerf
.reqacq:
    xor eax,eax
    mov edx,1
    lock cmpxchg [reqLock],edx
    je .reqgot
    pause
    jmp .reqacq
.reqgot:
    mov eax,[rbp-24]
    mov [scanReqReuse],eax
    test eax,eax
    jz .fullrequest
    ; If F5/folder change has not yet finished, latest zoom does not
    ; cancel the required refresh. It changes only the requested size.
    cmp dword [scanRefreshPending],0
    je .zoomcheckanchor
    mov dword [scanReqReuse],0
.zoomcheckanchor:
    ; Coalesce quick wheel changes: stable anchor until the latest
    ; generation completes. No earlier request mutates inventory.
    cmp dword [scanReqAnchorValid],1
    je .setzoom
    mov ecx,[scrollY]
    mov edx,[gridCols]
    mov r8d,[thumbSize]
    add r8d,CELL_H_EXTRA
    mov r9d,[count]
    call ThumbZoomAnchor
    mov [scanReqAnchorIndex],eax
    mov [scanReqAnchorOffset],edx
    mov eax,[thumbSize]
    add eax,CELL_H_EXTRA
    mov [scanReqAnchorOldH],eax
    mov dword [scanReqAnchorValid],1
.setzoom:
    mov eax,[rbp-32]
    mov [thumbSize],eax
    jmp .copybegin
.fullrequest:
    mov dword [scanRefreshPending],1
    mov dword [scanReqAnchorValid],0
.copybegin:
    lea r10,[curDir]
    lea r11,[scanReqDir]
    xor ecx,ecx
.copyreq:
    movzx eax,byte [r10+rcx]
    mov [r11+rcx],al
    inc rcx
    cmp rcx,260
    jb .copyreq
    mov eax,[thumbSize]
    mov [scanReqSize],eax
    mov eax,[recurseEnabled]
    mov [scanReqRecursive],eax
    lock inc dword [generation]
    mov eax,[generation]
    mov [rbp-16],rax
%ifdef PROFILE_BUILD
    cmp qword [rbp-40],0
    je .profile_request_done
    mov rcx,[rbp-40]
    mov edx,eax
    mov r8d,[rbp-24]
    call ProfileRequestBegin
.profile_request_done:
%endif
    mov dword [reqLock],0
    call WorkerWakeAll          ; generation cancelled, even idle workers leave
    mov dword [working],1
    xor ecx,ecx
    xor edx,edx
    lea r8,[ScanThread]
    mov r9,[rbp-16]
    mov qword [rsp+32],0
    lea rax,[rbp-8]
    mov [rsp+40],rax
    call CreateThread
    test rax,rax
    jnz .spawned
    lea rcx,[szScanFail]
    call LogLine
    jmp .done
.spawned:
    mov rcx,rax
    call CloseHandle
.done:
    leave
    ret

; ------------------------------------------------------------ arbre
; TreeInsert(rcx=parent, rdx=texte, r8=chemin) -> rax HTREEITEM
TreeInsert:
    push rbp
    mov rbp,rsp
    sub rsp,320
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    ; copier chemin en heap (lParam)
    mov rcx,[rbp-24]
    call lstrlenA
    add rax,17                  ; count/error, request id, NUL-terminated path
    mov [rbp-32],rax
    call GetProcessHeap
    mov rcx,rax
    mov edx,HEAP_ZERO_MEMORY
    mov r8,[rbp-32]
    call HeapAlloc
    mov [rbp-40],rax
    test rax,rax
    jz .fail
    lea rcx,[rax+16]
    mov rdx,[rbp-24]
    call lstrcpyA
    ; TVINSERTSTRUCTA a [rbp-256], zero AVX2
    lea r10,[rbp-256]
    vpxor ymm0,ymm0,ymm0
    vmovdqu [r10],ymm0
    vmovdqu [r10+32],ymm0
    vmovdqu [r10+64],ymm0
    vzeroupper
    mov rax,[rbp-8]
    mov [r10],rax
    mov qword [r10+8],-0x0FFFE
    mov dword [r10+16],TVIF_TEXT|TVIF_PARAM|TVIF_CHILDREN
    mov rax,[rbp-16]
    mov [r10+16+24],rax
    mov dword [r10+16+44],1
    mov rax,[rbp-40]
    add rax,16
    mov [r10+16+48],rax
    mov rcx,[hwndTree]
    mov edx,TVM_INSERTITEMA
    xor r8d,r8d
    lea r9,[rbp-256]
    call SendMessageA
    test rax,rax
    jnz .inserted               ; tree now owns lParam
    call GetProcessHeap
    mov rcx,rax
    xor edx,edx
    mov r8,[rbp-40]
    call HeapFree
.fail:
    xor eax,eax
.inserted:
    leave
    ret

; TreeDummy(rcx=parent)
TreeDummy:
    lea rdx,[szEmpty]
TreeDummyWithText88:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    lea r10,[rbp-128]
    vpxor ymm0,ymm0,ymm0
    vmovdqu [r10],ymm0
    vmovdqu [r10+32],ymm0
    vmovdqu [r10+64],ymm0
    vzeroupper
    mov rax,[rbp-8]
    mov [r10],rax
    mov qword [r10+8],-0x0FFFE
    mov dword [r10+16],TVIF_TEXT
    mov rax,[rbp-16]
    mov [r10+16+24],rax
    mov rcx,[hwndTree]
    mov edx,TVM_INSERTITEMA
    xor r8d,r8d
    lea r9,[rbp-128]
    call SendMessageA
    leave
    ret

%include "tree_async88.inc"

TreeAddDrives:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov dword [rbp-24],0
    call GetLogicalDrives
    mov [rbp-8],rax
    xor r10d,r10d
.loop:
    cmp r10d,26
    jae .done
    mov rax,[rbp-8]
    mov ecx,r10d
    shr rax,cl
    test eax,1
    jz .next
    mov [rbp-16],r10
    lea rdi,[rbp-64]
    mov eax,r10d
    add eax,'A'
    mov [rdi],al
    mov byte [rdi+1],':'
    mov byte [rdi+2],'\'
    mov byte [rdi+3],0
    xor ecx,ecx
    lea rdx,[rbp-64]
    lea r8,[rbp-64]
    call TreeInsert
    test rax,rax
    jz .next2
    inc dword [rbp-24]
    mov rcx,rax
    call TreeDummy
.next2:
    mov r10,[rbp-16]
.next:
    inc r10d
    jmp .loop
.done:
    lea rcx,[szFmtTreeRoots]
    mov edx,[rbp-24]
    xor r8d,r8d
    call LogFmt2
    leave
    ret

; ------------------------------------------------------------ grille
; Cols(rcx=largeur client, scrollbar deja exclue par GetClientRect)
; -> eax colonnes ; cellule = thumbSize+16, marges laterales 8+8.
; gridStartX centre la grille : aucune cellule ne depasse la zone utile.
Cols:
    push rbp
    mov rbp,rsp
    sub rsp,112
    mov [rbp-8],rcx
    mov eax,ecx
    sub eax,2*GRID_MARGIN
    jns .usable
    xor eax,eax
.usable:
    mov [rbp-16],rax
    mov ecx,[thumbSize]
    add ecx,CELL_W_EXTRA
    mov [rbp-24],rcx
    xor edx,edx
    div ecx
    test eax,eax
    jnz .colsok
    mov eax,1
.colsok:
    mov [rbp-32],rax
    imul rax,[rbp-24]
    mov rcx,[rbp-16]
    sub rcx,rax
    jns .leftok
    xor ecx,ecx
.leftok:
    shr rcx,1
    add rcx,GRID_MARGIN
    mov [gridStartX],ecx
    mov rax,[rbp-32]
    leave
    ret


; UpdateScroll : calcule lignes/colonnes/max, renseigne la scrollbar verticale.
; Sans SetScrollInfo, WS_VSCROLL reste une barre morte (plage 0..0) : v6.
UpdateScroll:
    xor edx,edx
    jmp UpdateScrollCommon
; ApplyScroll may omit the old-position publication only if the geometry
; exactly matches what was last published. It will publish the position once.
UpdateScrollForApply:
    mov edx,1
    jmp UpdateScrollCommon
; The ordinary full paint follows the last position publication. If the
; complete geometry and published position still match, no scrollbar call.
UpdateScrollForPaint:
    mov edx,2
UpdateScrollCommon:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-136],edx
    cmp qword [hwndGrid],0
    je .invalid
    mov rcx,[hwndGrid]
    lea rdx,[rbp-64]
    call GetClientRect
    test eax,eax
    jz .invalid
    mov eax,[rbp-64+8]
    mov [rbp-8],rax
    mov eax,[rbp-64+12]
    mov [rbp-16],rax
    cmp qword [rbp-8],0
    jle .invalid
    cmp qword [rbp-16],0
    jle .invalid
    mov rcx,[rbp-8]
    call Cols
    mov [gridCols],eax
    mov [rbp-24],rax
    mov eax,[count]
    add eax,[gridCols]
    dec eax
    xor edx,edx
    div dword [gridCols]
    mov [gridRows],eax
    mov [rbp-32],rax
    mov eax,[thumbSize]
    add eax,CELL_H_EXTRA
    mov [rbp-40],rax
    mov rax,[rbp-16]
    xor edx,edx
    div qword [rbp-40]
    test eax,eax
    jnz .pageok
    mov eax,1
.pageok:
    mov [gridPageRows],eax
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    add rax,2*GRID_MARGIN
    sub rax,[rbp-16]
    jns .maxok
    xor eax,eax
.maxok:
    mov [maxScrollY],eax
    mov [rbp-48],rax
    cmp dword [scrollY],eax
    jle .clamp2
    mov [scrollY],eax
    mov dword [wheelStuckLogged],0 ; scroll a bouge : episode anomalie clos
.clamp2:
    cmp dword [scrollY],0
    jge .si
    mov dword [scrollY],0
    mov dword [wheelStuckLogged],0 ; scroll a bouge : episode anomalie clos
.si:
    lea r10,[rbp-128]
    mov dword [r10],28
    mov dword [r10+4],SIF_RANGE|SIF_PAGE|SIF_POS
    mov dword [r10+8],0
    mov rax,[rbp-32]
    imul rax,[rbp-40]
    add rax,2*GRID_MARGIN-1
    mov [r10+12],eax
    mov eax,[rbp-16]
    mov [r10+16],eax
    mov eax,[scrollY]
    mov [r10+20],eax
    mov dword [r10+24],0
    cmp dword [rbp-136],0
    je .publish
    mov rcx,[hwndGrid]
    cmp rcx,[scrollPubHwnd]
    jne .publish
    mov eax,[rbp-8]
    cmp eax,[scrollPubWidth]
    jne .publish
    mov eax,[r10+12]
    cmp eax,[scrollPubRange]
    jne .publish
    mov eax,[r10+16]
    cmp eax,[scrollPubPage]
    jne .publish
    mov eax,[count]
    cmp eax,[scrollPubCount]
    jne .publish
    mov eax,[thumbSize]
    cmp eax,[scrollPubThumb]
    jne .publish
    mov eax,[gridCols]
    cmp eax,[scrollPubCols]
    jne .publish
    cmp dword [rbp-136],2
    jne .defer
    mov eax,[scrollY]
    cmp eax,[scrollPubPos]
    jne .publish
    xor eax,eax                ; paint: existing position already published
    leave
    ret
.defer:
    mov eax,1                  ; ApplyScroll: position publication deferred
    leave
    ret
.publish:
    ; Save before the call: a reentrant WM_SIZE updates the record itself.
    mov rcx,[hwndGrid]
    mov [scrollPubHwnd],rcx
    mov eax,[rbp-8]
    mov [scrollPubWidth],eax
    mov eax,[r10+12]
    mov [scrollPubRange],eax
    mov eax,[r10+16]
    mov [scrollPubPage],eax
    mov eax,[count]
    mov [scrollPubCount],eax
    mov eax,[thumbSize]
    mov [scrollPubThumb],eax
    mov eax,[gridCols]
    mov [scrollPubCols],eax
    mov eax,[scrollY]
    mov [scrollPubPos],eax
    mov edx,SB_VERT
    lea r8,[rbp-128]
    mov r9,1
    call SetScrollInfo
    xor eax,eax
    leave
    ret
.invalid:
    mov qword [scrollPubHwnd],0 ; geometry no longer proven
    xor eax,eax
    leave
    ret

; RecalcGrid : UpdateScroll + log "grille" si colonnes/lignes/scroll max
; ont change depuis le dernier log. v9 : Layout deplacait la grille sans
; recalculer, aucun handler WM_SIZE cote grille, log grille seulement a
; la fin du scan -> apres maximisation 1920, gridCols restait a 5 calcule
; a 1264x761, zone vide a droite. Appele par Layout, WM_SIZE grille et
; le controle timer 500 ms. Pas de spam : log seulement sur changement.
RecalcGrid:
    push rbp
    mov rbp,rsp
    sub rsp,112
    call UpdateScroll
    cmp qword [hwndGrid],0
    je .done
    mov eax,[gridCols]
    cmp eax,[logCols]
    jne .log
    mov eax,[gridRows]
    cmp eax,[logRows]
    jne .log
    mov eax,[maxScrollY]
    cmp eax,[logMax]
    je .done
.log:
    mov eax,[gridCols]
    mov [logCols],eax
    mov eax,[gridRows]
    mov [logRows],eax
    mov eax,[maxScrollY]
    mov [logMax],eax
    lea rcx,[szFmtScroll]
    mov edx,[gridRows]
    mov r8d,[gridPageRows]
    mov r9d,[maxScrollY]
    mov eax,[gridCols]
    mov [rsp+32],rax
    call LogFmt4
.done:
    leave
    ret

; ApplyScroll(rcx=nouveau scrollY demande) : borne, scrollbar, repaint sans erase.
ApplyScroll:
    push rbp
    mov rbp,rsp
    sub rsp,112
    mov [rbp-8],rcx
    call UpdateScrollForApply
    mov [rbp-24],eax
    mov rax,[rbp-8]
    cmp rax,0
    jge .lo
    xor eax,eax
.lo:
    cmp eax,[maxScrollY]
    jle .hi
    mov eax,[maxScrollY]
.hi:
    cmp eax,[scrollY]
    jne .changed
    cmp dword [rbp-24],0
    je .done
    mov dword [rbp-32],0
    jmp .position
.changed:
    mov [scrollY],eax
    mov dword [wheelStuckLogged],0 ; scroll a bouge : episode anomalie clos
    mov dword [rbp-32],1
.position:
    mov [rbp-16],rax
    mov rcx,[hwndGrid]
    test rcx,rcx
    jz .position_call
    cmp rcx,[scrollPubHwnd]
    jne .position_call
    mov [scrollPubPos],eax
.position_call:
    mov edx,SB_VERT
    mov r8,[rbp-16]
    mov r9,1
    call SetScrollPos
    cmp dword [rbp-32],0
    je .done
    mov dword [dirtyValid],0
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
.done:
    leave
    ret

; EnsureVisible : fait defiler pour montrer selIndex.
EnsureVisible:
    push rbp
    mov rbp,rsp
    sub rsp,128
    cmp dword [selIndex],0
    jl .done
    call UpdateScroll
    cmp dword [gridCols],0
    je .done
    mov eax,[selIndex]
    xor edx,edx
    div dword [gridCols]
    mov [rbp-8],rax
    mov ecx,[thumbSize]
    add ecx,CELL_H_EXTRA
    mov [rbp-16],rcx
    imul rax,rcx
    add rax,GRID_MARGIN
    mov [rbp-24],rax
    cmp eax,[scrollY]
    jae .below
    mov rcx,rax
    call ApplyScroll
    jmp .done
.below:
    mov rcx,[hwndGrid]
    lea rdx,[rbp-64]
    call GetClientRect
    mov eax,[rbp-64+12]
    mov [rbp-32],rax
    mov rax,[rbp-24]
    add rax,[rbp-16]
    sub rax,[rbp-32]
    cmp eax,[scrollY]
    jle .done
    mov rcx,rax
    call ApplyScroll
.done:
    leave
    ret

; VisTerminalCount -> eax : cellules visibles terminees (etat 1 ou 2).
; v27 signature peinture : une invalidation complete n'est utile que si
; ce compteur ou la plage visible a change depuis la derniere peinture.
; Avant : chaque fin de decodage (visible ou non) armait needPaint et la
; coalescence 96 ms + le filet 500 ms + chaque message batch repeignaient
; TOUTE la grille (Tmp v26 : 13 peintures, moy 18 ms, max 169 ms, alors
; que 120 des 145 cellules etaient hors ecran). Les cellules visibles
; sont deja repeintes en partiel via dirtyRect (16 ms) ; la peinture
; finale complete reste garantie (message batch final + filet 500 ms
; si finalPaintGen != generation), donc aucun ecran fige facon v23.
VisTerminalCount:
    push rbp
    mov rbp,rsp
    sub rsp,64
    mov qword [rbp-8],0
    mov eax,[visStart]
    mov [rbp-16],rax
.loop:
    mov rax,[rbp-16]
    cmp eax,[visEnd]
    jae .done
    cmp eax,[count]
    jae .done
    imul rax,ENTRY_SIZE
    mov rcx,[entries]
    mov eax,[rcx+rax+E_STATE]
    cmp eax,1
    je .term
    cmp eax,2
    jne .next
.term:
    inc qword [rbp-8]
.next:
    inc qword [rbp-16]
    jmp .loop
.done:
    mov rax,[rbp-8]
    leave
    ret

; PaintVisChanged -> eax 1 si une repeinture complete changerait l'ecran
PaintVisChanged:
    push rbp
    mov rbp,rsp
    sub rsp,64
    cmp dword [paintForce],0
    jne .yes
    mov eax,[visStart]
    cmp eax,[paintedVisStart]
    jne .yes
    mov eax,[visEnd]
    cmp eax,[paintedVisEnd]
    jne .yes
    call VisTerminalCount
    cmp eax,[visTerminalPainted]
    jne .yes
    xor eax,eax
    leave
    ret
.yes:
    mov eax,1
    leave
    ret

%include "paint_final91.inc"

PaintGrid:
    push rbp
    mov rbp,rsp
    sub rsp,768
    mov [rbp-8],rcx
    mov dword [rbp-632],0        ; pre-paint snapshot admissible
    mov dword [rbp-636],0        ; a bitmap/placeholder/background transfer failed
    ; v20 : ne jamais lire entries pendant une transition de dossier.
    ; lock inc = barriere complete face au lock xchg de scanQuiesce.
    cmp dword [scanQuiesce],0
    jne .quiesced
    lock inc dword [paintActive]
    cmp dword [scanQuiesce],0
    je .paintenter
    lock dec dword [paintActive]
.quiesced:
    mov rcx,[rbp-8]
    lea rdx,[rbp-448]
    call BeginPaint
    mov rcx,[rbp-8]
    lea rdx,[rbp-448]
    call EndPaint
    leave
    ret
.paintenter:
    call NowUs
    mov [rbp-336],rax
    mov rcx,[hwndNames]
    mov edx,BM_GETCHECK
    xor r8d,r8d
    xor r9d,r9d
    call SendMessageA
    mov [rbp-344],rax
    ; v22 : rcx DOIT etre recharge (volatil ecrase par SendMessageA).
    ; Sans ca BeginPaint recoit un hwnd quelconque : hdc invalide,
    ; CreateCompatibleBitmap echoue, aucune peinture ne reussit.
    mov rcx,[rbp-8]
    lea rdx,[rbp-448]
    call BeginPaint
    mov [rbp-16],rax
    test rax,rax
    jnz .hdcok
    call GetLastError
    mov [rbp-360],rax
    mov dword [paintRetry],1
    xor eax,eax
    mov edx,1
    lock cmpxchg [paintFailLogged],edx
    jne .hdcfaildone
    lea rcx,[szFmtPaintFail]
    mov rdx,[rbp-360]
    xor r8d,r8d
    xor r9d,r9d
    mov qword [rsp+32],0
    call LogFmt4
.hdcfaildone:
    mov rcx,[rbp-8]
    lea rdx,[rbp-448]
    call EndPaint
    lock dec dword [paintActive]
    leave
    ret
.hdcok:
    ; rcPaint copie hors PAINTSTRUCT. v25 : rcPaint est a +12 dans
    ; PAINTSTRUCT (hdc +0 sur 8 octets, fErase +8 sur 4 octets,
    ; rcPaint.left +12, top +16, right +20, bottom +24). Les anciens
    ; offsets +16..+28 lisaient chaque champ decale d'un cran :
    ; invalidation complete classee partielle, blit transpose.
    mov eax,[rbp-448+12]
    mov [rbp-320],eax
    mov eax,[rbp-448+16]
    mov [rbp-316],eax
    mov eax,[rbp-448+20]
    mov [rbp-312],eax
    mov eax,[rbp-448+24]
    mov [rbp-308],eax
    mov rcx,[rbp-8]
    lea rdx,[rbp-192]
    call GetClientRect
    test eax,eax
    jz .dimfail
    mov eax,[rbp-192+8]
    mov [rbp-24],rax
    mov eax,[rbp-192+12]
    mov [rbp-32],rax
    cmp qword [rbp-24],0
    jle .dimfail
    cmp qword [rbp-32],0
    jg .dimsok
.dimfail:
    mov dword [paintRetry],1
    mov rcx,[rbp-8]
    lea rdx,[rbp-448]
    call EndPaint
    lock dec dword [paintActive]
    leave
    ret
.dimsok:
    ; v19 peinture partielle : rcPaint strictement plus petit que le
    ; client et double buffer a la bonne taille => ne redessiner que
    ; les cellules sales, blitter que rcPaint. Invalidation complete
    ; (resize/scroll/zoom/dossier) => rcPaint plein => chemin complet.
    mov qword [rbp-352],0
    ; v25 : rcPaint doit etre un rect valide DANS le client, sinon
    ; peinture complete. Un rcPaint incoherent (ancien bug offsets)
    ; ne doit plus jamais produire un blit partiel transpose.
    cmp dword [rbp-320],0
    jl .fullpaint
    cmp dword [rbp-316],0
    jl .fullpaint
    mov eax,[rbp-312]
    cmp eax,[rbp-320]
    jle .fullpaint
    cmp eax,[rbp-24]
    jg .fullpaint
    mov eax,[rbp-308]
    cmp eax,[rbp-316]
    jle .fullpaint
    cmp eax,[rbp-32]
    jg .fullpaint
    cmp qword [backDC],0
    je .fullpaint
    mov eax,[rbp-24]
    cmp eax,[backW]
    jne .fullpaint
    mov eax,[rbp-32]
    cmp eax,[backH]
    jne .fullpaint
    mov eax,[rbp-312]
    sub eax,[rbp-320]
    cmp eax,[rbp-24]
    jb .partial
    mov eax,[rbp-308]
    sub eax,[rbp-316]
    cmp eax,[rbp-32]
    jae .fullpaint
.partial:
    mov qword [rbp-352],1
    jmp .backok
.fullpaint:
    call UpdateScrollForPaint
    ; double buffer PERSISTANT : recree seulement si la taille change
    cmp qword [backDC],0
    je .newback
    mov eax,[rbp-24]
    cmp eax,[backW]
    jne .newback
    mov eax,[rbp-32]
    cmp eax,[backH]
    je .backok
.newback:
    cmp qword [backDC],0
    je .mkback
    mov rcx,[backDC]
    mov rdx,[backOld]
    call SelectObject
    mov rcx,[backBmp]
    call DeleteObject
    mov rcx,[backDC]
    call DeleteDC
    mov qword [backDC],0
.mkback:
    mov rcx,[rbp-16]
    call CreateCompatibleDC
    mov [backDC],rax
    mov rcx,[rbp-16]
    mov edx,[rbp-24]
    mov r8d,[rbp-32]
    call CreateCompatibleBitmap
    mov [backBmp],rax
    mov rcx,[backDC]
    mov rdx,rax
    call SelectObject
    mov [backOld],rax
    mov eax,[rbp-24]
    mov [backW],eax
    mov eax,[rbp-32]
    mov [backH],eax
    cmp qword [backDC],0
    je .backfail
    cmp qword [backBmp],0
    jne .backok
.backfail:
    call GetLastError
    mov [rbp-360],rax
    ; etat propre : aucun handle a moitie cree conserve, la prochaine
    ; peinture repart de zero au lieu de re-echouer sur un etat mort
    cmp qword [backBmp],0
    je .bfnodc
    mov rcx,[backBmp]
    call DeleteObject
    mov qword [backBmp],0
.bfnodc:
    cmp qword [backDC],0
    je .bfclean
    mov rcx,[backDC]
    call DeleteDC
    mov qword [backDC],0
.bfclean:
    mov qword [backOld],0
    mov dword [backW],0
    mov dword [backH],0
    mov dword [paintRetry],1
    xor eax,eax
    mov edx,1
    lock cmpxchg [paintFailLogged],edx
    jne .backfaildone
    lea rcx,[szFmtPaintFail]
    mov rdx,[rbp-360]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    mov rax,[rbp-16]
    mov [rsp+32],rax
    call LogFmt4
.backfaildone:
    mov rcx,[rbp-8]
    lea rdx,[rbp-448]
    call EndPaint
    lock dec dword [paintActive]
    leave
    ret
.backok:
    mov qword [rbp-368],0
    mov qword [rbp-376],0
    mov dword [paintFailLogged],0
    mov dword [paintRetry],0
    mov rax,[backDC]
    mov [rbp-40],rax
    cmp qword [thumbDC],0
    jne .thumbok
    mov rcx,[rbp-16]
    call CreateCompatibleDC
    mov [thumbDC],rax
.thumbok:
    ; v17 qualite : HALFTONE par defaut (photos) ; v40 : cellules
    ; pixel (entree+380) en COLORONCOLOR plus-proche-voisin au
    ; StretchBlt, regle par cellule plus bas. Origine brosse zero.
    mov rcx,[rbp-40]
    mov edx,HALFTONE
    call SetStretchBltMode
    mov rcx,[rbp-40]
    xor edx,edx
    xor r8d,r8d
    xor r9d,r9d
    call SetBrushOrgEx
    mov rcx,[rbp-40]
    mov edx,TRANSPARENT_BK
    call SetBkMode
    ; fond grille blanc : GetSysColorBrush prend UN argument (ecx=index).
    ; v8 passait les arguments de FillRect -> brosse NULL, fond jamais peint,
    ; double buffer noir visible a droite/en bas.
    mov ecx,5
    call GetSysColorBrush
    mov r8,rax
    mov rcx,[rbp-40]
    lea rdx,[rbp-192]
    cmp qword [rbp-352],0
    je .fillfull
    lea rdx,[rbp-320]
.fillfull:
    call FillRect
    test eax,eax
    jnz .fillok91
    mov dword [rbp-636],1
.fillok91:
    ; v12 : peindre avec gridCols recalcule par UpdateScroll ci-dessus
    ; sur la largeur client reelle, jamais une valeur figee au scan.
    mov eax,[gridCols]
    test eax,eax
    jnz .colsok
    mov eax,1
.colsok:
    mov [rbp-64],rax
    ; v14 : journaliser la peinture reelle si client/colonnes/double
    ; buffer ont change : le log prouve dessin = calcul. Capture v13 :
    ; calcul 8 colonnes / grille 1599, dessin reste a 5 colonnes / 960 px
    ; (largeur initiale), bande grise a droite.
    mov eax,[rbp-24]
    cmp eax,[paintedW]
    jne .paintlog
    mov eax,[rbp-32]
    cmp eax,[paintedH]
    jne .paintlog
    mov eax,[rbp-64]
    cmp eax,[paintedCols]
    je .paintlogdone
.paintlog:
    mov eax,[rbp-24]
    mov [paintedW],eax
    mov eax,[rbp-32]
    mov [paintedH],eax
    mov eax,[rbp-64]
    mov [paintedCols],eax
    lea rcx,[szFmtPaint]
    mov edx,[rbp-24]
    mov r8d,[rbp-32]
    mov r9d,[rbp-64]
    mov eax,[backW]
    mov [rsp+32],rax
    mov eax,[backH]
    mov [rsp+40],rax
    call LogFmt5
    mov dword [paintCellsLogged],0
.paintlogdone:
    mov eax,[thumbSize]
    add eax,CELL_H_EXTRA
    mov [rbp-72],rax
    mov eax,[thumbSize]
    add eax,CELL_W_EXTRA
    mov [rbp-80],rax
    ; premiere ligne visible
    mov eax,[scrollY]
    xor edx,edx
    div qword [rbp-72]
    mov [rbp-88],rax
    imul rax,[rbp-64]
    mov [rbp-96],rax
    mov rax,[rbp-32]
    xor edx,edx
    div qword [rbp-72]
    add rax,2
    imul rax,[rbp-64]
    add rax,[rbp-96]
    cmp eax,[count]
    jbe .lastok
    mov eax,[count]
.lastok:
    mov [rbp-104],rax
    mov eax,[rbp-96]
    cmp eax,[visStart]
    jne .vischg
    mov eax,[rbp-104]
    cmp eax,[visEnd]
    jne .vischg
    mov eax,[count]
    cmp eax,[queueCount]
    je .visdone
.vischg:
    mov ecx,[rbp-96]
    mov edx,[rbp-104]
    call PublishQueueBounds
.visdone:
    ; After grid recalculation and bounds publication, BEFORE drawing.
    ; Partial paints cannot prove complete publication.
    cmp qword [rbp-352],0
    jne .finalpre91done
    ; V92: a rebuilt full backing bitmap does not expand BeginPaint's
    ; clipped update region. Require the whole client update rectangle.
    cmp dword [rbp-320],0
    jne .finalpre91done
    cmp dword [rbp-316],0
    jne .finalpre91done
    mov eax,[rbp-312]
    cmp eax,[rbp-24]
    jne .finalpre91done
    mov eax,[rbp-308]
    cmp eax,[rbp-32]
    jne .finalpre91done
    mov eax,[generation]
    cmp eax,[finalPaintGen]
    je .finalpre91done
    lea rcx,[rbp-560]
    call PaintFinalSnapshot
    mov [rbp-632],eax
.finalpre91done:
    mov rax,[rbp-96]
    mov [rbp-112],rax
    cmp qword [rbp-352],0
    je .loop
    ; restreindre la boucle aux lignes intersectant rcPaint
    mov eax,[scrollY]
    add eax,[rbp-316]
    sub eax,GRID_MARGIN
    jns .prowpos
    xor eax,eax
.prowpos:
    xor edx,edx
    div qword [rbp-72]
    test rax,rax
    jz .prowok
    dec rax
.prowok:
    imul rax,[rbp-64]
    cmp rax,[rbp-112]
    jbe .pstartok
    mov [rbp-112],rax
.pstartok:
    mov eax,[scrollY]
    add eax,[rbp-308]
    sub eax,GRID_MARGIN
    jns .pendpos
    xor eax,eax
.pendpos:
    xor edx,edx
    div qword [rbp-72]
    inc rax
    imul rax,[rbp-64]
    cmp rax,[rbp-104]
    jae .loop
    mov [rbp-104],rax
.loop:
    mov rax,[rbp-112]
    cmp rax,[rbp-104]
    jae .blit
    ; cellule fixe : [rbp-136]=x [rbp-144]=y, largeur [rbp-80], hauteur [rbp-72]
    ; zone image thumbSize x thumbSize en (x+8,y+8), nom en y+8+thumb+4 (h=20)
    xor edx,edx
    div qword [rbp-64]
    mov [rbp-120],rax
    mov [rbp-128],rdx
    mov rax,rdx
    imul rax,[rbp-80]
    mov edx,[gridStartX]
    add rax,rdx
    mov [rbp-136],rax
    mov rax,[rbp-120]
    imul rax,[rbp-72]
    sub eax,[scrollY]
    add rax,GRID_MARGIN
    mov [rbp-144],rax
    ; v25 : coordonnees premiere/derniere cellule pour le log preuve
    cmp dword [paintCellsLogged],0
    jne .cellcoord
    mov eax,[rbp-136]
    mov [paintFirstX],eax
    mov eax,[rbp-144]
    mov [paintFirstY],eax
    mov dword [paintCellsLogged],1
.cellcoord:
    mov eax,[rbp-136]
    mov [paintLastX],eax
    mov eax,[rbp-144]
    mov [paintLastY],eax
    cmp qword [rbp-352],0
    je .cellin
    mov rax,[rbp-136]
    add rax,[rbp-80]
    cmp eax,[rbp-320]
    jl .next
    mov rax,[rbp-136]
    cmp eax,[rbp-312]
    jg .next
.cellin:
    mov rax,[rbp-112]
    imul rax,ENTRY_SIZE
    mov rcx,[entries]
    add rcx,rax
    mov [rbp-152],rcx
    mov eax,[rbp-112]
    cmp eax,[visStart]
    jb .countdone
    cmp eax,[visEnd]
    jae .countdone
    inc qword [rbp-376]
.countdone:
    cmp dword [rcx+E_STATE],1
    jne .placeholder
    call ThumbJobCurrent
    test eax,eax
    jz .placeholder
    mov rcx,[rbp-152]
    cmp qword [thumbDC],0
    je .placeholder
    cmp qword [rcx+E_THUMB],0
    je .placeholder
    ; dimensions stockees a la fin du decodage (aucun GetObject par cellule)
    mov eax,[rcx+328]
    mov [rbp-208],rax
    mov eax,[rcx+332]
    mov [rbp-216],rax
    cmp qword [rbp-208],0
    jle .placeholder
    cmp qword [rbp-216],0
    jle .placeholder
    mov rax,[rbp-208]
    mov [rbp-224],rax
    mov rax,[rbp-216]
    mov [rbp-232],rax
    mov eax,[thumbSize]
    cmp [rbp-224],rax
    ja .fit
    cmp [rbp-232],rax
    jbe .fitdone
.fit:
    mov rax,[rbp-208]
    cmp rax,[rbp-216]
    jb .fitportrait
    mov eax,[thumbSize]
    mov [rbp-224],rax
    imul rax,[rbp-216]
    xor edx,edx
    div qword [rbp-208]
    test eax,eax
    jnz .seth
    mov eax,1
.seth:
    mov [rbp-232],rax
    jmp .fitdone
.fitportrait:
    mov eax,[thumbSize]
    mov [rbp-232],rax
    imul rax,[rbp-208]
    xor edx,edx
    div qword [rbp-216]
    test eax,eax
    jnz .setw
    mov eax,1
.setw:
    mov [rbp-224],rax
.fitdone:
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_cell_off
    call NowUs
    mov [rbp-480],rax
.profile_cell_off:
%endif
    mov rax,[thumbDC]
    mov [rbp-160],rax
    mov rcx,rax
    mov rax,[rbp-152]
    mov rdx,[rax+E_THUMB]
    call SelectObject
    mov [rbp-168],rax
    test rax,rax
    jz .placeholder
    cmp rax,-1
    je .placeholder
    mov edx,[thumbSize]
    sub edx,[rbp-224]
    shr edx,1
    add edx,[rbp-136]
    add edx,8
    mov [rbp-264],rdx
    mov r8d,[thumbSize]
    sub r8d,[rbp-232]
    shr r8d,1
    add r8d,[rbp-144]
    add r8d,8
    mov [rbp-272],r8
    ; taille identique : BitBlt 1:1, zero reechantillonnage
    mov rax,[rbp-224]
    cmp rax,[rbp-208]
    jne .stretch
    mov rax,[rbp-232]
    cmp rax,[rbp-216]
    jne .stretch
    mov rcx,[rbp-40]
    mov rdx,[rbp-264]
    mov r8,[rbp-272]
    mov r9,[rbp-224]
    mov rax,[rbp-232]
    mov [rsp+32],rax
    mov rax,[rbp-160]
    mov [rsp+40],rax
    mov qword [rsp+48],0
    mov qword [rsp+56],0
    mov qword [rsp+64],SRCCOPY
    call BitBlt
    jmp .drawn
.stretch:
    ; v40 mode selon drapeau pixel de l'entree
    mov rax,[rbp-152]
    cmp dword [rax+380],0
    je .halftone
    mov rcx,[rbp-40]
    mov edx,COLORONCOLOR
    call SetStretchBltMode
    jmp .stretchgo
.halftone:
    mov rcx,[rbp-40]
    mov edx,HALFTONE
    call SetStretchBltMode
.stretchgo:
    mov rcx,[rbp-40]
    mov rdx,[rbp-264]
    mov r8,[rbp-272]
    mov r9,[rbp-224]
    mov rax,[rbp-232]
    mov [rsp+32],rax
    mov rax,[rbp-160]
    mov [rsp+40],rax
    mov qword [rsp+48],0
    mov qword [rsp+56],0
    mov rax,[rbp-208]
    mov [rsp+64],rax
    mov rax,[rbp-216]
    mov [rsp+72],rax
    mov qword [rsp+80],SRCCOPY
    call StretchBlt
.drawn:
    ; Count only successful bitmap transfers (not published handles).
    test eax,eax
    jnz .drawncheck91
    mov dword [rbp-636],1
    jmp .drawnrestore
.drawncheck91:
    mov eax,[rbp-112]
    cmp eax,[visStart]
    jb .drawnrestore
    cmp eax,[visEnd]
    jae .drawnrestore
    ; At least one image pixel must intersect actual client bounds.
    mov rax,[rbp-264]
    add rax,[rbp-224]
    test eax,eax
    jle .drawnrestore
    mov eax,[rbp-264]
    cmp eax,[rbp-24]
    jge .drawnrestore
    mov rax,[rbp-272]
    add rax,[rbp-232]
    test eax,eax
    jle .drawnrestore
    mov eax,[rbp-272]
    cmp eax,[rbp-32]
    jge .drawnrestore
    ; A dirty caption/margin alone is not a painted thumbnail pixel.
    cmp qword [rbp-352],0
    je .drawncount
    mov rax,[rbp-264]
    add rax,[rbp-224]
    cmp eax,[rbp-320]
    jle .drawnrestore
    mov eax,[rbp-264]
    cmp eax,[rbp-312]
    jge .drawnrestore
    mov rax,[rbp-272]
    add rax,[rbp-232]
    cmp eax,[rbp-316]
    jle .drawnrestore
    mov eax,[rbp-272]
    cmp eax,[rbp-308]
    jge .drawnrestore
.drawncount:
    inc qword [rbp-368]
.drawnrestore:
    mov rcx,[rbp-160]
    mov rdx,[rbp-168]
    call SelectObject
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_cell_done
    call NowUs
    sub rax,[rbp-480]
    add [profilePaintCellUs],rax
    inc qword [profilePaintCells]
.profile_cell_done:
%endif
    mov rcx,[rbp-152]
    cmp dword [rcx+376],0x4a584c44
    jne .name
    ; A visible badge, even when filenames are hidden.
    lea rdi,[rbp-256]
    mov eax,[rbp-136]
    add eax,8
    mov [rdi],eax
    add eax,54
    mov [rdi+8],eax
    mov eax,[rbp-144]
    add eax,8
    mov [rdi+4],eax
    add eax,18
    mov [rdi+12],eax
    mov ecx,5 ; COLOR_WINDOW
    call GetSysColorBrush
    mov r8,rax
    mov rcx,[rbp-40]
    lea rdx,[rbp-256]
    call FillRect
    mov rcx,[rbp-40]
    lea rdx,[szJxlDCBadge]
    mov r8d,6
    lea r9,[rbp-256]
    mov qword [rsp+32],DT_CENTER|DT_SINGLELINE|DT_NOPREFIX
    call DrawTextA
    jmp .name
.placeholder:
    ; A genuine terminal refusal is allowed; an unexpectedly missing
    ; ready bitmap is not proof even if the final whole-client blit works.
    cmp dword [rbp-632],0
    je .placeholder91
    mov rcx,[rbp-152]
    cmp dword [rcx+E_STATE],2
    je .placeholder91
    mov dword [rbp-636],1
.placeholder91:
    lea rdi,[rbp-256]
    mov eax,[rbp-136]
    add eax,8
    mov [rdi],eax
    mov eax,[rbp-144]
    add eax,8
    mov [rdi+4],eax
    mov eax,[rbp-136]
    add eax,8
    add eax,[thumbSize]
    mov [rdi+8],eax
    mov eax,[rbp-144]
    add eax,8
    add eax,[thumbSize]
    mov [rdi+12],eax
    mov ecx,15
    call GetSysColorBrush
    mov r8,rax
    mov rcx,[rbp-40]
    lea rdx,[rbp-256]
    call FillRect
    test eax,eax
    jnz .placeholderfill91
    mov dword [rbp-636],1
.placeholderfill91:
    mov rcx,[rbp-152]
    cmp dword [rcx+E_STATE],2
    jne .name
    call ThumbJobCurrent
    test eax,eax
    jz .name
    mov rcx,[rbp-152]
    mov eax,[rcx+368]
    cmp al,71
    jne .name
    lea rdx,[szJxlRefusal]
    cmp eax,71+(79<<8)
    jne .refusaltext
    lea rdx,[szJxlZoomRefusal]
.refusaltext:
    mov rcx,[rbp-40]
    mov r8,-1
    lea r9,[rbp-256]
    mov qword [rsp+32],DT_CENTER|DT_NOPREFIX|0x10 ; DT_WORDBREAK
    call DrawTextA
.name:
    cmp qword [rbp-344],0
    je .sel
    mov rax,[rbp-152]
    lea rcx,[rax+E_PATH]
    mov edx,[rax+344]
    add rcx,rdx
    mov [rbp-184],rcx
    ; nom borne a la cellule : une ligne centree, ellipse si trop long
    lea rdi,[rbp-256]
    mov eax,[rbp-136]
    add eax,2
    mov [rdi],eax
    mov eax,[rbp-144]
    add eax,8
    add eax,[thumbSize]
    add eax,4
    mov [rdi+4],eax
    mov eax,[rbp-136]
    add eax,[rbp-80]
    sub eax,2
    mov [rdi+8],eax
    mov eax,[rdi+4]
    add eax,20
    mov [rdi+12],eax
    mov rcx,[rbp-40]
    mov rdx,[rbp-184]
    mov r8,-1
    lea r9,[rbp-256]
    mov qword [rsp+32],DT_CENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS
    call DrawTextA
.sel:
    mov eax,[selIndex]
    cmp rax,[rbp-112]
    jne .next
    ; cadre autour de la cellule entiere, bordure seulement (nom lisible)
    lea rdi,[rbp-256]
    mov eax,[rbp-136]
    inc eax
    mov [rdi],eax
    mov eax,[rbp-144]
    inc eax
    mov [rdi+4],eax
    mov eax,[rbp-136]
    add eax,[rbp-80]
    dec eax
    mov [rdi+8],eax
    mov eax,[rbp-144]
    add eax,[rbp-72]
    dec eax
    mov [rdi+12],eax
    cmp qword [selBrush],0
    jne .brushok
    mov ecx,0x00FF8000
    call CreateSolidBrush
    mov [selBrush],rax
.brushok:
    mov rcx,[rbp-40]
    lea rdx,[rbp-256]
    mov r8,[selBrush]
    call FrameRect
.next:
    inc qword [rbp-112]
    jmp .loop
.blit:
    ; v14 : BitBlt de TOUTE la zone client, jamais rcPaint seul.
    ; La classe grille n'avait ni CS_HREDRAW ni CS_VREDRAW : au
    ; redimensionnement Windows n'invalidait que la bande exposee et
    ; l'ancien dessin (960 px, 5 colonnes) restait affiche malgre un
    ; calcul a 8 colonnes / 1599 px (capture v13 mesuree au pixel :
    ; blanc jusqu'a x=1267, scrollbar au bord droit x=1904).
    ; Le double buffer est deja redessine en entier : blitter en entier
    ; coute un seul BitBlt et garantit aucune bande perimee.
    cmp qword [rbp-352],0
    jne .blitpartial
    mov rcx,[rbp-16]
    xor edx,edx
    xor r8d,r8d
    mov r9d,[rbp-24]
    mov eax,[rbp-32]
    mov [rsp+32],rax
    mov rax,[rbp-40]
    mov [rsp+40],rax
    mov qword [rsp+48],0
    mov qword [rsp+56],0
    mov qword [rsp+64],SRCCOPY
    call BitBlt
    jmp .blitdone
.blitpartial:
    mov rcx,[rbp-16]
    mov edx,[rbp-320]
    mov r8d,[rbp-316]
    mov r9d,[rbp-312]
    sub r9d,[rbp-320]
    mov eax,[rbp-308]
    sub eax,[rbp-316]
    mov [rsp+32],rax
    mov rax,[rbp-40]
    mov [rsp+40],rax
    mov eax,[rbp-320]
    mov [rsp+48],rax
    mov eax,[rbp-316]
    mov [rsp+56],rax
    mov qword [rsp+64],SRCCOPY
    call BitBlt
.blitdone:
    test eax,eax
    jnz .blitsucceeded
    mov qword [rbp-368],0
    mov qword [rbp-376],0
    mov dword [paintRetry],1
    mov dword [rbp-636],1
.blitsucceeded:
    mov eax,[rbp-368]
    mov [paintVisReady],eax
    mov eax,[rbp-376]
    mov [paintVisTotal],eax
    ; v27 compteurs + signature visible peinte
    cmp qword [rbp-352],0
    jne .partialcnt
    lock inc qword [paintFullCount]
    mov dword [paintForce],0
    jmp .sigrecord
.partialcnt:
    lock inc qword [paintPartialCount]
.sigrecord:
    mov eax,[visStart]
    mov [paintedVisStart],eax
    mov eax,[visEnd]
    mov [paintedVisEnd],eax
    call VisTerminalCount
    mov [visTerminalPainted],eax
    call NowUs
    sub rax,[rbp-336]
    lock inc qword [paintCount]
    lock add [paintUs],rax
    cmp rax,[paintMaxUs]
    jbe .paintmaxok
    mov [paintMaxUs],rax
.paintmaxok:
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_paint_off
    call ProfilePaint
.profile_paint_off:
%endif
    ; v25 : log coordonnees cellules quand la geometrie a change
    ; (paintCellsLogged=1 pose par la boucle, remis a 0 apres log ;
    ; le reset ci-dessus a .paintlog arme le prochain log)
    cmp qword [rbp-352],0
    jne .cellslogdone
    cmp dword [paintCellsLogged],1
    jne .cellslogdone
    mov dword [paintCellsLogged],2
    lea rcx,[szFmtPaintCells]
    mov edx,[paintFirstX]
    mov r8d,[paintFirstY]
    mov r9d,[paintLastX]
    mov eax,[paintLastY]
    mov [rsp+32],rax
    mov eax,[gridStartX]
    mov [rsp+40],rax
    mov eax,[rbp-320]
    mov [rsp+48],rax
    mov eax,[rbp-316]
    mov [rsp+56],rax
    mov eax,[rbp-312]
    mov [rsp+64],rax
    mov eax,[rbp-308]
    mov [rsp+72],rax
    mov rax,[rbp-352]
    mov [rsp+80],rax
    call LogFmt10
.cellslogdone:
    ; V91 : final only after an eligible PRE-paint snapshot, successful
    ; transfers and whole-client BitBlt, and identical POST-paint state.
    ; Visible ready count excludes off-client margin pixels; total is the
    ; published window (including margins). Refusals are terminal too.
    cmp dword [rbp-632],1
    jne .finaldone
    cmp dword [rbp-636],0
    jne .finaldone
    ; A reentrant resize must not certify the old client dimensions.
    mov rcx,[rbp-8]
    lea rdx,[rbp-192]
    call GetClientRect
    test eax,eax
    jz .finaldone
    mov eax,[rbp-192+8]
    cmp eax,[rbp-24]
    jne .finaldone
    mov eax,[rbp-192+12]
    cmp eax,[rbp-32]
    jne .finaldone
    lea rcx,[rbp-624]
    call PaintFinalSnapshot
    test eax,eax
    jz .finaldone
    lea rcx,[rbp-560]
    lea rdx,[rbp-624]
    call PaintFinalMatch
    test eax,eax
    jz .finaldone
    mov eax,[rbp-560+PFINAL91_END]
    sub eax,[rbp-560+PFINAL91_START]
    cmp eax,[paintVisTotal]
    jne .finaldone
    mov eax,[rbp-560+PFINAL91_GEN]
    mov [finalPaintGen],eax
    lea rcx,[szFmtPaintFinal]
    mov edx,[rbp-560+PFINAL91_GEN]
    mov r8,[paintCount]
    mov r9d,[paintVisReady]
    mov eax,[paintVisTotal]
    mov [rsp+32],rax
    mov eax,[rbp-560+PFINAL91_DONE]
    mov [rsp+40],rax
    mov eax,[rbp-560+PFINAL91_FAIL]
    mov [rsp+48],rax
    call LogFmt6
.finaldone:
    mov rcx,[rbp-8]
    lea rdx,[rbp-448]
    call EndPaint
    lock dec dword [paintActive]
    leave
    ret

; WheelTarget(rcx=lParam packed SCREEN POINT) -> tree/grid HWND or 0.
; Signed coordinates cover monitors left/above the primary. GetCapture
; is only queried, never changed. No focus or mouse capture manipulation.
WheelTarget:
    push rbp
    mov rbp,rsp
    sub rsp,96
    movsx eax,cx
    mov [rbp-8],eax
    shr rcx,16
    movsx eax,cx
    mov [rbp-12],eax
    mov qword [rbp-24],0
.try:
    mov rcx,[hwndTree]
    cmp qword [rbp-24],0
    je .handle
    mov rcx,[hwndGrid]
.handle:
    test rcx,rcx
    jz .next
    mov [rbp-32],rcx
    lea rdx,[rbp-48]
    call GetWindowRect
    test eax,eax
    jz .next
    mov eax,[rbp-8]
    cmp eax,[rbp-48]
    jl .next
    cmp eax,[rbp-40]
    jge .next
    mov eax,[rbp-12]
    cmp eax,[rbp-44]
    jl .next
    cmp eax,[rbp-36]
    jge .next
    mov rax,[rbp-32]
    leave
    ret
.next:
    inc qword [rbp-24]
    cmp qword [rbp-24],2
    jb .try
    xor eax,eax
    leave
    ret

GridProc:
    push rbp
    mov rbp,rsp
    sub rsp,672
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    cmp edx,0x000F
    je .paint
    cmp edx,0x0005
    je .gsize
    cmp edx,WM_ERASEBKGND
    je .erase
    cmp edx,WM_APP_THUMB
    je .thumb
    cmp edx,WM_MOUSEWHEEL
    je .wheel
    cmp edx,WM_MOUSEMOVE
    je .mousemove
    cmp edx,0x0201
    je .click
    cmp edx,WM_LBUTTONUP
    je .lup
    cmp edx,0x0215
    je .disarmdrag              ; WM_CAPTURECHANGED (capture systeme/OLE, jamais la notre)
    cmp edx,WM_MOUSELEAVE
    je .disarmdrag
    cmp edx,WM_KILLFOCUS
    je .disarmdrag
    cmp edx,0x0203
    je .dbl
    cmp edx,WM_VSCROLL
    je .vscroll
    cmp edx,WM_KEYDOWN
    je .keydown
    cmp edx,0x0113
    je .gtimer
    jmp .def
.erase:
    mov eax,1
    leave
    ret
.gsize:
    ; v12 : la grille recalcule colonnes/lignes/scroll max/scrollbar sur
    ; sa vraie largeur des le redimensionnement et le journalise si ca
    ; change, repaint complet sans erase (pas de clignotement : double
    ; buffer + WM_ERASEBKGND neutralise).
    call RecalcGrid
    mov rcx,[rbp-8]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
    xor eax,eax
    leave
    ret
.mousemove:
    ; v38 drag : candidat arme au clic, seuil 4 px franchi bouton
    ; enfonce => DoDragDrop (boucle modale OLE). Sous le seuil, rien :
    ; clic, selection et double-clic intacts. Post-v44 : aucune
    ; capture souris (seuil intra-fenetre) ; bouton relache vu ici ou
    ; sortie de grille (WM_MOUSELEAVE) desarme le candidat.
    cmp dword [dragCandidate],0
    je .mmfocus
    mov rax,[rbp-24]
    test eax,MK_LBUTTON
    jnz .mmdragcheck
    mov dword [dragCandidate],0
    jmp .mmfocus
.mmdragcheck:
    mov rax,[rbp-32]
    movsx rcx,ax
    shr rax,16
    movsx rdx,ax
    sub ecx,[dragStartX]
    sub edx,[dragStartY]
    call DragThresholdExceeded
    test eax,eax
    jz .mmfocus
    mov dword [dragCandidate],0
    mov rcx,[rbp-8]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
    call StartDrag
    xor eax,eax
    leave
    ret
.mmfocus:
    ; Mouse wheel routing is by pointer in the queue, not focus stealing.
.mmdone:
    xor eax,eax
    leave
    ret
.gtimer:
    ; Post-v44 : AUCUN watchdog capture ici. L'application ne pose
    ; jamais de capture souris ; une capture sur la grille appartient
    ; au systeme (tracking scrollbar WS_VSCROLL) ou a OLE, la liberer
    ; depuis ce timer 16 ms cassait le scroll en cours en boucle
    ; (log v44, grappes de "capture coincee liberee"). Le candidat
    ; drag se desarme sur relache/sortie/focus/Echap/dossier.
    ; coalescence : zone sale unie toutes les 16 ms ; v24 drapeau
    ; needPaint (pose par les workers) consomme toutes les ~96 ms en
    ; invalidation COMPLETE : repeinture progressive garantie meme si
    ; une cellule a ete decodee hors fenetre visible du moment.
    inc dword [paintTick]
    cmp dword [paintTick],6
    jb .gtdirty
    mov dword [paintTick],0
    cmp dword [needPaint],0
    je .gtdirty
    mov dword [needPaint],0
    ; v27 : invalidation complete seulement si l'ecran changerait
    ; (signature visible) ; sinon supprimee et comptee. Le partiel
    ; dirtyRect ci-dessous reste arme dans tous les cas.
    call PaintVisChanged
    test eax,eax
    jnz .gtfull
    lock inc qword [paintSuppressed]
    jmp .gtdirty
.gtfull:
    mov dword [dirtyValid],0
    mov rcx,[rbp-8]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
    jmp .gtdone
.gtdirty:
    cmp dword [dirtyValid],0
    je .gtdone
    mov dword [dirtyValid],0
    mov rcx,[rbp-8]
    lea rdx,[dirtyRect]
    xor r8d,r8d
    call InvalidateRect
.gtdone:
    xor eax,eax
    leave
    ret
.paint:
    mov rcx,[rbp-8]
    call PaintGrid
    xor eax,eax
    leave
    ret
.thumb:
    cmp qword [rbp-24],0
    jne .cell
    ; v24 : batch/fin de decodage = peinture finale COMPLETE garantie.
    ; Avant : UpdateStatus seul, la grille n'etait jamais repeinte.
    ; v27 : batch intermediaire (decodage en cours) = simple armement
    ; needPaint, la coalescence 96 ms decide par signature ; batch
    ; final (plus aucun decodage actif) = invalidation complete sauf
    ; si la finale de cette generation est deja peinte a signature
    ; egale (les 4 workers + le perf postent chacun un batch final).
    call UpdateStatus
    cmp dword [activeDecode],0
    jne .batchdefer
    mov eax,[generation]
    cmp eax,[finalPaintGen]
    jne .batchfinal
    call PaintVisChanged
    test eax,eax
    jnz .batchfinal
    lock inc qword [paintSuppressed]
    mov dword [needPaint],0
    xor eax,eax
    leave
    ret
.batchdefer:
    mov dword [needPaint],1
    xor eax,eax
    leave
    ret
.batchfinal:
    mov dword [needPaint],0
    mov dword [dirtyValid],0
    mov rcx,[rbp-8]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
    xor eax,eax
    leave
    ret
.cell:
    mov rcx,[rbp-8]
    lea rdx,[rbp-192]
    call GetClientRect
    mov rcx,[rbp-192+8]
    call Cols
    mov [rbp-64],rax
    mov rax,[rbp-24]
    dec rax
    xor edx,edx
    div qword [rbp-64]
    mov [rbp-72],rax
    mov [rbp-80],rdx
    mov rax,rdx
    mov ecx,[thumbSize]
    add ecx,CELL_W_EXTRA
    imul rax,rcx
    mov ecx,[gridStartX]
    add rax,rcx
    lea rdi,[rbp-256]
    mov [rdi],eax
    mov ecx,[thumbSize]
    add ecx,CELL_W_EXTRA
    add eax,ecx
    mov [rdi+8],eax
    mov rax,[rbp-72]
    mov ecx,[thumbSize]
    add ecx,CELL_H_EXTRA
    imul rax,rcx
    sub eax,[scrollY]
    add rax,GRID_MARGIN
    mov [rdi+4],eax
    mov ecx,[thumbSize]
    add ecx,CELL_H_EXTRA
    add eax,ecx
    mov [rdi+12],eax
    cmp dword [rdi+12],0
    jl .cellskip
    mov eax,[rbp-192+12]
    cmp [rdi+4],eax
    jg .cellskip
    jmp .cellunion
.cellskip:
    ; cellule terminee hors client au moment du message : le partiel
    ; ne la couvrira pas, forcer la prochaine complete (v27)
    mov dword [paintForce],1
    mov dword [needPaint],1
    jmp .thumbdone
.cellunion:
    cmp dword [dirtyValid],0
    jne .union
    mov eax,[rdi]
    mov [dirtyRect],eax
    mov eax,[rdi+4]
    mov [dirtyRect+4],eax
    mov eax,[rdi+8]
    mov [dirtyRect+8],eax
    mov eax,[rdi+12]
    mov [dirtyRect+12],eax
    mov dword [dirtyValid],1
    jmp .thumbdone
.union:
    mov eax,[rdi]
    cmp eax,[dirtyRect]
    jge .u2
    mov [dirtyRect],eax
.u2:
    mov eax,[rdi+4]
    cmp eax,[dirtyRect+4]
    jge .u3
    mov [dirtyRect+4],eax
.u3:
    mov eax,[rdi+8]
    cmp eax,[dirtyRect+8]
    jle .u4
    mov [dirtyRect+8],eax
.u4:
    mov eax,[rdi+12]
    cmp eax,[dirtyRect+12]
    jle .thumbdone
    mov [dirtyRect+12],eax
.thumbdone:
    xor eax,eax
    leave
    ret
.wheel:
    ; Also cover direct/synchronously delivered wheel messages.
    call GetCapture
    test rax,rax
    jnz .wheelhere
    mov rcx,[rbp-32]
    call WheelTarget
    test rax,rax
    jz .wheeldone
    cmp rax,[hwndGrid]
    je .wheelhere
    mov rcx,rax
    mov edx,WM_MOUSEWHEEL
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call SendMessageA
    jmp .wheeldone
.wheelhere:
    mov rax,[rbp-24]
    shr rax,16
    movsx rax,ax
    mov [rbp-40],rax
    mov rax,[rbp-24]
    and eax,8
    jnz .zoom
    ; v38 scroll molette proportionnel au delta, au pixel : un cran
    ; (120) = 3 lignes, les molettes haute resolution (delta 15/30...)
    ; defilent en douceur sans perte, reste conserve en numerateur.
    mov ecx,[thumbSize]
    add ecx,CELL_H_EXTRA
    imul rcx,3
    mov rax,[rbp-40]
    imul rax,rcx
    movsxd rcx,dword [wheelRem]
    add rax,rcx
    mov [rbp-48],rax
    mov ecx,120
    cqo
    idiv rcx                    ; rax = pixels, rdx = reste numerateur
    mov [wheelRem],edx
    mov [rbp-64],rax
    mov eax,[scrollY]
    mov [rbp-72],rax
    sub rax,[rbp-64]
    mov rcx,rax
    call ApplyScroll
    mov eax,[scrollY]
    cmp rax,[rbp-72]
    jne .wheeldone              ; scroll a bouge (episode anomalie rearme dans ApplyScroll)
    cmp qword [rbp-64],0
    je .wheeldone               ; delta haute resolution accumule, pas encore un pixel
    cmp dword [maxScrollY],0
    je .wheeldone               ; tout tient dans la fenetre, rien a defiler
    ; Post-v44 : butee normale silencieuse (log v44 : 92/92 des
    ; "molette bloquee" etaient scrollY=0 delta>0 ou
    ; scrollY=maxScrollY delta<0). Pixels demandes [rbp-64] > 0 =
    ; vers le haut, < 0 = vers le bas.
    cmp qword [rbp-64],0
    jg .wboundup
    mov eax,[scrollY]
    cmp eax,[maxScrollY]
    jae .wheeldone              ; deja en bas : fin de scroll normale
    jmp .wheelstuck
.wboundup:
    cmp dword [scrollY],0
    jle .wheeldone              ; deja en haut : fin de scroll normale
.wheelstuck:
    ; Sans effet alors qu'il reste de la course : anomalie reelle,
    ; journalisee une seule fois par episode (rearmee quand scrollY
    ; bouge, voir ApplyScroll/UpdateScroll).
    cmp dword [wheelStuckLogged],0
    jne .wheeldone
    mov dword [wheelStuckLogged],1
    lea rcx,[szFmtWheelStuck]
    mov rdx,[rbp-40]
    mov r8d,[scrollY]
    mov r9d,[maxScrollY]
    mov eax,[count]
    mov [rsp+32],rax
    mov eax,[dragCandidate]
    mov [rsp+40],rax
    call LogFmt5
.wheeldone:
    xor eax,eax
    leave
    ret
.zoom:
    ; v38 Ctrl+molette : zoom proportionnel accumule, 16 px par cran
    movsxd rax,dword [zoomRem]
    add rax,[rbp-40]
    mov [rbp-48],rax
    mov ecx,120
    cqo
    idiv rcx
    mov [zoomRem],edx
    test rax,rax
    jz .zdone
    imul rax,16
    add eax,[thumbSize]
.zclamp:
    cmp eax,64
    jge .z2
    mov eax,64
.z2:
    cmp eax,256
    jle .z3
    mov eax,256
.z3:
    cmp eax,[thumbSize]
    je .zdone
    mov ecx,eax
    call StartZoomScan
.zdone:
.inv:
    call UpdateScroll
    mov rcx,[rbp-8]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
    xor eax,eax
    leave
    ret
.click:
    mov dword [dragCandidate],0
    mov rcx,[rbp-8]
    call SetFocus
    mov rax,[rbp-32]
    movsx rcx,ax
    shr rax,16
    movsx rdx,ax
    mov [rbp-40],rcx
    mov [rbp-48],rdx
    mov rcx,[rbp-8]
    lea rdx,[rbp-128]
    call GetClientRect
    mov ecx,[rbp-128+8]
    call Cols
    mov [rbp-56],rax
    mov eax,[thumbSize]
    add eax,CELL_W_EXTRA
    mov [rbp-64],rax
    mov eax,[thumbSize]
    add eax,CELL_H_EXTRA
    mov [rbp-72],rax
    mov rax,[rbp-40]
    mov ecx,[gridStartX]
    sub rax,rcx
    js .inv2
    xor edx,edx
    div qword [rbp-64]
    cmp rax,[rbp-56]
    jae .inv2
    mov [rbp-80],rax
    mov rax,[rbp-48]
    add eax,[scrollY]
    sub rax,GRID_MARGIN
    js .inv2
    xor edx,edx
    div qword [rbp-72]
    imul rax,[rbp-56]
    add rax,[rbp-80]
    cmp eax,[count]
    jae .inv2
    mov [selIndex],eax
    ; v38 : arme le candidat drag (seuil verifie au WM_MOUSEMOVE).
    ; Post-v44 : pas de SetCapture (seuil 4 px intra-fenetre, la
    ; capture sur la grille est celle du systeme pour la scrollbar).
    ; TrackMouseEvent arme WM_MOUSELEAVE : sortie de grille bouton
    ; enfonce = candidat desarme, aucun drag perime au retour.
    mov eax,[rbp-40]
    mov [dragStartX],eax
    mov eax,[rbp-48]
    mov [dragStartY],eax
    mov dword [dragCandidate],1
    lea rdi,[rbp-288]           ; TRACKMOUSEEVENT 24 octets, cadre 320
    mov dword [rdi],24          ; cbSize
    mov dword [rdi+4],TME_LEAVE
    mov rax,[rbp-8]
    mov [rdi+8],rax             ; hwndTrack = grille
    mov dword [rdi+16],0        ; dwHoverTime
    lea rcx,[rbp-288]
    call TrackMouseEvent
.inv2:
    mov rcx,[rbp-8]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
    xor eax,eax
    leave
    ret
.disarmdrag:
    ; WM_CAPTURECHANGED / WM_MOUSELEAVE / WM_KILLFOCUS : candidat
    ; drag desarme, rien d'autre (aucune capture a liberer, elle
    ; n'est jamais la notre).
    mov dword [dragCandidate],0
    xor eax,eax
    leave
    ret
.lup:
    ; relache sous le seuil : simple clic, candidat desarme
    mov dword [dragCandidate],0
    xor eax,eax
    leave
    ret
.dbl:
    mov dword [dragCandidate],0
    lea rcx,[rbp-608]
    call InventoryCopySelectedPath
    test eax,eax
    jz .inv
    lea rax,[rbp-608]
    mov [rbp-40],rax
    ; revue secu : jamais ShellExecute sur executable/script
    ; (dernier point, casse ignoree, voir securite.inc).
    mov rcx,rax
    call IsBlockedExtension
    test eax,eax
    jnz .blockedopen
    xor ecx,ecx
    lea rdx,[szOpen]
    mov r8,[rbp-40]
    xor r9d,r9d
    mov qword [rsp+32],0
    mov qword [rsp+40],SW_SHOW
    call ShellExecuteA
    xor eax,eax
    leave
    ret
.blockedopen:
    lea rcx,[szFmtBlockedOpen]
    mov rdx,[rbp-40]
    xor r8d,r8d
    call LogFmt2                ; refus journalise, rien n'est lance
    xor eax,eax
    leave
    ret
.vscroll:
    mov rax,[rbp-24]
    mov [rbp-40],rax
    and eax,0xFFFF
    mov [rbp-48],rax
    mov ecx,[thumbSize]
    add ecx,CELL_H_EXTRA
    mov [rbp-56],rcx
    mov rcx,[rbp-8]
    lea rdx,[rbp-128]
    call GetClientRect
    mov eax,[rbp-128+12]
    sub rax,[rbp-56]
    jns .pageok2
    mov rax,[rbp-56]
.pageok2:
    mov [rbp-64],rax
    mov rax,[rbp-48]
    cmp eax,0
    je .vslineup
    cmp eax,1
    je .vslinedown
    cmp eax,2
    je .vspageup
    cmp eax,3
    je .vspagedown
    cmp eax,4
    je .vsthumb
    cmp eax,5
    je .vsthumb
    cmp eax,6
    je .vstop
    cmp eax,7
    je .vsbottom
    xor eax,eax
    leave
    ret
.vslineup:
    mov eax,[scrollY]
    sub rax,[rbp-56]
    jmp .vsapply
.vslinedown:
    mov eax,[scrollY]
    add rax,[rbp-56]
    jmp .vsapply
.vspageup:
    mov eax,[scrollY]
    sub rax,[rbp-64]
    jmp .vsapply
.vspagedown:
    mov eax,[scrollY]
    add rax,[rbp-64]
    jmp .vsapply
.vsthumb:
    lea rdi,[rbp-256]
    mov dword [rdi],28
    mov dword [rdi+4],0x10      ; SIF_TRACKPOS
    mov rcx,[rbp-8]
    mov edx,SB_VERT
    lea r8,[rbp-256]
    call GetScrollInfo
    test eax,eax
    jz .vsthumb16
    mov eax,[rbp-256+24]        ; nTrackPos 32 bits
    jmp .vsapply
.vsthumb16:
    mov rax,[rbp-40]
    shr rax,16
    and eax,0xFFFF
    jmp .vsapply
.vstop:
    xor eax,eax
    jmp .vsapply
.vsbottom:
    mov eax,[maxScrollY]
.vsapply:
    mov rcx,rax
    call ApplyScroll
    xor eax,eax
    leave
    ret
.keydown:
    cmp r8d,VK_ESCAPE
    jne .keygo
    mov dword [dragCandidate],0
.keygo:
    mov rax,[rbp-24]
    mov [rbp-40],rax
    call UpdateScroll
    mov ecx,[thumbSize]
    add ecx,CELL_H_EXTRA
    mov [rbp-56],rcx
    mov rax,[rbp-40]
    cmp eax,VK_DOWN
    je .kdown
    cmp eax,VK_UP
    je .kup
    cmp eax,VK_RIGHT
    je .kright
    cmp eax,VK_LEFT
    je .kleft
    cmp eax,VK_NEXT
    je .knext
    cmp eax,VK_PRIOR
    je .kprior
    cmp eax,VK_HOME
    je .khome
    cmp eax,VK_END
    je .kend
    jmp .def
.kdown:
    mov eax,[gridCols]
    jmp .kmove
.kup:
    mov eax,[gridCols]
    neg eax
    jmp .kmove
.kright:
    mov eax,1
    jmp .kmove
.kleft:
    mov eax,-1
.kmove:
    mov [rbp-64],rax
    cmp dword [count],0
    je .kdone
    cmp dword [selIndex],0
    jge .ksel
    mov dword [selIndex],0
    jmp .kvis
.ksel:
    mov eax,[selIndex]
    add rax,[rbp-64]
    cmp rax,0
    jge .klo
    xor eax,eax
.klo:
    cmp eax,[count]
    jl .khi
    mov eax,[count]
    dec eax
.khi:
    mov [selIndex],eax
.kvis:
    call EnsureVisible
    mov rcx,[rbp-8]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
.kdone:
    xor eax,eax
    leave
    ret
.knext:
    mov eax,[scrollY]
    mov ecx,[gridPageRows]
    imul rcx,[rbp-56]
    add rax,rcx
    mov rcx,rax
    call ApplyScroll
    xor eax,eax
    leave
    ret
.kprior:
    mov eax,[scrollY]
    mov ecx,[gridPageRows]
    imul rcx,[rbp-56]
    sub rax,rcx
    mov rcx,rax
    call ApplyScroll
    xor eax,eax
    leave
    ret
.khome:
    xor ecx,ecx
    call ApplyScroll
    xor eax,eax
    leave
    ret
.kend:
    mov ecx,[maxScrollY]
    call ApplyScroll
    xor eax,eax
    leave
    ret
.def:
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call DefWindowProcA
    leave
    ret

UpdateStatus:
    push rbp
    mov rbp,rsp
    sub rsp,640
    ; statut explicite pendant un blocage declare : prefixe BLOQUE
    ; en tete (visible meme si la barre tronque la fin), compteurs
    ; conserves. Appele uniquement depuis l'UI (timer/message).
    cmp dword [closing],0
    jne .normal
    cmp dword [blockedGen],0
    je .normal
    cmp dword [activeDecode],0
    je .normal
    lea rcx,[rbp-512]
    lea rdx,[szFmtStatusBlocked]
    mov r8d,[activeDecode]
    mov r9d,[count]
    mov eax,[readyCount]
    mov [rsp+32],rax
    mov eax,[failCount]
    mov [rsp+40],rax
    lea rax,[curDir]
    mov [rsp+48],rax
    call wsprintfA
    jmp .show
.normal:
    mov eax,[droppedCount]
    or eax,[inventoryAllocFailed]
    or eax,[longPathCount]
    or eax,[scanUnicodeCount]
    or eax,[scanReparseCount]
    or eax,[scanDirErrorCount]
    or eax,[scanDepthCount]
    jz .full
    ; Erreur de capacite visible en tete, prioritaire sur les mesures
    ; de vitesse. Le statut BLOQUE conserve sa priorite.
    lea rcx,[rbp-512]
    lea rdx,[szFmtStatusLimit]
    mov r8d,[count]
    mov r9d,[droppedCount]
    mov eax,[inventoryAllocFailed]
    mov [rsp+32],rax
    mov eax,[longPathCount]
    mov [rsp+40],rax
    mov eax,[scanUnicodeCount]
    mov [rsp+48],rax
    mov eax,[scanReparseCount]
    mov [rsp+56],rax
    mov eax,[scanDirErrorCount]
    mov [rsp+64],rax
    mov eax,[scanDepthCount]
    mov [rsp+72],rax
    call wsprintfA
    jmp .show
.full:
    cmp dword [scanAppendActive],0
    je .completedstatus
    lea rcx,[rbp-512]
    lea rdx,[szFmtStatusScanning]
    mov r8d,[count]
    mov r9d,[readyCount]
    mov eax,[failCount]
    mov [rsp+32],rax
    call wsprintfA
    jmp .show
.completedstatus:
    lea rcx,[rbp-512]
    lea rdx,[szFmtStatus]
    mov r8d,[count]
    mov r9d,[readyCount]
    mov eax,[failCount]
    mov [rsp+32],rax
    mov eax,[scanMs]
    mov [rsp+40],rax
    xor eax,eax
    cmp qword [decodeStart],0
    je .persec
    push rcx
    push rdx
    push r8
    push r9
    call GetTickCount64
    sub rax,[decodeStart]
    cmp rax,86400000
    ja .badtime
    test rax,rax
    jz .badtime
    mov rcx,rax
    mov eax,[doneCount]
    imul rax,1000
    xor edx,edx
    div rcx
    jmp .gottime
.badtime:
    xor eax,eax
.gottime:
    mov [rbp-520],rax
    pop r9
    pop r8
    pop rdx
    pop rcx
    mov rax,[rbp-520]
.persec:
    mov [rsp+48],rax
    lea rax,[curDir]
    mov [rsp+56],rax
    call wsprintfA
.show:
    mov rcx,[hwndStatus]
    lea rdx,[rbp-512]
    call SetWindowTextA
    leave
    ret

Layout:
    push rbp
    mov rbp,rsp
    sub rsp,192
    mov [rbp-8],rcx
    lea rdx,[rbp-64]
    call GetClientRect
    mov eax,[rbp-64+8]
    mov [rbp-16],rax
    mov eax,[rbp-64+12]
    mov [rbp-24],rax
    ; hauteur utile enfants : client - barre haut 36 - statut 28, bornee >= 0
    mov rax,[rbp-24]
    sub rax,36+28
    jns .hok
    xor eax,eax
.hok:
    mov [rbp-32],rax
    ; largeur grille : tout a droite de l'arbre (304) jusqu'au bord, bornee
    mov rax,[rbp-16]
    sub rax,304
    jns .wok
    xor eax,eax
.wok:
    mov [rbp-40],rax
    cmp qword [hwndTree],0
    je .notree
    mov rcx,[hwndTree]
    xor edx,edx
    mov r8,36
    mov r9,300
    mov rax,[rbp-32]
    mov [rsp+32],rax
    mov qword [rsp+40],1
    call MoveWindow
.notree:
    cmp qword [hwndGrid],0
    je .nogrid
    mov rcx,[hwndGrid]
    mov edx,304
    mov r8,36
    mov r9,[rbp-40]
    mov rax,[rbp-32]
    mov [rsp+32],rax
    mov qword [rsp+40],1
    call MoveWindow
    ; v14 : repaint SYNCHRONE complet apres redimensionnement.
    ; InvalidateRect seul laissait l'ancien dessin affiche (v13 : calcul
    ; 8 colonnes, dessin 5). RDW_INVALIDATE|RDW_UPDATENOW force le
    ; WM_PAINT immediat, PaintGrid blitte toute la zone client.
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    mov r9,0x0101
    call RedrawWindow
.nogrid:
    cmp qword [hwndStatus],0
    je .nostat
    mov rcx,[hwndStatus]
    xor edx,edx
    mov r8,[rbp-24]
    sub r8,28
    jns .syok
    xor r8d,r8d
.syok:
    mov r9,[rbp-16]
    sub r9,40
    jns .swok
    xor r9d,r9d
.swok:
    mov qword [rsp+32],28
    mov qword [rsp+40],1
    call MoveWindow
.nostat:
    ; v10 : mesurer la grille REELLE apres MoveWindow (pas la taille
    ; demandee) et journaliser les colonnes calculees sur cette largeur.
    ; Capture v9 : grille ~1080 px dans une fenetre de 1920, 5 colonnes,
    ; grande bande grise a droite alors que Layout demandait client-304.
    mov qword [rbp-88],0
    mov qword [rbp-96],0
    mov qword [rbp-104],0
    cmp qword [hwndGrid],0
    je .loggeom
    mov rcx,[hwndGrid]
    lea rdx,[rbp-80]
    call GetClientRect
    mov eax,[rbp-80+8]
    mov [rbp-88],rax
    mov eax,[rbp-80+12]
    mov [rbp-96],rax
    mov rcx,[rbp-88]
    call Cols
    mov [rbp-104],rax
    mov [gridCols],eax
    call RecalcGrid
.loggeom:
    lea rcx,[szFmtGeom]
    mov edx,[rbp-16]
    mov r8d,[rbp-24]
    mov r9d,[rbp-88]
    mov eax,[rbp-96]
    mov [rsp+32],rax
    mov eax,[rbp-104]
    mov [rsp+40],rax
    call LogFmt5
    leave
    ret

WndProc:
    push rbp
    mov rbp,rsp
    sub rsp,576
    mov [rbp-440],rdi           ; preserve across all callback paths
    mov [rbp-8],rcx
    mov [rbp-16],rdx
    mov [rbp-24],r8
    mov [rbp-32],r9
    cmp edx,0x0002
    je .destroy
    cmp edx,0x0005
    je .size
    cmp edx,0x004E
    je .notify
    cmp edx,WM_APP_SCAN_DONE
    je .scandone
    cmp edx,WM_APP_BLOCKED
    je .blockedmsg
    cmp edx,WM_APP_TREE_BATCH88
    je .treebatch
    cmp edx,0x0113
    je .timer
    cmp edx,0x000F
    je .paint
    cmp edx,WM_ERASEBKGND
    je .erase
    cmp edx,WM_MOUSEWHEEL
    je .wheelmain
    cmp edx,0x0111
    je .command
    jmp .def
.treebatch:
    mov rcx,[rbp-24]
    call TreeConsume88
    xor eax,eax
    jmp .return
.command:
    mov rax,[rbp-24]
    and eax,0xFFFF
    cmp eax,1006
    je .recursive
    cmp eax,1004
    jne .def
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
    xor eax,eax
    jmp .return
.recursive:
    mov rcx,[hwndRecurse]
    mov edx,BM_GETCHECK
    xor r8d,r8d
    xor r9d,r9d
    call SendMessageA
    and eax,1
    cmp eax,[recurseEnabled]
    je .recursiveDone
    mov [recurseEnabled],eax
    call StartScan
.recursiveDone:
    xor eax,eax
    jmp .return
.erase:
    mov eax,1
    jmp .return
.wheelmain:
    ; Native tree can bubble WM_MOUSEWHEEL at a boundary. Never route
    ; it into the grid when the pointer is on the tree or toolbar.
    call GetCapture
    test rax,rax
    jnz .wheelmain_done
    mov rcx,[rbp-32]
    call WheelTarget
    cmp rax,[hwndGrid]
    jne .wheelmain_done
    test rax,rax
    jz .wheelmain_done
    mov rcx,rax
    mov edx,WM_MOUSEWHEEL
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call SendMessageA
.wheelmain_done:
    xor eax,eax
    jmp .return
.destroy:
    ; fermeture propre meme avec workers bloques, ordre garanti :
    ; 1. closing pose d'abord : watchdog et scan cessent d'emettre,
    ;    aucun nouveau scan, statut BLOQUE leve.
    ; 2. generation incrementee : les workers sains sortent apres
    ;    leur fichier courant, les bloques restent coinces.
    ; 3. bilan partiel de fermeture (revendication unique : aucun
    ;    doublon si le watchdog l'a deja emis au blocage).
    ; 4. attente bornee : watchdog arrete (700 ms max, son cycle est
    ;    500 ms) et grace des workers sains (500 ms max, aucune
    ;    grace si blocage declare : ils sont coinces depuis >= 10 s).
    ; 5. ligne finale avec workers restants, puis PostQuitMessage ;
    ;    la boucle de messages appelle ExitProcess, qui termine les
    ;    workers bloques avec le processus (aucun TerminateThread).
    mov dword [closing],1
    lock inc dword [generation]
    call WorkerWakeAll
    mov rcx,[cacheAsyncEvent]
    test rcx,rcx
    jz .asyncstop
    call SetEvent
.asyncstop:
    lea rcx,[szMotifClose]
    call LogPartialPerf
    call GetTickCount64
    mov [rbp-408],rax           ; debut attente fermeture
.waitclose:
    call GetTickCount64
    sub rax,[rbp-408]
    mov [rbp-416],rax           ; ecoule ms
    mov qword [rbp-424],0       ; watchdogOk
    cmp dword [watchdogStarted],0
    je .watchok
    cmp dword [watchdogDone],0
    jne .watchok
    cmp qword [rbp-416],CLOSE_WATCHDOG_WAIT_MS
    jb .watchcheckdone
.watchok:
    mov qword [rbp-424],1
.watchcheckdone:
    mov qword [rbp-432],0       ; workersOk
    cmp dword [workersActive],0
    je .workersok
    cmp dword [blockedGen],0
    jne .workersok              ; bloques declares : sortie sans grace
    cmp qword [rbp-416],CLOSE_WORKER_GRACE_MS
    jb .workerscheckdone
.workersok:
    mov qword [rbp-432],1
.workerscheckdone:
    cmp qword [cacheAsyncThread],0
    je .asyncclosed
    cmp dword [cacheAsyncDone],0
    jne .asyncclosed
    cmp qword [rbp-416],CLOSE_WORKER_GRACE_MS
    jb .waitsleep
.asyncclosed:
    cmp qword [rbp-424],0
    je .waitsleep
    cmp qword [rbp-432],0
    jne .waitdone
.waitsleep:
    mov ecx,5
    call Sleep
    jmp .waitclose
.waitdone:
%ifdef PROFILE_BUILD
    cmp dword [profileEnabled],0
    je .profile_close_off
    cmp dword [workersActive],0
    jne .profile_close_off
    cmp dword [scanLock],0
    jne .profile_close_off
    cmp dword [paintActive],0
    jne .profile_close_off
    call ProfileLog
.profile_close_off:
%endif
    mov eax,[watchdogDone]
    cmp dword [watchdogStarted],0
    jne .watchflag
    mov eax,1                   ; jamais demarre = rien a attendre
.watchflag:
    mov rdx,rax
    mov r8d,[workersActive]
    lea rcx,[szFmtClose]
    call LogFmt2
    xor ecx,ecx
    call PostQuitMessage
    xor eax,eax
    jmp .return
.size:
    mov rcx,[rbp-8]
    call Layout
    ; v10 : repeindre tout le parent (sans erase) pour effacer toute
    ; bande grise residuelle hors grille apres redimensionnement.
    mov rcx,[rbp-8]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
    xor eax,eax
    jmp .return
.blockedmsg:
    ; declaration/levee de blocage par le watchdog : statut immediat,
    ; voyant recalcule au prochain timer 500 ms au plus tard.
    call UpdateStatus
    xor eax,eax
    jmp .return
.scandone:
    mov eax,[generation]
    cmp rax,[rbp-24]
    jne .scanignored
    call UpdateStatus
    mov dword [logCols],-1
    call RecalcGrid
    cmp qword [rbp-32],1        ; completion, not partial scan notification
    jne .paintscan
    mov eax,[generation]
    cmp rax,[rbp-24]
    jne .scanignored
    cmp eax,[zoomApplyGen]
    jne .clearanchor
    mov ecx,[zoomApplyIndex]
    mov edx,[gridCols]
    mov r8d,[zoomApplyOffset]
    mov r9d,[zoomApplyOldH]
    mov eax,[thumbSize]
    add eax,CELL_H_EXTRA
    mov [rsp+32],rax
    call ThumbZoomScroll
    mov ecx,eax
    call ApplyScroll
.clearanchor:
    mov dword [zoomApplyGen],0
    mov dword [scanReqAnchorValid],0
    mov eax,[generation]
    cmp rax,[rbp-24]
    jne .scanignored
    mov [uiScanDoneGen],eax      ; only full accepted UI completion
.paintscan:
    ; Force the first partial paint on the UI thread, not in the scanner.
    ; Subsequent batches coalesce through InvalidateRect.
    cmp qword [rbp-32],0
    jne .paintinvalidate
    cmp dword [queueCount],0
    jne .paintinvalidate
    cmp dword [count],0
    je .paintinvalidate
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    mov r9d,0x0101 ; RDW_INVALIDATE|RDW_UPDATENOW
    call RedrawWindow
    jmp .scanignored
.paintinvalidate:
    ; Async scan completion must not steal keyboard focus from tree.
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
.scanignored:
    xor eax,eax
    jmp .return
.timer:
    ; v10 auto-correction geometrie : toutes les 500 ms, verifier que la
    ; fenetre grille occupe bien client-304 x client-64 ; sinon relancer
    ; Layout. Capture v9 : grille figee a ~1080 px dans 1920 malgre un
    ; Layout correct sur le papier ; ce controle garantit le remplissage
    ; meme si un WM_SIZE est manque ou ecrase. Cout : 2 appels/500 ms.
    cmp qword [hwndGrid],0
    je .geomok
    mov rcx,[rbp-8]
    lea rdx,[rbp-320]
    call GetClientRect
    mov eax,[rbp-320+8]
    sub eax,304
    jns .gwok
    xor eax,eax
.gwok:
    mov [rbp-360],rax
    mov eax,[rbp-320+12]
    sub eax,64
    jns .ghok
    xor eax,eax
.ghok:
    mov [rbp-368],rax
    mov rcx,[hwndGrid]
    lea rdx,[rbp-352]
    call GetWindowRect
    mov eax,[rbp-352+8]
    sub eax,[rbp-352]
    cmp rax,[rbp-360]
    jne .relayout
    mov eax,[rbp-352+12]
    sub eax,[rbp-352+4]
    cmp rax,[rbp-368]
    jne .relayout
    ; v12 : verifier aussi les colonnes attendues sur la largeur client
    ; reelle de la grille vs gridCols ; incoherence -> recalcul + repaint.
    mov rcx,[hwndGrid]
    lea rdx,[rbp-400]
    call GetClientRect
    mov ecx,[rbp-400+8]
    call Cols
    cmp eax,[gridCols]
    jne .recalcpaint
    ; v14 : verifier aussi ce qui est REELLEMENT peint (taille client
    ; et colonnes du dernier PaintGrid) ; ecart -> redraw synchrone.
    mov eax,[rbp-400+8]
    cmp eax,[paintedW]
    jne .repaintnow
    mov eax,[rbp-400+12]
    cmp eax,[paintedH]
    jne .repaintnow
    mov eax,[gridCols]
    cmp eax,[paintedCols]
    je .geomok
.repaintnow:
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    mov r9,0x0101
    call RedrawWindow
    jmp .geomok
.recalcpaint:
    call RecalcGrid
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    mov r9,0x0101
    call RedrawWindow
    jmp .geomok
.relayout:
    mov rcx,[rbp-8]
    call Layout
    mov rcx,[rbp-8]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
.geomok:
    call EvictThumbs
    ; v22 : peinture echouee = retry toutes les 500 ms jusqu'a succes
    cmp dword [paintRetry],0
    je .nopaintretry
    mov dword [paintRetry],0
    cmp qword [hwndGrid],0
    je .nopaintretry
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
.nopaintretry:
    ; post-v29 : watchdog deplace dans WatchdogThread dedie (le
    ; timer UI ne peut pas signaler un gel UI ni une mort < 5 s).
.nowatch:
    ; voyant post-v30, recalcule toutes les 500 ms :
    ; - BLOQUE (rouge fixe) si blocage declare et decodage actif ;
    ; - BLINK (orange/jaune) seulement si decodage actif ET progres
    ;   done+fail vu par l'UI dans les 3 dernieres secondes, grace
    ;   3 s apres decodeStart pour le premier fichier ;
    ; - WAIT (jaune fixe) si scan/quiescence ou actif sans progres
    ;   recent (avant le seuil watchdog de 10 s) ;
    ; - DONE (vert fixe) si aucun decodage actif / fermeture.
    ; voyantOn ne bascule qu'en BLINK : plus de clignotement
    ; indefini quand les workers sont coinces.
    call GetTickCount64
    mov [rbp-408],rax           ; now
    mov eax,[doneCount]
    add eax,[failCount]
    cmp eax,[uiProgressVal]
    je .uiprogok
    mov [uiProgressVal],eax
    mov rax,[rbp-408]
    mov [uiProgressTick],rax
.uiprogok:
    mov qword [rbp-432],0       ; blockedNow
    cmp dword [closing],0
    jne .voyantstate
    cmp dword [blockedGen],0
    je .voyantstate
    cmp dword [activeDecode],0
    je .voyantstate
    mov qword [rbp-432],1
.voyantstate:
    cmp dword [closing],0
    jne .statedone
    cmp qword [rbp-432],0
    jne .stateblocked
    cmp dword [scanQuiesce],0
    jne .statewait
    cmp dword [scanAppendActive],0
    jne .statewait
    cmp dword [activeDecode],0
    je .statedone
    cmp qword [uiProgressTick],0
    je .stategrace
    mov rax,[rbp-408]
    sub rax,[uiProgressTick]
    cmp rax,PROGRESS_BLINK_MS
    jbe .stateblink
.stategrace:
    cmp qword [decodeStart],0
    je .statewait
    mov rax,[rbp-408]
    cmp rax,[decodeStart]
    jb .statewait
    sub rax,[decodeStart]
    cmp rax,PROGRESS_BLINK_MS
    jb .stateblink
    jmp .statewait
.stateblocked:
    mov qword [rbp-424],VOYANT_BLOCKED
    jmp .statehave
.stateblink:
    mov qword [rbp-424],VOYANT_BLINK
    jmp .statehave
.statewait:
    mov qword [rbp-424],VOYANT_WAIT
    jmp .statehave
.statedone:
    mov qword [rbp-424],VOYANT_DONE
.statehave:
    mov eax,[rbp-424]
    mov [voyantState],eax
    cmp qword [rbp-424],VOYANT_BLINK
    jne .voyantfixed
    xor dword [voyantOn],1      ; seule bascule autorisee
    mov dword [working],1
    jmp .statuscheck
.voyantfixed:
    mov dword [voyantOn],1
    cmp qword [rbp-424],VOYANT_DONE
    je .workingdone
    mov dword [working],1
    jmp .statuscheck
.workingdone:
    mov dword [working],0
.statuscheck:
    mov eax,[doneCount]
    cmp eax,[lastDone]
    jne .statuschg
    mov eax,[failCount]
    cmp eax,[lastFail]
    jne .statuschg
    mov eax,[count]
    cmp eax,[lastCount]
    jne .statuschg
    mov rax,[rbp-432]
    cmp eax,[lastStatusBlocked]
    jne .statuschg              ; transition BLOQUE <-> normal
    cmp dword [needPaint],0
    je .finalcheck
.statuschg:
    mov eax,[doneCount]
    mov [lastDone],eax
    mov eax,[failCount]
    mov [lastFail],eax
    mov eax,[count]
    mov [lastCount],eax
    mov eax,[rbp-432]
    mov [lastStatusBlocked],eax
    call UpdateStatus
    ; v24 filet de securite 500 ms : progression = repeinture grille
    ; v27 : seulement si la signature visible a change (sinon
    ; supprimee/comptee) ; la finale reste garantie ci-dessous.
    cmp qword [hwndGrid],0
    je .nostatus
    cmp dword [needPaint],0
    je .finalcheck
    mov dword [needPaint],0
    call PaintVisChanged
    test eax,eax
    jnz .timerpaint
    lock inc qword [paintSuppressed]
    jmp .finalcheck
.timerpaint:
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
.finalcheck:
    ; Retry even if status counters have not changed since scan completion.
    ; The helper protects entries and rejects incomplete/moving windows.
    cmp qword [hwndGrid],0
    je .nostatus
    call PaintFinalMayRetry
    test eax,eax
    jz .nostatus
    mov rcx,[hwndGrid]
    xor edx,edx
    xor r8d,r8d
    call InvalidateRect
.nostatus:
    ; invalider le voyant seulement si l'etat a change ou si la
    ; phase de clignotement vient de basculer : en etat fixe
    ; (vert/jaune/rouge) aucun repaint periodique du voyant.
    mov rax,[rbp-424]
    cmp eax,[lastVoyantState]
    jne .invvoyant
    cmp qword [rbp-424],VOYANT_BLINK
    je .invvoyant
    xor eax,eax
    jmp .return
.invvoyant:
    mov eax,[rbp-424]
    mov [lastVoyantState],eax
    ; voyant seulement : invalider toute la fenetre parente sans
    ; WS_CLIPCHILDREN repeignait par-dessus la grille = clignotement v6
    mov rcx,[rbp-8]
    lea rdx,[rbp-192]
    call GetClientRect
    lea rdi,[rbp-256]
    mov eax,[rbp-192+8]
    sub eax,32
    mov [rdi],eax
    mov eax,[rbp-192+12]
    sub eax,24
    mov [rdi+4],eax
    mov eax,[rbp-192+8]
    sub eax,8
    mov [rdi+8],eax
    mov eax,[rbp-192+12]
    sub eax,4
    mov [rdi+12],eax
    mov rcx,[rbp-8]
    lea rdx,[rbp-256]
    xor r8d,r8d
    call InvalidateRect
    xor eax,eax
    jmp .return
.paint:
    mov rcx,[rbp-8]
    lea rdx,[rbp-128]
    call BeginPaint
    mov [rbp-40],rax
    mov rcx,[rbp-8]
    lea rdx,[rbp-192]
    call GetClientRect
    mov ecx,15
    call GetSysColorBrush
    mov r8,rax
    mov rcx,[rbp-40]
    lea rdx,[rbp-192]
    call FillRect
    lea rdi,[rbp-256]
    mov eax,[rbp-192+8]
    sub eax,32
    mov [rdi],eax
    mov eax,[rbp-192+12]
    sub eax,24
    mov [rdi+4],eax
    mov eax,[rbp-192+8]
    sub eax,8
    mov [rdi+8],eax
    mov eax,[rbp-192+12]
    sub eax,4
    mov [rdi+12],eax
    cmp dword [voyantState],VOYANT_BLOCKED
    je .red
    cmp dword [voyantState],VOYANT_BLINK
    je .blink
    cmp dword [voyantState],VOYANT_WAIT
    je .yellow
    mov ecx,0x0000C000          ; DONE : vert fixe (COLORREF BGR)
    jmp .brush
.red:
    mov ecx,0x000000D8          ; BLOQUE : rouge fixe
    jmp .brush
.blink:
    cmp dword [voyantOn],0
    je .yellow
    mov ecx,0x0000A5FF          ; BLINK phase orange
    jmp .brush
.yellow:
    mov ecx,0x0000FFFF          ; WAIT jaune fixe / BLINK phase jaune
    jmp .brush
.brush:
    call CreateSolidBrush
    mov [rbp-48],rax
    mov rcx,[rbp-40]
    lea rdx,[rbp-256]
    mov r8,rax
    call FillRect
    mov rcx,[rbp-48]
    call DeleteObject
    mov rcx,[rbp-8]
    lea rdx,[rbp-128]
    call EndPaint
    xor eax,eax
    jmp .return
.notify:
    mov rax,[rbp-32]
    mov rcx,[rax]               ; NMHDR.hwndFrom
    cmp rcx,[hwndTree]
    jne .def
    mov eax,[rax+16]
    cmp eax,TVN_DELETEITEMA
    je .tree_deleted
    cmp eax,TVN_ITEMEXPANDINGA
    je .expand
    cmp eax,TVN_SELCHANGEDA
    je .selchanged
    jmp .def
.tree_deleted:
    mov rax,[rbp-32]
    mov rax,[rax+80]            ; NMTREEVIEWA.itemOld.lParam, Win64
    test rax,rax
    jz .deleted_done            ; dummy nodes have no path
    mov [rbp-40],rax
    mov rcx,rax
    call TreeCancel88
    mov rax,[rbp-40]
    sub rax,16                 ; actual allocation begins before path
    mov [rbp-40],rax
    call GetProcessHeap
    mov rcx,rax
    xor edx,edx
    mov r8,[rbp-40]
    call HeapFree
.deleted_done:
    xor eax,eax
    jmp .return
.expand:
    mov rax,[rbp-32]
    mov rdx,[rax+136]
    test rdx,rdx
    jz .def
    cmp dword [rax+24],1
    jne .expand_go
    mov rcx,rdx
    call TreeCancel88          ; stop outdated enumeration after current OS call
    xor eax,eax
    jmp .return
.expand_go:
    cmp dword [rax+24],2
    jne .def
    mov rcx,[rax+96]
    call TreeStart88
    xor eax,1                  ; failed/busy: keep node collapsed, retry safely
    jmp .return
.selchanged:
    mov rax,[rbp-32]
    mov rax,[rax+136]
    test rax,rax
    jz .def
    mov [rbp-40],rax
    lea rcx,[curDir]
    mov rdx,rax
    mov r8,260
    call lstrcpynA
    call StartScan
    xor eax,eax
    jmp .return
.def:
    mov rcx,[rbp-8]
    mov rdx,[rbp-16]
    mov r8,[rbp-24]
    mov r9,[rbp-32]
    call DefWindowProcA
.return:
    mov rdi,[rbp-440]
    leave
    ret

WinMain:
    push rbp
    mov rbp,rsp
    sub rsp,1088
    lea rcx,[ExcHandler]
    call SetUnhandledExceptionFilter
    mov ecx,1                   ; v32 VEH en tete de chaine
    lea rdx,[ExcVeh]
    call AddVectoredExceptionHandler
    call GetCurrentThreadId
    mov [mainThreadId],eax
    mov dword [thumbSize],160
    mov dword [selIndex],-1
    mov dword [lastVoyantState],-1
    xor ecx,ecx
    call GetModuleHandleA
    mov [hInst],rax
    ; dossier exe + log
    xor ecx,ecx
    lea rdx,[exeDir]
    mov r8,260
    call GetModuleFileNameA
    lea rcx,[exeDir]
    call lstrlenA
    lea rcx,[exeDir]
    lea rax,[rcx+rax]
.back:
    cmp rax,rcx
    jbe .gotdir
    dec rax
    cmp byte [rax],'\'
    jne .back
    mov byte [rax+1],0
.gotdir:
    lea rcx,[logPath]
    lea rdx,[exeDir]
    mov r8,300
    call lstrcpynA
    lea rcx,[logPath]
    lea rdx,[szLogName]
    call lstrcatA
    ; v37 rotation : log > 8 Mio -> navigateur-v42.log.old (un seul, ecrase)
    lea rcx,[logOldPath]
    lea rdx,[exeDir]
    mov r8,300
    call lstrcpynA
    lea rcx,[logOldPath]
    lea rdx,[szLogOld]
    call lstrcatA
    lea rcx,[logPath]
    mov edx,GENERIC_READ
    mov r8,FILE_SHARE_READ
    xor r9d,r9d
    mov qword [rsp+32],OPEN_EXISTING
    mov qword [rsp+40],0x80
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .norotate
    mov [rbp-1072],rax
    mov rcx,rax
    lea rdx,[rbp-1064]
    call GetFileSizeEx
    mov rcx,[rbp-1072]
    call CloseHandle
    cmp qword [rbp-1064],8388608
    jbe .norotate
    lea rcx,[logOldPath]
    call DeleteFileA
    lea rcx,[logPath]
    lea rdx,[logOldPath]
    call MoveFileA
.norotate:
    lea rcx,[logPath]
    mov edx,4                   ; v28 FILE_APPEND_DATA : append atomique,
    mov r8,FILE_SHARE_READ      ; handler et LogLine ne se recouvrent plus
    xor r9d,r9d
    mov qword [rsp+32],4        ; OPEN_ALWAYS
    mov qword [rsp+40],0x80000080 ; FILE_FLAG_WRITE_THROUGH|NORMAL
    mov qword [rsp+48],0
    call CreateFileA
    cmp rax,INVALID_HANDLE_VALUE
    je .nolog
    mov [hLog],rax
.nolog:
    lea rcx,[szVersion]
    call LogLine
    ; v38 : OLE pour le drag and drop source (thread UI). Echec =
    ; drag desactive proprement, le reste fonctionne.
    xor ecx,ecx
    call OleInitialize
    test eax,eax
    js .olefail
    mov dword [oleReady],1
    jmp .oleok
.olefail:
    lea rcx,[szDragOleFail]
    call LogLine
.oleok:
    ; post-v29 : pile handler reservee pour le thread UI/peinture,
    ; index workers a -1, watchdog dedie demarre tot (avant tout scan)
    mov dword [rbp-1040],65536
    lea rcx,[rbp-1040]
    call SetThreadStackGuarantee
    xor ecx,ecx
.initthreadidx:
    cmp ecx,WORKER_LIMIT
    jae .initthreadidxdone
    lea rax,[threadIdx]
    mov dword [rax+rcx*4],-1
    lea rax,[threadBlockedIdx]
    mov dword [rax+rcx*4],-1
    inc ecx
    jmp .initthreadidx
.initthreadidxdone:
    xor ecx,ecx
    xor edx,edx
    lea r8,[WatchdogThread]
    xor r9d,r9d
    mov qword [rsp+32],0
    lea rax,[rbp-1032]
    mov [rsp+40],rax
    call CreateThread
    test rax,rax
    jz .nowatchdog
    mov dword [watchdogStarted],1
    mov rcx,rax
    call CloseHandle
    jmp .watchdogok
.nowatchdog:
    lea rcx,[szWatchdogFail]
    call LogLine
.watchdogok:
    call CpuCheck
    test eax,eax
    jnz .cpuok
    xor ecx,ecx
    lea rdx,[szErrCpu]
    lea r8,[szErrTitle]
    mov r9,0x10
    call MessageBoxA
    mov ecx,1
    call ExitProcess            ; watchdog deja lance : retour brut = processus vivant
    xor eax,eax
    leave
    ret
.cpuok:
    ; v18 : aucun GDI+/COM, decodage 100% natif maison
    lea rcx,[qpcFreq]
    call QueryPerformanceFrequency
    call ProfileInit
    call BuildExtHash
    ; cache disque a cote de l'exe
    xor ecx,ecx
    lea rdx,[cacheDir]
    mov r8d,260
    call GetModuleFileNameA
    lea rsi,[cacheDir]
    xor edx,edx
    xor r10d,r10d
.cachedirscan:
    movzx eax,byte [rsi+r10]
    test eax,eax
    jz .cachedirhave
    cmp eax,'\'
    jne .cachedirnext
    lea rdx,[r10+1]
.cachedirnext:
    inc r10
    jmp .cachedirscan
.cachedirhave:
    mov byte [rsi+rdx],0
    lea rcx,[cacheDir]
    lea rdx,[szCacheDirName]
    call lstrcatA
    lea rcx,[cacheDir]
    xor edx,edx
    call CreateDirectoryA
    mov dword [cacheReady],1
    call DCCacheStartup
    cmp dword [dcCacheReady],0
    je .cache_read_only
    call PruneCache
.cache_read_only:
    call CacheAsyncStart
    call WorkerWakeInit
    ; controles communs arbre
    lea rdi,[rbp-160]
    mov dword [rdi],8
    mov dword [rdi+4],2
    lea rcx,[rbp-160]
    call InitCommonControlsEx
    ; classe principale
    lea rdi,[rbp-320]
    vpxor ymm0,ymm0,ymm0
    vmovdqu [rdi],ymm0
    vmovdqu [rdi+32],ymm0
    vmovdqu [rdi+64],ymm0
    vzeroupper
    mov dword [rdi],80
    mov dword [rdi+4],0x0003
    lea rax,[WndProc]
    mov [rdi+8],rax
    mov rax,[hInst]
    mov [rdi+24],rax
    xor ecx,ecx
    mov edx,IDI_APPLICATION
    call LoadIconA
    lea rdi,[rbp-320]
    mov [rdi+32],rax
    xor ecx,ecx
    mov edx,IDC_ARROW
    call LoadCursorA
    lea rdi,[rbp-320]
    mov [rdi+40],rax
    mov ecx,15
    call GetSysColorBrush
    lea rdi,[rbp-320]
    mov [rdi+48],rax
    lea rax,[szClass]
    mov [rdi+64],rax
    lea rcx,[rbp-320]
    call RegisterClassExA
    ; classe grille
    lea rdi,[rbp-320]
    vpxor ymm0,ymm0,ymm0
    vmovdqu [rdi],ymm0
    vmovdqu [rdi+32],ymm0
    vmovdqu [rdi+64],ymm0
    vzeroupper
    mov dword [rdi],80
    mov dword [rdi+4],0x000B ; CS_VREDRAW|CS_HREDRAW|CS_DBLCLKS (v14 : 0x0008 seul = pas de repaint au resize)
    lea rax,[GridProc]
    mov [rdi+8],rax
    mov rax,[hInst]
    mov [rdi+24],rax
    xor ecx,ecx
    mov edx,IDC_ARROW
    call LoadCursorA
    lea rdi,[rbp-320]
    mov [rdi+40],rax
    mov ecx,5
    call GetSysColorBrush
    lea rdi,[rbp-320]
    mov [rdi+48],rax
    lea rax,[szGridClass]
    mov [rdi+64],rax
    lea rcx,[rbp-320]
    call RegisterClassExA
    ; fenetre
    xor ecx,ecx
    lea rdx,[szClass]
    lea r8,[szTitle]
    mov r9,WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN
    mov qword [rsp+32],CW_USEDEFAULT
    mov qword [rsp+40],CW_USEDEFAULT
    mov qword [rsp+48],1280
    mov qword [rsp+56],800
    mov qword [rsp+64],0
    mov qword [rsp+72],0
    mov rax,[hInst]
    mov [rsp+80],rax
    mov qword [rsp+88],0
    call CreateWindowExA
    mov [hwndMain],rax
    test rax,rax
    jz .fail
    ; arbre
    xor ecx,ecx
    lea rdx,[szTree]
    lea r8,[szEmpty]
    mov r9,WS_CHILD|WS_VISIBLE|WS_BORDER|TVS_HASBUTTONS|TVS_HASLINES|TVS_LINESATROOT|TVS_SHOWSELALWAYS
    mov qword [rsp+32],0
    mov qword [rsp+40],36
    mov qword [rsp+48],300
    mov qword [rsp+56],700
    mov rax,[hwndMain]
    mov [rsp+64],rax
    mov qword [rsp+72],1001
    mov rax,[hInst]
    mov [rsp+80],rax
    mov qword [rsp+88],0
    call CreateWindowExA
    mov [hwndTree],rax
    test rax,rax
    jnz .treeok
    call GetLastError
    mov rdx,rax
    lea rcx,[szFmtTreeErr]
    xor r8d,r8d
    call LogFmt2
.treeok:
    ; grille
    xor ecx,ecx
    lea rdx,[szGridClass]
    lea r8,[szEmpty]
    mov r9,WS_CHILD|WS_VISIBLE|WS_VSCROLL|WS_TABSTOP
    mov qword [rsp+32],304
    mov qword [rsp+40],36
    mov qword [rsp+48],960
    mov qword [rsp+56],700
    mov rax,[hwndMain]
    mov [rsp+64],rax
    mov qword [rsp+72],1002
    mov rax,[hInst]
    mov [rsp+80],rax
    mov qword [rsp+88],0
    call CreateWindowExA
    mov [hwndGrid],rax
    mov rcx,rax
    mov edx,2
    mov r8,16
    xor r9d,r9d
    call SetTimer
    ; case Noms et option sous-dossiers independante
    xor ecx,ecx
    lea rdx,[szButton]
    lea r8,[szNoms]
    mov r9,WS_CHILD|WS_VISIBLE|BS_AUTOCHECKBOX
    mov qword [rsp+32],8
    mov qword [rsp+40],8
    mov qword [rsp+48],80
    mov qword [rsp+56],24
    mov rax,[hwndMain]
    mov [rsp+64],rax
    mov qword [rsp+72],1004
    mov rax,[hInst]
    mov [rsp+80],rax
    mov qword [rsp+88],0
    call CreateWindowExA
    mov [hwndNames],rax
    mov rcx,rax
    mov edx,BM_SETCHECK
    mov r8,BST_CHECKED
    xor r9d,r9d
    call SendMessageA
    ; Optional recursive inventory, OFF by default.
    xor ecx,ecx
    lea rdx,[szButton]
    lea r8,[szRecurse]
    mov r9,WS_CHILD|WS_VISIBLE|BS_AUTOCHECKBOX
    mov qword [rsp+32],96
    mov qword [rsp+40],8
    mov qword [rsp+48],200
    mov qword [rsp+56],24
    mov rax,[hwndMain]
    mov [rsp+64],rax
    mov qword [rsp+72],1006
    mov rax,[hInst]
    mov [rsp+80],rax
    mov qword [rsp+88],0
    call CreateWindowExA
    mov [hwndRecurse],rax
    ; statut
    xor ecx,ecx
    lea rdx,[szStatic]
    lea r8,[szReady]
    mov r9,WS_CHILD|WS_VISIBLE
    mov qword [rsp+32],0
    mov qword [rsp+40],740
    mov qword [rsp+48],1240
    mov qword [rsp+56],28
    mov rax,[hwndMain]
    mov [rsp+64],rax
    mov qword [rsp+72],1005
    mov rax,[hInst]
    mov [rsp+80],rax
    mov qword [rsp+88],0
    call CreateWindowExA
    mov [hwndStatus],rax
    call TreeAddDrives
    lea rcx,[curDir]
    ; Optional directory for isolated benchmarks. No change to normal startup.
    lea rdx,[curDir]
    lea rcx,[szStartEnv]
    mov r8d,260
    call GetEnvironmentVariableA
    test eax,eax
    jz .defaultStart
    cmp eax,260
    jb .startReady
.defaultStart:
    lea rcx,[curDir]
    lea rdx,[szDefDir]
    mov r8d,260
    call lstrcpynA
.startReady:
    mov rcx,[hwndMain]
    mov edx,1
    mov r8,500
    xor r9d,r9d
    call SetTimer
    mov rcx,[hwndMain]
    call Layout
    mov rcx,[hwndMain]
    mov edx,SW_SHOW
    call ShowWindow
    mov rcx,[hwndMain]
    call UpdateWindow
    ; v12 : second Layout apres affichage, taille reelle connue (y compris
    ; demarrage maximise) -> premier affichage deja au bon nombre de
    ; colonnes, journalise par RecalcGrid si changement.
    mov rcx,[hwndMain]
    call Layout
    call StartScan
.msgloop:
    lea rcx,[rbp-512]
    xor edx,edx
    xor r8d,r8d
    xor r9d,r9d
    call GetMessageA
    test eax,eax
    jle .quit
    cmp dword [rbp-512+8],WM_KEYDOWN
    jne .checkwheel
    cmp qword [rbp-512+16],0x74 ; VK_F5: explicit inventory refresh
    jne .checkwheel
    call StartScan
    jmp .msgloop
.checkwheel:
    cmp dword [rbp-512+8],WM_MOUSEWHEEL
    jne .dispatch
    ; Queued wheel messages are routed to the pane under the cursor;
    ; if the system owns a capture, leave the original message alone.
    call GetCapture
    test rax,rax
    jnz .dispatch
    mov rcx,[rbp-512+24] ; MSG.lParam (screen point)
    call WheelTarget
    test rax,rax
    jz .msgloop ; pointer outside both panes: do not scroll focused pane
    mov [rbp-512],rax
.dispatch:
    lea rcx,[rbp-512]
    call TranslateMessage
    lea rcx,[rbp-512]
    call DispatchMessageA
    jmp .msgloop
.quit:
    ; entree directe golink, aucun CRT : retourner de WinMain ne
    ; termine que le thread principal et laisse watchdog/workers
    ; (bloques ou non) garder le processus vivant sans fenetre.
    ; ExitProcess explicite apres WM_QUIT : sortie bornee, les
    ; workers coinces meurent avec le processus.
    cmp qword [hLog],0
    je .exitproc
    mov rcx,[hLog]
    call FlushFileBuffers
.exitproc:
    xor ecx,ecx
    call ExitProcess
    xor eax,eax
    leave
    ret
.fail:
    mov ecx,1
    call ExitProcess
    mov eax,1
    leave
    ret

section .bss align=64
alignb 64
scrollPubHwnd resq 1             ; last range publication; zero until first UpdateScroll
scrollPubWidth resd 1
scrollPubRange resd 1
scrollPubPage resd 1
scrollPubCount resd 1
scrollPubThumb resd 1
scrollPubCols resd 1
scrollPubPos resd 1
