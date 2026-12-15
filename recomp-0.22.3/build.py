import argparse
import struct
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory


def align(value):
    return (value + 4095) & ~4095


def pack(elf):
    assert elf[:7] == b'\x7fELF\x01\x01\x01' and struct.unpack_from('<H', elf, 18)[0] == 40
    phoff = struct.unpack_from('<I', elf, 28)[0]
    stride, count = struct.unpack_from('<HH', elf, 42)
    headers = [struct.unpack_from('<8I', elf, phoff + stride * i) for i in range(count)]
    loads = [h for h in headers if h[0] == 1]
    dynamic, = (h[2] for h in headers if h[0] == 2)
    assert [h[6] for h in loads] == [5, 4, 6]
    starts = [h[2] for h in loads]
    assert starts[0] == 0 and all(x % 4096 == 0 for x in starts)
    size = align(starts[2] + loads[2][4])
    bss = max(0, align(starts[2] + loads[2][5]) - size)
    image = bytearray(size)
    for _, offset, address, _, length, *_ in loads:
        image[address:address+length] = elf[offset:offset+length]
    struct.pack_into('<I', image, 4, 0x80)
    struct.pack_into('<4s10I', image, 0x10, b'NRO0', 0, size, 0,
                     0, starts[1], starts[1], starts[2] - starts[1],
                     starts[2], size - starts[2], bss)
    struct.pack_into('<4s6I', image, 0x80, b'MOD0', dynamic - 0x80,
                     size - 0x80, size + bss - 0x80, 0, 0, size - 0x80)
    return image


def main():
    parser = argparse.ArgumentParser(description='Build the MHGU Switch Forge NRO with Zig 0.15.2')
    parser.add_argument('--zig', default='zig')
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    args = parser.parse_args()
    with TemporaryDirectory() as tmp:
        elf = Path(tmp) / 'plugin.elf'
        subprocess.run([args.zig, 'cc', '--target=arm-linux-gnueabi', '-marm', '-mcpu=cortex_a9',
                        '-mfloat-abi=softfp', '-Os', '-fPIC', '-ffreestanding', '-fno-stack-protector',
                        '-fno-unwind-tables', '-fno-strict-aliasing', '-nostdlib', '-shared',
                        '-Wl,--hash-style=sysv,-z,max-page-size=4096,-z,norelro,--build-id=none',
                        '-Wl,-T,' + str(Path(__file__).with_name('nro.ld')),
                        str(args.source), '-o', str(elf)], check=True)
        result = pack(elf.read_bytes())
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(result)
    print(f'{args.output.name}: {len(result)} bytes')


if __name__ == '__main__':
    main()
