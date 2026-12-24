// Test only: compares our Ed25519 and X25519 with OpenSSL's on random keys and messages.
import { createPrivateKey, createPublicKey, sign, randomBytes } from "node:crypto";
import { execFileSync } from "node:child_process";
const bin = new URL("../build/selftest", import.meta.url).pathname;
const der = { ed: "302e020100300506032b657004220420", x: "302e020100300506032b656e04220420" };
const load = (kind, seed) => createPrivateKey({ key: Buffer.concat([Buffer.from(der[kind], "hex"), seed]), format: "der", type: "pkcs8" });
const raw = (k) => createPublicKey(k).export({ format: "der", type: "spki" }).subarray(-32).toString("hex");
const N = Number(process.argv[2] ?? 500);
for (let i = 0; i < N; i++) {
  const seed = randomBytes(32), msg = randomBytes(i % 300);
  const ed = load("ed", seed), want = [raw(ed), sign(null, msg, ed).toString("hex"), "valid", raw(load("x", seed))].join(" ");
  const got = execFileSync(bin, ["sign", seed.toString("hex"), msg.toString("hex")]).toString().trim();
  if (got !== want) { console.error("MISMATCH", seed.toString("hex"), msg.toString("hex"), "\n", got, "\n", want); process.exit(1); }
}
console.log(`${N} random keys and messages match OpenSSL`);
