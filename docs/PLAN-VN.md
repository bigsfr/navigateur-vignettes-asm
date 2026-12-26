# Formats d'images de visual novels — feuille de route

Images autonomes uniquement ; pas d'archives, scripts, sons, données de
jeux protégées, ni variantes nécessitant une clé externe. Les implémentations
publiques documentent le format ; aucune dépendance runtime. GARbro est sous
[MIT](https://github.com/morkt/GARbro/blob/master/LICENSE), attribution morkt.
Les tests arc_unpacker (GPLv3) sont des oracles séparés, sans copie de code.
Aucune association à une édition précise de Sagara Family n'est confirmée.

| Lot | Famille | Référence technique |
|---|---|---|
| 1 — candidat | QNT | [GARbro QNT](https://github.com/morkt/GARbro/blob/master/ArcFormats/AliceSoft/ImageQNT.cs) |
| 1 — candidat | PMS | [GARbro PMS](https://github.com/morkt/GARbro/blob/master/ArcFormats/AliceSoft/ImagePMS.cs) |
| 1 — candidat | GGA, GGS, VRS/DO (D.O.) | [GGA](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageGGA.cs), [GGS](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageGGS.cs), [VRS](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageVRS.cs) |
| 1 — candidat (PDT11 opaque) | PDT10/11, RC8 | [PDT](https://github.com/morkt/GARbro/blob/master/ArcFormats/RealLive/ImagePDT.cs), [RC8](https://github.com/morkt/GARbro/blob/master/ArcFormats/Majiro/ImageRC8.cs) |
| 2 — candidat TLG5 ; TLG6 à faire | TLG5, TLG6 (KiriKiri) | [moteur KiriKiri](https://github.com/krkrz/krkrz/blob/master/visual/LoadTLG.cpp), [encoder TLG5](https://github.com/krkrz/krkrz/blob/master/visual/SaveTLG5.cpp) |
| 2 — candidat (frame/slice uniques) | HG2, HG3 (CatSystem) | [HG2](https://github.com/morkt/GARbro/blob/master/ArcFormats/CatSystem/ImageHG2.cs), [HG3](https://github.com/morkt/GARbro/blob/master/ArcFormats/CatSystem/ImageHG3.cs) |
| 3 | G00, WIPF | [G00](https://github.com/morkt/GARbro/blob/master/ArcFormats/RealLive/ImageG00.cs), [WIP](https://github.com/morkt/GARbro/blob/master/ArcFormats/Will/ImageWIP.cs) |
| À évaluer | AJP, RCT, CRX | [AJP](https://github.com/morkt/GARbro/blob/master/ArcFormats/AliceSoft/ImageAJP.cs), [RCT](https://github.com/morkt/GARbro/blob/master/ArcFormats/Majiro/ImageRCT.cs), [CRX](https://github.com/morkt/GARbro/blob/master/ArcFormats/Circus/ImageCRX.cs) |
| À évaluer | LFG, CBG, ERI, GAL | [LFG](https://github.com/morkt/GARbro/blob/master/ArcFormats/Leaf/ImageLFG.cs), [CBG](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ethornell/ImageCBG.cs), [ERI](https://github.com/morkt/GARbro/blob/master/ArcFormats/Entis/ImageERI.cs), [GAL](https://github.com/morkt/GARbro/blob/master/ArcFormats/LiveMaker/ImageGAL.cs) |
| Standalone non protégé seulement | DRG/GGD/DGD, GGP | [DRG](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageDRG.cs), [GGP](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageGGP.cs) |

GGA/GGS sans magic : extension exacte + structure, dimensions et données
strictement contrôlées. WIPF peut utiliser .mos, qui entre en collision
avec le RAW photo Leaf MOS déjà recensé : signature indispensable.
MRS reste documentaire, signature non vérifiée. Le SPB chez NScripter est
un mode de compression d'archive, pas un format autonome prouvé ici.

Chaque ajout doit passer : pixels de fixtures synthétiques comparés,
troncatures/mutations/caps/budget, alpha sémantique, route réelle,
cache froid/chaud et tests Windows sur corpus fictif avant publication.
