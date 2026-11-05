# Finnhub notes

Finnhub is not part of the dashboard. The stock provider is Yahoo's chart endpoint (see "Stock providers" in design.md). These notes keep what was learned about Finnhub's free tier, in case a second provider is ever needed.

## What the free tier gives

| | Finnhub free |
| --- | --- |
| Status | Official API |
| Key | Free account key, kept in NVS |
| Markets | US only (TSX symbols and candles return 403) |
| `QUOTE` | Yes (`c`, `pc`, `d`, `dp`; no extended-hours price) |
| `EXTENDED_HOURS` | Not declared; believed absent on the free quote |
| `OVERNIGHT` | Not declared; unconfirmed |
| `INTRADAY_SERIES` | No (candles are paid), so the trend would be built from device samples |
| `RETURNS` | Yes, from `stock/metric` (about 240 KB, so fetched once per stock and cached) |
| `SEARCH` | Yes |
| `MARKET_STATUS` | Yes, including holiday |
| Rate budget | 60 calls per minute per key, reported in `X-Ratelimit-*` headers |

With this source a stock would show one price and the closed state outside regular hours, and the trend axis would span 9:30 to 16:00 only.

## Rate budget (8 tickers)

While the market is open: 8 quotes plus 1 status call per minute is 9 of 60. Metrics: once a day per stock, cached. Closed: one status check every 10 to 15 minutes. Calls are spaced about a second apart, never in a burst. The remaining count in `X-Ratelimit-Remaining` is read on every reply and optional calls are skipped when it is low. On HTTP 429 the provider stops until `X-Ratelimit-Reset` and the page shows its stale state.

## Open checks

- Does the free quote move during pre-market or after-hours? Poll `quote` a few times on a weekday after 16:00 ET and see whether `c` and `t` change.
- The exact values of the `session` field in market status are unconfirmed (it was `null` when closed).
- Finnhub and Yahoo gave different day lows for the same stock and day (334.35 and 342.35). Compare with a broker before trusting either range.

## If it is added

The provider interface and capability flags already allow it. It would need a Data source switch in Settings > Stocks (shown only when both providers are built), a key stored in its own NVS entry and set from the web page or PC app, an amber "no key" note that falls back to Yahoo, and the Kconfig switches for primary and fallback. The Settings mock in `mockups/settings.html` still shows these screens.
