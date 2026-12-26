"""Generate exact timing report from the saved CSVs (no benchmark reruns)."""
import csv,json,math,statistics as S,sys,pathlib
root=pathlib.Path(sys.argv[1]).resolve()
def rows(folder):return list(csv.DictReader((root/folder/'summary.csv').open()))
def ms(x,k='wall_ns_median'):return float(x[k])/1e6
def us(x,k='wall_ns_median'):return float(x[k])/1e3
def fmt(x):return f'{float(x):.3f}'
r=rows('baseline');m=[x for x in r if x['phase']=='miss'];h={(x['name'],x['target']):x for x in r if x['phase']=='hit'}
valid=[x for x in m if int(x['accepted'])==int(x['reps'])]
meta=json.loads((root/'baseline/environment.json').read_text())
o=[]
o+=['# V82 — mesures natives par format (V81 exacte, cloud uniquement)','',
'- Source : V81 testée PC, archive SHA-256 `9f2bb014dfbec3ea04f3f4749a76cbdffdceb4519781c8083496c400e4862953` ; manifeste intégral vérifié.',
f"- CPU de mesure : {meta['cpu']} (CPU logique {meta['logical_cpu_pinned']} fixé si disponible), Linux {meta['kernel']}, NASM {meta['nasm']}. **Ce n'est pas le i5-12400F/Windows de Jérôme.**",
'- Banc réel : `TestDecode → DecodeThumb → CacheLoad/DecodeNativeAll`, compteurs de `profile.inc` existants, mêmes routines NASM que le programme. Shims Win32 POSIX ; GDI = allocation/copie simulées, pas de fenêtre ni peinture Windows.',
'- Images entièrement synthétiques, SHA et paramètres dans manifest.json. Cinq répétitions, ordre mélangé à graine fixe, même CPU logique. Les entrées ont des chemins uniques pour le cache applicatif vide ; OS volontairement préchauffé en lisant la source avant chaque miss. **Pas de disque physique froid ni de baisse contrôlée du pagecache.** Deuxième appel = hit applicatif, avec memcmp exact des BGRA et dimensions.',
'- Temps wall autour de DecodeThumb, CPU du thread, compteurs internes en µs. Lecture native inclut lecture/préparation source lorsque mesurée ; lecture syscalls seule mesurée séparément. Résiduel decode+dispatch = temps natif moins lecture, resize externe et GDI simulé ; il inclut allocations, retries et resize interne (p.ex. PNG streaming). À chaud lookup inclut lecture cache et reconstruction ; les champs internes ne s’additionnent pas avec lookup. Les médianes de phases indépendantes ne s’additionnent pas forcément à la médiane totale. TestStore synchrone mesuré hors DecodeThumb, pas le writer async de production.',
'- Les mesures sont celles d’une seule voie, avec instrumentation active ; aucune extrapolation CPU Windows, GPU, disques USB, concurrence, FPS ou temps affichage.',
'']
o += [f'## Résultat global : {len(m)} cas, {len(valid)} acceptés',
f"{sum(int(x['reps']) for x in r)} échantillons enregistrés, dont {sum(int(x['reps']) for x in valid)*2} résultats acceptés avec cache froid/chaud vérifié. Chaque cas est une combinaison format/variante, géométrie et cible.",
f"Médiane des {len(valid)} médianes (non pondérée) : froid {S.median(ms(x) for x in valid):.3f} ms ; chaud {S.median(us(h[x['name'],x['target']]) for x in valid):.3f} µs, extrêmes des médianes chaudes {min(us(h[x['name'],x['target']]) for x in valid):.1f}–{max(us(h[x['name'],x['target']]) for x in valid):.1f} µs.",
'','### Les dix variantes les plus lentes à froid','',
'| Fichier synthétique | Cible | Froid (ms) | Résiduel (ms) | Lecture (ms) | Resize ext. (ms) | Chaud (µs) |','|---|---:|---:|---:|---:|---:|---:|']
for x in sorted(valid,key=ms,reverse=True)[:10]:
 y=h[x['name'],x['target']]
 o += [f"| {x['name']} | {x['target']} | {ms(x):.3f} | {float(x['decode_residual_us_median'])/1000:.3f} | {float(x['read_us_median'])/1000:.3f} | {float(x['resize_us_median'])/1000:.3f} | {us(y):.1f} |"]
