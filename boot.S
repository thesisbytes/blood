# BloodOS bring-up: GRUB hands us 32-bit mode, we climb to 64-bit and call C.
.set FLAGS, 0x10007                 # page align, memory map, video mode, explicit load addresses
.set KBASE, 0x600000000000          # the kernel sees physical memory from here; Linux programs own everything below
.section .multiboot,"a"
.align 4
mb: .long 0x1BADB002, FLAGS, -(0x1BADB002+FLAGS)
    .long mb-KBASE, 0x100000, _edata-KBASE, _end-KBASE, _start-KBASE
    .long 0,1024,768,32             # linear framebuffer, preferred mode

.section .bss
.align 4096
.globl pml4, pdpt
pml4: .skip 4096
pdpt: .skip 4096
pds:  .skip 4096*4
.align 16
      .skip 1048576
stack_top:
      .skip 32768
irq_top:
      .skip 32768
fault_top:
.globl ticks
.align 8
ticks: .skip 8
kernel_fs: .skip 8
cur_ctx: .skip 8
k_rsp: .skip 8
u_rsp: .skip 8
u_rax: .skip 8

.section .text
.code32
.globl _start
_start:
    cli
    cld
    mov $stack_top-KBASE, %esp
    mov %eax, %esi                  # magic, second C argument
    mov %ebx, %ebp                  # multiboot info
    mov $pdpt-KBASE+3, %eax
    mov %eax, pml4-KBASE
    mov %eax, pml4-KBASE+192*8
    mov $pds-KBASE+3, %eax
    xor %ecx, %ecx
1:  mov %eax, pdpt-KBASE(,%ecx,8)
    add $4096, %eax
    inc %ecx
    cmp $4, %ecx
    jne 1b
    xor %ecx, %ecx                  # identity map 4 GiB in 2 MiB pages
2:  mov %ecx, %eax
    shl $21, %eax
    or $0x83, %eax
    mov %eax, pds-KBASE(,%ecx,8)
    inc %ecx
    cmp $2048, %ecx
    jne 2b
    mov $pml4-KBASE, %eax
    mov %eax, %cr3
    mov $0x620, %eax                # PAE + SSE
    mov %eax, %cr4
    mov $0xC0000080, %ecx
    rdmsr
    or $0x901, %eax                 # long mode, no-execute, syscall
    wrmsr
    mov $0x80010033, %eax           # paging, WP, MP, NE, ET, PE
    mov %eax, %cr0
    lgdt gdtr-KBASE
    ljmp $8, $long_mode-KBASE
.code64
long_mode:
    movabs $high, %rax
    jmp *%rax
high:
    lgdt gdtr_high(%rip)
    mov $16, %ax
    mov %ax, %ds
    mov %ax, %es
    mov %ax, %ss
    xor %eax, %eax
    mov %ax, %fs
    mov %ax, %gs
    lea tss(%rip), %rax             # fill in the TSS descriptor base
    mov %ax, gdt+24+2(%rip)
    shr $16, %rax
    mov %al, gdt+24+4(%rip)
    mov %ah, gdt+24+7(%rip)
    shr $16, %rax
    mov %eax, gdt+24+8(%rip)
    mov $24, %ax
    ltr %ax
    fninit
    lea stack_top(%rip), %rsp
    mov %ebp, %edi
    xor %ebp, %ebp
    call boot_main
3:  cli
    hlt
    jmp 3b

# Blood code uses the red zone below rsp, so interrupts MUST switch stacks (IST1).
.globl isr_timer, isr_ignore, isr_ignore2
isr_timer:
    push $0
    push $32
    push %rax
    incq ticks(%rip)
    mov $0x20, %al
    out %al, $0x20
    pop %rax
    testb $3, 24(%rsp)              # interrupted a Linux program? report back to the kernel
    jnz user_exit
    add $16, %rsp
    iretq
isr_ignore2:
    push %rax
    mov $0x20, %al
    out %al, $0xA0
    out %al, $0x20
    pop %rax
    iretq
isr_ignore:
    push %rax
    mov $0x20, %al
    out %al, $0x20
    pop %rax
    iretq

.macro FAULT n err
fault_\n:
    .if \err == 0
    push $0
    .endif
    push $\n
    jmp fault_common
.endm
.irp n,0,1,2,3,4,5,6,7,9,15,16,18,19,20,22,23,24,25,26,27,28,31
    FAULT \n 0
.endr
.irp n,8,10,11,12,13,14,17,21,29,30
    FAULT \n 1
.endr
fault_common:
    testb $3, 24(%rsp)
    jnz user_exit
    pop %rdi
    pop %rsi
    mov (%rsp), %rdx
    mov %cr2, %rcx
    and $-16, %rsp
    call cpu_fault
4:  hlt
    jmp 4b

