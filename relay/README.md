# capsule-relay

The relay Capsule's co-op uses when the two players aren't on the same Wi-Fi: a Cloudflare Worker with two Durable
Objects (free plan). It only passes bytes along; the co-op link is end-to-end encrypted.

Deployed by the "Deploy relay" GitHub workflow (repository secrets `CLOUDFLARE_API_TOKEN` and `CLOUDFLARE_ACCOUNT_ID`),
or by hand: `npm install && npx wrangler deploy`. Local: `npx wrangler dev`.
