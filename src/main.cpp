//
// ESP32 E-Ink Dashboard: Tram 17 + Weather + Plantas
// Fetches tram departures from drgl.nl and weather from OpenWeatherMap
// Renders on a 2.9" e-ink display (128×296)
// Coordinates: Statenkwartier, Den Haag (52.075, 4.305)
//

#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <time.h>

// ── GxEPD2 E-Ink Display ───────────────────────────────────────────────────
#define ENABLE_GxEPD2_GFX 0
#include <GxEPD2_BW.h>

// ── Icon Bitmaps (18x18, converted from SVG) ───────────────────────────────
#include "icons.h"

// ── Fonts ────────────────────────────────────────────────────────────────────
#include "04B_30_10pt7b.h"          // titles (04B_30 10pt)
#include "04B_30_7pt7b.h"           // clock (04B_30 7pt, ~30% smaller)
#include "RobotoMono6pt7b.h"        // body text (RobotoMono Regular 6pt)
#include "RobotoMonoBold10pt7b.h"   // unused (kept for compatibility)
#include "RobotoMonoBold12pt7b.h"   // big numbers (bold 12pt)

// ── Credentials (WiFi + API keys) ───────────────────────────────────────────
#include "credentials.h"

// Pin definitions for e-ink display
#define EPD_CS    10
#define EPD_DC     4
#define EPD_RST    2
#define EPD_BUSY   3
#define EPD_SCL    6  // SPI SCK
#define EPD_SDA    7  // SPI MOSI

// 2.9" 128x296 e-ink display (DEPG0290BNS75A / SSD1680 based)
GxEPD2_BW<GxEPD2_290_T94_V2, GxEPD2_290_T94_V2::HEIGHT>
    display(GxEPD2_290_T94_V2(EPD_CS, EPD_DC, EPD_RST, EPD_BUSY));

// Display dimensions (portrait: 128 wide x 296 tall)
#define DISPLAY_W  128
#define DISPLAY_H  296

// ── OpenWeatherMap Configuration ────────────────────────────────────────────
const float LAT = 52.075;
const float LON = 4.305;
const char* UNITS = "metric";

// ── Tram Configuration ─────────────────────────────────────────────────────
const char* DRGL_URL = "https://drgl.nl/stop/NL:S:32000903";
const int   MAX_TRAM_DEPARTURES = 4;
const int   WALKING_OFFSET_MIN = 1;  // subtract 1 min for walking time

// ── NTP Configuration ───────────────────────────────────────────────────────
const char* NTP_SERVER = "pool.ntp.org";
// Use POSIX TZ string for CET/CEST (fixes localtime on ESP32-C3)
const char* TIMEZONE = "CET-1CEST,M3.5.0,M10.5.0/3";

// ── Timing ──────────────────────────────────────────────────────────────────
const unsigned long FETCH_INTERVAL_MS    = 5UL * 60UL * 1000UL;  // 5 min: re-fetch data
const unsigned long REFRESH_INTERVAL_MS  = 30UL * 1000UL;         // 30 sec: redraw screen
const int FULL_REFRESH_EVERY = 20;  // do a full (flashing) refresh every N partial refreshes
unsigned long lastFetchTime = 0;
unsigned long lastRefreshTime = 0;
int partialRefreshCount = 0;        // counts partial refreshes since last full refresh

// ── Data Structs ────────────────────────────────────────────────────────────
struct WeatherData {
    String condition;
    String description;
    int    weatherId;     // OWM weather condition ID for icon selection
    float  temp;
    float  dailyMin;      // daily forecast min
    float  dailyMax;      // daily forecast max
    float  windSpeed;
    int    humidity;
    String rainForecast;  // e.g. "Rain in 2h" or "No rain 12h"
    bool   valid = false;
};

struct TramDeparture {
    String time;        // "HH:MM"
    int    minutesAway; // minutes until departure (with walking offset)
    bool   delayed;
};

