"""
Fetch weather data from OpenWeatherMap API for Statenkwartier, The Hague.
This script is used for local testing before deploying to ESP32.

Coordinates: Lat 52.075, Lon 4.305
API: OpenWeatherMap Current Weather
"""

import json
import sys
from datetime import datetime

try:
    import requests
except ImportError:
    print("Installing requests...")
    import subprocess
    subprocess.check_call([sys.executable, "-m", "pip", "install", "requests"])
    import requests

# ── Configuration ────────────────────────────────────────────────────────────
API_KEY = "7868070b095275309709e6922f7ecf7a"
LAT = 52.075
LON = 4.305
UNITS = "metric"  # Celsius
API_URL = (
    f"https://api.openweathermap.org/data/2.5/weather"
    f"?lat={LAT}&lon={LON}&units={UNITS}&appid={API_KEY}"
)

# ── Condition → Icon mapping ─────────────────────────────────────────────────
CONDITION_ICONS = {
    "Clear":        "☀️",
    "Clouds":       "☁️",
    "Rain":         "🌧️",
    "Drizzle":      "🌧️",
    "Thunderstorm": "🌩️",
    "Snow":         "❄️",
    "Mist":         "🌫️",
    "Fog":          "🌫️",
    "Haze":         "🌫️",
    "Smoke":        "🌫️",
    "Dust":         "🌫️",
    "Sand":         "🌫️",
    "Ash":          "🌫️",
    "Squall":       "💨",
    "Tornado":      "🌪️",
}

# ── ANSI colors ──────────────────────────────────────────────────────────────
class C:
    RESET   = "\033[0m"
    BOLD    = "\033[1m"
    DIM     = "\033[2m"
    CYAN    = "\033[36m"
    YELLOW  = "\033[33m"
    BLUE    = "\033[34m"
    GREEN   = "\033[32m"
    RED     = "\033[31m"
    MAGENTA = "\033[35m"
    WHITE   = "\033[97m"
    GRAY    = "\033[90m"


def wind_direction(deg: float) -> str:
    """Convert wind degrees to compass direction."""
    dirs = ["N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
            "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"]
    idx = round(deg / 22.5) % 16
    return dirs[idx]


def wind_label(speed: float) -> str:
    """Return a Beaufort-scale-inspired label for the wind speed."""
    if speed < 0.5:
        return "Calm"
    elif speed < 3.4:
        return "Light"
    elif speed < 8.0:
        return "Moderate"
    elif speed < 13.9:
        return "Strong"
    else:
        return "Very strong"


def temp_bar(temp: float, low: float, high: float, width: int = 20) -> str:
    """Draw a tiny ASCII bar showing where current temp sits between low & high."""
    if high == low:
        pos = width // 2
    else:
        pos = int((temp - low) / (high - low) * (width - 1))
    pos = max(0, min(pos, width - 1))
    bar = f"{C.BLUE}{'─' * pos}{C.YELLOW}●{C.RED}{'─' * (width - 1 - pos)}{C.RESET}"
    return bar


def fetch_weather() -> dict:
    """Fetch current weather data from OpenWeatherMap."""
    response = requests.get(API_URL, timeout=10)
    response.raise_for_status()
    return response.json()


def parse_weather(data: dict) -> dict:
    """Extract the fields we care about from the API response."""
    condition = data["weather"][0]["main"]
    description = data["weather"][0]["description"]
    temp = data["main"]["temp"]
    temp_min = data["main"]["temp_min"]
    temp_max = data["main"]["temp_max"]
    feels_like = data["main"]["feels_like"]
    wind_speed = data["wind"]["speed"]
    wind_deg = data["wind"].get("deg", 0)
    wind_gust = data["wind"].get("gust", None)
    humidity = data["main"]["humidity"]
    pressure = data["main"]["pressure"]
    visibility = data.get("visibility", 0)  # in meters
    clouds = data["clouds"]["all"]
    sunrise = datetime.fromtimestamp(data["sys"]["sunrise"])
    sunset = datetime.fromtimestamp(data["sys"]["sunset"])
    icon = CONDITION_ICONS.get(condition, "❓")

    return {
        "condition": condition,
        "description": description.capitalize(),
        "icon": icon,
        "temp": temp,
        "feels_like": feels_like,
        "temp_min": temp_min,
        "temp_max": temp_max,
        "wind_speed": wind_speed,
        "wind_deg": wind_deg,
        "wind_gust": wind_gust,
        "wind_dir": wind_direction(wind_deg),
        "wind_label": wind_label(wind_speed),
        "humidity": humidity,
        "pressure": pressure,
        "visibility": visibility / 1000,  # km
        "clouds": clouds,
        "sunrise": sunrise,
        "sunset": sunset,
    }


