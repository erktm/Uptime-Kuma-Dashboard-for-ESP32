# Uptime Kuma Dashboard for ESP32

A small touch display that shows whether your services are up. It gets its data from [Uptime Kuma](https://github.com/louislam/uptime-kuma) and runs on a Freenove ESP32-S3 board. I built it for my server rack, but it works just as well on a desk.

Tap a service to see its history, tap the header to go back.

| Everything is fine | Something is down |
| --- | --- |
| ![Everything is fine](vorschau/bilder/2_alles_laeuft.png) | ![Something is down](vorschau/bilder/3_stoerung.png) |
| **History of a service** | **Uptime Kuma can't be reached** |
| ![History of a service](vorschau/bilder/9_historie.png) | ![Uptime Kuma can't be reached](vorschau/bilder/4_kuma_weg.png) |

The display only reads the public status page of Uptime Kuma, so you don't need an API key or a login for it.

One thing to know up front: the texts on the screen, the config keys and the code comments are in German. You don't need to speak German to set it up, everything you need is explained here.

## What you need

* The **Freenove ESP32-S3 Display 3.5" with touch, model FNK0104N**. It has a 480 × 320 screen with an ST77922 controller, 16 MB of flash and 8 MB of PSRAM. Freenove sells similar boards with other controllers. Those won't work unless you adapt `display.cpp`.
* A microSD card, formatted as FAT32. You only need it for the setup.
* A USB-C cable that can transfer data. Some cables only charge.
* A 2.4 GHz WiFi network, because the ESP32-S3 can't use 5 GHz.
* Uptime Kuma 2.x, reachable from that network.
* A computer with [arduino-cli](https://arduino.github.io/arduino-cli/latest/installation/) or the Arduino IDE 2.

## Step 1: Set up Uptime Kuma

If you don't have Uptime Kuma yet, the quickest way is Docker:

```bash
docker run -d --restart=always -p 3001:3001 -v uptime-kuma:/app/data --name uptime-kuma louislam/uptime-kuma:2
```

Open `http://<server IP>:3001` and create your admin account. Then add a monitor for every service you want to see. Checking every 60 seconds with 2 retries works well.

Now go to *Status Pages*, create a page with the slug `rack`, add your monitors and save it. You can check that it works like this:

```bash
curl http://<server IP>:3001/api/status-page/heartbeat/rack
```

Keep in mind that a status page is public. Anyone who can reach your Uptime Kuma can see the names and the state of the services on it.

## Step 2: Prepare the SD card

Copy `sd-karte/config.vorlage.json` to the card and rename it to `config.json`. It has to be in the top folder. Then fill in your WiFi and the address of Uptime Kuma:

```json
{
  "wlan": {
    "name": "MyWiFi",
    "passwort": "my password"
  },
  "kuma": {
    "adresse": "http://192.168.1.20:3001",
    "statusseite": "rack",
    "abfrage_sekunden": 30
  },
  "anzeige": {
    "helligkeit": 80,
    "nacht_helligkeit": 10,
    "nacht_von": "22:30",
    "nacht_bis": "07:00",
    "kopfstehend": false
  }
}
```

| Key | What it does |
| --- | --- |
| `wlan.name`, `wlan.passwort` | Name and password of your WiFi |
| `kuma.adresse` | Address of Uptime Kuma, starting with `http://` or `https://` |
| `kuma.statusseite` | Slug of your status page |
| `kuma.abfrage_sekunden` | How often the display asks for new data, from 10 to 600 seconds |
| `anzeige.helligkeit` | Brightness in percent |
| `anzeige.nacht_helligkeit` | Brightness at night in percent, 0 turns the light off |
| `anzeige.nacht_von`, `anzeige.nacht_bis` | When the night starts and ends. If a service is down, the display stays bright |
| `anzeige.kopfstehend` | Set this to `true` if the picture is upside down |

Put the card into the display. It copies the settings to its own memory when it starts, so you can take the card out afterwards. To change something later, edit the file, put the card back in and press RESET.

**About your WiFi password:** it is stored as plain text on the card and in the memory of the display. I recommend a separate WiFi network for devices like this. You can also delete the file from the card after the first start. Git ignores `config.json`, so you won't upload it by accident.

## Step 3: Build and flash the firmware

### Using arduino-cli on macOS or Linux

Install the ESP32 core and the two libraries. You only have to do this once:

```bash
arduino-cli config init --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli core update-index
arduino-cli core install esp32:esp32@3.3.13
arduino-cli lib install lvgl@9.6.1 ArduinoJson@7.4.3
```

If the first line complains that a config file already exists, use this one instead:

```bash
arduino-cli config add board_manager.additional_urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
```

Connect the display with the USB cable and run:

```bash
./bauen.sh flash
```

The script finds the display on its own. If you have more than one board connected, add the port, for example `./bauen.sh flash /dev/ttyACM0`. If you leave out `flash`, it only builds the firmware and saves it as `firmware/rack-monitor.bin`.

### Using the Arduino IDE, also on Windows

1. Open the preferences and add this URL for additional boards: `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. Install **esp32 by Espressif 3.3.13** in the boards manager. Then install **lvgl 9.6.1** and **ArduinoJson 7.4.3** in the library manager.
3. Copy `rack-monitor/lv_conf.h` into your `Arduino/libraries` folder. It belongs next to the `lvgl` folder, not inside it.
4. Open `rack-monitor/rack-monitor.ino`, choose the board **ESP32S3 Dev Module** and set these options in the *Tools* menu:

   | Option | Value |
   | --- | --- |
   | USB CDC On Boot | Enabled |
   | Flash Size | 16MB (128Mb) |
   | Partition Scheme | 16M Flash (3MB APP/9.9MB FATFS) |
   | PSRAM | OPI PSRAM |

5. Choose the port and click upload.

### If your computer doesn't find the display

Hold down BOOT, press RESET once, let go of BOOT and try again. When flashing is done, press RESET one more time.

After about ten seconds you should see your services.

The first build takes a few minutes and prints a lot of deprecation warnings from LVGL. You can ignore them.

## What the display tells you

The color of the header shows how things are going:

| Header | Meaning |
| --- | --- |
| Green, "Alle 6 Dienste laufen" | All 6 services are up |
| Red, "1 von 6 gestört" | 1 of 6 services is down. It moves to the first tile and shows since when |
| Red, "Kuma nicht erreichbar" | The display can't reach Uptime Kuma. The tiles turn gray because the data is old |
| Red, "Kein WLAN" | No WiFi |
| Yellow | A check failed and Uptime Kuma is trying again |
| Blue | A service is in maintenance |
| Gray | There is no data yet for at least one service |

Every tile shows the response time, the uptime of the last 24 hours and the latest checks, with the newest one on the right. If you have more than eight services, the display switches pages every 10 seconds. Tap the header to switch right away.

Tap a tile to open the history of that service. Failed checks are red, and you can tap a bar to see the time and response time of that check. To go back, tap the header, where it says "Zurück". The display also goes back on its own after a minute, or as soon as another service goes down.

The history covers the last 100 checks, because that is what the status page provides. With one check per minute that is a bit more than an hour and a half. You can find older data in Uptime Kuma itself.

## HTTP or HTTPS

If you can, use `https://`. The display checks the certificate and trusts the root certificates of Let's Encrypt, which you can find in `rack-monitor/root_cas.h`. If yours comes from somewhere else, add its root certificate to that file.

You can also use `http://` in your own network, but then nothing is encrypted. I run mine with HTTPS and haven't tried HTTP on the real device yet, so let me know if you run into problems.

Please don't put Uptime Kuma on the internet without protection. The display only needs to reach it in your home network.

## Make it your own

* **Time zone:** it is set to Germany. Look for `configTzTime` in `rack-monitor/netz.cpp`.
* **Language:** most texts are in `rack-monitor/ui.cpp`. Error messages are also in `netz.cpp`, `config.cpp` and `rack-monitor.ino`.
* **Design:** you can work on the interface without the display. `./vorschau/vorschau.sh` builds it for your computer, runs a few tests and saves screenshots in `vorschau/bilder`. To see your own data, run `./vorschau/vorschau.sh live https://uptime.example.com rack`. You need `clang` and Python 3, and so far I have only used it on a Mac.

Here is where you find things:

| Path | What's inside |
| --- | --- |
| `rack-monitor/rack-monitor.ino` | Startup and main loop |
| `rack-monitor/display.cpp` | Driver for the screen, touch and backlight |
| `rack-monitor/netz.cpp` | WiFi, clock and requests to Uptime Kuma |
| `rack-monitor/kuma.cpp` | Reads the answers from Uptime Kuma |
| `rack-monitor/ui.cpp` | The interface, made with LVGL |
| `rack-monitor/config.cpp` | Reads the settings |
| `rack-monitor/lv_speicher.c` | Moves the LVGL memory to PSRAM so there is enough left for WiFi and TLS |
| `sd-karte/config.vorlage.json` | Template for the SD card |
| `vorschau/` | Tests and screenshots on your computer |

## When something doesn't work

| The display says | What to do |
| --- | --- |
| "Einrichtung nötig" | `config.json` is missing or incomplete. The line below tells you what is wrong |
| "Kein WLAN" | Check the WiFi name and password, and make sure the network offers 2.4 GHz |
| "Statusseite "rack" fehlt (404)" | The slug in `config.json` doesn't match your status page |
| "Zugriff verweigert (403)" | A proxy or firewall in front of Uptime Kuma blocks the display |
| "... im DNS nicht gefunden" | This network can't resolve the name. Check the address or use the IP |
| "Zertifikat von ... ungültig" | The certificate isn't trusted, see [HTTP or HTTPS](#http-or-https) |
| "... antwortet nicht" | No answer. Check the address and port, and whether you can open it from the same WiFi |
| "WLAN schwach" | The WiFi signal is too weak. This happens easily inside a metal rack, so try moving the display or your access point |

You can also read the log over USB. Replace the port with yours:

```bash
arduino-cli monitor -p /dev/ttyACM0 -c baudrate=115200
```

At startup it tells you whether the screen and touch work and why the board last restarted. The most common codes are 1 for power on, 4 for a crash, 9 for low voltage and 11 for a reset over USB. After that you see the signal strength and free memory for every request and the position of every tap.

You can type these letters into the monitor:

| Input | What happens |
| --- | --- |
| `d` and `n` | Start and stop a stress test with one request per second |
| `r` and `s` | Start and stop logging the raw touch data |
| `t120,94` | Simulates a tap at this position |

## Credits and licenses

* The startup sequence for the screen in `rack-monitor/st77922_init.h` is copied from the [Freenove repository](https://github.com/Freenove/Freenove_ESP32_S3_Display). It is licensed under [CC BY-NC-SA 3.0](https://creativecommons.org/licenses/by-nc-sa/3.0/), so you can't use it commercially.
* The font is Montserrat, Copyright 2011 The Montserrat Project Authors, licensed under the [SIL Open Font License 1.1](lizenzen/Montserrat-OFL.txt).
* The interface uses [LVGL](https://lvgl.io) and [ArduinoJson](https://arduinojson.org), both under the MIT license. They are downloaded when you install the libraries and are not part of this repository.

This is a hobby project and has nothing to do with the makers of Uptime Kuma or Freenove.