struct TramData {
    TramDeparture departures[4];
    int count = 0;
    bool valid = false;
};

WeatherData currentWeather;
TramData    currentTram;

// ── Tracked layout values ───────────────────────────────────────────────────
int clockTopY   = 0;   // Y where clock section starts (divider line)

// ── WiFi Connection ─────────────────────────────────────────────────────────
void connectWiFi() {
    Serial.print("Connecting to WiFi");
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    int attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 30) {
        delay(500);
        Serial.print(".");
        attempts++;
    }
    if (WiFi.status() == WL_CONNECTED) {
        Serial.println(" Connected!");
        Serial.print("  IP: ");
        Serial.println(WiFi.localIP());
    } else {
        Serial.println(" FAILED!");
    }
}

bool ensureWiFi() {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi not connected, reconnecting...");
        connectWiFi();
    }
    return WiFi.status() == WL_CONNECTED;
}

// ── Get current time ────────────────────────────────────────────────────────
bool getCurrentTime(int* hour, int* minute) {
    struct tm timeinfo;
    if (!getLocalTime(&timeinfo, 1000)) {
        return false;
    }
    *hour = timeinfo.tm_hour;
    *minute = timeinfo.tm_min;
    return true;
}

bool getCurrentTimeFull(int* hour, int* minute, int* second) {
    struct tm timeinfo;
    if (!getLocalTime(&timeinfo, 1000)) {
        return false;
    }
    *hour = timeinfo.tm_hour;
    *minute = timeinfo.tm_min;
    *second = timeinfo.tm_sec;
    return true;
}

// ── Compute minutes between now and a departure time string "HH:MM" ────────
int minutesUntil(const String& depTime) {
    int depH = depTime.substring(0, 2).toInt();
    int depM = depTime.substring(3, 5).toInt();

    int nowH, nowM;
    if (!getCurrentTime(&nowH, &nowM)) return -1;

    int diff = (depH * 60 + depM) - (nowH * 60 + nowM);
    // Handle midnight wrap: only wrap if diff is very negative
    // A tram shouldn't be more than ~2 hours away, so if diff < -60
    // it's likely a past departure we should skip (or a midnight wrap)
    if (diff < -60) diff += 24 * 60;
    return diff;
}

// ── Recalculate tram minutes from stored times (no re-fetch) ────────────────
void recalcTramMinutes() {
    for (int i = 0; i < currentTram.count; i++) {
        int raw = minutesUntil(currentTram.departures[i].time);
        currentTram.departures[i].minutesAway = max(0, raw - WALKING_OFFSET_MIN);
    }
}

