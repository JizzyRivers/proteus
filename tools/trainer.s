# SPDX-License-Identifier: BSD-2-Clause OR CC0-1.0
#
# What runs in the game for a trainer: src/trainer_code.h is made from this by
# tools/trainer.py. All of it works at any address: the ones it needs are put in by
# src/trainer.c, in the places that have 0x5AFE00xx here.

.intel_syntax noprefix
.code32

.globl begin
# the game starts here now, n its own start comes after it. What goes in memory for
# the trainer is only allowed with this bit of cr0 off
begin:
	pushfd
	pushad
	cld
	mov eax, cr0
	push eax
	and eax, 0xFFFEFFFF
	mov cr0, eax
	mov ebp, 0x5AFE0000		# where the trainer is
	mov ecx, 0x5AFE0001		# its start
	call ecx
	pop eax
	mov cr0, eax
	popad
	popfd
	push 0x5AFE0002			# the game's own start
	ret

# what an .xbtf can ask for. They all take their words off the stack
.globl smbus
smbus:						# (command, value) to the chip w the fan n the light
	push edx
	push eax
	mov dx, 0xC004
	mov al, 0x20
	out dx, al
	mov dx, 0xC008
	mov al, [esp + 12]
	out dx, al
	mov dx, 0xC006
	mov al, [esp + 16]
	out dx, al
	out dx, al
	mov dx, 0xC002
	mov al, 0x1A
	out dx, al
	mov eax, 1000000
1:	dec eax
	jnz 1b
	pop eax
	pop edx
	ret 8

.globl patchit
patchit:					# (address, value)
	pushad
	mov ebx, cr0
	mov eax, ebx
	and eax, 0xFFFEFFFF
	mov cr0, eax
	mov edx, [esp + 36]
	mov eax, [esp + 40]
	mov [edx], eax
	mov cr0, ebx
	popad
	ret 8

.globl hookit
hookit:						# (address, a place in the trainer): goes there from now on
	pushad
	mov edx, [esp + 36]
	mov eax, [esp + 40]
	add eax, 0x5AFE0000
	mov byte ptr [edx], 0x68
	mov [edx + 1], eax
	mov byte ptr [edx + 5], 0xC3
	popad
	ret 8

.globl hookigk
hookigk:					# (the call that reads the pad): the buttons first come here
	pushad
	mov edx, [esp + 36]
	mov ecx, 32
2:	mov bl, [edx]			# which register has the pad: the push before it says so
	sub bl, 0x50
	cmp bl, 3
	jbe 3f
	dec edx
	loop 2b
	jmp 4f
3:	add bl, 0x48
	mov edi, 0x5AFE0003		# keys
	mov [edi + 2], bl			# (in the lea)
	mov edx, [esp + 36]
	mov eax, [edx + 1]
	lea eax, [eax + edx + 5]
	mov esi, 0x5AFE0004		# its two words of memory
	mov [esi + 4], eax
	sub edi, edx
	sub edi, 5
	mov [edx + 1], edi
4:	popad
	ret 4

# two buttons at once turn a cheat on n off. The trainers look at 10151 to 1015D
.globl keys
keys:
	push ecx
	lea ecx, [edx + 8]
	pushad
	mov esi, 0x5AFE0004
	cmp dword ptr [0x1014C], 0x1A4
	je 5f
	mov dword ptr [0x1014C], 0x1A4
	mov dword ptr [esi], 0
	xor eax, eax
	mov edi, 0x10150
	mov ecx, 5
	rep stosd
	jmp 8f
5:	movzx eax, byte ptr [ecx + 12]
	cmp eax, [esi]
	je 8f
	mov [esi], eax
	xor edi, edi
6:	movzx edx, byte ptr [esi + edi + 8]
	mov ebx, eax
	and ebx, edx
	cmp ebx, edx
	je 7f
	inc edi
	cmp edi, 13
	jb 6b
	jmp 8f
7:	xor byte ptr [edi + 0x10151], 1
8:	popad
	pop ecx
	pop ebx
	call dword ptr [0x5AFE0005]	# what was called there before
	push ebx
	xor ebx, ebx
	ret

# the little screens of some mod chips: there is none
.globl clear
clear:
	ret
.globl write
write:
	ret 8
.globl memory
memory:
	.long 0, 0
	# right stick w up, down, left, right. left stick w the same. both. back or start w each
	.byte 0x81, 0x82, 0x84, 0x88, 0x41, 0x42, 0x44, 0x48, 0xC0, 0x60, 0x50, 0xA0, 0x90, 0, 0, 0
.globl end
end:
