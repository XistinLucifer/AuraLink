# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

AuraLink — firmware configured for one target: an ESP32-S3 N16R8 with a PCM5102A I2S DAC and SSD1306 OLED. It supports AirPlay 2 (ALAC/AAC), HTTPS MP3 internet radio, WiFi configuration, and OTA updates. Shared code for optional audio backends remains in the repository, but other board targets have been removed. The documentation site also lives in this repo, under `docs/`.

**Every supported board must have PSRAM.** A module without it will not run this firmware — the jitter buffer, the AAC decoder's scratch and the timeline all live in external RAM.

## Build & Flash

**PlatformIO**:
```bash
pio run -e esp32s3 -t build
pio run -e esp32s3 -t upload
pio run -e esp32s3 -t monitor
pio run -e esp32s3 -t uploadfs
pio run -e esp32s3 -t menuconfig
```

**ESP-IDF** (native):
```bash
source /path/to/esp-idf/export.sh
idf.py set-target esp32s3
idf.py -DSDKCONFIG_DEFAULTS="config/sdkconfig.defaults;config/sdkconfig.defaults.esp32s3;config/sdkconfig.defaults.airplay-s3" build
idf.py -p /dev/ttyUSB0 flash
idf.py -p /dev/ttyUSB0 monitor
```

## Build Environment

| Environment | Board | Notes |
|---|---|---|
| `esp32s3` | ESP32-S3 N16R8 + PCM5102A + SSD1306 | The only configured target; 16 MB flash, 8 MB PSRAM |

The official image is built by `.github/workflows/build.yml`. Optional feature overlays are
in `config/`; defaults are layered left-to-right. `config/sdkconfig.defaults.airplay-s3`
selects the N16R8 partition map and OLED.

Bluetooth Classic is not available on ESP32-S3. Other board targets and board-support
implementations have been removed.

## Architecture

