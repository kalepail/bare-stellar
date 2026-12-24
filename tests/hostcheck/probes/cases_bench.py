import re as _re
def cost(m,*args,opts=(),which=-1):
    p=T+'/b.wasm'; open(p,'wb').write(m)
    r=subprocess.run([HC,p,*opts,'--costs',*args],capture_output=True,text=True)
    out=r.stdout
    if 'FAILED' in out or r.returncode: return None,out[-600:]+r.stderr
    blocks=_re.split(r'(?m)^(?=upload:|create:|invoke)',out)
    b=blocks[which]; c,mm=map(int,_re.search(r'cpu (\d+)  mem (\d+)',b).groups())
    f=_re.search(r'WasmInsnExec\s+n=(\d+)',b)
    return (c,mm,int(f[1]) if f else 0),''
U32=lambda n:i64c(n<<32|4)
print('--- wasm instructions: fuel per op (4 cpu each), 200 copies')
def ops(lab,code,setup='',decl='',n=200):
    w=lambda k:wat(f'(module {decl} (func $h (result i64) i64.const 4) (func (export "f") (result i64) (local i64 i32) {setup} {code*k} i64.const 4))')
    a,e1=cost(w(0),'f'); b,e2=cost(w(n),'f')
    if a is None or b is None: print(lab,'ERR',(e1 or e2)[-300:]); return
    d=(b[2]-a[2])/n; print(f'{lab:46} fuel {d:6.2f}  cpu {4*d:7.1f}')
ops('i64.const + drop','(drop (i64.const 5))')
ops('nop','nop ')
ops('local.get + local.set','(local.set 0 (local.get 0))')
ops('local.get + drop','(drop (local.get 0))')
ops('get get add set','(local.set 0 (i64.add (local.get 0) (local.get 0)))')
ops('get const mul set','(local.set 0 (i64.mul (local.get 0) (i64.const 3)))')
ops('get const div_u set','(local.set 0 (i64.div_u (local.get 0) (i64.const 3)))')
ops('global.get + drop','(drop (global.get 0))',decl='(global (mut i64) (i64.const 1))')
ops('i64.const + global.set','(global.set 0 (i64.const 1))',decl='(global (mut i64) (i64.const 1))')
ops('i32.const + i64.load + drop','(drop (i64.load (i32.const 0)))',decl='(memory 1)')
ops('i32.const + i64.const + i64.store','(i64.store (i32.const 0) (i64.const 1))',decl='(memory 1)')
ops('call $h + drop (h: 1 const)','(drop (call $h))')
ops('memory.size + drop','(drop (memory.size))',decl='(memory 1)')
ops('empty block','(block)')
ops('if taken, empty','(if (i32.const 1) (then))')
ops('select + 3 const + drop','(drop (select (i64.const 1) (i64.const 2) (i32.const 1)))')
print('--- host calls: marginal cpu and mem of 1st and 2nd identical call')
def host(lab,imports,call,p=b'',args=(),pre=b'',mem=None,loc=b'\0',n=(0,1,2,3)):
    # imports: list of (mod,name,nargs); call: bytes using func indices; ends by dropping
    ty=[ft(I64*i,I64) for i in range(7)]+[ft(p,I64)]
    imps=[imp(a,b,c) for a,b,c in imports]
    res=[]
    for k in n:
        m=mod(ty,imps,[7],None,None,meta_=b'',mid=(sec(5,vec([b'\0\1'])) if mem is not None else b'')
              +sec(7,vec([name('f')+b'\0'+leb(len(imps))]+([name('memory')+b'\2\0'] if mem is not None else [])))
              +sec(10,vec([body(pre+call*k+i64c(4),loc)]))+(sec(11,vec([b'\0\x41\0\x0b'+leb(len(mem))+mem])) if mem else b'')+meta())
        c,e=cost(m,'f',*args)
        if c is None: print(lab,'ERR',e[-400:]); return
        res.append(c)
    d=[(res[i+1][0]-res[i][0],res[i+1][1]-res[i][1]) for i in range(len(res)-1)]
    print(f'{lab:50} 1st {d[0][0]:8} / {d[0][1]:6}   2nd {d[1][0]:8} / {d[1][1]:6}   3rd {d[2][0]:8}')
D=b'\x1a'
host('t._ dummy0',[('t','_',0)],b'\x10\0'+D)
host('x.3 ledger_sequence',[('x','3',0)],b'\x10\0'+D)
host('x.4 timestamp',[('x','4',0)],b'\x10\0'+D)
host('x.7 current_contract_address',[('x','7',0)],b'\x10\0'+D)
for nm,t in (('persistent',1),('temporary',0),('instance',2)):
    host(f'l.0 has, {nm}, missing',[('l','0',2)],b'\x42\4\x42'+bytes([t])+b'\x10\0'+D)
    host(f'l._ put u32, {nm}',[('l','_',3)],b'\x42\4\x42\4\x42'+bytes([t])+b'\x10\0'+D)
    host(f'l.1 get u32, {nm}, after 1 put',[('l','_',3),('l','1',2)],b'\x42\4\x42'+bytes([t])+b'\x10\1'+D,pre=b'\x42\4\x42\4\x42'+bytes([t])+b'\x10\0'+D)
