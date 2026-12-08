bits 16
org 0x7c00

start:
	mov ax, 0x0e41
	int 0x10
	hlt
	jmp start

times 16 - ($ - $$) db 0x90
dw 0xaa55
