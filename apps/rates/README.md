# Exchange rates

Each screen shows the selected pair as `BASE / QUOTE`, including while rates
load or are unavailable. Below it are the price of one unit of the base
currency and the 30-day chart; at the bottom, the data source: Frankfurter
for fiat pairs, Binance for crypto pairs.

## Update from 0.2.2

On the device web page, open the app catalog and select **Update** on
**Exchange rates**. The switch to `api.frankfurter.dev` requires one manual
update because the firmware asks users to approve a new network destination.
The crypto pairs of 0.2.5 bring a second one, `api.binance.com`, and the
firmware asks you to approve it once as well. Your saved currency list and
refresh and rotation settings carry over.

## Set up currency pairs

Open the device web page, select the gear on **Exchange rates**, and enter one
pair per line in **Currency pairs**. For example, this list shows six screens
in the order entered.

```text
USD/RUB
EUR/RUB
CNY/RUB
JPY/CNY
USD/EUR
GBP/CHF
```

`JPY/CNY` shows yuan per yen. Reverse the codes to see yen per yuan. Use two
different currency codes. Lowercase letters and spaces around
the slash are accepted, so `eur / usd` and `EUR/USD` share one screen.
The app shows up to eight entries. A malformed entry
shows the expected format on its screen.

## Crypto pairs

A pair is a crypto pair when one of its codes is a crypto symbol: `BTC/USD`,
`USDT/BTC`, `ETH/USD` and so on. Symbols: BTC, ETH, USDT, USDC, BNB, SOL, XRP,
ADA, DOGE, TRX, DOT, LINK, AVAX, LTC, ETC, XLM, UNI, ATOM, APT, ARB, NEAR,
SHIB, PEPE, FIL, ICP, SUI, TIA, POL, BCH, DASH. USD and USDT are the anchor;
the code EUR has candles of its own. A pair of two anchors such as `USD/USDT`,
a side the source has no candles of such as `RUB/BTC`, a side the source
stopped publishing, and a cross too small or too large for eight decimals such
as `PEPE/BTC` or `BTC/SHIB` show the no-rate message.

Each side of a crypto pair is priced against the USD anchor from one source,
and the app divides the two series point by point, so the chart holds the
rate of the pair you chose. Values are daily closes, the same daily rhythm
the fiat screens keep. Fiat pairs stay on Frankfurter exactly as before.

A pair with two priced sides, such as `ETH/BTC` or `BTC/EUR`, takes two
requests. The app keeps the first answer in its store until the second
arrives, and such pairs load one after another, so their screens fill in
turn after a refresh.

The default list is `EUR/USD`, `GBP/USD` and `USD/RUB`, in that order.
Replace any saved single code with a full pair. Saving the list schedules a refresh.

## Controls and refresh

- UP and DOWN switch pairs. OK toggles automatic rotation.
- **Rotation** sets the time spent on each screen to 1, 2, 5 or 10 minutes.
- **Refresh** checks for new publications every hour, every six hours or once a day. The
  default is six hours. The chart contains the observations published within
  the last 30 calendar days. Weekends and holidays can have no observation.
- A network failure leaves the last successful quote on screen.
  A pair without a published rate has its own unavailable-data message.
- When storage is full, the current screen can still show a received rate
  and its chart. A storage warning indicates that saving failed.

## Data source

The app uses Frankfurter v2, a free public API that requires no account or API
key. Each request selects the configured base and quote and restricts providers
to the European Central Bank (ECB) and Magyar Nemzeti Bank (MNB). Frankfurter
calculates cross rates and blends available reference rates. MNB supplies
current ruble coverage. These are daily reference prices.
[Frankfurter API](https://frankfurter.dev/) · [Methodology](https://frankfurter.dev/methodology/) ·
[ECB reference rates](https://www.ecb.europa.eu/stats/policy_and_exchange_rates/euro_reference_exchange_rates/html/index.en.html) ·
[MNB daily rates](https://www.mnb.hu/en/arfolyam-lekerdezes)

Crypto pairs use a second keyless public API: the daily candles of Binance
(`api.binance.com`, SYMBOL-USDT markets), closing prices in UTC days. The
manifest lists it beside Frankfurter as an approved host; a firmware that
approves Frankfurter approves nothing else by itself.

[Simulator screenshots](test/simulator/six-pairs/) · [Running the tests](test/README.md)
