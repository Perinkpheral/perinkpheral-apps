# Stocks

Stock prices from Yahoo Finance and, for `MOEX:` tickers, the Moscow Exchange
(`iss.moex.com`).

## Certificate

- The package carries Russian Trusted Root CA, the root also used by Rates and Metals.
  SHA-256 fingerprint:
  `D26D2D0231B7C39F92CC738512BA54103519E4405D68B5BD703E9788CA8ECF31`.
- Perinkpheral OS 0.2.0 includes the NumericString certificate parser correction that
  the MOEX chain needs.
- Evidence: `docs/decisions/0008-moex-tls.md` in the firmware repository. Simulator and
  capability checks use mocks and do not test a live TLS handshake.

## Storage failures

- A failed preference restore leaves the saved preferences untouched until a later
  load reads them.
- A failed quote or chart read skips the update; an unreadable record is never
  replaced with an empty one. A later successful read permits updates again.
