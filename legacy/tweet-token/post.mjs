import fs from 'node:fs'
import {encode,decode} from 'base2048'
import tt from 'twitter-text'
import assert from 'node:assert/strict'
const [op,src,dst]=process.argv.slice(2)
if(op==='encode') {
  const buf = fs.readFileSync(src)
  const payload=encode(buf)
  const prefix=(process.argv[5]||'Wasm P20')+'\n'
  const post=prefix+payload
  const parsed=tt.parseTweet(post)
  console.log({prefix,bytes:buf.length,codepoints:Array.from(payload).length,...parsed})
  assert.equal(post.normalize('NFC'),post)
  assert.equal(tt.extractUrls(post).length,0)
  assert(parsed.valid)
  assert.deepEqual(Buffer.from(decode(payload)),buf)
  fs.writeFileSync(dst,post)
} else if(op==='decode') {
  const s=fs.readFileSync(src,'utf8').trimEnd().split('\n').at(-1)
  fs.writeFileSync(dst,decode(s))
} else throw Error('encode|decode src dst')
