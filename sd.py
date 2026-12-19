"""WADAMESH USB Files client for this project. No overwrite or erase."""
import argparse, struct, serial, time, json, secrets
from pathlib import Path
from struct import pack, unpack
from zlib import crc32

def receive():
    deadline = time.monotonic() + 6
    while time.monotonic() < deadline:
        if port.read(1) != b'\xe7' or port.read(1) != b'Z':
            continue
        header = port.read(5)
        t, seq, n = unpack('<BHH', header)
        data = port.read(n)
        if port.read(4) == pack('<I', crc32(header + data)):
            if t == 65:
                raise SystemExit('USB Files closed')
            return t, seq, data
    raise TimeoutError('No response. Open USB Files on the T-Deck and disconnect the browser.')

def request(t, data):
    global seq
    seq = seq % 65535 + 1
    body = pack('<BHH', t, seq, len(data)) + data
    for attempt in range(4):
        port.write(b'\xe7Z' + body + pack('<I', crc32(body)))
        deadline = time.monotonic() + 8
        while time.monotonic() < deadline:
            try:
                kind, number, reply = receive()
            except (TimeoutError,struct.error):
                break
            if (kind, number) == (t | 128, seq):
                if reply[0]:
                    raise SystemExit(f'USB Files error {reply[0]} (3 means already exists)')
                return reply[1:]
    raise SystemExit('Transfer timed out')

def put(name, data):
    path = root + b'/' + name.encode()
    request(5, pack('<IB',len(data),0) + path)
    for off in range(0,len(data),chunk):
        part = data[off:off+chunk]
        if request(6,pack('<I',off)+part)[:4] != pack('<I',off+len(part)):
            raise SystemExit('Wrong write offset')
    request(7,pack('<I',crc32(data)))
    for off in range(0,len(data),chunk):
        if request(4,pack('<IH',off,chunk)+path) != pack('<I',off)+data[off:off+chunk]:
            raise SystemExit('Readback failed')
    print('Verified', name)

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("action", choices=["check", "app"], default="check", nargs="?")
parser.add_argument("--port", required=True, help="Serial port running WADAMESH USB Files")
args = parser.parse_args()
seq = secrets.randbelow(65535)
with serial.Serial(args.port,115200,timeout=1,write_timeout=4) as port:
    if receive()[0]!=64: raise SystemExit("Open USB Files")
    info = json.loads(request(1,b'\x01'))
    if info.get('board') != 'LilyGo T-Deck':
        raise SystemExit('Unexpected board')
    print(info.get('board'),info.get('fw'),info['roots'])
    chunk = min(4096,info.get('chunk',4096))
    root = b'/sd'
    start = 0
    while start >= 0:
        page = json.loads(request(2,pack('<IH',start,64)+root))
        print([e[:3] for e in page['e'] if e[0].lower().endswith('.bin') or e[0].lower()=='wifi.txt' or e[1]])
        start = page['n']
    if args.action == 'app':
        put('WiFrog.bin',(Path(__file__).resolve().parent / 'dist/WiFrog.bin').read_bytes())
