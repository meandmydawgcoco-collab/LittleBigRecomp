#!/usr/bin/env python3
"""gen_slots.py <port-names.txt> <app|module> <out.S>: the list of names the game's code takes from the port, as the
app's table of addresses or the module's table of address-table slots (same order, same hash)."""
import sys
names = open(sys.argv[1]).read().split()
h = 0xCBF29CE484222325
for c in '\n'.join(names).encode(): h = ((h ^ c) * 0x100000001B3) & (2**64 - 1)
# both are filled by code: an address in the address table (GOT) is all there is of a system function
at, find, how = ('lbp_port_table', 'lbp_port_table_fill', 'movq') if sys.argv[2] == 'app' else ('port_slots', 'port_slots_find', 'leaq')
o = ['.section .bss,"aw",@nobits', '.balign 8', f'.globl {at}', f'{at}:', f'.zero {8 * len(names)}',
     '.section .text,"ax",@progbits', f'.globl {find}', f'{find}:', f'leaq {at}(%rip), %rcx']
for i, n in enumerate(names): o += [f'{how} "{n}"@GOTPCREL(%rip), %rax', f'movq %rax, {8 * i}(%rcx)']
o += ['ret', '.section .rodata,"a",@progbits', '.balign 8']
o += ['.globl port_names_hash', 'port_names_hash:', f'.quad {h:#x}', '.globl port_slots_count', 'port_slots_count:', f'.long {len(names)}',
      '.section .note.GNU-stack,"",@progbits']
open(sys.argv[3], 'w', newline='\n').write('\n'.join(o) + '\n')
