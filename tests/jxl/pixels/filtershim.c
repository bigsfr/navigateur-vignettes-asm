#define M __attribute__((ms_abi))
extern M int JxlVDcPlanes(void*);
extern M int JxlVGaborish(void*);
extern M int JxlVEpfOne(void*);
extern M int JxlVSigmaOne(void*);
extern M int JxlVToBgraSDR(void*);
int dc(void*p){return JxlVDcPlanes(p);}
int gab(void*p){return JxlVGaborish(p);}
int epf(void*p){return JxlVEpfOne(p);}
int sigma(void*p){return JxlVSigmaOne(p);}
int rgb(void*p){return JxlVToBgraSDR(p);}