# u64 enter_user(u64 *ctx): run a program until it makes a system call (256), faults, or the timer ticks (32).
# ctx: rax rbx rcx rdx rsi rdi rbp rsp r8-r15 rip rflags fsbase vec err cr2, and an XSAVE area at +1024.
.globl enter_user, syscall_entry, kernel_fs
enter_user:
    push %rbx
    push %rbp
    push %r12
    push %r13
    push %r14
    push %r15
    cli
    mov %rsp, k_rsp(%rip)
    mov %rdi, cur_ctx(%rip)
    mov $0xC0000100, %ecx
    mov 144(%rdi), %eax
    mov 148(%rdi), %edx
    wrmsr
    mov $7, %eax
    xor %edx, %edx
    xrstor64 1024(%rdi)
    mov 136(%rdi), %rax             # only the harmless flags; interrupts always on
    and $0x200CD5, %rax
    or $0x202, %rax
    push $0x2B
    push 56(%rdi)
    push %rax
    push $0x33
    push 128(%rdi)
    mov 0(%rdi), %rax
    mov 8(%rdi), %rbx
    mov 16(%rdi), %rcx
    mov 24(%rdi), %rdx
    mov 32(%rdi), %rsi
    mov 48(%rdi), %rbp
    mov 64(%rdi), %r8
    mov 72(%rdi), %r9
    mov 80(%rdi), %r10
    mov 88(%rdi), %r11
    mov 96(%rdi), %r12
    mov 104(%rdi), %r13
    mov 112(%rdi), %r14
    mov 120(%rdi), %r15
    mov 40(%rdi), %rdi
    iretq

.macro SAVE_REGS                    # rsp = ctx; everything but rax rsp rip rflags
    mov %rbx, 8(%rsp)
    mov %rcx, 16(%rsp)
    mov %rdx, 24(%rsp)
    mov %rsi, 32(%rsp)
    mov %rdi, 40(%rsp)
    mov %rbp, 48(%rsp)
    mov %r8, 64(%rsp)
    mov %r9, 72(%rsp)
    mov %r10, 80(%rsp)
    mov %r11, 88(%rsp)
    mov %r12, 96(%rsp)
    mov %r13, 104(%rsp)
    mov %r14, 112(%rsp)
    mov %r15, 120(%rsp)
.endm
syscall_entry:
    mov %rsp, u_rsp(%rip)
    mov cur_ctx(%rip), %rsp
    mov %rax, 0(%rsp)
    SAVE_REGS
    mov %rcx, 128(%rsp)
    mov %r11, 136(%rsp)
    mov u_rsp(%rip), %rax
    mov %rax, 56(%rsp)
    movq $256, 152(%rsp)
    jmp leave_user
user_exit:                          # stack: vec err rip cs rflags rsp ss
    mov %rax, u_rax(%rip)
    mov %rsp, u_rsp(%rip)
    mov cur_ctx(%rip), %rsp
    SAVE_REGS
    mov u_rax(%rip), %rax
    mov %rax, 0(%rsp)
    mov u_rsp(%rip), %rsi
    mov 0(%rsi), %rax
    mov %rax, 152(%rsp)
    mov 8(%rsi), %rax
    mov %rax, 160(%rsp)
    mov 16(%rsi), %rax
    mov %rax, 128(%rsp)
    mov 32(%rsi), %rax
    mov %rax, 136(%rsp)
    mov 40(%rsi), %rax
    mov %rax, 56(%rsp)
    mov %cr2, %rax
    mov %rax, 168(%rsp)
leave_user:
    cld
    mov $7, %eax
    xor %edx, %edx
    xsave64 1024(%rsp)
    mov 152(%rsp), %rbx
    mov k_rsp(%rip), %rsp
    mov $0xC0000100, %ecx
    mov kernel_fs(%rip), %eax
    mov kernel_fs+4(%rip), %edx
    wrmsr
    movl $0x1F80, -8(%rsp)
    ldmxcsr -8(%rsp)
    sti
    mov %rbx, %rax
    pop %r15
    pop %r14
    pop %r13
    pop %r12
    pop %rbp
    pop %rbx
    ret

.globl _setjmp, _longjmp
_setjmp:
    mov %rbx,0(%rdi)
    mov %rbp,8(%rdi)
    mov %r12,16(%rdi)
    mov %r13,24(%rdi)
    mov %r14,32(%rdi)
    mov %r15,40(%rdi)
    lea 8(%rsp),%rax
    mov %rax,48(%rdi)
    mov (%rsp),%rax
    mov %rax,56(%rdi)
    xor %eax,%eax
    ret
_longjmp:
    mov %esi,%eax
    test %eax,%eax
    jnz 5f
    inc %eax
5:  mov 0(%rdi),%rbx
    mov 8(%rdi),%rbp
    mov 16(%rdi),%r12
    mov 24(%rdi),%r13
    mov 32(%rdi),%r14
    mov 40(%rdi),%r15
    mov 48(%rdi),%rsp
    jmp *56(%rdi)

.section .data
.align 16
gdt: .quad 0
     .quad 0x00AF9A000000FFFF
     .quad 0x00CF92000000FFFF
     .quad 0x0000890000000067, 0
     .quad 0x00CFF2000000FFFF       # 0x28 user data
     .quad 0x00AFFA000000FFFF       # 0x30 user code
gdtr: .word gdtr-gdt-1
      .long gdt-KBASE, 0
gdtr_high: .word gdtr-gdt-1
      .quad gdt
.align 16
tss: .long 0
     .quad stack_top, 0, 0          # rsp0-2
     .quad 0
     .quad irq_top, fault_top       # IST1, IST2
     .quad 0,0,0,0,0
     .quad 0
     .word 0, 104
.section .rodata
.globl fault_table, font_psf
.align 8
fault_table:
.irp n,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    .quad fault_\n
.endr
font_psf: .incbin "font.psf"
.section .note.GNU-stack,"",@progbits
