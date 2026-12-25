extern __attribute__((ms_abi)) int JxlVReconstructBlock(void*);
int recon(void*p){return JxlVReconstructBlock(p);}
