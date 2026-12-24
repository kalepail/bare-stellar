tag=mod([ft(I64,I64)],None,F0,E0,[body(b'\x20\0\x42\xff\1\x83\x42\x20\x86\x42\4\x84')])
print('tag of the argument word as the contract sees it')
for a in ('5','i32:-1','bool:true','void','u64:5',f'u64:{2**56-1}',f'u64:{2**56}',f'i64:{-2**55}',f'i64:{-2**55-1}','u128:5',f'u128:{2**56}','i128:-5',f'i128:{2**55}','sym:transfer','sym:ninechars','sym:tenletters','sym:','str:a','hex:00','self','source','err:7'):
    run(a,tag,'f',a)
hi=mod([ft(I64,I64)],None,F0,E0,[body(b'\x20\0\x42\x20\x88\x42\x20\x86\x42\4\x84')])
print('high half of the first object handle'); run('u64 object',hi,'f',f'u64:{2**60}')
print('object form of a small value')
ty=[ft(I64*i,I64) for i in range(4)]
m=lambda imps,code:mod(ty,[imp(a,b,c) for a,b,c in imps],[0],[('f',0,len(imps))],[body(code)])
D=b'\x1a'
run('put key U64Object(5), has key U64Small(5)',m([('i','_',1),('l','_',3),('l','0',2)],b'\x42\5\x10\0\x42\4\x42\1\x10\1'+D+i64c(5<<8|6)+b'\x42\1\x10\2'),'f')
run('obj_cmp(U64Object(5), U64Small(5)) == 0 -> Bool',m([('i','_',1),('x','0',2)],b'\x42\5\x10\0'+i64c(5<<8|6)+b'\x10\1\x50\xad'),'f')
run('return U64Object(5)',m([('i','_',1)],b'\x42\5\x10\0'),'f')
run('i.0 (obj_to_u64) given U64Small(5)',m([('i','0',1),('i','_',1)],i64c(5<<8|6)+b'\x10\0\x10\1'),'f')
run('put I128Small, get it back, tag',m([('l','_',3),('l','1',2)],b'\x42\4'+i64c(5<<8|11)+b'\x42\1\x10\0'+D+b'\x42\4\x42\1\x10\1\x42\xff\1\x83\x42\x20\x86\x42\4\x84'),'f')
print('memory.grow'); run('grow by 70000 pages (over the 65536 wasm maximum)',wat('(module (memory 1) (func (export "f") (result i64) (i64.or (i64.shl (i64.extend_i32_u (memory.grow (i32.const 70000))) (i64.const 32)) (i64.const 4))))'),'f')
