import assert from 'node:assert/strict';
import fs from 'node:fs';
import { runInBrowserAudit } from './public/soroban-vm.js';

const revised = await runInBrowserAudit(fs.readFileSync('public/contracts/revised.wasm'));
const published = await runInBrowserAudit(fs.readFileSync('public/contracts/published.wasm'));
const required = (result) => result.rows.filter((row) => !row.infoOnly);
const failed = (result) => required(result).filter((row) => !row.ok).map((row) => row.name);

assert.equal(revised.passed, true);
assert.equal(required(revised).length, 20);
assert.deepEqual(failed(revised), []);
assert.equal(published.passed, false);
assert.deepEqual(failed(published), [
  'approve rejects Bytes in an Address position without changing storage',
  'burn_from rejects Bytes in an Address position without changing storage',
  'transfer_from rejects Bytes in an Address position without changing storage',
]);
console.log('Browser audit: revised 20/20 pass; published fails all three malformed Address checks.');
