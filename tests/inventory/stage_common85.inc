; Standalone AddFile/ScanDir harness: the C stub recognizes only ordinary BMPs.
; Use the real V85 staging and publication code, supplying classification as in production.
RouteForName:
    sub rsp,40
    call ScanRoute84
    add rsp,40
    xor edx,edx
    ret
ScanPrepared85:
    ud2                         ; no ambiguous extensions in this harness
%include "inventory_pool85.inc"