// ── Fetch Weather (current + forecast for daily temps & rain) ───────────────
bool fetchWeather(WeatherData& w) {
    if (!ensureWiFi()) return false;

    // 1) Current weather
    String url = "http://api.openweathermap.org/data/2.5/weather"
                 "?lat=" + String(LAT, 3) +
                 "&lon=" + String(LON, 3) +
                 "&units=" + String(UNITS) +
                 "&appid=" + String(OWM_API_KEY);

    Serial.println("Fetching current weather...");
    HTTPClient http;
    http.begin(url);
    int httpCode = http.GET();

    if (httpCode != 200) {
        Serial.printf("  HTTP Error: %d\n", httpCode);
        http.end();
        return false;
    }

    String payload = http.getString();
    http.end();

    JsonDocument doc;
    if (deserializeJson(doc, payload)) {
        Serial.println("  JSON parse error");
        return false;
    }

    w.condition   = doc["weather"][0]["main"].as<String>();
    w.description = doc["weather"][0]["description"].as<String>();
    w.weatherId   = doc["weather"][0]["id"].as<int>();
    w.temp        = doc["main"]["temp"].as<float>();
    w.windSpeed   = doc["wind"]["speed"].as<float>();
    w.humidity    = doc["main"]["humidity"].as<int>();
    w.valid       = true;

    Serial.printf("  Current: %s (id=%d) %.1f°C\n", w.description.c_str(), w.weatherId, w.temp);

    // 2) OneCall API 3.0 for daily forecast (includes daily high/low and rain)
    String forecastUrl = "http://api.openweathermap.org/data/3.0/onecall"
                         "?lat=" + String(LAT, 3) +
                         "&lon=" + String(LON, 3) +
                         "&units=" + String(UNITS) +
                         "&exclude=minutely,alerts" +
                         "&appid=" + String(OWM_API_KEY);

    Serial.println("Fetching forecast...");
    HTTPClient http2;
    http2.begin(forecastUrl);
    int forecastCode = http2.GET();

    if (forecastCode == 200) {
        String forecastPayload = http2.getString();
        http2.end();

        JsonDocument fdoc;
        if (!deserializeJson(fdoc, forecastPayload)) {
            // Get today's daily forecast (index 0)
            JsonObject today = fdoc["daily"][0];
            w.dailyMin = today["temp"]["min"].as<float>();
            w.dailyMax = today["temp"]["max"].as<float>();

            // Rain prediction from hourly forecast
            JsonArray hourly = fdoc["hourly"].as<JsonArray>();
            bool foundRain = false;
            int rainInHours = -1;
            float rainAmount = 0.0;

            // Check if it's currently raining
            if (w.weatherId >= 200 && w.weatherId < 600) {
                w.rainForecast = "Raining now";
            } else {
                // Check next 48 hours for rain
                int hourIdx = 0;
                for (JsonObject hour : hourly) {
                    if (hourIdx >= 48) break;  // only check 48 hours ahead
                    
                    float pop = hour["pop"].as<float>();  // probability of precipitation
                    float rain1h = 0.0;
                    if (hour.containsKey("rain") && hour["rain"].containsKey("1h")) {
                        rain1h = hour["rain"]["1h"].as<float>();
                    }

                    // Rain if actual precipitation > 0 or probability >= 30%
                    if (rain1h > 0.0 || pop >= 0.3) {
                        foundRain = true;
                        rainInHours = hourIdx + 1;
                        rainAmount = rain1h;
                        break;
                    }
                    hourIdx++;
                }

                if (foundRain) {
                    String intensity;
                    if (rainAmount > 7.5)      intensity = "heavy-rain";
                    else if (rainAmount > 2.5) intensity = "mod-rain";
                    else                       intensity = "light-rain";
                    w.rainForecast = intensity + " ~" + String(rainInHours) + "h";
                } else {
                    w.rainForecast = "No rain 48h";
                }
            }

            Serial.printf("  Daily: %.0f-%.0f°C | %s\n",
                w.dailyMin, w.dailyMax, w.rainForecast.c_str());
        } else {
            Serial.println("  Forecast JSON parse error");
            w.dailyMin = w.temp;
            w.dailyMax = w.temp;
            w.rainForecast = "";
        }
    } else {
        Serial.printf("  Forecast HTTP Error: %d\n", forecastCode);
        http2.end();
        w.dailyMin = w.temp;
        w.dailyMax = w.temp;
        w.rainForecast = "";
    }

    return true;
}