host('l.7 extend persistent ttl, after 1 put',[('l','_',3),('l','7',4)],b'\x42\4\x42\1'+U32(200000)+U32(300000)+b'\x10\1'+D,pre=b'\x42\4\x42\4\x42\1\x10\0'+D)
host('l.8 extend instance+code ttl',[('l','8',2)],U32(200000)+U32(300000)+b'\x10\0'+D)
host('a.0 require_auth(source)',[('a','0',1)],b'\x20\0\x10\0'+D,p=I64,args=('source',))
host('v._ vec_new',[('v','_',0)],b'\x10\0'+D)
host('v._ + v.6 push_back',[('v','_',0),('v','6',2)],b'\x10\0\x42\4\x10\1'+D)
host('v.g vec of 1 from memory',[('v','g',2)],U32(0)+U32(1)+b'\x10\0'+D,mem=b'\x04'+b'\0'*7)
host('v.g vec of 4 from memory',[('v','g',2)],U32(0)+U32(4)+b'\x10\0'+D,mem=(b'\x04'+b'\0'*7)*4)
host('b.3 bytes 32 from memory',[('b','3',2)],U32(0)+U32(32)+b'\x10\0'+D,mem=b'\1'*32)
host('b.j symbol 12 from memory',[('b','j',2)],U32(0)+U32(12)+b'\x10\0'+D,mem=b'transfer_all')
host('x.1 event, topics from v._+v.6, data u32',[('v','_',0),('v','6',2),('x','1',2)],b'\x10\0'+i64c(sym('count'))+b'\x10\1\x42\4\x10\2'+D)
host('i._ u64 object from u64',[('i','_',1)],i64c(2**60)+b'\x10\0'+D)
host('i._ then i.0 back',[('i','_',1),('i','0',1)],i64c(2**60)+b'\x10\0\x10\1'+D)
host('i.6 i128 object from pieces',[('i','6',2)],b'\x42\1\x42\0\x10\0'+D)
host('i.n u256_add small+small',[('i','n',2)],i64c(5<<8|12)*2+b'\x10\0'+D)
host('i.p u256_mul small*small',[('i','p',2)],i64c(5<<8|12)*2+b'\x10\0'+D)
host('b.3 32 bytes then c._ sha256',[('b','3',2),('c','_',1)],U32(0)+U32(32)+b'\x10\0\x10\1'+D,mem=b'\1'*32)
host('x.0 obj_cmp of two u64 objects',[('i','_',1),('x','0',2)],i64c(2**60)+b'\x10\0'+i64c(2**60)+b'\x10\0\x10\1'+D)
print('--- module shape: whole-stage cpu/mem relative to const0 (upload, create, invoke, invoke uncached)')
base=ret(4)
def shape(lab,m,*args):
    a=[cost(base,'f',which=i)[0] for i in (-3,-2,-1)]+[cost(base,'f',opts=['--uncached'])[0]]
    b=[cost(m,'f',*args,which=i) for i in (-3,-2,-1)]+[cost(m,'f',*args,opts=['--uncached'])]
    if any(x[0] is None for x in b): print(lab,'ERR',b[-1][1][-300:]); return
    print(f'{lab:44} [{len(m):4}] '+'  '.join(f'{y[0][0]-x[0]:+8}/{y[0][1]-x[1]:+7}' for x,y in zip(a,b)))
shape('+1 import (x.3)',mod(T0,[imp('x','3',0)],F0,[('f',0,1)],C4))
shape('+2 imports (x.3, x.2)',mod(T0,[imp('x','3',0),imp('x','2',0)],F0,[('f',0,2)],C4))
shape('+1 internal function',mod(T0,None,[0,0],E0,C4*2))
shape('+1 exported function',mod(T0,None,[0,0],E0+[('g',0,1)],C4*2))
shape('+1 unused type',mod(T0+[ft(I64,I64)],None,F0,E0,C4))
shape('+1 global',wat('(module (global (mut i64) (i64.const 0)) (func (export "f") (result i64) i64.const 4))'))
shape('+memory 0 pages',wat('(module (memory 0) (func (export "f") (result i64) i64.const 4))'))
shape('+memory 1 page',wat('(module (memory 1) (func (export "f") (result i64) i64.const 4))'))
shape('+memory 1 page, exported',wat('(module (memory (export "memory") 1) (func (export "f") (result i64) i64.const 4))'))
shape('+memory 16 pages (rustc default)',wat('(module (memory 16) (func (export "f") (result i64) i64.const 4))'))
shape('+memory 1 page + 1 data segment of 8',wat('(module (memory 1) (data (i32.const 0) "12345678") (func (export "f") (result i64) i64.const 4))'))
shape('+table 1 + 1 elem',wat('(module (table 1 funcref) (elem (i32.const 0) 0) (func (export "f") (result i64) i64.const 4))'))
shape('+custom section, 100 bytes',ret(4,post=sec(0,name('x')+b'\0'*100)))
shape('+custom section, 1000 bytes',ret(4,post=sec(0,name('x')+b'\0'*1000)))
shape('+100 dead instructions (nop)',mod(T0,None,F0,E0,[body(i64c(4)+b'\x0f'+b'\1'*100+b'\x00')]))
