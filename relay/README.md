# capsule-relay

The relay Capsule's co-op uses when the two players aren't on the same Wi-Fi: a Cloudflare Worker with two Durable
Objects (free plan). It only passes bytes along; the co-op link is end-to-end encrypted.

Deployed by the "Deploy relay" GitHub workflow (repository secrets `CLOUDFLARE_API_TOKEN` and `CLOUDFLARE_ACCOUNT_ID`),
or by hand: `npm install && npx wrangler deploy`. Local: `npx wrangler dev`.

It also keeps the players' save files (`/s/<file>`, in the R2 bucket `capsule-saves`, bound as `SAVES`), each under
its owner's account: every call carries the player's Firebase ID token, checked against Google's keys. The workflow
makes the bucket and binds it; that needs R2 turned on once in the Cloudflare dashboard (R2 > Get started; the free
tier holds 10 GB). Without it the routes answer 503 and the apps keep the saves' bytes in Firestore as before.
