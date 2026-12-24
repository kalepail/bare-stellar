R=lambda n:open(f'{W}/probes/contracts/{n}.wasm','rb').read()
run('const0 without its 8 header bytes',R('const0')[8:],'f')
for n,a in (('ledger_seq',[]),('add1',['41']),('counter_u64',[]),('counter_u32',[])):
    b=R(n); i=b.index(b'\1\x66\0'); L=b.rindex(b'\7\5\1',0,i); c=b[:L]+b'\7\4\1\0\0'+b[i+3:]; run(n+' with empty export name',c,'',*a)
ty=[ft(I64*i,I64) for i in range(3)]
for lab,x,y in (('5 vs 6',5,6),('6 vs 5',6,5)):
    run('x.0 obj_cmp raw, u64 objects '+lab,mod(ty,[imp('i','_',1),imp('x','0',2)],[0],[('f',0,2)],[body(b'\x42'+bytes([x])+b'\x10\0\x42'+bytes([y])+b'\x10\0\x10\1\x42\x20\x86\x42\5\x84')]),'f')
big=i64c(2**60)
run('i.n u256_add on U256 objects',mod([ft(I64*i,I64) for i in range(5)],[imp('i','9',4),imp('i','n',2)],[0],[('f',0,2)],[body((b'\x42\0'*3+big+b'\x10\0')*2+b'\x10\1')]),'f')
print('one push: vec via v._+v.6 against memory+v.g, whole invoke cpu')
