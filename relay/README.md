# capsule-relay

The relay Capsule's co-op uses when the two players aren't on the same Wi-Fi: a Cloudflare Worker with two Durable
Objects (free plan). It only passes bytes along; the co-op link is end-to-end encrypted.

Deployed by the "Deploy relay" GitHub workflow (repository secrets `CLOUDFLARE_API_TOKEN` and `CLOUDFLARE_ACCOUNT_ID`),
or by hand: `npm install && npx wrangler deploy`. Local: `npx wrangler dev`.

It also keeps the players' save files (`/s/<file>`, in the R2 bucket `capsule-saves`, bound as `SAVES`), each under
its owner's account: every call carries the player's Firebase ID token, checked against Google's keys. The workflow
makes the bucket and binds it; that needs R2 turned on once in the Cloudflare dashboard (R2 > Get started; the free
tier holds 10 GB). Without it the routes answer 503 and the apps keep the saves' bytes in Firestore as before.

R2 bills past its free tier, and Cloudflare's spending limits don't cover R2, so the relay keeps its own ledger
(the `Ledger` Durable Object: every file's size, each calendar month's writes and reads) and refuses before the free
tier: at most 8 GB stored, 450,000 writes and 4.5 million reads a calendar month (a billing month spanning two calendar
months stays under the free 1 million / 10 million), and per account 256 MB, 10,000 writes and 50,000 reads a month.
A refused save goes to Firestore instead (free, and capped by Google rather than billed). `LIMITS` in `src/index.js`.
