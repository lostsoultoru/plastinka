# Plastinka

<p>
<img src="https://img.shields.io/badge/version-0.5.0-f0743f" alt="Version 0.5.0">
<img src="https://img.shields.io/badge/board-ESP32--2432S028-3b82f6" alt="Board ESP32-2432S028">
<img src="https://img.shields.io/badge/Arduino--ESP32-3.3.0-00979d" alt="Arduino-ESP32 3.3.0">
<img src="https://img.shields.io/badge/license-MIT-6b7280" alt="MIT license">
</p>

A homemade MP3 player on an ESP32. It plays music from a memory card over Bluetooth headphones, with no phone or internet. A record with the track's cover spins on the screen, hence the name: *plastinka* is Russian for a vinyl record.

<p align="center"><img src="docs/player.png" alt="Player" width="300"></p>

## Features

- Up to 1000 tracks on one card
- Polished animations and smooth playback
- Stable Bluetooth sound without dropouts, with playback and volume controlled from the headphones
- Custom albums and playlists, from folders on the card or put together on the screen
- Fully standalone: no phone, no internet
- Picks up where it left off after being switched off
- Repeat, shuffle, seeking and a sleep timer

<p align="center"><img src="docs/albums.png" alt="Albums and track list" width="560"></p>

## Requirements

- ESP32-2432S028 with two USB ports (ST7789 display, XPT2046 touch)
- microSD card, FAT or FAT32
- Windows and Arduino IDE with the esp32 3.3.0 package and the Adafruit ST7735 and ST7789 library
- Python 3: `pip install -r requirements.txt`

The interface is in Russian.

## Flashing

The firmware builds with one command:

```powershell
.\build.ps1
```

The first time, the board has to be in BOOT mode: hold BOOT, press RST, then release both. Whatever was on the board before will be erased.

```powershell
.\flash-boot.ps1 -Port COM3
```

After that the player updates over USB, no buttons needed:

```powershell
python tools\update.py COM3
```

## Music

Copying MP3 files to the card is enough. Each folder becomes an album. If a file has no cover, the player uses `cover.jpg` from the same folder.

A `.cyd` folder will appear on the card. It is best left alone: albums created on the screen are stored there.

Some covers (progressive JPEG and WebP) can't be opened by the player itself. They can be prepared on a computer: `python tools\prepare_covers.py E:`

## Headphones and settings

Headphones are found and connected right on the screen, and next time the player finds them by itself. These boards come with different displays, so if the colors look off, Настройки → Цвета экрана (Settings → Screen colors) will help.

<p align="center"><img src="docs/settings.png" alt="Bluetooth and settings" width="560"></p>

<details>
<summary><b>USB commands (115200 baud)</b></summary>

| Command | Action |
|---|---|
| `p` `n` `b` | pause, next, previous |
| `+` `-` | volume |
| `h` `e` | shuffle, repeat |
| `x` `l` `m` | player, list, Bluetooth |
| `s` | search for headphones or disconnect |
| `c` `o` `i` | calibration, rotation, color mode |
| `r` `R` | reread the card, rebuild the list |
| `@x,y` | tap at a point |
| `?` | status |

Screenshot: `python tools\shot.py out.png COM3`

</details>

## License

[MIT](LICENSE). Helix MP3 decoder: [RPSL](Plastinka/src/helix/RPSL.txt) and [RCSL](Plastinka/src/helix/RCSL.txt). DejaVu Sans font: [license](licenses/DejaVu.txt).
