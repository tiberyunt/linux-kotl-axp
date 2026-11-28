/* Minimal Linux/Alpha userspace smoke test, no libc.
 * SPDX-License-Identifier: MIT */
.set noreorder
.text
.globl _start
.ent _start
_start:
 br $9,1f
1:
 lda $16,1($31)
 lda $17,message-1b($9)
 lda $18,message_end-message($31)
 lda $0,4($31) /* Linux/Alpha write */
 call_pal 0x83
 lda $1,magic1-1b($9)
 ldl $16,0($1)
 lda $1,magic2-1b($9)
 ldl $17,0($1)
 lda $1,poweroff-1b($9)
 ldl $18,0($1)
 lda $0,311($31) /* Linux/Alpha reboot */
 call_pal 0x83
2:
 br $31,2b
.end _start
.balign 4
magic1: .long 0xfee1dead
magic2: .long 0x28121969
poweroff: .long 0x4321fedc
message: .ascii "PASS: Kotl Linux UEFI/DTB userspace\n"
message_end:
.section .note.GNU-stack,"",@progbits