```
main/
├── main.c                  # Entry point — initializes NVS, WiFi, starts AirPlay services
├── settings.c              # NVS persistence for device name, WiFi credentials, volume
├── radio.c                 # HTTPS MP3 radio, ICY metadata, station persistence
├── audio/                  # Audio pipeline
│   ├── audio_receiver.c    # RTSP session manager — orchestrates streams (buffered/realtime)
│   ├── audio_stream.c      # Base stream abstraction
│   ├── audio_stream_buffered.c   # AirPlay 2 AAC (deep jitter buffer)
│   ├── audio_stream_realtime.c     # AirPlay 1 ALAC (low latency UDP)
│   ├── audio_decoder.c     # ALAC and AAC decoders
│   ├── audio_decode_worker.c # Decoder task fed from the receive path
│   ├── audio_buffer.c      # Decoder scratch space (the sorted PCM ring is gone)
│   ├── audio_timeline.c    # RTP-addressed PCM store — holds the decoded audio
│   ├── audio_engine_v2.c   # Owns the epoch, timeline, clock map and scheduler
│   ├── audio_scheduler.c   # Anchor/preroll/play/pause/recover state machine + drift servo
│   ├── audio_clock_map.c   # Sender time ↔ RTP mapping (PTP for AP2, NTP for AP1)
│   ├── audio_epoch.c       # Generation counter that invalidates stale work
│   ├── audio_timing.c      # Clock plumbing shared by the streams
│   ├── audio_resample.c    # Sample rate conversion (44.1→48kHz)
│   ├── audio_output.c      # I2S output
│   ├── audio_eq.c          # Software EQ (/bq page) for DACs without a DSP
│   ├── audio_output_spdif.c # S/PDIF output
│   ├── audio_output_usb.c  # USB audio *source* — board enumerates as a mic
│   ├── usb_audio_sink.c    # USB audio *sink* — board enumerates as a speaker
│   ├── audio_crypto.c      # AirPlay encryption
│   └── a2dp_sink.c         # Bluetooth A2DP sink
├── rtsp/                   # RTSP protocol server
│   ├── rtsp_server.c       # RTSP connection handler
│   ├── rtsp_conn.c         # Connection management
│   ├── rtsp_handlers.c     # RTSP method handlers (OPTIONS, SETUP, PLAY, etc.)
│   ├── rtsp_crypto.c       # RTSP-level encryption
│   ├── rtsp_fairplay.c     # Apple FairPlay integration
│   └── rtsp_rsa.c          # RSA crypto
├── hap/                    # HomeKit Accessory Protocol
│   ├── hap.c               # Core HAP
│   ├── hap_pair_setup.c    # Pairing setup (SRP handshake)
│   ├── hap_pair_verify.c   # Pair verify (Ed25519)
│   ├── hap_crypto.c        # HAP encryption
│   └── srp.c               # SRP-6a key exchange
├── plist/                  # Apple Property List parsing
├── sendspin/               # Sendspin player role (Kconfig-gated, experimental)
│   ├── sendspin.c          # WebSocket endpoint, protocol state machine, mDNS
│   ├── sendspin_time.c     # Server clock estimator (offset + skew least-squares fit)
│   └── sendspin_player.c   # Re-blocks chunks into its own audio_engine_v2 timeline
├── usb/                    # TinyUSB composite device (UAC + HID transport controls)
├── network/                # Network stack
│   ├── wifi.c              # WiFi AP+STA, captive portal, auto-reconnect
│   ├── ethernet.c          # W5500 SPI Ethernet driver
│   ├── mdns_airplay.c      # mDNS AirPlay service advertisement
│   ├── ptp_clock.c         # Precision Time Protocol clock
│   ├── ntp_clock.c         # NTP time sync fallback
│   ├── web_server.c        # HTTP config/control server
│   ├── ota.c               # OTA firmware updates
│   ├── dns_server.c        # Captive portal DNS
│   └── log_stream.c        # Remote log streaming
├── dacp_client.c           # DACP (Digital Audio Control Protocol) — button/remote commands
├── playback_control.c      # Unified playback control abstraction
├── playback_events.c       # Per-source playback state, fanned out as an aggregate
├── bt_coex.c               # Frees the Bluetooth stack's DRAM when AirPlay takes over
├── spiram_task.h           # Task-creation wrappers (stacks must stay in internal RAM)
├── buttons.c               # Hardware button input with debounce + auto-repeat
└── led.c                   # LED status indicator

components/
├── dac/                    # Abstract DAC API (Kconfig-selected implementation)
│   └── dac.c               # Dispatch layer → TAS57xx or TAS58xx driver
├── dac_tas57xx/            # TI TAS57xx (TAS5756/5754/5751) DAC driver with hybrid flow DSP
├── dac_tas58xx/            # TI TAS58xx (TAS5825M/TAS5805M) driver with on-chip DSP + biquad chains
├── dac_es8311/             # Everest ES8311 codec driver
├── husb238a/               # HUSB238A USB-PD trigger: asks a USB-C charger for up to 20 V
├── display/                # Display drivers
│   ├── display.c           # Common display API
│   ├── display_st7789.c    # ST7789 TFT with LVGL 9 rendering (ESP32-S3)
│   └── display_stub.c      # No-op stub when display disabled
├── boards/                 # Board support (HAL) + partition tables
│   ├── board_common.c      # Shared board utilities
│   ├── esp32s3-generic/    # ESP32-S3 generic board init
│   └── partitions-16m.csv # ESP32-S3 N16R8 partition table
├── spiffs_storage/         # SPIFFS filesystem mount (stores web pages + DSP configs)
├── audio-resampler/        # sinc-based audio resampler (44.1→48kHz)
└── board_utils/            # Board-level utilities
```

## Key Conventions

