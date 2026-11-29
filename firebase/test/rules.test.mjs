// Checks firestore.rules on the emulator: presence read by friends only, joins between friends only, answered by the
// one asked. Run: npx firebase emulators:exec --only firestore --project demo-capsule "node test/rules.test.mjs"
import { initializeTestEnvironment, assertSucceeds, assertFails } from "@firebase/rules-unit-testing";
import { readFileSync } from "node:fs";
import { doc, getDoc, setDoc, updateDoc, Timestamp } from "firebase/firestore";

const env = await initializeTestEnvironment({
  projectId: "demo-capsule",
  firestore: { rules: readFileSync("firestore.rules", "utf8"), host: "127.0.0.1", port: 8085 },
});
await env.withSecurityRulesDisabled(async (ctx) => {
  await setDoc(doc(ctx.firestore(), "friendships/alice_bob"), { members: ["alice", "bob"], requester: "alice", accepted: true });
  await setDoc(doc(ctx.firestore(), "friendships/alice_eve"), { members: ["alice", "eve"], requester: "eve", accepted: false });
});
const db = (uid) => env.authenticatedContext(uid).firestore();
const presence = { name: "Alice", at: Timestamp.now(), game: "Pokémon Émeraude", console: "GBA", rom: "x", coopKey: "k", playing: true };

await assertSucceeds(setDoc(doc(db("alice"), "presence/alice"), presence));
await assertFails(setDoc(doc(db("bob"), "presence/alice"), presence));
await assertFails(setDoc(doc(db("alice"), "presence/alice"), { ...presence, extra: 1 }));
await assertSucceeds(getDoc(doc(db("bob"), "presence/alice")));
await assertFails(getDoc(doc(db("eve"), "presence/alice"))); // asked, not accepted
await assertFails(getDoc(doc(db("mallory"), "presence/alice")));

const join = (from, to) => ({ from, to, members: [from, to], pair: "alice_bob", fromName: "A", fromKey: "k", game: "g",
  rom: "x", already: false, status: "asked", at: Timestamp.now() });
await assertSucceeds(setDoc(doc(db("bob"), "joins/j1"), join("bob", "alice")));
await assertFails(setDoc(doc(db("eve"), "joins/j2"), join("eve", "alice")));
await assertFails(setDoc(doc(db("bob"), "joins/j3"), { ...join("bob", "alice"), status: "accepted" }));
await assertSucceeds(getDoc(doc(db("alice"), "joins/j1")));
await assertFails(getDoc(doc(db("eve"), "joins/j1")));
await assertFails(updateDoc(doc(db("bob"), "joins/j1"), { status: "accepted" })); // only the one asked answers
await assertSucceeds(updateDoc(doc(db("alice"), "joins/j1"), { status: "accepted" }));

await env.cleanup();
console.log("rules: ok");
