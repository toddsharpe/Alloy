; The host's assembly: a frame that stands for a saved context, so the unwinder passes through it straight to where that context was

_TEXT SEGMENT

; PhxCallOnContext(callback, record, context) calls callback(record, context) on a frame whose unwind data is a machine frame (rip, rsp) and save slots (the other registers) filled from the context
PhxCallOnContext PROC FRAME
	sub rsp, 128h
	.pushframe
	.allocstack 100h
	.savereg rbx, 20h
	.savereg rbp, 28h
	.savereg rsi, 30h
	.savereg rdi, 38h
	.savereg r12, 40h
	.savereg r13, 48h
	.savereg r14, 50h
	.savereg r15, 58h
	.savexmm128 xmm6, 60h
	.savexmm128 xmm7, 70h
	.savexmm128 xmm8, 80h
	.savexmm128 xmm9, 90h
	.savexmm128 xmm10, 0A0h
	.savexmm128 xmm11, 0B0h
	.savexmm128 xmm12, 0C0h
	.savexmm128 xmm13, 0D0h
	.savexmm128 xmm14, 0E0h
	.savexmm128 xmm15, 0F0h
	.endprolog
	mov rax, [r8 + 0F8h]
	mov [rsp + 100h], rax
	mov rax, [r8 + 98h]
	mov [rsp + 118h], rax
	mov rax, [r8 + 90h]
	mov [rsp + 20h], rax
	mov rax, [r8 + 0A0h]
	mov [rsp + 28h], rax
	mov rax, [r8 + 0A8h]
	mov [rsp + 30h], rax
	mov rax, [r8 + 0B0h]
	mov [rsp + 38h], rax
	mov rax, [r8 + 0D8h]
	mov [rsp + 40h], rax
	mov rax, [r8 + 0E0h]
	mov [rsp + 48h], rax
	mov rax, [r8 + 0E8h]
	mov [rsp + 50h], rax
	mov rax, [r8 + 0F0h]
	mov [rsp + 58h], rax
	movaps xmm0, xmmword ptr [r8 + 200h]
	movaps xmmword ptr [rsp + 60h], xmm0
	movaps xmm0, xmmword ptr [r8 + 210h]
	movaps xmmword ptr [rsp + 70h], xmm0
	movaps xmm0, xmmword ptr [r8 + 220h]
	movaps xmmword ptr [rsp + 80h], xmm0
	movaps xmm0, xmmword ptr [r8 + 230h]
	movaps xmmword ptr [rsp + 90h], xmm0
	movaps xmm0, xmmword ptr [r8 + 240h]
	movaps xmmword ptr [rsp + 0A0h], xmm0
	movaps xmm0, xmmword ptr [r8 + 250h]
	movaps xmmword ptr [rsp + 0B0h], xmm0
	movaps xmm0, xmmword ptr [r8 + 260h]
	movaps xmmword ptr [rsp + 0C0h], xmm0
	movaps xmm0, xmmword ptr [r8 + 270h]
	movaps xmmword ptr [rsp + 0D0h], xmm0
	movaps xmm0, xmmword ptr [r8 + 280h]
	movaps xmmword ptr [rsp + 0E0h], xmm0
	movaps xmm0, xmmword ptr [r8 + 290h]
	movaps xmmword ptr [rsp + 0F0h], xmm0
	mov rax, rcx
	mov rcx, rdx
	mov rdx, r8
	call rax
	nop
	add rsp, 128h
	ret
PhxCallOnContext ENDP

_TEXT ENDS

END