- **PSRAM is required**: `CONFIG_SPIRAM=y` is set in `config/sdkconfig.defaults`; the ESP32-S3 profile selects octal PSRAM mode for the N16R8. A Kconfig `depends on SPIRAM` is therefore satisfied for the configured target.
- **CMake/Kconfig**: Board selection is via `CONFIG_` Kconfig options. DAC driver is auto-selected (`CONFIG_DAC_TAS57XX` or `CONFIG_DAC_TAS58XX`). Display, buttons, BT, Ethernet are all Kconfig-gated.
- **Component structure**: Each component has its own `CMakeLists.txt` with `idf_component_register()`.
- **Git submodules**: `u8g2` (OLED graphics) and `u8g2-hal-esp-idf` (ESP-IDF HAL for u8g2) are submodules — always clone with `--recursive`.
- **SPIFFS**: `data/` directory contents are flashed to SPIFFS. `data/www/` = web UI, `data/hf/` = DSP binaries. Only the four `base-hf<n>-<rate>.bin` hybrid-flow bases are tracked; tuned PPC3 dumps are user-supplied and deliberately untracked.
- **Web UI**: separate pages (`/` Overview, `/config` Configuration, `/network`, `/bq`, `/hf`, `/logs`) served from SPIFFS through `STATIC_FILES` in `web_server.c`. Each loads `/shell.js` as the first thing in `<body>`; it draws the navigation, the status strip (polls `/api/status` every 5 s: link, now playing, volume, pending-restart list), the restart banner and the log drawer, and gives pages `Shell.get/post` (one request at a time: the server has 3 sockets), `Shell.info()`, `Shell.tick()` and `Shell.refresh()`. `app.css` styles Overview, Configuration and Network; the shell styles itself (`sh-` classes) so `bq.html`/`hf.html` keep their own CSS. A setting that needs a restart belongs in the `restart` list of `status_handler`. Pages and firmware update separately (app OTA leaves SPIFFS alone), so feature-detect from `/api/system/info`.
- **Audio pipeline**: receiver → decode worker → **RTP-addressed timeline** → scheduler → AudioOutput (I2S/SPDIF/USB). Both the buffered (AAC) and realtime (ALAC) paths now run through engine v2; the old sorted PCM pool is gone. The scheduler anchors on the sender's clock (PTP for AirPlay 2, NTP for AirPlay 1), prerolls, then closes a drift servo against the DMA play position.
- **Output source indirection**: the playback task in every backend pulls through `audio_output_read_source()` (`audio_output_common.c`), which defaults to `audio_receiver_read` until something calls `audio_output_set_source()`. That is how Sendspin renders from its own engine without touching the AirPlay path. `audio_output_stop()` has a weak no-op default there too — only the I2S backend has a real stop, because only it has a DMA channel to hand over.
- **Sendspin**: `CONFIG_SENDSPIN_ENABLE` defaults **on** wherever there is PSRAM, but compiling it in is not the same as running it — `settings_sendspin_enabled()` gates `sendspin_init()`, defaults to off, and only takes effect on a restart. It puts a `/sendspin` WebSocket on the existing web server and advertises `_sendspin._tcp` on port 80. PCM and FLAC are supported; Opus is enabled for ESP32-S3 (`CONFIG_SENDSPIN_OPUS`). Opus also needs a far deeper timeline (1024 blocks, 2 MB) because the server meters its queue in *bytes*, so the same budget buys ~10x the duration and anything past the window is rejected and later concealed. Pairing (static PIN via CPace, and the pairing PSK) and in-band re-handshaking are in place, so a session can be authenticated rather than merely encrypted; until a server pairs, the Sentinel PSK keeps it unpaired. It owns a *separate* `audio_engine_v2_t` from `audio_receiver.c`, because the receiver's is deliberately never torn down. Chunks must be re-cut into fixed 512-frame blocks: `audio_engine_v2_push_pcm()` rejects more than `frame_samples`, and `audio_timeline_phase_blocked()` requires block-aligned RTP. **AirPlay outranks it.** `audio_receiver_set_format()`/`audio_receiver_end_session()` drive an edge-triggered activity callback into `main.c`, which calls `sendspin_set_output_available()`; those two are the claim/release pair because both are immediate, whereas `PLAYBACK_EVENT_DISCONNECTED` can sit behind the RTSP DACP grace period for minutes. The release is deliberately *not* on `audio_receiver_stop()`, which also runs for a stream-level TEARDOWN — and that is a pause, so releasing there would have Music Assistant playing out loud the moment the phone pauses. An RTSP connection being *replaced* (`slot->is_old`) never releases, because `is_old` is set before the replacement is accepted and its SETUP already owns the claim; `on_airplay_audio_active(false)` also bails out while USB sink is streaming, since its `stop_airplay_services()` ended the AirPlay session. The AirPlay services stay up while Sendspin streams, so only the playback task changes hands. Reporting `available:false` on its own leaves the server's queue *stopped*, and a stopped queue never restarts itself — so the takeover also sends a `client/command` `pause` through the controller role and the release sends a `play`, queued rather than sent inline so the tick reports the state first. A gap in delivery is **not** a reason to re-anchor: the anchor still maps server time onto RTP, so `sendspin_player_skip_to()` moves the write position and the timeline conceals the hole. Only a rewind rebuilds the map, because only then has RTP stopped being a continuous function of server time.
- **Sendspin has no cleartext mode.** Only `client/init`, `server/init` and `noise/handshake` travel in the open, as WebSocket *text* frames; everything after the split is a Noise transport message in a *binary* frame whose first decrypted byte is the Sendspin message type. `sendspin_noise.c` implements `Noise_KKpsk2_25519_ChaChaPoly_SHA256` on libsodium primitives — the server is the initiator, the board the responder. The prologue is the **raw wire bytes** of the two init messages, never a re-encoding. Without pairing the PSK is the spec's published **Sentinel** value, so a session is encrypted but not authenticated; `unpaired_access.enabled` is what tells the server we will accept that. Two easy-to-miss details: in a PSK-modified pattern every `e` token does `MixHash` **then** `MixKey`, and `MixKey`/`MixKeyAndHash` reset the nonce counter to 0. Nothing at all may leave the client between `client/init` and the first `server/activate`, not even a `client/time`.
- **One processing path to I2S**: every source goes through `process_pcm()` in `audio_output.c` — channel mode, then the software EQ (`CONFIG_SOFTWARE_EQ`), then software volume (skipped under `CONFIG_DAC_CONTROLS_VOLUME`). AirPlay and Sendspin get it from the playback task; USB and Bluetooth sinks call `audio_output_write_pcm()`, which also carries a frame split across a ring-buffer wrap. A source that calls `audio_output_write()` directly skips all three, and must write in the I2S word size. That is 16-bit unless `CONFIG_I2S_32BIT_OUTPUT` is set: then the EQ hands over unrounded float (`audio_eq_process_float()`), the volume is applied at full precision, and the only rounding is into the 32-bit word. 16-bit words are still made in place, bit for bit as before.
- **USB audio, two directions**: `defaults.usb` (`CONFIG_AUDIO_OUTPUT_USB`) makes the board a USB *source* — it appears as a microphone and AirPlay audio leaves over USB. `defaults.uac` (`CONFIG_USB_AUDIO_SINK`) makes it a USB *speaker* — the host plays into the same I2S DAC, which stops the AirPlay services while it streams. The UAC descriptor advertises a single rate, so `CONFIG_UAC_SAMPLE_RATE` must equal `CONFIG_OUTPUT_SAMPLE_RATE_HZ`.
- **Task stacks stay in internal RAM** (`main/spiram_task.h`): flash operations disable the cache, so a stack in SPIRAM trips `esp_task_stack_is_sane_cache_disabled()`. Large *local* buffers are the opposite problem — `CONFIG_ESP_MAIN_TASK_STACK_SIZE` is only 3584 bytes, so anything of that order belongs in a `heap_caps_calloc(..., MALLOC_CAP_SPIRAM)` allocation. Overflowing it corrupts whatever was allocated next, which shows up as unrelated driver failures.

