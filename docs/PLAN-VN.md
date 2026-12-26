# Formats d'images de visual novels — feuille de route

Images autonomes uniquement ; pas d'archives, scripts, sons, données de
jeux protégées, ni variantes nécessitant une clé externe. Les implémentations
publiques documentent le format ; aucune dépendance runtime. GARbro est sous
[MIT](https://github.com/morkt/GARbro/blob/master/LICENSE), attribution morkt.
Les tests arc_unpacker (GPLv3) sont des oracles séparés, sans copie de code.
Aucune association à une édition précise de Sagara Family n'est confirmée.

| Lot | Famille | Référence technique |
|---|---|---|
| 1 — fusionné | QNT | [GARbro QNT](https://github.com/morkt/GARbro/blob/master/ArcFormats/AliceSoft/ImageQNT.cs) |
| 1 — fusionné | PMS | [GARbro PMS](https://github.com/morkt/GARbro/blob/master/ArcFormats/AliceSoft/ImagePMS.cs) |
| 1 — fusionné | GGA, GGS, VRS/DO (D.O.) | [GGA](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageGGA.cs), [GGS](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageGGS.cs), [VRS](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageVRS.cs) |
| 1 — fusionné (PDT11 opaque) | PDT10/11, RC8 | [PDT](https://github.com/morkt/GARbro/blob/master/ArcFormats/RealLive/ImagePDT.cs), [RC8](https://github.com/morkt/GARbro/blob/master/ArcFormats/Majiro/ImageRC8.cs) |
| 2 — fusionné TLG5 ; TLG6 à faire | TLG5, TLG6 (KiriKiri) | [moteur KiriKiri](https://github.com/krkrz/krkrz/blob/master/visual/LoadTLG.cpp), [encoder TLG5](https://github.com/krkrz/krkrz/blob/master/visual/SaveTLG5.cpp) |
| 2 — fusionné (frame/slice uniques) | HG2, HG3 (CatSystem) | [HG2](https://github.com/morkt/GARbro/blob/master/ArcFormats/CatSystem/ImageHG2.cs), [HG3](https://github.com/morkt/GARbro/blob/master/ArcFormats/CatSystem/ImageHG3.cs) |
| 3 — candidat (G00 0/1, WIPF 1 frame) | G00, WIPF | [G00](https://github.com/morkt/GARbro/blob/master/ArcFormats/RealLive/ImageG00.cs), [WIP](https://github.com/morkt/GARbro/blob/master/ArcFormats/Will/ImageWIP.cs) |
| 4 — candidats RCT clair / CRX2 ; AJP à évaluer | AJP, RCT, CRX | [AJP](https://github.com/morkt/GARbro/blob/master/ArcFormats/AliceSoft/ImageAJP.cs), [RCT](https://github.com/morkt/GARbro/blob/master/ArcFormats/Majiro/ImageRCT.cs), [CRX](https://github.com/morkt/GARbro/blob/master/ArcFormats/Circus/ImageCRX.cs) |
| 4 — candidat LFG ; CBG, ERI, GAL à évaluer | LFG, CBG, ERI, GAL | [LFG](https://github.com/morkt/GARbro/blob/master/ArcFormats/Leaf/ImageLFG.cs), [CBG](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ethornell/ImageCBG.cs), [ERI](https://github.com/morkt/GARbro/blob/master/ArcFormats/Entis/ImageERI.cs), [GAL](https://github.com/morkt/GARbro/blob/master/ArcFormats/LiveMaker/ImageGAL.cs) |
| 4 — candidats LGF, VSP, WCG | LGF, VSP, WCG | [LGF](https://github.com/morkt/GARbro/blob/master/ArcFormats/Leaf/ImageLGF.cs), [VSP](https://haniwa.technology/tech/vsp.html), [WCG](https://github.com/morkt/GARbro/blob/master/ArcFormats/Liar/ImageWCG.cs) |
| Standalone non protégé seulement | DRG/GGD/DGD, GGP | [DRG](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageDRG.cs), [GGP](https://github.com/morkt/GARbro/blob/master/ArcFormats/Ikura/ImageGGP.cs) |

GGA/GGS sans magic : extension exacte + structure, dimensions et données
strictement contrôlées. WIPF peut utiliser .mos, qui entre en collision
avec le RAW photo Leaf MOS déjà recensé : signature indispensable.
MRS reste documentaire, signature non vérifiée. Le SPB chez NScripter est
un mode de compression d'archive, pas un format autonome prouvé ici.

Chaque ajout doit passer : pixels de fixtures synthétiques comparés,
troncatures/mutations/caps/budget, alpha sémantique, route réelle,
cache froid/chaud et tests Windows sur corpus fictif avant publication.

V73 : six familles supplémentaires candidates, [rapport détaillé](../RAPPORT-VN-V73.md).
