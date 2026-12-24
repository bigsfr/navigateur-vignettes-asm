import os, random, struct
from PIL import Image
out='.'; random.seed(42)
def save(img,name,**kw):
    p=os.path.join(out,name+'.webp')
    img.save(p,lossless=True,exact=True,**kw)
    ref=Image.open(p).convert('RGBA')
    # BGRA bytes
    rgba=ref.tobytes(); bgra=bytearray(len(rgba))
    bgra[0::4]=rgba[2::4]; bgra[1::4]=rgba[1::4]; bgra[2::4]=rgba[0::4]; bgra[3::4]=rgba[3::4]
    open(os.path.join(out,name+'.bgra'),'wb').write(bgra)
    data=open(p,'rb').read()
    chunks=[];pos=12
    while pos+8<=len(data):
        cc=data[pos:pos+4].decode('latin1');sz=struct.unpack('<I',data[pos+4:pos+8])[0];chunks.append(f"{cc}:{sz}");pos+=8+sz+(sz&1)
    print(name,img.size,img.mode,len(data),chunks,kw)

# 1x1
save(Image.new('RGBA',(1,1),(10,20,30,40)),'t01_1x1',method=6)
save(Image.new('RGB',(1,1),(200,100,50)),'t02_1x1rgb',method=6)
# small odd
img=Image.new('RGBA',(17,13))
img.putdata([(x*13%256,y*19%256,(x+y)*7%256,255-(x*3+y)%200) for y in range(13) for x in range(17)])
save(img,'t03_17x13',method=6)
# gradient+noise photo-like 320x240
for method in (0,1,3,6):
    img=Image.new('RGB',(320,240));px=[]
    for y in range(240):
        for x in range(320):
            px.append((min(255,max(0,x*255//320+random.randint(-18,18))),
                       min(255,max(0,y*255//240+random.randint(-18,18))),
                       min(255,max(0,(x+y)*255//560+random.randint(-18,18)))))
    img.putdata(px); save(img,f't04_photo_m{method}',method=method,quality=100)
# alpha gradient 200x150
img=Image.new('RGBA',(200,150))
img.putdata([(x%256,y%256,(x*y)%256,(x*255//200)) for y in range(150) for x in range(200)])
save(img,'t05_alpha',method=6,quality=100)
# palette-like few colors (aplat)
cols=[(255,0,0,255),(0,255,0,255),(0,0,255,128),(255,255,0,255),(0,255,255,0),(255,0,255,255),(12,34,56,78),(200,200,200,255)]
img=Image.new('RGBA',(256,192))
img.putdata([cols[((x//16)+(y//16)*3)%len(cols)] for y in range(192) for x in range(256)])
save(img,'t06_palette8',method=6,quality=100)
# 2 colors -> packed indices maybe
img=Image.new('RGB',(333,111))
img.putdata([(255,255,255) if (x+y)%3 else (0,0,0) for y in range(111) for x in range(333)])
save(img,'t07_2col',method=6,quality=100)
# many colors flat blocks 64 colors
img=Image.new('RGB',(400,300))
img.putdata([((x//25)*37%256,(y//25)*53%256,((x//25)+(y//25))*29%256) for y in range(300) for x in range(400)])
save(img,'t08_blocks',method=6,quality=100)
# 1024x768 gradient smooth + shapes
img=Image.new('RGB',(1024,768));px=[]
for y in range(768):
    for x in range(1024):
        r=x*255//1024;g=y*255//768;b=(x^y)%256
        if (x-512)**2+(y-384)**2<200**2: r,g,b=240,180,40
        px.append((r,g,b))
img.putdata(px);save(img,'t09_1024x768',method=6,quality=100)
# random noise (hard, big alphabet, cache/lz useless)
img=Image.new('RGB',(128,128))
img.putdata([(random.randrange(256),random.randrange(256),random.randrange(256)) for _ in range(128*128)])
save(img,'t10_noise',method=6,quality=100)
# vertical stripes / repeats for LZ distances
img=Image.new('RGBA',(640,480))
img.putdata([((x%32)*8,(y%16)*16,((x//32)+(y//16))*11%256,255) for y in range(480) for x in range(640)])
save(img,'t11_stripes',method=6,quality=100)
# solid large
save(Image.new('RGBA',(800,600),(77,88,99,111)),'t12_solid',method=6)
# wide / tall
img=Image.new('RGB',(16384,2));img.putdata([(x%256,(x//64)%256,128) for y in range(2) for x in range(16384)])
save(img,'t13_wide',method=6)
img=Image.new('RGB',(2,16384));img.putdata([(y%256,(y//64)%256,64) for y in range(16384) for x in range(2)])
save(img,'t14_tall',method=6)
# text-like sharp edges
img=Image.new('RGB',(500,375),(255,255,255))
for y in range(375):
    for x in range(500):
        if (x//7+y//11)%5==0 and x%7<5: img.putpixel((x,y),(0,0,0))
save(img,'t15_textlike',method=6,quality=100)
