// usage: node tweet.mjs payload.bin out.txt [prefix]   (uses base2048 + twitter-text from ../site)
import fs from 'node:fs'
import assert from 'node:assert/strict'
import { createRequire } from 'node:module'
const require = createRequire(new URL('../site/package.json', import.meta.url))
const { encode, decode } = require('base2048')
const tt = require('twitter-text')
const [src, dst, prefix = ''] = process.argv.slice(2)
const buf = fs.readFileSync(src)
const post = prefix + encode(buf)
const p = tt.parseTweet(post)
assert.equal(post.normalize('NFC'), post)
assert.equal(tt.extractUrls(post).length, 0)
assert.deepEqual(Buffer.from(decode(post.slice(prefix.length))), buf)
fs.writeFileSync(dst, post)
console.log({ bytes: buf.length, codepoints: Array.from(post).length, weightedLength: p.weightedLength, valid: p.valid })
