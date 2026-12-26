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
