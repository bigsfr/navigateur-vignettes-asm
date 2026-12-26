bits 64
default rel
global MaybeTrimWorkerBuffers,TrimWorkerBuffers,threadWorkPtr,threadPixPtr,threadFileBufPtr,EnsureThreadBuffers,FileBufEnsure,GrowBuffer
%include "tests/profile/probe.asm"
