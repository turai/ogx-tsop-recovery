// Runs from Modxo's rescue area (modxo/modxo/include/modxo/rescue.h) at 90040000, on a console in TSOP mode: the X-codes left a jump to it at RAM 0.
// Copies the program (tsop_flasher) with its order and the BIOS image to RAM, and runs it. The header (rescue.py) at 90040800:
// magic, the program's length, the order's 16 bytes.
    .code32
    .globl _start
_start:
    cli
    cld
    movl $0x01880000, %esp
    movl $0x90043C00, %esi      // the program
    movl $0x01800000, %edi
    movl 0x90040804, %ecx
    addl $3, %ecx
    shrl $2, %ecx
    rep movsl
    movl $0x90040808, %esi      // the order
    movl $0x018FFFF0, %edi
    movl $4, %ecx
    rep movsl
    movl $0x90000000, %esi      // the image
    movl $0x01900000, %edi
    movl $0x10000, %ecx
    rep movsl
    movl $0x01800000, %eax
    jmp *%eax

// The exception route (docs/how-it-works.md, "Fast route"): after a CF9 reset MCPX 1.0 has no boot ROM, and the CPU starts at FFFFFFF0 in the TSOP. A blank chip has FF FF there,
// an invalid instruction: the CPU, in real mode, goes on where the vector table at RAM 0 points. All vectors point to the handler below, which the program on the TV
// copies to RAM 400. It enters protected mode and comes here, to 90040400: in the boot ROM's place, run the X-codes (they set up RAM), then the loader above.
// Uses no RAM.
    .org 0x400
interpreter:
    movl $0x10, %eax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movl $0x90043000, %esi      // rescue.py XCODES_1_0
    xorl %edi, %edi             // the accumulator
next:
    movzbl (%esi), %ebp
    movl 1(%esi), %ebx
    movl 5(%esi), %ecx
    addl $9, %esi
    cmpl $0x07, %ebp            // another opcode, with the accumulator as its second operand
    jne 1f
    movzbl %bl, %ebp
    movl %ecx, %ebx
    movl %edi, %ecx
1:  cmpl $0x02, %ebp
    jne 1f
    movl (%ebx), %edi
    jmp next
1:  cmpl $0x03, %ebp
    jne 1f
    movl %ecx, (%ebx)
    jmp next
1:  cmpl $0x04, %ebp
    jne 1f
    movl %ebx, %eax
    movw $0xCF8, %dx
    outl %eax, %dx
    movl %ecx, %eax
    movw $0xCFC, %dx
    outl %eax, %dx
    jmp next
1:  cmpl $0x05, %ebp
    jne 1f
    movl %ebx, %eax
    movw $0xCF8, %dx
    outl %eax, %dx
    movw $0xCFC, %dx
    inl %dx, %eax
    movl %eax, %edi
    jmp next
1:  cmpl $0x06, %ebp
    jne 1f
    andl %ebx, %edi
    orl %ecx, %edi
    jmp next
1:  cmpl $0x08, %ebp
    jne 1f
    cmpl %ebx, %edi
    je next
    addl %ecx, %esi
    jmp next
1:  cmpl $0x09, %ebp
    jne 1f
    addl %ecx, %esi
    jmp next
1:  cmpl $0x11, %ebp
    jne 1f
    movl %ebx, %edx
    movb %cl, %al
    outb %al, %dx
    jmp next
1:  cmpl $0x12, %ebp
    jne 1f
    movl %ebx, %edx
    inb %dx, %al
    movzbl %al, %edi
    jmp next
1:  cmpl $0xEE, %ebp
    jne next
finish:
    movl $0x2FF, %ecx           // the MTRRs' default type, then the caches on, as the boot ROM does it
    xorl %edx, %edx
    movl %ebx, %eax
    wrmsr
    movl %cr0, %eax
    andl $0x9FFFFFFF, %eax
    movl %eax, %cr0
    movl $0x90040000, %eax
    jmp *%eax

    .org 0x600
    .code16
handler:                        // runs at 0000:0400
    cli
    invd                        // whatever the caches kept: all we need was written past them
    movl $0x80000084, %eax      // the memory limit, 64 MB: above it is LPC
    movw $0xCF8, %dx
    outl %eax, %dx
    movl $0x03FFFFFF, %eax
    movw $0xCFC, %dx
    outl %eax, %dx
    lgdtl gdt_register - handler + 0x400
    movl %cr0, %eax
    orb $1, %al
    movl %eax, %cr0
    ljmpl $8, $0x90040400
    .balign 8
gdt:
    .quad 0, 0x00CF9A000000FFFF, 0x00CF92000000FFFF
gdt_register:
    .word 23
    .long gdt - handler + 0x400

// Stock BIOSes: the CPU starts in the copy of an old boot ROM in their last 512 bytes and comes to X-codes of ours (decoy.py). They have set up RAM and end here, at
// 90040700, in protected mode. The flat segments in use are the TSOP's: ours replace them before that is erased.
    .org 0x700
    .code32
from_decoy:
    invd
    lgdtl 0x90040700 + gdt_register_2 - from_decoy
    movl $0x806, %ebx
    movl $0x90040000 + finish - _start, %eax
    jmp *%eax
    .balign 8
gdt_2:
    .quad 0, 0x00CF9A000000FFFF, 0x00CF92000000FFFF
gdt_register_2:
    .word 23
    .long 0x90040700 + gdt_2 - from_decoy
