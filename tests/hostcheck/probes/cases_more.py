def raw(m,*args,opts=(),pat=r'^(invoke|  rw|  ro|  wrote|  cpu|  event|  diag)'):
    p=T+'/r.wasm'; open(p,'wb').write(m)
    r=subprocess.run([HC,p,*opts,*args],capture_output=True,text=True)
    out=r.stdout[r.stdout.find('invoke'):]
    for l in out.splitlines():
        if re.match(pat,l): print('   ',re.sub(r'C[A-Z2-7]{55}','C..',l)[:260])
    if r.returncode==2: print('    HARNESS',r.stderr[-300:])
def H2(imps,ty,code,p=b'',loc=b'\0'):
    return mod([ft(I64*i,I64) for i in range(6)]+[ft(p,I64)],[imp(a,b,c) for a,b,c in imps],[6],[('f',0,len(imps))],[body(code,loc)])
U32=lambda n:i64c(n<<32|4)
D=b'\x1a'
print('require_auth(source) twice in one call'); raw(H2([('a','0',1)],0,b'\x20\0\x10\0'+D+b'\x20\0\x10\0',I64),'f','source')
print('put persistent, extend threshold 120959 = current ttl, to 300000'); raw(H2([('l','_',3),('l','7',4)],0,b'\x42\4\x42\4\x42\1\x10\0'+D+b'\x42\4\x42\1'+U32(120959)+U32(300000)+b'\x10\1'),'f',pat=r'^(invoke|  rw|  wrote)')
print('  same, threshold 120958'); raw(H2([('l','_',3),('l','7',4)],0,b'\x42\4\x42\4\x42\1\x10\0'+D+b'\x42\4\x42\1'+U32(120958)+U32(300000)+b'\x10\1'),'f',pat=r'^(invoke|  rw|  wrote)')
print('  persistent, to 2^32-1'); raw(H2([('l','_',3),('l','7',4)],0,b'\x42\4\x42\4\x42\1\x10\0'+D+b'\x42\4\x42\1'+U32(120959)+U32(2**32-1)+b'\x10\1'),'f',pat=r'^(invoke|  rw|  wrote)')
print('  temporary, to 2^32-1'); raw(H2([('l','_',3),('l','7',4)],0,b'\x42\4\x42\4\x42\0\x10\0'+D+b'\x42\4\x42\0'+U32(719)+U32(2**32-1)+b'\x10\1'),'f',pat=r'^(invoke|  rw|  wrote|  diag)')
print('put instance'); raw(H2([('l','_',3)],0,b'\x42\4\x42\4\x42\2\x10\0'),'f',pat=r'^(invoke|  rw|  ro|  wrote)')
print('put temporary'); raw(H2([('l','_',3)],0,b'\x42\4\x42\4\x42\0\x10\0'),'f',pat=r'^(invoke|  rw|  ro|  wrote)')
print('event [Symbol count], U32(7)'); raw(H2([('v','_',0),('v','6',2),('x','1',2)],0,b'\x10\0'+i64c(sym('count'))+b'\x10\1'+U32(7)+b'\x10\2'),'f',pat=r'^(invoke|  event)')
print('counter: storage type is one byte (3 calls each)')
c=open(W+'/probes/contracts/counter_u32.wasm','rb').read()
i=c.index(b'\x42\4\x42\4\x42\1\x10\0')
for nm,t in (('persistent',1),('temporary',0),('instance',2)):
    b=c.replace(b'\x42\1\x10',b'\x42'+bytes([t])+b'\x10'); assert len(b)==len(c) and b.count(b'\x42'+bytes([t])+b'\x10')==3
    print(' ',nm); raw(b,'f','--','f',pat=r'^(invoke|  cpu)')
print('upload-only meta protocol 21 vs 30: create cost')
for p in (21,22,30):
    open(T+'/r.wasm','wb').write(ret(4,meta_=meta(p))); r=subprocess.run([HC,T+'/r.wasm','f'],capture_output=True,text=True).stdout.splitlines(); print('  protocol',p,[r[i+1].strip() for i,l in enumerate(r) if re.match('create|invoke',l)])
print('--- cross-contract: g(hash) deploys a second instance of this module, then calls it k times')
err=lambda t,c:c<<32|t<<8|3
# funcs: imports x.7(0 args) l.3(3) v._(0) d._(3) d.0(3); then f const, e returns Contract error 7, u traps, g...
ty=[ft(b'',I64),ft(I64,I64),ft(I64*3,I64)]
imps=[imp('x','7',0),imp('l','3',2),imp('v','_',0),imp('d','_',2),imp('d','0',2)]
dep=b'\x10\0\x20\0\x20\0\x10\1\x21\1'
def call(fn,name,tail): return b'\x20\1'+i64c(sym(name))+b'\x10\2'+b'\x10'+bytes([fn])+tail
hi=b'\x42\x20\x88\x42\x20\x86\x42\4\x84'  # keep the high half, retag as u32
L=b'\1\1\x7e'
bodies=[body(i64c(4)),body(i64c(err(0,7))),body(b'\0'),
  body(dep+i64c(4),L),body(dep+call(3,'f',b''),L),body(dep+call(3,'f',D)+call(3,'f',b''),L),
  body(dep+call(4,'e',hi),L),body(dep+call(4,'u',hi),L),body(dep+call(3,'e',b''),L),body(dep+call(4,'nope',hi),L),body(dep+call(4,'__x',hi),L),
  body(b'\x10\0'+i64c(sym('f'))+b'\x10\2\x10\4'+hi)]
names=['f','e','u','g0','g1','g2','te','tu','ce','tn','tx']
m=mod(ty,imps,[0,0,0]+[1]*8+[0],[(n,0,5+i) for i,n in enumerate(names+['re'])],bodies)
import hashlib; h=hashlib.sha256(m).hexdigest()
for n,w in (('f','plain'),('g0','deploy only'),('g1','deploy + 1 call'),('g2','deploy + 2 calls'),('te','try_call a contract error 7 -> code'),('tu','try_call a trap -> code'),('ce','call a contract error 7'),('tn','try_call missing function -> code'),('tx','try_call __x -> code'),('re','try_call self -> code')):
    print(n,w); raw(m,n,*([] if n in ('f','re') else ['hex:'+h]),pat=r'^(invoke|  cpu)')