// ── Fetch Tram Departures (HTML scraping on ESP32) ──────────────────────────
bool fetchTram(TramData& t) {
    if (!ensureWiFi()) return false;

    Serial.println("Fetching tram departures...");
    HTTPClient http;
    http.begin(DRGL_URL);
    http.addHeader("User-Agent", "ESP32-EinkDisplay/1.0");
    int httpCode = http.GET();

    if (httpCode != 200) {
        Serial.printf("  HTTP Error: %d\n", httpCode);
        http.end();
        return false;
    }

    String html = http.getString();
    http.end();

    // Debug: print current ESP32 time
    int dbgH, dbgM, dbgS;
    if (getCurrentTimeFull(&dbgH, &dbgM, &dbgS)) {
        Serial.printf("  ESP32 local time: %02d:%02d:%02d\n", dbgH, dbgM, dbgS);
    } else {
        Serial.println("  ESP32 time not available!");
    }

    // Parse departure times from HTML
    // Look for: <div class="ott-departure-time ...">HH:MM</div>
    t.count = 0;
    int searchFrom = 0;

    while (t.count < MAX_TRAM_DEPARTURES) {
        int pos = html.indexOf("ott-departure-time", searchFrom);
        if (pos < 0) break;

        int tagStart = html.lastIndexOf('<', pos);
        int tagEnd = html.indexOf('>', pos);
        if (tagStart < 0 || tagEnd < 0) break;

        String tag = html.substring(tagStart, tagEnd + 1);
        bool delayed = tag.indexOf("ott-departure-delayed") >= 0;

        int textStart = tagEnd + 1;
        int textEnd = html.indexOf('<', textStart);
        if (textEnd < 0) break;

        String depTime = html.substring(textStart, textEnd);
        depTime.trim();

        // Extract only the time portion (HH:MM) — ignore any trailing text
        int colonPos = depTime.indexOf(':');
        if (colonPos > 0 && colonPos <= 2) {
            // Take just the digits around the colon
            String hourPart = depTime.substring(0, colonPos);
            String minPart = "";
            for (int i = colonPos + 1; i < depTime.length() && i < colonPos + 3; i++) {
                if (isDigit(depTime.charAt(i))) {
                    minPart += depTime.charAt(i);
                } else {
                    break;
                }
            }

            if (hourPart.length() >= 1 && hourPart.length() <= 2 && minPart.length() == 2) {
                if (hourPart.length() == 1) hourPart = "0" + hourPart;
                depTime = hourPart + ":" + minPart;

                int raw = minutesUntil(depTime);
                // Skip past departures (negative or very small after offset)
                int adjusted = raw - WALKING_OFFSET_MIN;
                if (adjusted < -5) {
                    // This departure is in the past, skip it
                    searchFrom = textEnd;
                    continue;
                }

                t.departures[t.count].time = depTime;
                t.departures[t.count].delayed = delayed;
                t.departures[t.count].minutesAway = max(0, adjusted);
                t.count++;

                Serial.printf("  Tram at %s (raw=%d min, adj=%d min) %s\n",
                    depTime.c_str(), raw, max(0, adjusted),
                    delayed ? "DELAYED" : "on time");
            }
        }

        searchFrom = textEnd;
    }

    t.valid = (t.count > 0);
    Serial.printf("  Found %d departures\n", t.count);
    return t.valid;
}

// ── Map condition to short label ────────────────────────────────────────────
String weatherLabel(const String& condition) {
    if (condition == "Clear")        return "Clear";
    if (condition == "Clouds")       return "Cloudy";
    if (condition == "Rain")         return "Rainy";
    if (condition == "Drizzle")      return "Drizzle";
    if (condition == "Thunderstorm") return "Storm";
    if (condition == "Snow")         return "Snow";
    if (condition == "Mist" || condition == "Fog" || condition == "Haze")
        return "Foggy";
    return condition;
}

// ── Pick weather icon based on OWM weather ID ──────────────────────────────
const unsigned char* getWeatherIcon(int weatherId) {
    if (weatherId >= 200 && weatherId < 300) return icon_thunderstorm;  // Thunderstorm
    if (weatherId >= 300 && weatherId < 400) return icon_rainy;         // Drizzle
    if (weatherId >= 500 && weatherId < 600) return icon_rainy;         // Rain
    if (weatherId >= 600 && weatherId < 700) return icon_snowy;         // Snow
    if (weatherId >= 700 && weatherId < 800) return icon_foggy;         // Atmosphere (fog/mist/haze)
    if (weatherId == 800)                    return icon_sunny;         // Clear sky
    if (weatherId == 801 || weatherId == 802) return icon_partly_cloudy; // Few/scattered clouds
    if (weatherId >= 803)                    return icon_cloud;         // Broken/overcast clouds
    return icon_sunny;  // fallback
}