o+=['','### Tous les cas (tri par fichier)','',
'| Variante | Cible | Froid ms | Chaud µs | CPU froid ms | Min–max froid ms | Lookup µs | Lecture µs | Décodage résiduel µs | Resize µs |','|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|']
for x in valid:
 y=h[x['name'],x['target']]
 o += [f"| {x['name']} | {x['target']} | {ms(x):.3f} | {us(y):.1f} | {ms(x,'cpu_ns_median'):.3f} | {ms(x,'wall_ns_min'):.3f}–{ms(x,'wall_ns_max'):.3f} | {x['lookup_us_median']} | {x['read_us_median']} | {x['decode_residual_us_median']} | {x['resize_us_median']} |"]
o+=['','### Refus explicites (aucun temps de décodage fictif)','',
'| Variante | Nombre refusés | Raison | Détail |','|---|---:|---:|---:|']
for x in m:
 if x not in valid:o += [f"| {x['name']} | {int(x['reps'])-int(x['accepted'])} | {x['reason']} | {x['detail']} |"]
o+=['','Ces refus ne prouvent pas que le format entier est non supporté : ils ne concernent que les encodages synthétiques précis de ce banc.',
'','## Priorités de performance','',
'1. WEBP lossy/lossless, TIFF LZW, PPM et BC7 1080p : résiduel natif dominant, cache chaud déjà rapide. Profiler précisément les kernels internes avant changement de qualité ; privilégier les chemins de vignette qui évitent le décodage complet.',
'2. PNG RGBA 4K : le streaming alpha est plus coûteux que RGB, alors que le resize externe est très faible ; inspecter conversion alpha et filtre/decompression, pas seulement MakeThumb.',
'3. DDS/KTX BC7 : coût de calcul du décodage par bloc ; un parcours direct des blocs réellement nécessaires à la vignette mérite un prototype distinct, mais seulement avec oracle pixel exact, alpha et bords partiels.',
'4. KTX/PVR non compressés : copie/conversion de tous les pixels source dominante sur le fichier 4K sans mip. AVX2 de copie/permute est un candidat indépendant. Les mipmaps existantes réduisent déjà le travail de décodage, mais le lecteur actuel charge le fichier complet. Lire uniquement l’en-tête/index/niveau sélectionné nécessiterait de conserver les contrôles de structure et la politique de cache ; ne pas le faire sans tests de fichier modifié/tronqué et offsets.',
'5. Resize externe : généralement faible sur les variantes coûteuses de ce banc ; ne pas le prioriser sans mesure sur le PC. Les routes BMP rapides illustrent une lecture/décodage ciblés plutôt que le rendu intégral.',
'']
if (root/'supplement/summary.csv').exists():
 sr=rows('supplement');sm=[x for x in sr if x['phase']=='miss'];sh={(x['name'],x['target']):x for x in sr if x['phase']=='hit'}
 o += ['## Complément JXL, AVIF et HEIF/JPEG','Encodages simples supplémentaires, même binaire V81 et méthode, cinq répétitions; refus conservés.','','| Variante | Acceptés | Froid ms | Chaud µs | Route ou raison/détail |','|---|---:|---:|---:|---|']
 for x in sm:
  if x['accepted']=='5':o += [f"| {x['name']} | 5 | {ms(x):.3f} | {us(sh[x['name'],x['target']]):.1f} | {x['routes']} |"]
  else:o += [f"| {x['name']} | {x['accepted']} | — | — | {x['reason']}/{x['detail']} |"]
 sv=[x for x in sm if x['accepted']=='5']
 o+=['',f"Total V81, banc principal + complément : {len(m)+len(sm)} cas distincts, {len(valid)+len(sv)} acceptés à chaque passage, {sum(int(x['reps']) for x in r+sr)} échantillons, dont {sum(int(x['reps']) for x in valid+sv)*2} résultats acceptés avec cache froid/chaud vérifié.",
 'JXL : deux images 4K VarDCT simples empruntent la route L, puis hit D (cache DC réduit) ; aucune assimilation à un décodeur JXL général. Les huit encodages JXL plus petits de ce complément sont refusés. AVIF : les six encodages libaom still-picture fonctionnent ; les deux encodages Pillow du banc principal ne passent pas. La variante AVIF 4:4:4 640×480 est la plus coûteuse du complément, résiduel dominant. Ne pas généraliser à toutes les images AVIF.',
 'HEIF : item JPEG primaire uniquement ; les deux paires HEIF et JPEG ont exactement la même empreinte BGRA, et les temps proches. Aucune affirmation HEVC/HEIC général.']
 for size in ('320x200','1920x1080'):
  a=next(x for x in sv if x['name']==size+'-paired.heif')
  b=next(x for x in sv if x['name']==size+'-paired.jpg')
  assert a['digest']==b['digest']
