#include <stdint.h>
#include <stddef.h>
extern __attribute__((ms_abi)) int DecodeVnNative(const void*, size_t, int, void*);
int decode(const void* p,size_t n,void* info){return DecodeVnNative(p,n,160,info);}

extern __attribute__((ms_abi)) int PcxPsdInflate(const void*,size_t,void*,size_t,void*,void*);
extern __attribute__((ms_abi)) int PcxPsdInflateStrict(const void*,size_t,void*,size_t,void*,void*);
int inflate_legacy(const void*p,size_t n,void*d,size_t m,void*t,void*i){return PcxPsdInflate(p,n,d,m,t,i);}
int inflate_strict(const void*p,size_t n,void*d,size_t m,void*t,void*i){return PcxPsdInflateStrict(p,n,d,m,t,i);}

extern __attribute__((ms_abi)) int DecodeVnMoreNative(const void*,size_t,int,void*,const char*);
int decode_more(const void*p,size_t n,void*i,const char*ext){return DecodeVnMoreNative(p,n,160,i,ext);}

extern __attribute__((ms_abi)) int DecodeVnTlgNative(const void*,size_t,int,void*);
int decode_tlg(const void*p,size_t n,void*i){return DecodeVnTlgNative(p,n,160,i);}

extern __attribute__((ms_abi)) int DecodeVnHgNative(const void*,size_t,int,void*);
int decode_hg(const void*p,size_t n,void*i){return DecodeVnHgNative(p,n,160,i);}

extern __attribute__((ms_abi)) int DecodeVnG00Native(const void*,size_t,int,void*);
int decode_g00(const void*p,size_t n,void*i){return DecodeVnG00Native(p,n,160,i);}

extern __attribute__((ms_abi)) int DecodeVnWipNative(const void*,size_t,int,void*);
int decode_wip(const void*p,size_t n,void*i){return DecodeVnWipNative(p,n,160,i);}

extern __attribute__((ms_abi)) int DecodeVnLgfNative(const void*,size_t,int,void*),DecodeVnVspNative(const void*,size_t,int,void*);
int decode_lgf(const void*p,size_t n,void*i){return DecodeVnLgfNative(p,n,160,i);}
int decode_vsp(const void*p,size_t n,void*i){return DecodeVnVspNative(p,n,160,i);}

extern __attribute__((ms_abi)) int DecodeVnRctNative(const void*,size_t,int,void*),DecodeVnCrxNative(const void*,size_t,int,void*);
int decode_rct(const void*p,size_t n,void*i){return DecodeVnRctNative(p,n,160,i);}
int decode_crx(const void*p,size_t n,void*i){return DecodeVnCrxNative(p,n,160,i);}

extern __attribute__((ms_abi)) int DecodeVnLfgNative(const void*,size_t,int,void*),DecodeVnWcgNative(const void*,size_t,int,void*);
int decode_lfg(const void*p,size_t n,void*i){return DecodeVnLfgNative(p,n,160,i);}
int decode_wcg(const void*p,size_t n,void*i){return DecodeVnWcgNative(p,n,160,i);}

extern __attribute__((ms_abi)) int DecodeVnDrsPlain(const void*,size_t,int,void*);
int decode_drs(const void*p,size_t n,void*i){return DecodeVnDrsPlain(p,n,160,i);}

extern __attribute__((ms_abi)) int DecodeVnGalPlain(const void*,size_t,int,void*);
int decode_gal(const void*p,size_t n,void*i){return DecodeVnGalPlain(p,n,160,i);}