// ═══════════════════════════════════════════════════════════════════════════
//  E-INK RENDERING (mixed Roboto fonts, partial refresh)
// ═══════════════════════════════════════════════════════════════════════════

// Helper: get pixel width of a string with current font settings
int16_t getTextWidth(const char* text) {
    int16_t x1, y1;
    uint16_t w, h;
    display.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
    return (int16_t)w;
}

// Draw all content onto the display buffer (called inside firstPage/nextPage)
void drawContent() {
    display.fillScreen(GxEPD_BLACK);
    display.setTextColor(GxEPD_WHITE);
    display.setTextSize(1);

    // Clock pinned at bottom (04B_30 7pt)
    const int clockHeight = 18;
    const int clockTop = DISPLAY_H - clockHeight;
    clockTopY = clockTop;

    const int sectionPad = 5;   // padding after divider
    const int preDivider = 3;   // padding before divider

    int y = 10;  // top margin (increased from 4)

    // ── SECTION 1: TRAM 17 ─────────────────────────────────────────
    // Center icon + title across full width
    const char* tramTitle = "Tram17";
    display.setFont(&B30_10pt8b);  // 04B_30 font for titles
    int16_t titleW = getTextWidth(tramTitle);
    int totalWidth = ICON_W + 4 + titleW;  // icon + gap + title
    int startX = (DISPLAY_W - totalWidth) / 2;
    
    display.drawBitmap(startX, y, icon_tram, ICON_W, ICON_H, GxEPD_WHITE);
    display.setCursor(startX + ICON_W + 4, y + 14);
    display.print(tramTitle);
    y += 26;  // increased padding after title

    if (currentTram.valid && currentTram.count > 0) {
        // Skip departures with 0 min — find first with > 0
        int primaryIdx = 0;
        for (int i = 0; i < currentTram.count; i++) {
            if (currentTram.departures[i].minutesAway > 0) {
                primaryIdx = i;
                break;
            }
        }

        // "Next in" label
        display.setFont(&RobotoMono_Regular6pt8b);
        display.setCursor(16, y + 8);  // moved right from 8
        display.print("Next in");

        // Save Y position for first right-side departure (align with "Next in")
        int firstRightY = y + 8;
        y += 12;

        // Big minutes for primary departure
        int firstMin = currentTram.departures[primaryIdx].minutesAway;
        char minBuf[8];
        snprintf(minBuf, sizeof(minBuf), "%d", firstMin);

        display.setFont(&RobotoMono_Bold12pt8b);
        display.setCursor(16, y + 22);  // moved right from 4
        display.print(minBuf);

        int16_t numW = getTextWidth(minBuf);

        // "min" label next to big number
        display.setFont(&RobotoMono_Regular6pt8b);
        display.setCursor(16 + numW + 4, y + 14);  // adjusted for new position
        display.print("min");

        // Calculate big number height and positioning
        int bigNumHeight = 28;  // approx height of the big number
        int bigNumBottom = y + 22;  // baseline of big number

        // Display 3 following departures on right side
        // Bottom-align with the big number
        int rightX = 74;
        int departuresToShow = min(3, currentTram.count - primaryIdx - 1);
        
        if (departuresToShow > 0) {
            // Calculate starting Y so that the last item aligns with big number bottom
            int itemHeight = 11;  // height per item including spacing
            int totalItemsHeight = departuresToShow * itemHeight - 2;  // remove extra spacing from last item
            int rightStartY = bigNumBottom - totalItemsHeight + 8;  // +8 for baseline offset
            
            // Draw vertical dashed line separator between big number and right-side times
            int dashLineX = 68;
            int dashStart = rightStartY - 5;
            int dashEnd = bigNumBottom + 2;
            // Draw dashes (4px on, 3px off pattern)
            for (int dy = dashStart; dy < dashEnd; dy += 7) {
                display.drawLine(dashLineX, dy, dashLineX, min(dy + 4, dashEnd), GxEPD_WHITE);
            }
            
            int rightY = rightStartY;
            for (int i = 0; i < departuresToShow; i++) {
                int idx = primaryIdx + 1 + i;
                display.setFont(&RobotoMono_Regular6pt8b);
                display.setCursor(rightX, rightY);
                char depBuf[12];
                snprintf(depBuf, sizeof(depBuf), "%d min", currentTram.departures[idx].minutesAway);
                display.print(depBuf);
                rightY += itemHeight;
            }
        }

        y += 30;
    } else {
        display.setFont(&RobotoMono_Regular6pt8b);
        display.setCursor(4, y + 8);
        display.print("No departures");
        y += 14;
    }

    y += 10;  // section spacing (increased from 6)

    // ── SECTION 2: WEATHER ──────────────────────────────────────────
    // Center icon + title across full width
    const unsigned char* wIcon = currentWeather.valid
        ? getWeatherIcon(currentWeather.weatherId) : icon_sunny;
    const char* weatherTitle = "Clima";
    display.setFont(&B30_10pt8b);  // 04B_30 font for titles
    int16_t weatherTitleW = getTextWidth(weatherTitle);
    int weatherTotalWidth = ICON_W + 4 + weatherTitleW;
    int weatherStartX = (DISPLAY_W - weatherTotalWidth) / 2;
    
    display.drawBitmap(weatherStartX, y, wIcon, ICON_W, ICON_H, GxEPD_WHITE);
    display.setCursor(weatherStartX + ICON_W + 4, y + 14);
    display.print(weatherTitle);
    y += 26;  // increased padding after title

    if (currentWeather.valid) {
        // Condition label centered
        String label = weatherLabel(currentWeather.condition);
        display.setFont(&RobotoMono_Regular6pt8b);
        int16_t labelW = getTextWidth(label.c_str());
        display.setCursor((DISPLAY_W - labelW) / 2, y + 8);
        display.print(label);
        y += 12;

        // Big temperature - calculate width for centering
        char tempBuf[8];
        snprintf(tempBuf, sizeof(tempBuf), "%.0f", currentWeather.temp);

        display.setFont(&RobotoMono_Bold12pt8b);
        int16_t tempNumW = getTextWidth(tempBuf);
        
        // Calculate °C width
        display.setFont(&RobotoMono_Regular6pt8b);
        int16_t degreeW = getTextWidth(" C") + 8;  // approximate degree symbol width
        
        // Calculate H/L text width
        char hlBuf[12];
        snprintf(hlBuf, sizeof(hlBuf), "H:%.0f", currentWeather.dailyMax);
        int16_t hTextW = getTextWidth(hlBuf);
        snprintf(hlBuf, sizeof(hlBuf), "L:%.0f", currentWeather.dailyMin);
        int16_t lTextW = getTextWidth(hlBuf);
        int16_t hlMaxW = max(hTextW, lTextW);
        
        // Total width: temp number + °C + gap + H/L column
        int tempTotalW = tempNumW + degreeW + 8 + hlMaxW;
        int tempStartX = (DISPLAY_W - tempTotalW) / 2;
        
        // Draw temperature
        display.setFont(&RobotoMono_Bold12pt8b);
        display.setCursor(tempStartX, y + 22);
        display.print(tempBuf);

        // °C after temperature
        display.setFont(&RobotoMono_Regular6pt8b);
        display.setCursor(tempStartX + tempNumW + 5, y + 10);
        display.print((char)176);  // degree symbol
        display.print("C");

        // H/L on right of temperature
        int hlX = tempStartX + tempNumW + degreeW + 8;
        display.setFont(&RobotoMono_Regular6pt8b);
        snprintf(hlBuf, sizeof(hlBuf), "H:%.0f", currentWeather.dailyMax);
        display.setCursor(hlX, y + 8);
        display.print(hlBuf);
        snprintf(hlBuf, sizeof(hlBuf), "L:%.0f", currentWeather.dailyMin);
        display.setCursor(hlX, y + 20);
        display.print(hlBuf);

        y += 26;

        // Wind speed - centered with icon
        char windBuf[20];
        snprintf(windBuf, sizeof(windBuf), "%.1f m/s", currentWeather.windSpeed);
        display.setFont(&RobotoMono_Regular6pt8b);
        int16_t windTextW = getTextWidth(windBuf);
        int windTotalW = ICON_W + 4 + windTextW;
        int windStartX = (DISPLAY_W - windTotalW) / 2;
        
        display.drawBitmap(windStartX, y + 1, icon_air, ICON_W, ICON_H, GxEPD_WHITE);
        display.setCursor(windStartX + ICON_W + 4, y + 12);
        display.print(windBuf);
        y += 20;

        // Rain forecast with intensity - only show if rain data exists
        if (currentWeather.rainForecast.length() > 0 && 
            currentWeather.rainForecast != "No rain 48h") {
            display.setFont(&RobotoMono_Regular6pt8b);
            int16_t rainTextW = getTextWidth(currentWeather.rainForecast.c_str());
            int rainTotalW = ICON_W + 4 + rainTextW;
            int rainStartX = (DISPLAY_W - rainTotalW) / 2;
            
            display.drawBitmap(rainStartX, y + 1, icon_rainy, ICON_W, ICON_H, GxEPD_WHITE);
            display.setCursor(rainStartX + ICON_W + 4, y + 12);
            display.print(currentWeather.rainForecast);
            y += 22;
        } else {
            y += 4;
        }
    } else {
        display.setFont(&RobotoMono_Regular6pt8b);
        display.setCursor(4, y + 8);
        display.print("No weather data");
        y += 14;
    }

    y += 10;  // section spacing (increased from 6)

    // ── SECTION 3: PLANTAS ──────────────────────────────────────────
    // Center icon + title across full width
    const char* plantTitle = "Plants";
    display.setFont(&B30_10pt8b);  // 04B_30 font for titles
    int16_t plantTitleW = getTextWidth(plantTitle);
    int plantTotalWidth = ICON_W + 4 + plantTitleW;
    int plantStartX = (DISPLAY_W - plantTotalWidth) / 2;
    
    display.drawBitmap(plantStartX, y, icon_plant, ICON_W, ICON_H, GxEPD_WHITE);
    display.setCursor(plantStartX + ICON_W + 4, y + 14);
    display.print(plantTitle);

    y += 26;  // increased padding after title
    // Center "All happy!" with heart icon
    const char* happyText = "All happy!";
    display.setFont(&RobotoMono_Regular6pt8b);
    int16_t happyTextW = getTextWidth(happyText);
    int happyTotalW = ICON_W + 4 + happyTextW;
    int happyStartX = (DISPLAY_W - happyTotalW) / 2;
    
    display.drawBitmap(happyStartX, y + 1, icon_heart, ICON_W, ICON_H, GxEPD_WHITE);
    display.setCursor(happyStartX + ICON_W + 4, y + 12);
    display.print(happyText);

    // ── BOTTOM: CURRENT TIME (pinned to bottom) ─────────────────────
    int nowH, nowM;
    if (getCurrentTime(&nowH, &nowM)) {
        char timeBuf[6];
        snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", nowH, nowM);

        display.setFont(&B30_7pt8b);
        int16_t timeW = getTextWidth(timeBuf);
        display.setCursor((DISPLAY_W - timeW) / 2, clockTop + 12);
        display.print(timeBuf);
    }
}

