    .code16
    .section .text
    .globl _start

# MASSANGO OS stage 1 bootloader.
# BIOS loads this sector at 0000:7c00 and passes the boot drive in DL.
# We load stage 2 (16 sectors, 8 KiB max) to 0000:7e00 and jump to it.
_start:
    cli
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $0x7c00, %sp
    sti

    movb %dl, boot_drive

    # Reset the disk system before reading.
    xorw %ax, %ax
    movb boot_drive, %dl
    int $0x13

    # Read stage 2: cylinder 0, head 0, sectors 2..17.
    movw $0x7e00, %bx
    movb $0x02, %ah        # BIOS read sectors
    movb $16, %al          # 16 sectors = 8192 bytes
    movb $0, %ch           # cylinder 0
    movb $2, %cl           # starting sector
    movb $0, %dh           # head 0
    movb boot_drive, %dl
    int $0x13
    jc disk_error

    jmp 0x7e00

disk_error:
    movw $error_msg, %si
1:
    lodsb
    testb %al, %al
    jz hang
    movb $0x0e, %ah
    xorw %bx, %bx
    int $0x10
    jmp 1b

hang:
    cli
    hlt
    jmp hang

boot_drive:
    .byte 0

error_msg:
    .asciz "MASSANGO: disk read error\r\n"

    # MBR partition table. Some BIOS implementations are happier booting a
    # USB stick when the first sector also looks like a hard-disk MBR.
    # Stage 2 lives in the unpartitioned gap at sectors 1..16; the marked
    # partition starts at LBA 2048 and is reserved for the future filesystem.
    .fill 446 - (. - _start), 1, 0
    .byte 0x80                      # bootable
    .byte 0x20, 0x21, 0x00          # start CHS (approx. LBA 2048)
    .byte 0x83                      # partition type: Linux/native
    .byte 0xfe, 0xff, 0xff          # end CHS: max
    .long 2048                      # start LBA
    .long 129024                    # sector count (64 MiB image total)
    .fill 48, 1, 0                  # remaining partition entries
    .word 0xaa55
