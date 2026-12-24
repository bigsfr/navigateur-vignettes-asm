import os,random,struct
from PIL import Image
random.seed(1234)
def save(img,name,**kw):
    p=name+'.webp'; img.save(p,lossless=True,exact=True,**kw)
    ref=Image.open(p).convert('RGBA'); rgba=ref.tobytes(); bgra=bytearray(len(rgba))
    bgra[0::4]=rgba[2::4];bgra[1::4]=rgba[1::4];bgra[2::4]=rgba[0::4];bgra[3::4]=rgba[3::4]
    open(name+'.bgra','wb').write(bgra)
    data=open(p,'rb').read();ch=[];pos=12
    while pos+8<=len(data):
        cc=data[pos:pos+4].decode('latin1');sz=struct.unpack('<I',data[pos+4:pos+8])[0];ch.append(cc);pos+=8+sz+(sz&1)
    print(name,img.size,len(data),ch,kw)
# palettes various sizes
for nc in (2,3,4,5,16,17,64,256):
    cols=[(random.randrange(256),random.randrange(256),random.randrange(256),random.randrange(256)) for _ in range(nc)]
    img=Image.new('RGBA',(180,140))
    img.putdata([cols[random.randrange(nc)] for _ in range(180*140)])
    save(img,f'b_pal{nc}',method=6,quality=100)
# methods on alpha photo
img=Image.new('RGBA',(256,256))
img.putdata([(x,y,(x*x+y)%256,128+(x-y)%128) for y in range(256) for x in range(256)])
for m in range(7): save(img,f'b_alpha_m{m}',method=m,quality=100)
# random small sizes
for i,(w,h) in enumerate([(1,100),(100,1),(2,2),(3,7),(31,17),(63,65),(127,3),(255,255),(17,1023)]):
    img=Image.new('RGBA',(w,h))
    img.putdata([(random.randrange(256),random.randrange(256),random.randrange(256),random.randrange(256)) for _ in range(w*h)])
    save(img,f'b_rand{i}_{w}x{h}',method=6,quality=100)
# smooth gradients (predictor modes variety)
for i,fn in enumerate([lambda x,y:(x%256,y%256,128,255),lambda x,y:((x+y)%256,(x-y)%256,(2*x+y)%256,255),lambda x,y:((x*x//64)%256,(y*y//64)%256,((x-y)**2//64)%256,200)]):
    img=Image.new('RGBA',(320,240));img.putdata([fn(x,y) for y in range(240) for x in range(320)])
    save(img,f'b_grad{i}',method=6,quality=100)
# near lossless (still VP8L)
img=Image.new('RGB',(200,200));img.putdata([(x%256,y%256,(x+y)%256) for y in range(200) for x in range(200)])
img.save('b_near.webp',lossless=True,near_lossless=60,method=6)
ref=Image.open('b_near.webp').convert('RGBA');rgba=ref.tobytes();bgra=bytearray(len(rgba))
bgra[0::4]=rgba[2::4];bgra[1::4]=rgba[1::4];bgra[2::4]=rgba[0::4];bgra[3::4]=rgba[3::4]
open('b_near.bgra','wb').write(bgra);print('b_near',os.path.getsize('b_near.webp'))
# VP8X container via ICC profile
img=Image.new('RGBA',(120,90));img.putdata([(x*2%256,y*2%256,99,255) for y in range(90) for x in range(120)])
save(img,'b_vp8x',method=6,icc_profile=b'\x00'*128)
# lossy + animated for refusal tests
Image.new('RGB',(64,64),(200,30,30)).save('b_lossy.webp',quality=80)
frames=[Image.new('RGBA',(32,32),(i*40,0,0,255)) for i in range(3)]
frames[0].save('b_anim.webp',save_all=True,append_images=frames[1:],lossless=True,duration=100,loop=0)
print('lossy/anim written')
