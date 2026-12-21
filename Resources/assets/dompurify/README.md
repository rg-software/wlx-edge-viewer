# DOMPurify

`purify.min.js` is `dist/purify.min.js` from the npm package
`dompurify@3.5.2`, unmodified (Apache-2.0 or MPL-2.0, see `LICENSE`).

- npm integrity of `dompurify-3.5.2.tgz`:
  `sha512-RvrJuC66vrhoj+qX7KJCM8b4831WYkav0NakRZhnAT283CIBYTfl87wAkqO6r9OPKJDoaNcMexNQRIDW94azOg==`
- SHA-256 of `purify.min.js`:
  `4393b00a2550753ce7ea2b54034f88d9a0759242af9d28c4315823ee52aaf4f9`

To check or update:

```sh
npm pack dompurify@3.5.2          # verifies the integrity above
tar -xzf dompurify-3.5.2.tgz package/dist/purify.min.js
sha256sum package/dist/purify.min.js
```

The loaders use it through `../sanitize.js`, never directly.
