from test_fax import *
def sff(w,h,pattern,multi=False):
 b,ref=fixture(w,h,pattern,'tiff_ccitt',fill=2,photo=0,rps=1);im=Image.open(io.BytesIO(b))
 body=b'\xff\x03abc'
 offsets,counts=im.tag_v2[273],im.tag_v2[279]
 if im.tag_v2[278]==1 and len(offsets)==len(counts)==h:
  encoded=[b[o:o+n] for o,n in zip(offsets,counts)]
 else:
  # Some Pillow/libtiff builds ignore RowsPerStrip=1 on MH encoding.
  # SFF is one MH record per line: never embed a multi-line TIFF strip.
  encoded=[]
  for y in range(h):
   row=im.crop((0,y,w,y+1));buf=io.BytesIO()
   row.save(buf,format='TIFF',compression='tiff_ccitt',tiffinfo={266:2,262:0,278:1})
   line=buf.getvalue();q=Image.open(io.BytesIO(line))
   assert q.size==(w,1) and q.tag_v2[266]==2 and q.tag_v2[262]==0 and q.tag_v2[278]==1
   assert len(q.tag_v2[273])==len(q.tag_v2[279])==1
   assert q.convert('RGBA').tobytes('raw','BGRA')==ref[y*w*4:(y+1)*w*4]
   off,n=q.tag_v2[273][0],q.tag_v2[279][0]
   encoded.append(line[off:off+n])
 assert len(encoded)==h
 for y,line in enumerate(encoded):
  if ref[y*w*4:(y+1)*w*4]==b'\xff'*(w*4):body+=bytes([217]);continue
  n=len(line);assert 0<n<=32767
  body+=(bytes([n]) if n<=216 else b'\x00'+st.pack('<H',n))+line
 def pg(nxt):return st.pack('<BB4BHHII',254,16,0,0,0,0,w,h,1,nxt)
 page=pg(38+len(body) if multi else 1)+body
 if multi:page+=pg(1)+bytes([217])*h
 return st.pack('<4sBBHHHII',b'Sfff',1,0,0,2 if multi else 1,20,38+len(body) if multi else 20,22+len(page))+page+b'\xfe\0',ref
if __name__=='__main__':
 with tempfile.TemporaryDirectory() as td:
  d=Path(td);n=os.environ.get('NASM','nasm')
  S.run([n,'-f','elf64','tests/harness.asm','-o',str(d/'h.o')],cwd=root,check=True)
  S.run(['ld',str(d/'h.o'),'-o',str(d/'h')],check=True)
  def dec(data):
   (d/'f').write_bytes(data);S.run([str(d/'h'),'s',str(d/'f'),str(d/'o'),'160'],check=True,timeout=4)
   b=(d/'o').read_bytes();return st.unpack('<8Q',b[:64]),b[64:]
  for w,h in [(32,3),(160,160),(2432,4)]:
   for pat in ['black','white','alt','random']:
    for multi in [False,True]:
     b,ref=sff(w,h,pat,multi);hdr,out=dec(b);assert hdr[:4]==(1,w,h,w) and out==ref,(w,h,pat,multi,hdr,out[:16],ref[:16])
  # Regression: one multi-line MH TIFF strip is NOT one valid SFF row.
  mb,_=fixture(160,160,'stripe','tiff_ccitt',fill=2,photo=0,rps=160)
  mi=Image.open(io.BytesIO(mb));assert len(mi.tag_v2[273])==1
  off,n=mi.tag_v2[273][0],mi.tag_v2[279][0];assert 0<n<=32767
  rec=(bytes([n]) if n<=216 else b'\0'+st.pack('<H',n))+mb[off:off+n]
  page=st.pack('<BB4BHHII',254,16,0,0,0,0,160,160,1,1)+rec
  invalid=st.pack('<4sBBHHHII',b'Sfff',1,0,0,1,20,20,22+len(page))+page+b'\xfe\0'
  assert dec(invalid)[0][0]!=1
  for i in [0,4,20,24,26,39]:
   m=bytearray(b);m[i]=255;assert dec(m)[0][0]!=1,i
  for i in range(0,len(b),max(1,len(b)//55)):assert dec(b[:i])[0][0]!=1
  print('24 SFF first pages exact, including multipage, short/extended records, skipped white lines; invalid and truncated records rejected.')
