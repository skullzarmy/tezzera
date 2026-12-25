# <img src="https://raw.githubusercontent.com/skullzarmy/tezzera/main/docs/logo.svg" alt="Tezzera logo" width="40" height="40" align="absmiddle"> Tezzera

[![Website](https://img.shields.io/badge/Website-skullzarmy.github.io%2Ftezzera-0d5bd9)](https://skullzarmy.github.io/tezzera/)
[![Add the Tessera repository to your Home Assistant](https://my.home-assistant.io/badges/supervisor_add_addon_repository.svg)](https://my.home-assistant.io/redirect/supervisor_add_addon_repository/?repository_url=https%3A%2F%2Fgithub.com%2FMaxGramser%2Fhomeassistant_espscreen)

Display Tezos FA2 and FA1.2 artwork from your wallets or favorite contracts on any Tessera screen, with smart sorting, random shuffle, a full-view detail card, and a standby gallery screensaver.

## What it shows

- **Tezos Art tile** (`1x1` up to `4x4`, or the full page): cycles through artworks from one or more wallet addresses (`tz1`, `tz2`, `tz3`, `tz4`) and/or collection contracts (`KT1`) on the same tile.
- **Artwork Details card**: tap a tile to inspect the full uncropped artwork alongside its resolved artist name, FA standard, media type, TZIP-21 dimensions, file size, token ID, contract, and transfer count, with **Prev**, **Shuffle**, and **Next** controls.
- **Tezos Art Clock (native Clock face)**: selectable directly under **Settings > Screensaver > Clock > Face**, inheriting all of Tessera's built-in Clock drawer options (outside temperature and up to 4 Home Assistant entities in the bottom row, 12h/24h format with baseline-aligned AM/PM, and localized date) overlaid on rotating Tezos art.
- **Tezos Gallery screensaver**: dark full-glass standby frame with the same full digital clock overlay (toggle on/off, **Show date**, **Show seconds**, and **Backdrop dimming**), optional artwork caption, and touch-safe **Prev**/**Next** controls that advance art without waking the screen.
- **Automatic artist identity resolution**: modeled on `hack.tez`, resolves creator wallet addresses to their `.tez` reverse record, primary `.hack.tez` domain, or TzKT ecosystem alias before falling back to a shortened address.
- **Native Aleatory (`ALEATORY-001`) support**: detects `ALEA` tokens, classifies canonical captures as stills (included under **Stills only**), derives generator collection names, labels them `Aleatory`, and prefers `https://aleatory.art/api/thumb/{contract}/{tokenId}` with automatic fallback to `assets.objkt.media`.
- **No-picture boards**: on smaller boards without picture memory (such as the 2.8-inch CYD), tiles cleanly show an editorial metadata placard instead of a blank card and automatically cap cached artworks (6) and artist profiles (8) to fit low-RAM budgets.

## Content notice

Anyone can send a token to a public Tezos wallet address, and Tezzera's wallet feed shows the newest tokens held by that address. Unsolicited spam or adult/NSFW imagery sent to a public wallet can therefore appear on a shared or living-room screen. The **Media filter** only checks file type (MIME type) — it does **not** moderate image content.

For curated wall displays where you want full control over what appears, prefer **Collection contracts (`KT1`)** or a dedicated display wallet that you keep clean.

## Set up

> New to Tessera? Follow the [beginner Home Assistant &amp; ~$30 4-inch screen setup guide](https://skullzarmy.github.io/tezzera/guide/) to flash your first display and install Tezzera from scratch.

1. Install **Tessera** in Home Assistant if you haven't already:
   [![Open your Home Assistant instance and show the add add-on repository dialog for Tessera.](https://my.home-assistant.io/badges/supervisor_add_addon_repository.svg)](https://my.home-assistant.io/redirect/supervisor_add_addon_repository/?repository_url=https%3A%2F%2Fgithub.com%2FMaxGramser%2Fhomeassistant_espscreen)
   [![Open your Home Assistant instance and show the Add-on Store.](https://my.home-assistant.io/badges/supervisor.svg)](https://my.home-assistant.io/redirect/supervisor/)
2. Open the Tessera app in Home Assistant and go to **Plugins**.
3. Choose **Add with a link** and enter `https://github.com/skullzarmy/tezzera`.
4. Add **Tezzera** to your screen and build the firmware.
5. Open **Layout**, add the **Tezos Art** tile, and pick any size from `1x1` to **Full page**.
6. In the tile inspector, add one or more Tezos **Wallet addresses** (`tz1`/`tz2`/`tz3`/`tz4`) and/or **Contract addresses** (`KT1`).
7. Choose your **Sort order** (`Newest`, `Oldest`, `Random`, `Popular`, or `Title`), **Rotation interval** (`0` to pause for manual browsing), and **Media filter**.
8. Optional: open your screen's **Settings > Screensaver**. For the full clock experience with your temperature sensor and Home Assistant entities over Tezos art, open **Clock > Face** and choose **Tezos Art Clock**. To run art first with an optional digital clock overlay and captions, add **Tezos Gallery** from plugins.
9. Optional: open the ESPHome integration in Home Assistant to automate **Pause rotation** and **Next artwork**:
   [![Open your Home Assistant instance and show the ESPHome integration.](https://my.home-assistant.io/badges/integration.svg)](https://my.home-assistant.io/redirect/integration/?domain=esphome)
   [![Open your Home Assistant instance and show Automations.](https://my.home-assistant.io/badges/automations.svg)](https://my.home-assistant.io/redirect/automations/)

## Media support and TZIP-21 resolution

Tessera delivers static decoded frames to ESP32 displays today (live video and multi-frame GIF animation are not yet supported by Tessera's plugin picture API). Tezzera handles every Tezos media type honestly:

- **Stills** (JPEG, PNG, WebP): displayed natively.
- **GIFs**: displayed as frame 0, labeled as `GIF (frame 0)` in captions and details.
- **Video and interactive tokens** (MP4, WebM, HTML, glTF, SVG): displayed using their still preview image, labeled as `Video preview` or `Interactive preview`.

Use the **Media filter** option (`All`, `Stills and GIFs`, or `Stills only`) per tile or screensaver to match your preference.

Tezzera reads FA1.2/FA2 and TZIP-21 `formats[]` metadata (`mimeType`, `dimensions`, `fileSize`) from TzKT and requests the smallest sufficient HTTP 200 (no-redirect) rendition from `assets.objkt.media` (`thumb288` for compact slots or small natural dimensions, `thumb400` for larger tiles and cards), automatically falling back to the alternate tier if a rendition is unavailable.

## Controls and settings

- **Tile taps**: on compact tiles, tapping anywhere opens **Artwork Details**. On larger tiles, tapping the left or right edge steps to the previous or next artwork, and tapping the center opens **Artwork Details**.
- **Global settings** (Home Assistant entities and on-screen **Settings > Plugins > Tezzera**):
  - **Pause rotation**: hold all active Tezzera tiles and screensavers on their current artwork.
  - **Next artwork**: immediately advance every active Tezzera tile and screensaver.

## Tested boards

Verified on physical Tessera hardware and on Tessera's native firmware preview bench across:
- CYD 2.8-inch (compact, no-picture placard mode)
- Guition 4-inch square
- Waveshare 4.3-inch portrait
- Guition 10.1-inch landscape

## Privacy

Tezzera makes read-only requests through the Tessera app to four public services:

- **`api.tzkt.io`**: queried for the public wallet or contract addresses you enter in tile or screensaver options to retrieve FA token metadata and TZIP-21 format records, and for fallback creator account aliases (`/v1/accounts/{address}`) when no domain name is found.
- **`hacktez.com`**: queried read-only (`/api/v1/resolve/{address}`) for creator wallet-to-domain reverse resolution (Tezos Domains reverse record or primary `.hack.tez` domain).
- **`aleatory.art`**: queried read-only (`/api/thumb/{contract}/{tokenId}`) for generated thumbnails of Aleatory (`ALEA`) pieces, falling back automatically to Objkt CDN if unavailable.
- **`assets.objkt.media`**: queried to fetch the thumbnail rendition of each displayed artwork (and as fallback for Aleatory pieces).

No API keys, private keys, wallet signatures, or Home Assistant entity states are read or sent.
