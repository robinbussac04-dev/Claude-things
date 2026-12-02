; Low-level routines not exposed through MSVC intrinsics.
; x86-64 Microsoft ABI: RCX = arg1, RDX = arg2, RAX = return.

.code

PUBLIC AsmReadCs
PUBLIC AsmReadSs
PUBLIC AsmReadDs
PUBLIC AsmReadEs
PUBLIC AsmReadFs
PUBLIC AsmReadGs
PUBLIC AsmReadTr
PUBLIC AsmReadLdtr
PUBLIC AsmSgdt
PUBLIC AsmSidt
PUBLIC AsmReadRflags

AsmReadCs PROC
    mov ax, cs
    ret
AsmReadCs ENDP

AsmReadSs PROC
    mov ax, ss
    ret
AsmReadSs ENDP

AsmReadDs PROC
    mov ax, ds
    ret
AsmReadDs ENDP

AsmReadEs PROC
    mov ax, es
    ret
AsmReadEs ENDP

AsmReadFs PROC
    mov ax, fs
    ret
AsmReadFs ENDP

AsmReadGs PROC
    mov ax, gs
    ret
AsmReadGs ENDP

AsmReadTr PROC
    str ax
    ret
AsmReadTr ENDP

AsmReadLdtr PROC
    sldt ax
    ret
AsmReadLdtr ENDP

; void AsmSgdt(DescriptorTable* out)   RCX = out
AsmSgdt PROC
    sgdt fword ptr [rcx]
    ret
AsmSgdt ENDP

; void AsmSidt(DescriptorTable* out)   RCX = out
AsmSidt PROC
    sidt fword ptr [rcx]
    ret
AsmSidt ENDP

AsmReadRflags PROC
    pushfq
    pop rax
    ret
AsmReadRflags ENDP

END