// Full refresh (flashing black/white — clears ghosting)
void drawDisplayFull() {
    display.setFullWindow();
    display.firstPage();
    do {
        drawContent();
    } while (display.nextPage());
    partialRefreshCount = 0;
    Serial.println("Display updated (full refresh).");
}

// Partial refresh (no flashing — smooth update, full screen)
void drawDisplayPartial() {
    display.setPartialWindow(0, 0, DISPLAY_W, DISPLAY_H);
    display.firstPage();
    do {
        drawContent();
    } while (display.nextPage());
    partialRefreshCount++;
    Serial.printf("Display updated (partial refresh #%d).\n", partialRefreshCount);
}

// ── Setup ───────────────────────────────────────────────────────────────────
void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println();
    Serial.println("=== E-Ink Dashboard ===");

    // Initialize SPI with custom pins
    // ESP32-C3 requires a valid GPIO for MISO even if unused by the display
    SPI.begin(EPD_SCL, 5, EPD_SDA, EPD_CS);  // SCK=6, MISO=5 (unused but valid), MOSI=7, SS=10

    // Initialize display
    display.init(115200, true, 2, false);
    display.setRotation(0);  // Portrait: 128 wide x 296 tall

    // Show startup message (full refresh)
    display.setFullWindow();
    display.firstPage();
    do {
        display.fillScreen(GxEPD_BLACK);
        display.setTextColor(GxEPD_WHITE);
        display.setFont(&RobotoMono_Regular6pt8b);
        display.setCursor(20, 148);
        display.print("Starting up...");
    } while (display.nextPage());

    // Connect WiFi
    connectWiFi();

    // Sync time via NTP with POSIX timezone
    Serial.println("Syncing time via NTP...");
    configTime(0, 0, NTP_SERVER);  // first sync UTC from NTP
    // Wait for NTP to actually sync before setting timezone
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 10000)) {
        Serial.printf("  UTC time: %02d:%02d:%02d\n",
            timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
    } else {
        Serial.println("  NTP sync failed");
    }
    // Now set POSIX timezone AFTER configTime (configTime can overwrite TZ)
    setenv("TZ", TIMEZONE, 1);
    tzset();
    if (getLocalTime(&timeinfo, 1000)) {
        Serial.printf("  Local time (CET/CEST): %02d:%02d:%02d\n",
            timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);
    }

    // Fetch initial data
    fetchWeather(currentWeather);
    fetchTram(currentTram);

    // First draw: full refresh to set baseline (clears any ghosting)
    drawDisplayFull();
    // Initialize partial refresh buffer so subsequent partials work cleanly
    display.epd2.writeScreenBufferAgain();

    lastFetchTime = millis();
    lastRefreshTime = millis();
}

// ── Loop ────────────────────────────────────────────────────────────────────
void loop() {
    unsigned long now = millis();

    // Every 5 minutes: re-fetch all data from APIs
    if (now - lastFetchTime >= FETCH_INTERVAL_MS) {
        Serial.println("Re-fetching data from APIs...");
        fetchWeather(currentWeather);
        fetchTram(currentTram);

        // Periodic full refresh to clear ghosting
        if (partialRefreshCount >= FULL_REFRESH_EVERY) {
            drawDisplayFull();
            display.epd2.writeScreenBufferAgain();
        } else {
            drawDisplayPartial();
        }

        lastFetchTime = now;
        lastRefreshTime = now;
    }
    // Every 30 seconds: recalculate tram minutes and redraw (partial)
    else if (now - lastRefreshTime >= REFRESH_INTERVAL_MS) {
        Serial.println("Refreshing display (recalc times)...");
        recalcTramMinutes();

        // Periodic full refresh to clear ghosting
        if (partialRefreshCount >= FULL_REFRESH_EVERY) {
            drawDisplayFull();
            display.epd2.writeScreenBufferAgain();
        } else {
            drawDisplayPartial();
        }

        lastRefreshTime = now;
    }

    delay(1000);
}