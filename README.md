# HomeCenter — ESP32 E-Ink Dashboard

A compact e-ink dashboard running on an **ESP32-C3** with a **2.9" 128×296 e-ink display**, showing real-time tram departures, weather data, and plant status for Statenkwartier, Den Haag.

## Features

### 🚊 Tram 17 Departures
- Real-time departures scraped from [drgl.nl](https://drgl.nl/stop/NL:S:32000903)
- Shows next departure in large font + 3 upcoming departures
- 1-minute walking offset automatically subtracted
- Skips departures with 0 minutes remaining
- Auto-refreshes every 30 seconds (recalculates from stored times)
- Full API re-fetch every 5 minutes

### ☀️ Weather
- Current temperature, condition, and wind speed from OpenWeatherMap
- Daily high/low from 5-day/3-hour forecast API
- Rain prediction with intensity (light/moderate/heavy) up to 48h ahead
- Dynamic weather icons (sunny, cloudy, rainy, thunderstorm, snow, fog)
- Location: Statenkwartier, Den Haag (52.075°N, 4.305°E)

### 🌱 Plantas
- Placeholder section for future plant sensor integration
- Currently shows "All happy!" status

### 🕐 Clock
- NTP-synced time displayed at the bottom
- CET/CEST timezone with automatic DST switching

## Hardware

| Component | Specification |
|-----------|--------------|
| MCU | ESP32-C3 (RISC-V, 160MHz) |
| Display | 2.9" E-Ink 128×296 (SSD1680 / DEPG0290BNS75A) |
| Interface | SPI |

### Wiring

| Display Pin | ESP32-C3 GPIO |
|------------|--------------|
| GND | GND |
| VCC | 3.3V |
| SCL (SCK) | GPIO 6 |
| SDA (MOSI) | GPIO 7 |
| RES | GPIO 2 |
| DC | GPIO 4 |
| CS | GPIO 10 |
| BUSY | GPIO 3 |

## Software

- **Framework**: Arduino (via PlatformIO)
- **Display driver**: GxEPD2 (partial refresh support)
- **Fonts**: Custom Helvetica bitmap fonts (7pt body, 9pt bold titles, 14pt bold numbers)
- **Icons**: 18×18 1-bit bitmaps converted from Material Design SVGs

### Refresh Strategy (Reduces Ghosting)
- **30-second cycle**: Targeted partial refresh — only redraws tram numbers + clock regions
- **5-minute cycle**: Full-screen partial refresh (all data re-fetched)
- **Every 20 partials**: Full flashing refresh to clear accumulated ghosting

## Setup

1. **Clone this repository**
   ```bash
   git clone https://github.com/Somat-1/HomeCenter.git
   cd HomeCenter
   ```

2. **Open in PlatformIO** (VS Code)

3. **Configure credentials**
   ```bash
   cp src/credentials.example.h src/credentials.h
   ```
   Edit `src/credentials.h` with your:
   - WiFi SSID and password
   - [OpenWeatherMap API key](https://openweathermap.org/api) (free tier works)

4. **Build and upload**
   ```bash
   pio run --target upload
   ```

5. **Monitor serial output** (optional)
   ```bash
   pio run --target monitor
   ```

## Dependencies

Automatically managed by PlatformIO:

- [GxEPD2](https://github.com/ZinggJM/GxEPD2) ^1.6.0 — E-ink display driver
- [Adafruit GFX Library](https://github.com/adafruit/Adafruit-GFX-Library) ^1.11.0 — Graphics primitives
- [ArduinoJson](https://github.com/bblanchon/ArduinoJson) ^7.0.0 — JSON parsing

## Project Structure

```
├── platformio.ini          # Build configuration (ESP32-C3)
├── src/
│   ├── main.cpp           # Main application
│   ├── icons.h            # Weather/tram/plant icons (18×18 bitmaps)
│   ├── Helvetica*.h       # Custom bitmap fonts
│   ├── credentials.h      # WiFi + API keys (gitignored)
│   └── credentials.example.h  # Template for credentials
├── tools/
│   └── convert_icons.py   # SVG → bitmap converter
└── README.md
```

## Customization

### Change Tram Stop
Edit the tram URL in `src/main.cpp`:
```cpp
const char* DRGL_URL = "https://drgl.nl/stop/YOUR_STOP_ID";
```

### Change Location for Weather
Edit coordinates in `src/main.cpp`:
```cpp
const float LAT = 52.075;  // Your latitude
const float LON = 4.305;   // Your longitude
```

### Adjust Refresh Intervals
```cpp
const unsigned long FETCH_INTERVAL_MS = 5UL * 60UL * 1000UL;  // API fetch (5 min)
const unsigned long REFRESH_INTERVAL_MS = 30UL * 1000UL;      // Screen update (30 sec)
const int FULL_REFRESH_EVERY = 20;  // Full refresh every N partials
```

## License

MIT

## Credits

- Icons from [Material Design Icons](https://materialdesignicons.com/)
- Fonts: Helvetica (converted with Adafruit GFX `fontconvert` tool)
- Display driver: [GxEPD2](https://github.com/ZinggJM/GxEPD2) by Jean-Marc Zingg