def display_weather(w: dict) -> None:
    """Pretty-print weather data in a beautiful terminal format."""
    now = datetime.now()
    date_str = now.strftime("%A, %B %d %Y")
    time_str = now.strftime("%H:%M")
    W = 52  # inner width

    def line(content=""):
        if content:
            print(f"  {C.GRAY}│{C.RESET}  {content}")
        else:
            print(f"  {C.GRAY}│{C.RESET}")

    def sep():
        print(f"  {C.GRAY}├{'─' * (W + 2)}┤{C.RESET}")

    def top():
        print(f"  {C.GRAY}╭{'─' * (W + 2)}╮{C.RESET}")

    def bottom():
        print(f"  {C.GRAY}╰{'─' * (W + 2)}╯{C.RESET}")

    print()
    top()

    # ── Header ──
    title = "STATENKWARTIER · DEN HAAG"
    pad = W - len(title) - 2
    line(f"{C.BOLD}{C.WHITE}{title}{C.RESET}{' ' * pad}")
    line(f"{C.DIM}{date_str}  ·  {time_str}{C.RESET}")
    sep()

    # ── Main weather ──
    icon = w["icon"]
    desc = w["description"]
    temp_str = f"{w['temp']:.1f}°C"
    feels_str = f"feels like {w['feels_like']:.1f}°C"

    line(f"  {icon}  {C.BOLD}{C.WHITE}{desc}{C.RESET}")
    line()
    line(f"       {C.BOLD}{C.YELLOW}{temp_str:>8}{C.RESET}     {C.DIM}{feels_str}{C.RESET}")
    line()

    # ── Temp bar ──
    bar = temp_bar(w["temp"], w["temp_min"], w["temp_max"])
    line(f"       {C.BLUE}{w['temp_min']:.1f}°{C.RESET}  {bar}  {C.RED}{w['temp_max']:.1f}°{C.RESET}")
    line(f"       {C.DIM}low{C.RESET}                          {C.DIM}high{C.RESET}")
    sep()

    # ── Details grid ──
    col1_items = [
        ("💨 Wind",       f"{w['wind_speed']:.1f} m/s {w['wind_dir']} · {w['wind_label']}"),
        ("💧 Humidity",   f"{w['humidity']}%"),
        ("🌡  Pressure",  f"{w['pressure']} hPa"),
    ]
    col2_items = [
        ("👁  Visibility", f"{w['visibility']:.1f} km"),
        ("☁️  Clouds",     f"{w['clouds']}%"),
    ]
    if w["wind_gust"] is not None:
        col2_items.append(("💨 Gusts", f"{w['wind_gust']:.1f} m/s"))

    for i in range(max(len(col1_items), len(col2_items))):
        left = ""
        right = ""
        if i < len(col1_items):
            label, val = col1_items[i]
            left = f"{C.CYAN}{label:<14}{C.RESET} {val}"
        if i < len(col2_items):
            label, val = col2_items[i]
            right = f"{C.CYAN}{label:<14}{C.RESET} {val}"

        # We just print them in two rough columns
        # Strip ANSI for length calc
        import re
        def visible_len(s):
            return len(re.sub(r'\033\[[0-9;]*m', '', s))

        left_pad = 26 - visible_len(left) if left else 26
        if left_pad < 1:
            left_pad = 1
        line(f"  {left}{' ' * left_pad}{right}")

    sep()

    # ── Sunrise / Sunset ──
    sunrise_str = w["sunrise"].strftime("%H:%M")
    sunset_str = w["sunset"].strftime("%H:%M")
    daylight = w["sunset"] - w["sunrise"]
    hours, remainder = divmod(int(daylight.total_seconds()), 3600)
    minutes = remainder // 60

    line(f"  {C.YELLOW}🌅 {sunrise_str}{C.RESET}                    {C.MAGENTA}🌇 {sunset_str}{C.RESET}")
    line(f"  {C.DIM}Daylight: {hours}h {minutes}m{C.RESET}")

    bottom()
    print()


def display_raw_json(data: dict) -> None:
    """Optionally dump the raw JSON for debugging."""
    print(f"\n  {C.DIM}── Raw API Response ──{C.RESET}")
    print(json.dumps(data, indent=2))


def main():
    try:
        print(f"\n  {C.DIM}Fetching weather data...{C.RESET}", end="", flush=True)
        data = fetch_weather()
        print(f"\r  {C.GREEN}✓ Weather data received{C.RESET}   ")

        weather = parse_weather(data)
        display_weather(weather)

        # Uncomment the next line to see the full API response
        # display_raw_json(data)

    except requests.exceptions.HTTPError as e:
        print(f"\n  {C.RED}✗ Weather HTTP Error: {e}{C.RESET}")
        print(f"    {C.DIM}{e.response.text}{C.RESET}")
        if e.response.status_code == 401:
            print(f"\n  {C.YELLOW}💡 Hint: API keys can take up to 2h to activate.{C.RESET}")
    except requests.exceptions.ConnectionError:
        print(f"\n  {C.RED}✗ Connection error — check your internet.{C.RESET}")
    except KeyError as e:
        print(f"\n  {C.RED}✗ Unexpected response — missing key: {e}{C.RESET}")

    # ── Tram departures ──────────────────────────────────────────────────
    try:
        from fetch_tram import fetch_departures, display_departures
        print(f"\n  {C.DIM}Fetching tram departures...{C.RESET}", end="", flush=True)
        departures = fetch_departures()
        print(f"\r  {C.GREEN}✓ Tram departures received{C.RESET}   ")
        display_departures(departures)
    except Exception as e:
        print(f"\n  {C.RED}✗ Tram fetch error: {e}{C.RESET}")


if __name__ == "__main__":
    main()