## TAS58xx notes

- **Two parts, one driver.** The model is guessed from the I2C address (0x4C–0x4F → TAS5825M, 0x2C–0x2F → TAS5805M), then confirmed against the die ID in register 0x67; a disagreement is logged as a warning.
- **A TAS5805M has no process flow.** PPC3 dumps are skipped for it (`tas58xx_load_hf()` returns early unless the model is a TAS5825M) and the input mixer refuses anything but stereo: `dac_tas58xx_can_route()` is false, `dac_tas58xx_set_mix()` returns `ESP_ERR_NOT_SUPPORTED`, init drops a stored routing, and `/api/bq` reports the amp as `mix_fixed` so the page greys the control out. Volume, mute and the 15 biquads per channel work on both parts, so the `/bq` web UI is the tuning route for a 5805M.
- **A TAS5805M's biquads run at 96 kHz, not the I2S rate.** Its ROM flow converts every input to 96 kHz (88.2 kHz for the 44.1 kHz family) ahead of the EQ (TI SLOA263A, Process Flow 1), so `bq_design_fs()` designs its sections at `tas5805m_dsp_rate()` and `/api/bq` reports that rate. Designed at the I2S rate instead, every section plays an octave high at 48 kHz. Designed at 96 kHz, our coefficients match the PPC3-generated ones for this part to within 3 LSB. A TAS5825M's sections run at the I2S rate, because its DSP_CTRL (0x46) rate field is left at 00, the input rate. The two parts' 0x46 differ: on the TAS5805M it is undocumented and picks the ROM program (0x01 Flow 1, 0x11 the 48 kHz program), so both init sequences write it explicitly.
- **PPC3 dump filenames**, searched most specific first: `tas5825m_fw<i>-<rate>.bin` → `tas5825m_fw-<rate>.bin` → `tas5825m_fw<i>.bin` → `tas5825m_fw.bin`. The unindexed names only stand in for device 0. `components/dac_tas58xx/ppc3_convert.py` produces them from a PPC3 export.
- **`GET /api/bq/readback` shows what the chip holds.** `dac_tas58xx_bq_readback()` reads every section back out of coefficient RAM (each page's share separately, so a section that crosses a page checks the auto-increment the writes rely on) next to the block the chain designs at the current rate, and the endpoint lists the sections that differ, with the amp's power state, mute and EQ bypass. The chain is written on entering PLAY, so read while playing: an idle amp still holds the last stream's rate.
- **Fault handling.** A clock fault is expected when the I2S clock stops at the end of a track, so it is logged and cleared rather than muting the amplifier; channel and global2 faults still mute. Rev D has no fault line at all and is polled instead.
- **The analog gain follows the supply unless set by hand; the digital gain is the user's.** AGAIN (0x54) sets where digital full scale lands: 29.5 V peak at 0 dB, down to −15.5 dB, and the output clips at about 93 % of PVDD. `dac_tas58xx_clean_db()` gives the analog gain that matches a supply (−11 dB at 9 V, −4.5 dB at 20 V); below about 5.2 V it runs out at −15.5 dB and loud passages clip. With `dac_tas58xx_set_analog_auto()` on and a supply known (`dac_tas58xx_set_supply_mv()`, fed by the HUSB238A callback or the TAS5825M's PVDD readback), the driver writes that gain; while the supply is unknown it plays at `CONFIG_TAS58XX_ANALOG_GAIN_UNKNOWN_SUPPLY` (−16, the 5 V level, on the Mini config). The digital gain (`dac_tas58xx_set_full_volume_db()`, the level AirPlay's full volume maps to) is 0 dB unless set by hand, and nothing moves it for EQ boosts: the EQ page shows the room left. Running the supply match digitally at 0 dB analog left the output stage's own artefacts (faint clicks and a moving noise floor at very low volume) 11 dB higher than needed on 9 V. Automatic voltage (the highest offer up to `CONFIG_HUSB238A_MAX_VOLTS`) and automatic analog gain are both on unless turned off (NVS `pd_auto`, `again_auto`); setting either by hand turns its own off. Stored: `full_vol` and `analog_gain`, half-dB steps. The supply and both gains are set on the Speaker page (`/`), the digital gain also on `/bq` (`/api/audio/digital-gain` takes `{"db"}`, `{"analog_db"}` or `{"analog_auto": bool}`; `/api/power/usb-pd` takes `{"auto": bool}`). The HUSB238A trigger forgets on power loss and is asked again on every boot, and only for the fixed 5–20 V offers, never EPR.

## Code Quality

**Requirements**: ESP-IDF >= 6.1. CI and PlatformIO use a platform/toolchain matching that minimum.

**Formatting**: LLVM-style, 2-space indent, 80-char column limit. See `.clang-format`.

**Linting**: clang-tidy with bugprone, performance, portability, and readability checks. See `.clang-tidy`.

**Pre-commit hook**: auto-formats staged C/H files with clang-format, runs clang-tidy (requires `build/compile_commands.json`). Install via `git config core.hooksPath .githooks`.

**CI**: `.github/workflows/build.yml` runs on every push and manual dispatch. It builds
the ESP32-S3 N16R8 image with ESP-IDF 6.1 and uploads the merged factory image as the
`AuraLink-ESP32S3-N16R8` artifact.

**Local tooling** (in `scripts/`):
```bash
scripts/format.sh          # Format all C/H files (excludes u8g2 submodule)
scripts/lint.sh            # Run clang-tidy on all C/H files
scripts/lint.sh --fix      # Attempt to auto-fix clang-tidy issues
```

**Host tests**: `tests/*/run.py` compile host-testable drivers and helpers with small mocks.
They are not run by the current GitHub Actions workflow; run relevant scripts explicitly
when modifying the corresponding code. Everything else needs testing on hardware.

## Documentation site

The site is built with **Zensical**, not mkdocs — it reads `mkdocs.yml` natively, and mkdocs is not installed.

```bash
python3 -m venv ~/.venvs/airplay-docs
~/.venvs/airplay-docs/bin/pip install -r docs/requirements.txt
~/.venvs/airplay-docs/bin/zensical build --strict --clean   # ~0.5 s
~/.venvs/airplay-docs/bin/zensical serve                    # http://localhost:8000
```

`--strict` turns a broken internal link into a build failure, which is the main thing worth checking locally. A new page **must** be added to `nav:` in `mkdocs.yml` or it is unreachable. Output lands in `site/`, which is gitignored.

VS Code's built-in Markdown preview does not understand `!!!` admonitions or `===` tabs and renders them as code blocks. That is a preview limitation, not a broken page — check with a real build before "fixing" the source.

## Board scope

The project is intentionally configured for the ESP32-S3 N16R8 + PCM5102A target only.
Keep board configuration, PlatformIO, GitHub Actions and documentation aligned with that
single target unless the user explicitly requests another board.
