; Common entry for "observe" hooks. A per-hook stub loads r11 with its Observer
; and jumps here. Every argument register is saved into a WmlContext, the
; callback runs, the registers are restored and control JUMPS to the original,
; so stack arguments and the return path are exactly as the caller left them.
;
; Frame (0E8h bytes; keeps rsp 16-byte aligned for the call):
;   +00h  shadow space for WmlDispatch
;   +20h  WmlContext: rcx rdx r8 r9 rax r10 | stack hook | xmm0..xmm5 | skip

EXTERN WmlDispatch:PROC

.code
WmlThunk PROC FRAME
    sub     rsp, 0E8h
    .allocstack 0E8h
    .endprolog

    mov     [rsp+20h], rcx
    mov     [rsp+28h], rdx
    mov     [rsp+30h], r8
    mov     [rsp+38h], r9
    mov     [rsp+40h], rax
    mov     [rsp+48h], r10
    lea     rax, [rsp+0E8h]             ; rsp as it was on entry
    mov     [rsp+50h], rax
    mov     [rsp+58h], r11
    movups  [rsp+60h], xmm0
    movups  [rsp+70h], xmm1
    movups  [rsp+80h], xmm2
    movups  [rsp+90h], xmm3
    movups  [rsp+0A0h], xmm4
    movups  [rsp+0B0h], xmm5
    mov     qword ptr [rsp+0C0h], 0

    lea     rcx, [rsp+20h]
    call    WmlDispatch                 ; rax = original, or 0 to skip it
    mov     r11, rax

    movups  xmm0, [rsp+60h]
    movups  xmm1, [rsp+70h]
    movups  xmm2, [rsp+80h]
    movups  xmm3, [rsp+90h]
    movups  xmm4, [rsp+0A0h]
    movups  xmm5, [rsp+0B0h]
    mov     rcx, [rsp+20h]
    mov     rdx, [rsp+28h]
    mov     r8,  [rsp+30h]
    mov     r9,  [rsp+38h]
    mov     rax, [rsp+40h]
    mov     r10, [rsp+48h]
    add     rsp, 0E8h
    test    r11, r11
    jz      skip_original
    jmp     r11
skip_original:
    ret                                 ; rax / xmm0 hold the callback's result
WmlThunk ENDP
END
