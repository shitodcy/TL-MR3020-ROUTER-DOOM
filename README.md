# Running DOOM Natively at 48 FPS on a TP-Link TL-MR3020 v1 (`AR9331`, 400 MHz MIPS32 BE)

Turning a **$20 pocket travel router** (**TP-Link TL-MR3020 v1**, single-core 400 MHz Atheros AR9331, 32 MiB RAM, stock 4 MB SPI flash) into a standalone **48 FPS DOOM console** — complete with an **8 MB SPI NOR flash hardware upgrade** (`Winbond W25Q64`), **UART serial console mod**, a custom **2.81 MB bare-metal `DOOM-OS` Minimal Linux firmware**, and a **native 320×200 RGB565 network framebuffer streamer**.

---

## Demo Video & Screenshots

![DOOM Gameplay Preview on TP-Link TL-MR3020 v1](media/doom-mr3020-preview.gif)

* **Full Gameplay Video (MP4, 720p H.264):** [**`media/doom-mr3020-gameplay.mp4`**](media/doom-mr3020-gameplay.mp4)

<table>
  <tr>
    <td align="center" width="50%">
      <img src="images/doom-native-320x200.png" alt="Native 320x200 RGB565 Stream at 48.1 FPS" width="100%" /><br/>
      <sub><b>Native 320×200 RGB565 Mode (<code>doom-net</code>):</b> 48.1 FPS crisp pixel-perfect render over TCP:6666</sub>
    </td>
    <td align="center" width="50%">
      <img src="images/doom-ansi-title.jpg" alt="DOOM Title Screen on DOOM-OS Minimal Linux" width="100%" /><br/>
      <sub><b>DOOM-OS Minimal Linux (Telnet ANSI):</b> TrueColor 24-bit half-block render without USB flash drive</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="images/doom-e1m1-combat.png" alt="DOOM E1M1 Hangar Combat" width="100%" /><br/>
      <sub><b>E1M1 Hangar Combat:</b> Playing Knee-Deep in the Dead (<code>I'm Too Young To Die</code>) over Telnet</sub>
    </td>
    <td align="center" width="50%">
      <img src="images/pcb-uart-p1.jpg" alt="TL-MR3020 v1 PCB with Soldered UART P1 Header" width="100%" /><br/>
      <sub><b>Hardware Mod:</b> AR9331 SoC, Zentel 32 MiB DDR1, W25Q64 8 MB flash upgrade &amp; soldered <code>P1</code> UART header</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="images/doom-ansi-menu.png" alt="DOOM ANSI Menu on TL-MR3020" width="100%" /><br/>
      <sub><b>Initial ANSI Render:</b> TrueColor menu running on the 400 MHz MIPS 24Kc CPU</sub>
    </td>
    <td align="center" width="50%">
      <img src="images/doom-skill-menu.png" alt="DOOM Skill Select Menu" width="100%" /><br/>
      <sub><b>Skill Menu:</b> Automated &amp; interactive gameplay verification via Telnet</sub>
    </td>
  </tr>
</table>

---

## Target Hardware & Mod Specifications

<table>
  <tr>
    <td align="center" width="33%">
      <img src="https://openwrt.org/_media/media/tplink/tl-mr3020/tl-mr3020_top-pcb.jpg?w=450&tok=97dc94" alt="TL-MR3020 v1 Top PCB" width="100%" /><br/>
      <sub><b>Top PCB</b> (Source: <a href="https://openwrt.org/toh/tp-link/tl-mr3020">OpenWrt Wiki</a>)</sub>
    </td>
    <td align="center" width="33%">
      <img src="https://openwrt.org/_media/media/tplink/tl-mr3020/tl-mr3020_bottom-pcb.jpg?w=450&tok=8d16f5" alt="TL-MR3020 v1 Bottom PCB" width="100%" /><br/>
      <sub><b>Bottom PCB</b> (Source: <a href="https://openwrt.org/toh/tp-link/tl-mr3020">OpenWrt Wiki</a>)</sub>
    </td>
    <td align="center" width="33%">
      <img src="https://openwrt.org/_media/media/tplink/tl-mr3020/tl-mr3020_serial_connector.jpg?w=250&tok=26c863" alt="TL-MR3020 v1 UART Serial Pinout" width="100%" /><br/>
      <sub><b>UART Serial Pinout (<code>P1</code>)</b> (Source: <a href="https://openwrt.org/toh/tp-link/tl-mr3020">OpenWrt Wiki</a>)</sub>
    </td>
  </tr>
</table>

| Component | Stock TL-MR3020 v1 | Modded (`DOOM-OS`) |
| :--- | :--- | :--- |
| **SoC / CPU** | Atheros `AR9330` / `AR9331` — MIPS 24Kc V7.4 Single-Core (`400 MHz`, `265.42 BogoMIPS`, MIPS32r2 BE, Soft-Float) | Same (`400 MHz`) |
| **RAM** | `32 MiB` DDR1 (`Zentel A3S56D40FTP`, `~27.9 MiB` usable) | `~13 MiB` free **while DOOM + WAD are running in RAM** (`7 MiB` total used!) |
| **SPI NOR Flash** | `4 MB` (`25Q32` SOIC-8) | **Upgraded to `8 MB` (`Winbond W25Q64JV`, SOIC-8)** via CH341A |
| **OS / Firmware** | OpenWrt Pulpstone 15.05.1 (~30 kernel modules, ~15 daemons, `~6.7 MB` free RAM) | **Custom `DOOM-OS` Minimal Linux** (`2.81 MB` image, **0 kernel modules**, 3 processes, **`16.8 MB` free RAM**) |
| **Storage for DOOM** | Didn't fit in 4 MB flash; initially tested on `28.7 GB` SanDisk Cruzer Blade (`ext4`) | **100% self-contained in 8 MB internal flash** (no USB drive needed!) |
| **Display / Output** | Headless (no GPU/HDMI) | **48.1 FPS** native `320×200` RGB565 TCP stream (`doom-net` → `doom_viewer.py`) + **15.9 FPS** TrueColor ANSI over Telnet |

---

## Engineering Journey (Step-by-Step)

### 1. 4 MB → 8 MB SPI NOR Flash Hardware Upgrade (`CH341A` + `flashrom`)
* Stock TL-MR3020 v1 only ships with 4 MB flash. We replaced the SOIC-8 SPI flash chip with an **8 MB Winbond `W25Q64JV`**.
* Built an exact 8 MB (`8,388,608` bytes) flash image from the original 4 MB backup (`dump2.bin`, MAC `14:cc:20:d2:50:84`, Model ID `30200001`), **duplicating the 64 KB `ART` Wi-Fi calibration partition at both `0x3F0000` and `0x7F0000`** so OpenWrt's dynamic 8 MB MTD layout initializes Wi-Fi cleanly:
  ```bash
  flashrom -p ch341a_spi -c "W25Q64JV-.Q" -w mr3020v1_dump2_8mb.bin
  ```
* After soldering the chip back, the kernel immediately detected `8192 Kbytes` and expanded `rootfs_data` (`/overlay`) to **4.3 MB**.

### 2. UART Serial Console (`P1` Header, `115200 8N1`)
* Soldered a 4-pin header onto **`P1`** (bottom edge of PCB near `R5` and `C55`, 3.3V logic only — leave `VCC` disconnected):
  * **Pin 1 (Square pad on back of PCB):** `TX` → USB-TTL `RX`
  * **Pin 2:** `RX` → USB-TTL `TX`
  * **Pin 3:** `GND` → USB-TTL `GND`
  * **Pin 4:** `VCC (3.3V)` → *unconnected*
* Connected at `115200 8N1`:
  ```bash
  sudo picocom -b 115200 /dev/ttyUSB0
  ```

### 3. Bottleneck Analysis & Eliminating Lag
Profiling live on the 400 MHz single-core MIPS CPU (`top`, `free`, and ANSI stream capture) revealed the exact causes of lag:
1. **SSH Encryption Overhead:** Dropbear AES-128 + HMAC-SHA1 starved the 400 MHz CPU when encrypting 100+ KB/frame of ANSI escapes → switching to **Telnet** jumped performance to **~15.9 FPS**.
2. **RAM Pressure & JFFS2 Decompression:** Stock OpenWrt left only `~888 KB` free RAM while DOOM ran, causing page-cache thrashing against zlib-compressed SPI flash.
3. **`640×400` Internal Resolution & Inner-Loop Division:** Default `doomgeneric` renders at `640×400` (4× more pixels than native DOOM `320×200`) and performed integer division per pixel on MIPS 24Kc.
4. **ANSI Text Overhead:** Formatting 24-bit `\033[38;2;R;G;Bm` strings for thousands of terminal cells burned CPU cycles and limited visual clarity to terminal character cells.

### 4. Stripping Audio Assets from `doom1.wad` (No USB Drive Needed)
Because the headless router has no sound hardware, stripping the **125 audio lumps** (`DS*`, `DP*`, `D_*`, `GENMIDI`, `DMXGUS` — replaced with 0-byte directory stubs so WAD lookups never fail) shrank `doom1.wad` from **4.00 MB → 3.24 MB**, allowing both `doom` and `doom1.wad` to fit permanently inside the 8 MB internal flash.

*(Bonus: we also built an experimental 8-channel 11025 Hz UDP PCM SFX audio streamer in [`src/i_udpsound.c`](src/i_udpsound.c) that streams live DOOM sound effects over Ethernet to a laptop's `aplay` speaker!)*

### 5. Building `DOOM-OS` Minimal Linux (`2.81 MB` Custom Firmware)
To eliminate all OpenWrt overhead (`procd`, `ubusd`, `netifd`, `uhttpd`, `wpa_supplicant`, `ath9k`, `mac80211`, `ipv6`, `iptables`, `ping_loop`), we built a dedicated **17-file bare-metal Minimal Linux SquashFS (`xz`, 256 KB blocks)** paired with the verified `Linux 3.18.23` MIPS kernel:
* **0 loaded kernel modules** (`lsmod` is completely empty)
* **Only 3 user-space services:** `/etc/preinit` (PID 1), `telnetd` (`:23` & `:2323`), and `doom-net` (`:6666`)
* **RAM-Disk Preloading:** Copies `/doom/doom1.wad` into `/tmp/doom1.wad` at boot (**0 ms SPI flash latency**)
* **Idle RAM:** Only **`4 MiB / 27 MiB` (15%)** used — **`16.8 MiB` free** even with `doom1.wad` in RAM!

### 6. Native `320×200` RGB565 Network Framebuffer (`48.1 FPS`!)
Instead of converting pixels to ANSI text escapes, [`src/doomgeneric_net.c`](src/doomgeneric_net.c) streams raw **320×200 RGB565_LE** frames (`4-byte "DMFB" header + 128,000 bytes`) over TCP port **`6666`** and receives real 2-byte `[pressed, doomKey]` hardware key-down/key-up events from [`client/doom_viewer.py`](client/doom_viewer.py):
* **Measured Throughput:** `145` frames in `3.02s` = **`48.1 FPS`** (faster than original 1993 DOOM's 35 FPS tick rate!)
* **Sharpness:** Crisp `960×720` (true 4:3 CRT aspect ratio, `Image.NEAREST`) desktop window — every pixel and HUD digit is razor-sharp.
* **Stability:** Runs with `-gameversion 1.8` inside an auto-restart supervisor loop so closing/reopening the viewer or idling on the title screen never crashes the server.

---

## Repository Contents

| Path | Description |
| :--- | :--- |
| [`bin/doom_os_mr3020v1.bin`](bin/doom_os_mr3020v1.bin) | Complete `2.81 MB` bare-metal **DOOM-OS Minimal Linux** firmware for TL-MR3020 v1 (8 MB flash) |
| [`bin/doom-net`](bin/doom-net) | Static MIPS32r2 BE `320×200` RGB565 TCP framebuffer server (`563 KB`) |
| [`bin/doom-320tc`](bin/doom-320tc) | Static MIPS32r2 BE `320×200` TrueColor LUT ANSI renderer (`571 KB`) |
| [`client/doom_viewer.py`](client/doom_viewer.py) | Native desktop viewer (`tkinter` + `Pillow` + `numpy`, `960×720` 4:3, real key up/down) |
| [`src/doomgeneric_net.c`](src/doomgeneric_net.c) | TCP:6666 RGB565 framebuffer server & key event receiver |
| [`src/doomgeneric_ansi_fast.c`](src/doomgeneric_ansi_fast.c) | Zero-division LUT 24-bit TrueColor ANSI half-block renderer |
| [`src/i_udpsound.c`](src/i_udpsound.c) | Optional 8-channel DMX SFX mixer streaming 11025 Hz `S16_LE` PCM over UDP |
| [`src/softfloat_rt.c`](src/softfloat_rt.c) | MIPS32 soft-float & 64-bit integer runtime helpers for `clang` + `musl` |

---

## How to Play (On `DOOM-OS`)

### 1. Connect Ethernet & Set Static Host Route on Laptop
The router boots with static IP **`192.168.10.254/24`** on `eth0`. If your Wi-Fi uses another subnet (or the same subnet), add a direct `/32` route on your Ethernet interface (e.g. `enp109s0`):

```bash
sudo ip addr replace 192.168.10.253/32 dev enp109s0
sudo ip route replace 192.168.10.254/32 dev enp109s0
```

### 2. Mode A — Native Desktop Window (`48 FPS`, Recommended)
`doom-net` starts automatically on boot on TCP port **`6666`**. Just launch the viewer on your laptop:

```bash
python3 client/doom_viewer.py
```

**Controls:** `W`/`S` or `↑`/`↓` (Move) · `←`/`→` (Turn) · `A`/`D` (Strafe) · `Ctrl`/`F`/`Z` (Fire) · `Space`/`E` (Use/Door) · `Shift` (Run) · `Tab` (Map) · `1`–`7` (Weapons) · `Esc`/`Enter` (Menu)

### 3. Mode B — Terminal Console via Telnet / UART
```bash
telnet 192.168.10.254
```
Inside the router shell (`root@DOOM-MR3020:/#`):
```sh
neofetch    # Show DOOM-OS Minimal Linux specs
playdoom    # Launch 320x200 TrueColor ANSI DOOM in terminal
free        # Check memory usage
```

---

## Building from Source

Cross-compiled on Linux x86_64 using `clang` + `ld.lld` against a static **`musl 1.2.5`** MIPS32r2 Big-Endian soft-float sysroot:

```bash
CFLAGS="--target=mips-linux-musl -EB -march=mips32r2 -mtune=24kc -msoft-float -O2 \
  -ffunction-sections -fdata-sections -nostdinc -isystem $SYS/include \
  -DNORMALUNIX -DLINUX -DSNDSERV -D_DEFAULT_SOURCE \
  -DDOOMGENERIC_RESX=320 -DDOOMGENERIC_RESY=200"

# Link statically with ld.lld -m elf32btsmip -static --gc-sections -s
```