if all((root/f'ab-{v}{n}'/'samples.csv').exists() for v in ('a','b') for n in (1,2)):
 # Pool 14 measurements per version. Compare exact per-run digests and raw medians.
 grouped={}
 for v in ('a','b'):
  for run in (1,2):
   for x in csv.DictReader(open(root/f'ab-{v}{run}/samples.csv')):
    assert x['ok']=='1'
    grouped.setdefault((v,x['name'],x['target'],x['pass']),[]).append(x)
 perf=[]
 for (v,name,target,phase),a in grouped.items():
  if v!='a':continue
  b=grouped['b',name,target,phase]
  assert len(a)==len(b)==14
  assert len({x['digest'] for x in a+b})==1,(name,target,phase)
  if phase=='miss':
   def med(z,k):return S.median(int(x[k]) for x in z)
   am,bm=med(a,'wall_ns'),med(b,'wall_ns')
   ac,bc=med(a,'cpu_ns'),med(b,'cpu_ns')
   ad,bd=med(a,'decode_residual_us'),med(b,'decode_residual_us')
   ar,br=med(a,'read_us'),med(b,'read_us')
   perf.append(dict(name=name,target=target,wall_a_ms=am/1e6,wall_b_ms=bm/1e6,wall_ratio=am/bm,cpu_a_ms=ac/1e6,cpu_b_ms=bc/1e6,decode_a_us=ad,decode_b_us=bd,read_a_us=ar,read_b_us=br,digest=a[0]['digest']))
 perf.sort(key=lambda x:(x['name'],int(x['target'])))
 with (root/'comparison.csv').open('w',newline='') as f:w=csv.DictWriter(f,fieldnames=list(perf[0]));w.writeheader();w.writerows(perf)
 gm=math.exp(S.mean(math.log(x['wall_ratio']) for x in perf))
 big=[x for x in perf if x['name'].startswith('3840x2160')]
 o+=['','## Comparaison isolée A/B/B/A : copie RGBA/BGRA AVX2','',
 'A = V81 scalaire ; B = candidat copie/permute de 8 pixels AVX2, reste inchangé. Même jeu de textures, même CPU logique, sept répétitions par exécution, deux exécutions par version, ordre A/B/B/A. 14 mesures par cas et version. Empreintes FNV64 des pixels identiques entre versions dans les 26 cas, memcmp cache froid/chaud à chaque passage. Le gain publié concerne ce jeu synthétique sur le cloud, pas un gain universel.',
 f'Moyenne géométrique des ratios des médianes froides, non pondérée : {gm:.3f}× ; 4K base seule : {math.exp(S.mean(math.log(x["wall_ratio"]) for x in big)):.3f}×. Extrêmes des ratios par cas : {min(x["wall_ratio"] for x in perf):.3f}–{max(x["wall_ratio"] for x in perf):.3f}×. Les ratios <1 représentent un ralentissement. Voir min/max et toutes les mesures brutes pour évaluer la variance.',
 '','| Texture | Cible | A froid ms | B froid ms | Ratio A/B | A résiduel µs | B résiduel µs |','|---|---:|---:|---:|---:|---:|---:|']
 for x in perf:o += [f"| {x['name']} | {x['target']} | {x['wall_a_ms']:.3f} | {x['wall_b_ms']:.3f} | {x['wall_ratio']:.3f} | {x['decode_a_us']} | {x['decode_b_us']} |"]
 o+=['','La copie vectorisée ne change ni l’algorithme de sélection de mip, ni le resize, ni les pixels, ni le cache. Les petits niveaux et les hits n’en tirent généralement aucun gain, car la lecture et les frais fixes dominent. Les mesures résiduelles et CPU sont plus révélatrices que le seul wall-clock sous charge cloud.']
(root/'RAPPORT-V82-PERF.md').write_text('\n'.join(o)+'\n')
print('Report generated',root/'RAPPORT-V82-PERF.md')
