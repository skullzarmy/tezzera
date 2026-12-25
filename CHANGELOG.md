# Changelog

## 0.5.0 - 2026-12-24
- Added a clear **Content notice** in the README, plugin option hints, and docs site explaining that anyone can send tokens to a public wallet address (so spam or adult imagery can appear) and recommending curated `KT1` collection contracts for shared or living-room displays.
- Compacted `Artwork` from 332 bytes to 212 bytes (dropped unused MIME/symbol buffers) and refactored tiles and savers to maintain a single `deck_` list instead of four separate lists.
- Raised manifest `memory:` budgets honestly (`art: 6400`, `gallery: 6800`, `clock: 7200`) and capped non-PSRAM boards (e.g. CYD) to 6 cached artworks and 8 cached profiles via `hw::caps()`.
- Moved all on-screen relative age text (`{n} min ago`, `{n} h ago`, `{n} d ago`) and the Aleatory collection fallback into `translations/en.json` (rule 10).
- Added a 15-second timeout (`on_interval` + `ensure_profile`) to `pending_profiles_` so unanswered domain/alias lookups never block future artist resolution.
- Added an explicit `empty_collection` (`"No artworks found"`) state so empty wallets and contracts stop showing `"Loading Tezos art..."` once a response arrives.

## 0.4.0 - 2026-12-21
- Added **Tezos Art Clock** (`step: clock`), a native Tessera Clock face selectable under **Settings > Screensaver > Clock > Face** that preserves all built-in Clock drawer options (outside temperature and up to 4 Home Assistant entities in the bottom row, 12h/24h format with baseline-aligned AM/PM, and localized date) overlaid on rotating Tezos art.
- Upgraded **Tezos Gallery** (`step: own`) from the compact top-right corner timestamp to the full standard digital clock overlay with a toggle on/off plus **Show date**, **Show seconds**, and **Backdrop dimming** (`None`, `Light`, `Medium`, `Dark`, with automatic night boost).
- Updated on-demand `wallet_tokens` fetches to sort by `lastTime` to match `wallet_feed` ordering on `/v1/tokens/balances`.
- Added pure C++ clock overlay helpers (`ClockScrim`, `split_clock_text`, `format_relative_age`, `tzkt_wallet_sort_params`) and ASan/UBSan unit tests.

## 0.3.0 - 2026-12-20
- Added native **Aleatory (`ALEATORY-001`)** support: detects `symbol: "ALEA"` tokens, classifies their canonical captures as `Still` (so they appear under **Stills only**), defaults dimensions to `1000×1000` when `formats[]` is omitted, derives generator collection names from `[Collection] #[n]` titles, and displays the `Aleatory` badge.
- Added `aleatory.art` direct thumbnail preference (`https://aleatory.art/api/thumb/{contract}/{tokenId}`) with automatic 3-tier fallback to `assets.objkt.media` (`thumb400` / `thumb288`).
- Generalized `on_picture` fallback retries across the Art tile, Artwork Details card, and Gallery screensaver.
- Fixed mobile responsiveness and WCAG 2.2 AA accessibility issues across `/` and `/guide/` (`375×812` and `320×568` reflow, native Popover mobile navbar, skip link, anchor clearance, tap targets).

## 0.2.0 - 2026-12-20
- Added `hack.tez`-modeled wallet-to-profile normalization: automatically resolves creator wallet addresses via `hacktez.com/api/v1/resolve/{address}` (Tezos Domains reverse record, else `hack.tez` primary domain), falling back to `api.tzkt.io/v1/accounts/{address}` ecosystem aliases, and finally truncated addresses.
- Shared 32-entry PSRAM-friendly profile cache with 1-hour TTL, in-flight cap (4 concurrent requests), and zero-flicker text-only UI updates across the Art tile, Artwork Details card, and Gallery screensaver.
- Added full beginner SEO setup guide at `/guide/` for flashing a first ~$30 4-inch ESP32-S3 Tessera screen starting from Home Assistant, plus `sitemap.xml` and `robots.txt`.

## 0.1.1 - 2026-12-20
- First tagged beta release for Tessera Community installs (switches from Test to Beta).
- New Tezos-inspired cobalt gallery logo across the store card, website, favicon, and README.
- Added GitHub Pages documentation site, CI checks, and one-click Home Assistant install links.
- Verified running on physical Tessera hardware in addition to all four firmware bench screens.

## 0.1.0 - 2026-12-20
- First release: Tezos Art tile (1x1 to full page), wide Artwork Details card, and dark Tezos Gallery screensaver.
- Follow up to 8 wallet addresses (tz1/tz2/tz3/tz4) and/or 8 FA2/FA1.2 contract addresses (KT1) per tile or screensaver.
- Sort by Newest, Oldest, Random (Fisher-Yates shuffle with auto-reshuffle), Popular, or Title, with configurable rotation interval.
- Media filter for All (stills, GIFs as frame 0, video/interactive previews), Stills and GIFs, or Stills only.
- TZIP-21 formats[] metadata parsing with automatic thumb288/thumb400 rendition selection and fallback.
- Global Pause rotation switch and Next artwork button in Home Assistant and on-screen plugin settings.
