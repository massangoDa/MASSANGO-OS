    .code16
    .section .text
    .globl _start

# MASSANGO OS stage 2 / tiny kernel.
# Loaded by boot/boot.S at 0000:7e00. Still in 16-bit real mode for v0.1.
_start:
    cli
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $0x7c00, %sp
    sti
    cld

    call show_splash
    call start_shell

hang:
    cli
    hlt
    jmp hang

# ---------------------------------------------------------------------------
# Boot splash: direct VGA text-memory writes.
# ---------------------------------------------------------------------------
show_splash:
    # 80x25 text mode, then hide the cursor during the splash.
    movw $0x0003, %ax
    int $0x10
    movb $0x01, %ah
    movw $0x2000, %cx
    int $0x10

    call clear_vga

    movw $splash_title, %si
    movw $((5 * 80 + 32) * 2), %di
    movb $0x0f, %ah                 # bright white on black
    call print_at

    movw $splash_powered, %si
    movw $((7 * 80 + 30) * 2), %di
    movb $0x0e, %ah                 # yellow on black
    call print_at

    movw $splash_subtitle, %si
    movw $((9 * 80 + 27) * 2), %di
    movb $0x07, %ah                 # light gray on black
    call print_at

    movw $splash_bar, %si
    movw $((12 * 80 + 29) * 2), %di
    movb $0x07, %ah
    call print_at

    # Fill the loading bar, one cell per BIOS timer tick.
    movw $((12 * 80 + 30) * 2), %di
    movw $20, %cx
1:
    pushw %cx
    pushw %di
    pushw %es
    movw $0xb800, %bx
    movw %bx, %es
    movw $0x0e23, %ax               # '#' with yellow attribute
    stosw
    popw %es
    call wait_tick
    popw %di
    addw $2, %di
    popw %cx
    loop 1b

    # Hold the splash briefly before entering the shell.
    movw $8, %cx
2:
    pushw %cx
    call wait_tick
    popw %cx
    loop 2b
    ret

clear_vga:
    pushw %es
    movw $0xb800, %ax
    movw %ax, %es
    xorw %di, %di
    movw $2000, %cx
    movw $0x0720, %ax               # space, light gray on black
    rep stosw
    popw %es
    ret

# print_at: SI = NUL-terminated string, DI = VGA byte offset, AH = attribute.
print_at:
    pushw %es
    movw $0xb800, %bx
    movw %bx, %es
1:
    lodsb
    testb %al, %al
    jz 2f
    stosw
    jmp 1b
2:
    popw %es
    ret

wait_tick:
    xorb %ah, %ah
    int $0x1a
    movw %dx, %bx
1:
    xorb %ah, %ah
    int $0x1a
    cmpw %bx, %dx
    je 1b
    ret

# ---------------------------------------------------------------------------
# Tiny keyboard-first shell.
# ---------------------------------------------------------------------------
start_shell:
    call clear_bios
    movw $banner_msg, %si
    call print_bios
    movw $prompt_msg, %si
    call print_bios
    xorw %bx, %bx                   # input length

read_key:
    xorb %ah, %ah
    int $0x16                       # AL = ASCII, AH = scancode

    cmpb $0x0d, %al                 # Enter
    je enter_key
    cmpb $0x08, %al                 # Backspace
    je backspace_key
    cmpb $0x20, %al
    jb read_key
    cmpb $0x7e, %al
    ja read_key
    cmpw $63, %bx
    jae read_key

    movb %al, input_buffer(%bx)
    incw %bx
    movb $0x0e, %ah
    pushw %bx
    xorw %bx, %bx
    int $0x10
    popw %bx
    jmp read_key

backspace_key:
    testw %bx, %bx
    jz read_key
    decw %bx
    pushw %bx
    movw $0x0e08, %ax
    xorw %bx, %bx
    int $0x10
    movw $0x0e20, %ax
    int $0x10
    movw $0x0e08, %ax
    int $0x10
    popw %bx
    jmp read_key

enter_key:
    movb $0, input_buffer(%bx)
    movw $newline_msg, %si
    call print_bios
    call execute_command
    movw $prompt_msg, %si
    call print_bios
    xorw %bx, %bx
    jmp read_key

execute_command:
    cmpb $0, input_buffer
    je 9f

    movw $input_buffer, %si
    movw $cmd_help, %di
    call streq
    testw %ax, %ax
    jnz do_help

    movw $input_buffer, %si
    movw $cmd_about, %di
    call streq
    testw %ax, %ax
    jnz do_about

    movw $input_buffer, %si
    movw $cmd_clear, %di
    call streq
    testw %ax, %ax
    jnz do_clear

    movw $input_buffer, %si
    movw $cmd_reboot, %di
    call streq
    testw %ax, %ax
    jnz do_reboot

    movw $unknown_msg, %si
    call print_bios
9:
    ret

do_help:
    movw $help_msg, %si
    call print_bios
    ret

do_about:
    movw $about_msg, %si
    call print_bios
    ret

do_clear:
    call clear_bios
    movw $banner_msg, %si
    call print_bios
    ret

do_reboot:
    ljmp $0xffff, $0x0000

# streq: SI and DI point to NUL-terminated strings. Returns AX=1 if equal.
streq:
1:
    movb (%si), %al
    movb (%di), %ah
    cmpb %ah, %al
    jne 2f
    testb %al, %al
    jz 3f
    incw %si
    incw %di
    jmp 1b
2:
    xorw %ax, %ax
    ret
3:
    movw $1, %ax
    ret

clear_bios:
    movw $0x0003, %ax
    int $0x10
    ret

# print_bios: SI = NUL-terminated string.
print_bios:
    lodsb
    testb %al, %al
    jz 1f
    movb $0x0e, %ah
    xorw %bx, %bx
    int $0x10
    jmp print_bios
1:
    ret

# ---------------------------------------------------------------------------
# Strings and buffers.
# ---------------------------------------------------------------------------
splash_title:
    .asciz "M A S S A N G O"
splash_powered:
    .asciz "Powered by MASSANGO"
splash_subtitle:
    .asciz "keyboard-first personal OS"
splash_bar:
    .asciz "[                    ]"

banner_msg:
    .asciz "MASSANGO OS v0.1\r\nPowered by MASSANGO\r\nType 'help' and press Enter.\r\n\r\n"
prompt_msg:
    .asciz "massango> "
newline_msg:
    .asciz "\r\n"
help_msg:
    .asciz "commands: help about clear reboot\r\n"
about_msg:
    .asciz "MASSANGO OS - built from scratch for one PC.\r\n"
unknown_msg:
    .asciz "unknown command\r\n"

cmd_help:
    .asciz "help"
cmd_about:
    .asciz "about"
cmd_clear:
    .asciz "clear"
cmd_reboot:
    .asciz "reboot"

input_buffer:
    .skip 64
