# The banked cart's pictures: each VRAM dump must hold its bank's pattern,
# colour and name tables, byte for byte, as the cart file has them.
#   python3 check-banks.py CART.crt DUMP0 DUMP1 ...   (dump k shows bank k % 8)
import sys
cart = open(sys.argv[1], 'rb').read()
bad = 0
for k, dump in enumerate(sys.argv[2:]):
    bank = k % 8
    image = cart[bank * 8192:bank * 8192 + 8192]
    vram = open(dump, 'rb').read()
    for name, table in (('pattern', image[0:0x800]), ('colour', image[0x800:0x820]), ('names', image[0x820:0xB20])):
        if table not in vram:
            print(f'  FAIL  step {k}, bank {bank}: its {name} table is not in VRAM')
            bad += 1
print(f'banked cart: {len(sys.argv) - 2} pictures, {bad} wrong')
sys.exit(1 if bad else 0)
