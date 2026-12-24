import * as base2048 from 'base2048';
import twitterText from 'twitter-text';
import brotliDecompress from 'brotli/decompress.js';

export const decodeBase2048 = base2048.decode;
export const encodeBase2048 = base2048.encode;
export const parseTweet = twitterText.parseTweet;
export const extractUrls = twitterText.extractUrls;
export function decompressBrotli(u8) {
  const out = brotliDecompress(u8);
  if (!out) throw new Error('Invalid Brotli stream');
  return out instanceof Uint8Array ? out : new Uint8Array(out);
}
