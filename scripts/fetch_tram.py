"""
Scrape Tram 17 departure times (→ Wateringen) from drgl.nl
for the Statenkwartier stop in Den Haag.

Source: https://drgl.nl/stop/NL:S:32000903
"""

import sys
from datetime import datetime

try:
    import requests
except ImportError:
    import subprocess
    subprocess.check_call([sys.executable, "-m", "pip", "install", "requests"])
    import requests

try:
    from bs4 import BeautifulSoup
except ImportError:
    import subprocess
    subprocess.check_call([sys.executable, "-m", "pip", "install", "beautifulsoup4"])
    from bs4 import BeautifulSoup


# ── Configuration ────────────────────────────────────────────────────────────
DRGL_URL = "https://drgl.nl/stop/NL:S:32000903"
MAX_DEPARTURES = 5  # how many upcoming departures to show


# ── ANSI colors (reuse same style as weather) ────────────────────────────────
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


def fetch_departures(url: str = DRGL_URL, max_deps: int = MAX_DEPARTURES) -> list[dict]:
    """
    Scrape the drgl.nl stop page and return a list of departure dicts.
    Each dict has: line, destination, time, delayed (bool)
    """
    response = requests.get(url, timeout=10)
    response.raise_for_status()

    soup = BeautifulSoup(response.text, "html.parser")
    departures = []

    for item in soup.select(".list-group-item"):
        time_div = item.select_one(".ott-departure-time")
        line_div = item.select_one(".ott-linecode")
        dest_div = item.select_one(".ott-destination")

        if not (time_div and line_div and dest_div):
            continue

        dep_time = time_div.get_text(strip=True)
        line = line_div.get_text(strip=True)
        destination = dest_div.get_text(strip=True)

        # Check if this departure is delayed
        classes = " ".join(time_div.get("class", []))
        delayed = "ott-departure-delayed" in classes

        departures.append({
            "line": line,
            "destination": destination,
            "time": dep_time,
            "delayed": delayed,
        })

        if len(departures) >= max_deps:
            break

    return departures


def display_departures(departures: list[dict]) -> None:
    """Pretty-print tram departures in a terminal box matching the weather style."""
    W = 52  # inner width — same as weather display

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
    line(f"{C.BOLD}{C.WHITE}🚊 TRAM 17 → Wateringen{C.RESET}")
    line(f"{C.DIM}Halte Statenkwartier (Statenlaan){C.RESET}")
    sep()

    if not departures:
        line(f"  {C.DIM}No upcoming departures found.{C.RESET}")
    else:
        line(f"  {C.DIM}{'Time':<10}{'Line':<8}{'Destination':<20}{'Status'}{C.RESET}")
        line()
        for dep in departures:
            time_str = dep["time"]
            line_str = dep["line"]
            dest_str = dep["destination"]

            if dep["delayed"]:
                status = f"{C.RED}delayed{C.RESET}"
                time_colored = f"{C.RED}{time_str}{C.RESET}"
            else:
                status = f"{C.GREEN}on time{C.RESET}"
                time_colored = f"{C.GREEN}{time_str}{C.RESET}"

            line(f"  {time_colored:<19}{C.CYAN}{line_str:<8}{C.RESET}{dest_str:<20}{status}")

    line()
    now = datetime.now().strftime("%H:%M")
    line(f"  {C.DIM}Updated at {now}{C.RESET}")
    bottom()
    print()


def main():
    try:
        print(f"\n  {C.DIM}Fetching tram departures...{C.RESET}", end="", flush=True)
        departures = fetch_departures()
        print(f"\r  {C.GREEN}✓ Tram departures received{C.RESET}   ")
        display_departures(departures)
        return departures

    except requests.exceptions.HTTPError as e:
        print(f"\n  {C.RED}✗ HTTP Error: {e}{C.RESET}")
        sys.exit(1)
    except requests.exceptions.ConnectionError:
        print(f"\n  {C.RED}✗ Connection error — check your internet.{C.RESET}")
        sys.exit(1)
    except Exception as e:
        print(f"\n  {C.RED}✗ Error: {e}{C.RESET}")
        sys.exit(1)


if __name__ == "__main__":
    main()
