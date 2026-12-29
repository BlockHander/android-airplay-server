# AirPlay 2 + HomeKit (HAP) Engine Plan & Scope

Goal: Add a native **AirPlay 2 + HomeKit (HAP)** receiver backend ported from [`airplay-esp32`](https://github.com/Kristian8606/airplay-esp32) (`components/ap2_core` + `components/apple_clock`, ~8,519 lines of C), selectable alongside the existing **Legacy (UxPlay)** backend via a switch in Settings (`AIRPLAY_ENGINE`).

## Source Mapping (`airplay-esp32` → Android)

| `airplay-esp32` component | Lines / files | Android replacement |
|---|---|---|
| `components/ap2_core/src/hap/*` (`hap.c`, `hap_crypto.c`, `hap_pair_setup.c`, `hap_pair_verify.c`, `hap_pairings.c`, `srp.c`, `tlv8.c`) | ~2,800 lines C | OpenSSL 3.4.4 (`EVP_*` Ed25519/X25519/ChaCha20-Poly1305/SHA-512/HKDF) + `filesDir` JSON/binary store replacing `nvs_flash` |
| `components/ap2_core/src/plist/*` (`bplist_parser.c`, `bplist_builder.c`) | ~700 lines C | Portable C (reusable as-is or reuse `libplist` already built in CMake) |
| `components/ap2_core/src/fairplay/*` + `audio_crypto.c` | ~1,100 lines C | Portable C + OpenSSL AES |
| `components/ap2_core/src/rtsp/*` (`rtsp_core.c`, `rtsp_server.c`, `rtsp_frame.c`, `rtsp_msg.c`, `rtsp_remote.c`, `rtsp_tables.c`) | ~2,900 lines C | POSIX sockets (replaces `lwip`) + `android/log.h` |
| `components/ap2_core/src/mdns/mdns_airplay_txt.c` | ~300 lines C | Feed TXT map into existing `NsdServiceManager` / `UsbMdnsAdvertiser` (replaces `espressif__mdns`) |
| `components/apple_clock/src/*` (IEEE 1588 PTP follower) | ~700 lines C | POSIX UDP sockets + `CLOCK_MONOTONIC` + software micro-resampling into `AudioEngine` / Oboe |
| `components/ap2_core/include/ap2_port.h` | 18 lines | `ap2_port_device_mac()` (existing `getHwAddr()`), `ap2_port_homekit_reset_schedule()` (`HomeKitPairingStore.reset()`) |

## Phased Rollout

### Phase A — Engine Switch & Pairing Store (implemented now)
- `Prefs.AIRPLAY_ENGINE`: `legacy_uxplay` (default) vs `ap2_homekit` (`restart = true`).
- `Prefs.HOMEKIT_SETUP_PIN`: 8-digit HomeKit setup code (`031-45-154` default, customizable).
- `HomeKitPairingStore.kt`: Persistent HomeKit accessory identity/pairing file in `filesDir/homekit_pairing.json` with `reset()` (clears stored pairings, rotates salt/seed on demand).
- `SettingsScreen.kt`: **AirPlay engine** segmented switch (`Legacy (UxPlay)` / `AirPlay 2 (HomeKit)`), setup code display, and **Reset HomeKit pairing** action.
- `AirPlayService.kt`: When `legacy_uxplay` is selected, behavior is 100% unchanged. When `ap2_homekit` is selected, initializes `HomeKitPairingStore` and logs mode clearly while keeping UxPlay audio/video streaming active (as fallback until Phases B–D land) so selecting the switch never bricks the app.

### Phase B — HAP Pairing Core (next)
- Build `ap2_hap` native library in `app/src/main/cpp/CMakeLists.txt` using OpenSSL 3.4.4 (`crypto`) and POSIX/Android port headers (`esp_err.h` shim).
- Implement TLV8, SRP-6a, Ed25519 identity, Pair-Setup (`M1–M5`), Pair-Verify (`M1–M3` + raw), and persistent controller pairing CRUD wired to `HomeKitPairingStore`.
- Advertise `_hap._tcp` / HomeKit TXT flags (`sf`, `ci`, `c#`, `s#`, `ff`, `id`, `md`) alongside `_airplay._tcp` / `_raop._tcp`.

### Phase C — AP2 RTSP Server & Buffered Audio (`TCP type 103`)
- Port `rtsp_server.c` + `bplist_*` + `audio_crypto.c` + `fairplay/*` to POSIX sockets.
- Add SSRC-keyed buffered TCP type 103 demuxer with a 6 MB ring buffer feeding `AudioEngine`.
- Preserve `Legacy (UxPlay)` switch so screen mirroring / video casting / older clients always stay available.

### Phase D — PTP Clock Sync (`apple_clock`) & Multiroom
- Port `apple_clock_core.c` over Android UDP sockets (`319`/`320`).
- Add software fractional resampling / drift tracking in `AudioEngine` against Oboe `AudioTimestamp` so grouped AirPlay 2 speakers stay synchronized within ±1 ms.
- Verify pairing, artwork, track metadata, and volume/play-pause controls in the Apple Home app on iOS/macOS.
