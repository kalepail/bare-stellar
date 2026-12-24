# Which opcodes does upload accept? Try each byte with several operand stacks and immediates.
import itertools
from concurrent.futures import ThreadPoolExecutor
A=b'\x41\0'; B=b'\x42\0'
stacks=[b'',A,B,A+A,B+B,A+B,A+A+A,B+B+A,A+A+A+A]
imms=[b'',b'\0',b'\0\0',b'\x40\x0b',b'\0\0\0',b'\x40\x05\x0b',b'\1\x7e',b'\0\0\0\0',b'\0'*8]
base=lambda c:mod([ft(b'',I64),ft(b'',b'')],None,[0,1],None,None,meta_=b'',mid=sec(4,vec([b'\x70\0\1']))+sec(5,vec([b'\0\1']))+sec(6,vec([b'\x7e\1\x42\0\x0b']))
  +sec(7,vec([name('f')+b'\0\0']))+sec(9,vec([b'\1\0\1\1']))+sec(12,b'\1')+sec(10,vec([body(c,b'\2\1\x7e\1\x7f'),body(b'')]))+sec(11,vec([b'\1\1\0']))+meta())
def ok(op):
    for s in stacks:
        for im in imms:
            for tail in (b'\x1a',b''):
                p=f'{T}/op{op.hex()}.wasm'; open(p,'wb').write(base(s+op+im+tail+b'\x42\4\x0f'))
                r=subprocess.run([HC,p,'--upload-only'],capture_output=True,text=True)
                if 'upload: ok' in r.stdout: os.remove(p); return True
    os.remove(p); return False
assert ok(b'\1')
def rng(xs):
    out=[]
    for x in xs:
        if out and out[-1][1]==x-1: out[-1][1]=x
        else: out.append([x,x])
    return ' '.join(f'{a:02x}' if a==b else f'{a:02x}-{b:02x}' for a,b in out)
with ThreadPoolExecutor(10) as ex:
    one=[b for b,r in zip(range(256),ex.map(lambda b:ok(bytes([b])),range(256))) if r]
    fc=[b for b,r in zip(range(32),ex.map(lambda b:ok(b'\xfc'+bytes([b])),range(32))) if r]
print('accepted single-byte:',rng(one)); print('rejected single-byte:',rng([b for b in range(256) if b not in one])); print('accepted after fc:',rng(fc))
