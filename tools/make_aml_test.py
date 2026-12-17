#!/usr/bin/env python3
"""Generate a synthetic DSDT AML stream + C harness data for aml.h test."""
import struct

def pkglen(n):
    # n = total length including pkglen field
    if n < 64:
        return bytes([n])
    # 2-byte form: total = payload + 2
    v = n
    return bytes([0x40 | (v & 0x0f), (v >> 4) & 0xff])

def pkg(opcode_bytes, body):
    total = len(opcode_bytes) + len(body)
    # pkglen counts itself + body (not opcode)
    pl = pkglen(len(body) + 1)
    if len(pl) == 2:
        pl = pkglen(len(body) + 2)
    return opcode_bytes + pl + body

def name_seg(s):
    return s.encode().ljust(4, b'_')[:4]

def name_op(name, data):
    return b'\x08' + name_seg(name) + data

def string(s):
    return b'\x0d' + s.encode() + b'\x00'

def integer(v):
    if v == 0: return b'\x00'
    if v == 1: return b'\x01'
    if v < 256: return b'\x0a' + bytes([v])
    if v < 65536: return b'\x0b' + struct.pack('<H', v)
    return b'\x0c' + struct.pack('<I', v)

def method(name, argc, body):
    return pkg(b'\x14', name_seg(name) + bytes([argc]) + body)

def device(name, body):
    return pkg(b'\x5b\x82', name_seg(name) + body)

def scope(name_bytes, body):
    return pkg(b'\x10', name_bytes + body)

def package(elements):
    body = bytes([len(elements)]) + b''.join(elements)
    return pkg(b'\x12', body)

def field(region, access, fields):
    # fields: list of (name or None for reserved, bits)
    body = name_seg(region) + bytes([access])
    for nm, bits in fields:
        if nm is None:
            body += b'\x00' + pkglen(bits)
        else:
            body += name_seg(nm) + pkglen(bits)
    return pkg(b'\x5b\x81', body)

# BAT0: EC fields BSTA(8) @0x10, BREM(16) @0x11, reserved to 0x20, BFUL(16)
# bit offsets: BSTA 128, BREM 136, then reserved 0x20*8-152=104 bits, BFUL 256
bat_fields = field('ECF', 1, [(None, 128), ('BSTA', 8), ('BREM', 16),
                              (None, 104), ('BFUL', 16)])
# _BST: Local0 = BREM; If (BSTA == 2) { Local0 = Local0 + 0 } Return Package{BSTA, 1000, Local0, 12000}
bst_body = (
    b'\x70' + name_seg('BREM') + b'\x60' +                      # Store(BREM, Local0)
    pkg(b'\xa0', b'\x93' + name_seg('BSTA') + integer(2) +      # If (BSTA == 2)
        b'\x72\x60' + integer(0) + b'\x60') +                   #   Add(Local0,0,Local0)
    b'\xa4' + package([name_seg('BSTA'), integer(1000), b'\x60', integer(12000)])
)
bif_body = b'\xa4' + package([integer(0), integer(5000), name_seg('BFUL'),
                              integer(1), integer(12000), string('TESTBAT')])
bat0 = device('BAT0',
    name_op('_HID', string('PNP0C0A')) +
    b'\x5b\x80' + name_seg('ECF') + bytes([3]) + integer(0) + integer(0xff) +
    bat_fields +
    method('_BST', 0, bst_body) +
    method('_BIF', 0, bif_body))
ac0 = device('AC0',
    name_op('_HID', string('PNP0C09')) +
    method('_PSR', 0, b'\xa4\x01'))
# LCD backlight: _BCL package, _BCM stores Arg0 to Local via Name BLVL
lcd = device('LCD0',
    name_op('BLVL', integer(50)) +
    method('_BCL', 0, b'\xa4' + package([integer(100), integer(50)] +
           [integer(x) for x in (0, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100)])) +
    method('_BCM', 1, b'\x70\x68' + name_seg('BLVL')))
sb = scope(name_seg('_SB'), bat0 + ac0 + lcd)
aml = sb
# DSDT header 36 bytes
header = bytearray(36)
header[0:4] = b'DSDT'
struct.pack_into('<I', header, 4, 36 + len(aml))
table = bytes(header) + aml
with open('/tmp/test_dsdt.bin', 'wb') as f:
    f.write(table)
print('table bytes', len(table))
