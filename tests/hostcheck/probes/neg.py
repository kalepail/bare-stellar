# Shared helpers for the probes. Loads one cases_*.py file, named by the second argument. Prints one line per case.
import subprocess,sys,os,re,tempfile
W=sys.argv[1]; HC=W+'/target/release/hostcheck'; T=tempfile.mkdtemp()
def leb(n):
    o=b''
    while True:
        b=n&0x7f; n>>=7
        if n: o+=bytes([b|0x80])
        else: return o+bytes([b])
def sleb(n):
    o=b''
    while True:
        b=n&0x7f; n>>=7
        if (n==0 and not b&0x40) or (n==-1 and b&0x40): return o+bytes([b])
        o+=bytes([b|0x80])
def sec(i,b): return bytes([i])+leb(len(b))+b
def vec(xs): return leb(len(xs))+b''.join(xs)
def name(s): s=s.encode() if isinstance(s,str) else s; return leb(len(s))+s
def meta(p=30,pre=0,kind=0,extra=b'',cut=None,nm='contractenvmetav0'):
    d=(kind.to_bytes(4,'big')+p.to_bytes(4,'big')+pre.to_bytes(4,'big')+extra)[:cut]
    return sec(0,name(nm)+d)
MAGIC=b'\0asm\1\0\0\0'
I64=b'\x7e';I32=b'\x7f'
def ft(p,r): return b'\x60'+leb(len(p))+p+leb(len(r))+r
def body(code,locals_=b'\0'): b=locals_+code+b'\x0b'; return leb(len(b))+b
def i64c(n): return b'\x42'+sleb(n if n<2**63 else n-2**64)
def mod(types=None,imports=None,funcs=None,exports=None,bodies=None,meta_=None,pre=b'',mid=b'',post=b''):
    m=MAGIC+pre
    if types is not None: m+=sec(1,vec(types))
    if imports is not None: m+=sec(2,vec(imports))
    if funcs is not None: m+=sec(3,vec([leb(f) for f in funcs]))
    m+=mid
    if exports is not None: m+=sec(7,vec([name(n)+bytes([k])+leb(i) for n,k,i in exports]))
    if bodies is not None: m+=sec(10,vec(bodies))
    return m+(meta() if meta_ is None else meta_)+post
T0=[ft(b'',I64)]; F0=[0]; E0=[('f',0,0)]; C4=[body(i64c(4))]
def ret(v,**k): return mod(T0,None,F0,E0,[body(i64c(v))],**k)
def imp(m,n,t): return name(m)+name(n)+b'\0'+leb(t)
def wat(src,flags=(),meta_=None):
    p=T+'/x.wat'; o=T+'/x.wasm'; open(p,'w').write(src)
    r=subprocess.run(['wat2wasm','--enable-all',*flags,p,'-o',o],capture_output=True,text=True)
    if r.returncode: raise SystemExit(src+r.stderr)
    return open(o,'rb').read()+(meta() if meta_ is None else meta_)
def run(label,m,*args,opts=()):
    p=T+'/m.wasm'; open(p,'wb').write(m)
    r=subprocess.run([HC,p,*opts,*args],capture_output=True,text=True)
    if r.returncode not in (0,1): print(f'{label:58} [{len(m):4}] HARNESS rc={r.returncode} {(r.stderr or r.stdout).strip()[-300:]}'); return
    lines=r.stdout.splitlines(); st=[l for l in lines if re.match(r'(upload|create|invoke)',l) and 'simulation reports' not in l]
    last=st[-1]; msg=''
    if 'FAILED' in last:
        d=[l for l in lines if l.startswith('  diag [') and 'Symbol(error)' in l]
        msg=' | '.join(re.sub(r'^  diag \[Symbol\(error\), Error\([^)]*\)+\] ','',x)[:230] for x in d[:2])
    last=re.sub(r'Bytes\([0-9a-f]+\)|Address\(C\w+\)','',last)
    print(f'{label:58} [{len(m):4}] {last}  {msg}')
def sym(s):
    a=0
    for c in s:
        o=1 if c=='_' else 2+ord(c)-48 if c.isdigit() else 12+ord(c)-65 if c.isupper() else 38+ord(c)-97
        a=a<<6|o
    return a<<8|14
exec(open(sys.argv[2]).read())
