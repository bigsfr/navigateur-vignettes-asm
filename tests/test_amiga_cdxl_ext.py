"""AGAConv/AGABlaster custom CDXL per author's published header. First image only.
Known image and optionally external FFmpeg normalized standard frame for padded or custom 12-bit variants."""
import struct,tempfile,itertools,subprocess
import test_retro_amiga as r

def fixture(mode,c24,stereo,padmode,w=128,h=128):
    # RGB 4 planes or 6-plane EHB, 8-plane HAM.
    if mode=='rgb':planes=4; n=16
    elif mode=='ehb':planes=6;n=32
    elif mode=='aga6':planes=6;n=64
    elif mode=='blank':planes=0;n=1
    else:planes=8;n=64
    pal=[((i*3%16)*16,(i*5%16)*16,(i*7%16)*16) if not c24 else ((i*11)%256,(i*19)%256,(i*13)%256) for i in range(n)]
    idx=[[(x+y*5)%(1<<planes) for x in range(w)] for y in range(h)]
    enc=mode=='ham'
    old=r.cdxl_file(idx,planes,pal,0,enc=int(enc),ftype=0 if c24 else 1)
    plen=int.from_bytes(old[20:22],'big')
    palette=old[32:32+plen];video=old[32+plen:]
    audio=bytes(98*(stereo+1))
    align=1<<(max(1,padmode)-1)
    pp=-len(palette)%align;vp=-len(video)%align;ap=-len(audio)%align
    head=bytearray(old[:32]);head[0]=0;head[1]|=int(stereo)<<4
    struct.pack_into('>HBBHH',head,24,22050,24,0x11 if c24 else 1,((padmode<<12)|(pp<<8)|(vp<<4)|ap),0)
    if mode=='aga6':head[27]|=0x20
    if mode=='ham':head[1]|=1
    struct.pack_into('>H',head,22,98)
    body=palette+bytes(pp)+video+bytes(vp)+audio+bytes(ap)
    struct.pack_into('>I',head,2,len(body)+32)
    pal0=pal if c24 else [((R>>4)*17,(G>>4)*17,(B>>4)*17) for R,G,B in pal]
    expected=r.expected(idx,w,h,pal0,ham_bits=6 if mode=='ham' else 0,ehb=(mode=='ehb'))
    # Equivalent FFmpeg standard frame without container extensions; FFmpeg
    # currently mishandles padding and custom 12-bit so do not feed those.
    canonical=bytearray(old)
    canonical[1]|=int(stereo)<<4
    struct.pack_into('>H',canonical,22,98)
    canonical+=audio
    struct.pack_into('>I',canonical,2,len(canonical))
    return bytes(head)+body,expected,bytes(canonical) if mode in ('rgb','ham') else None
def main():
 with tempfile.TemporaryDirectory() as work:
    r.TMP=work;r.build();count=0
    for mode,c24,stereo,padmode in itertools.product(('rgb','ehb','aga6','blank','ham'),(0,1),(0,1),(1,3,5)):
        d,expected,canonical=fixture(mode,c24,stereo,padmode)
        h,p=r.run_asm(d);assert h[0]==1 and p==expected,(mode,c24,stereo,padmode,h)
        assert r.guard(d)[0]==0
        assert r.run_asm(d[:-1])[0][0]!=1
        if canonical and mode=='rgb':
            ref=subprocess.check_output(['ffmpeg','-hide_banner','-v','error','-f','cdxl','-i','pipe:','-frames:v','1','-f','rawvideo','-pix_fmt','bgra','pipe:'],input=canonical)
            assert ref==expected,(mode,c24,stereo,padmode,ref[:16],expected[:16])
            if c24 and padmode==1:
                direct=subprocess.check_output(['ffmpeg','-hide_banner','-v','error','-f','cdxl','-i','pipe:','-frames:v','1','-f','rawvideo','-pix_fmt','bgra','pipe:'],input=d)
                assert direct==expected

        count+=1
    d,expected,_=fixture('rgb',1,1,5,w=160,h=160)
    # Control padding nibble, unknown bit, file type and bad palette.
    for offset,value in ((27,0x91),(29,0xff),(28,0xff),(31,1),(18,1),(12,2),(1,8)):
        bad=bytearray(d);bad[offset]=value
        assert r.run_asm(bad)[0][0]!=1,(offset,value)
        assert r.guard(bad)[0]==0
    # Second frame may differ; thumbnail must still show first image.
    second,_,_=fixture('rgb',0,0,1,w=128,h=128)
    h,p=r.run_asm(d+second);assert h[0]==1 and p==expected
    print(count,'AGAConv extended first frames exact; normalized RGB oracle FFmpeg and direct RGB24; 7 malformed controls')
if __name__=='__main__':main()
