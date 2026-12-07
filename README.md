# CardGroove OS

**Capture sounds. Create beats. Make music anywhere.**

![CardGroove OS — Pocket Sampler and Groovebox](images/cardgroove-hero.png)

Pocket sampler and groovebox for the M5Stack Cardputer ADV.

CardGroove OS is a standalone music production environment designed for portable sampling, beatmaking, and creative experimentation without requiring a computer, smartphone, or internet connection.

**Current version: v0.3.4 Alpha**

Independently developed and maintained by olehart-it. Tested on physical M5Stack Cardputer ADV hardware.

## Interface

| Sequencer | Sampler | Library |
|---|---|---|
| ![Sequencer](images/sequencer.png) | ![Sampler](images/sampler.png) | ![Library](images/library.png) |
| Create beats and edit patterns in real time. | Capture, trim, and prepare your own sounds. | Manage projects, recordings, and samples. |

*AI-enhanced product photography based on the actual device. Some visual details may differ from the real interface.*

## Features

- Eight tracks with four 16-step bars.
- Real-time pattern editing during playback.
- Adjustable BPM, swing, individual track levels, and master volume.
- Three dedicated tabs: Sequencer, Sampler, and Library.
- Electric Blue interface with color-coded tracks.
- Hybrid RAM/SD audio engine with 24 RAM voices, one independent SD stream, and a shared 32 kHz mixer.
- SD streaming tested with 10, 30, and 60-second WAV files.
- Built-in microphone recording.
- Signed min/max waveform visualization.
- Visual sample trimming and normalization.
- SD-based sample and recording library.
- Named CGP projects and automatic session recovery.
- Per-track MIDI and rendered WAV export with a shared timeline.
- MIDI and WAV import and alignment tested in Ableton Live.

## Hardware

Designed for the M5Stack Cardputer ADV.

- Built-in keyboard
- Built-in microphone
- Built-in speaker
- 240 × 135 display
- microSD storage
- ESP32-S3

## Quick Start

1. Download the firmware BIN and sample pack ZIP from the repository's Releases page.
2. **Optional:** Verify the firmware integrity using the supplied SHA256 checksum:

   `sha256sum -c CardGrooveOS-v0.3.4.bin.sha256`

3. Back up your microSD card.
4. Copy the firmware BIN to the microSD card.
5. Open M5Launcher 2.6.5 and select **SD → BIN → Install**.
6. Alternatively, install using Launcher WUI → OTA Update → Start Update → Reboot.
7. Extract the `CardGroove` folder from the sample pack ZIP to the root of your microSD card. Preserve existing files.
8. Launch CardGroove OS.
9. In Sequencer, select Option → Select sample, choose a WAV file, activate steps with Enter, and press Space to start playback.
10. Use Fn+L to save your work and return to Launcher.

No full-flash erase or microSD card formatting is required.

## Controls

| Keys | Action |
|---|---|
| `;` `.` `,` `/` | Up, down, left, right |
| Enter / Del | Confirm / back or cancel |
| Option / Tab | Context menu / help |
| Space | Play / stop; stop long preview |
| K / L | Track level −/+ |
| [ / ] | Master level −/+ |
| O / P | Swing −/+ |
| U / I | BPM −/+ |
| T / Y | Previous / next bar |
| N / M | Previous / next tab |
| Fn+D | Diagnostics |
| Fn+L | Save and return to Launcher |

## Project Structure

| Directory or file | Description |
|---|---|
| `src/` | Firmware source code |
| `samples/` | Audio samples |
| `scripts/` | Development and testing utilities |
| `test/` | Automated host tests |
| `images/` | Product photography |
| `.github/` | GitHub configuration and issue templates |
| `.gitignore` | Git exclusion rules |
| `platformio.ini` | Build configuration |
| `CHANGELOG.md` | Version history |
| `CONTRIBUTING.md` | Community participation guidelines |
| `THIRD_PARTY_NOTICES.md` | Third-party dependency information |
| `LICENSE` | Project license |

## Build from Source

The project uses PlatformIO and the Arduino ESP32 framework.

```sh
python -m pip install platformio==6.1.18
pio run -e cardputer_adv
```

Firmware output:

`.pio/build/cardputer_adv/firmware.bin`

Do not use a full-flash image to install CardGroove OS over M5Launcher.

## Automated Testing

```sh
python -m pip install mido==1.3.3
bash scripts/test_host.sh
```

Host tests require a C++17 compiler and UBSan.

Automated host tests do not replace physical hardware testing.

## Alpha Status

CardGroove OS is currently in Alpha development.

The firmware has been tested on physical M5Stack Cardputer ADV hardware, including audio playback, sampling, project persistence, SD streaming, and MIDI/WAV export.

Known limitations:

- Maximum of eight sequencer tracks.
- Four 16-step bars per project.
- One independent SD audio stream.
- Microphone recording limited to 2.5 seconds per take.
- Exact physical BPM and swing export verification remains pending.
- Compatibility with all microSD cards and hardware configurations is not guaranteed.

Back up important recordings and projects before testing.

## Community and Feedback

CardGroove OS is independently developed and maintained by its creator.

Community feedback, bug reports, feature suggestions, and hardware testing results are welcome.

When reporting an issue, please include:

- Firmware version
- Hardware model
- microSD card information
- Steps to reproduce the issue
- Fn+D diagnostics, where applicable

External code contributions and pull requests are not accepted at this time.

See [CONTRIBUTING.md](CONTRIBUTING.md) for community participation guidelines.

## Project Information

- [Changelog](CHANGELOG.md)
- [Community Guidelines](CONTRIBUTING.md)
- [Third-Party Notices](THIRD_PARTY_NOTICES.md)
- [License](LICENSE)

## License

CardGroove OS is free, source-available software distributed under the **CardGroove OS Non-Commercial License v1.0**.

Personal use, modification, and non-commercial redistribution are permitted.

Commercial use, sale, and commercial distribution of the firmware, including modified versions, require prior written permission from the copyright holder.

Music, beats, audio recordings, and other creative works produced using CardGroove OS may be freely published, monetized, and sold, subject to applicable third-party rights.

Third-party components retain their respective licenses. The supplied sample pack is separately distributed under the MIT License.

See [LICENSE](LICENSE) for the full license terms.

## Author

Developed and maintained by **olehart-it**.

Copyright © 2026 CardGroove OS.

---

**Capture sounds. Create beats. Make music anywhere.**
