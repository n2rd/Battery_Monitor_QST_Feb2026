#include "DisplayManager.h"
#include <bluefruit.h>
#include <time.h>

DisplayManager::DisplayManager(DisplayType& disp) 
    : display(disp), lastScreenType(0) {
}

void DisplayManager::begin() {
    display.begin(THINKINK_MONO);
#if defined(BOARD_XIAO) || defined(SEEED_XIAO_NRF52840)
    display.setRotation(0);  // Rotate 90° CW from driver default (rotation 3)
#endif
    lastScreenType = 0;  // Reset screen type so first draw after begin() always gets a clean slate
}

void DisplayManager::preDrawClear() {
#if defined(BOARD_XIAO) || defined(SEEED_XIAO_NRF52840)
    // clearDisplay() does a double-refresh (built-in Adafruit_EPD method specifically
    // designed to "remove any spooky ghost images"). Single display() is not enough
    // for the SSD1681 when transitioning from content with large filled black regions.
    display.clearDisplay();
    delay(3000);  // Settle after double-refresh — matches Adafruit board timing
#endif
}

void DisplayManager::powerDown() {
    // EPD controller power is handled by the FET via disableDisplayPower()
    // display.powerDown() is protected in Adafruit_EPD; no-op here is safe
}

void DisplayManager::waitForRefresh(uint32_t maxWaitMs) {
    // Fixed delay for both boards — mirrors the Adafruit Feather approach.
    // The XIAO has a BUSY pin but polling it adds extra complexity; a 3s fixed
    // delay is sufficient for both the Waveshare and Adafruit panels.
    delay(maxWaitMs);
}

void DisplayManager::showInitMessage(const char* message) {
    display.clearBuffer();
    display.setTextSize(1);
    display.setTextColor(EPD_BLACK);
    display.setCursor(0, 0);
    display.println(message);
    // Don't suspend/resume loop here - Bluefruit/SoftDevice not initialized yet
    display.display();
}

// Format relative time like "5m ago", "2h ago", "now"
void DisplayManager::formatRelativeTime(char* buffer, size_t bufferSize, unsigned long currentMillis, unsigned long eventMillis) {
    if (eventMillis == 0) {
        snprintf(buffer, bufferSize, "--");
        return;
    }
    
    unsigned long deltaMillis = currentMillis - eventMillis;
    unsigned long seconds = deltaMillis / 1000;
    
    if (seconds < 60) {
        snprintf(buffer, bufferSize, "< 1m");
    } else if (seconds < 3600) {
        snprintf(buffer, bufferSize, "%lum", seconds / 60);
    } else {
        snprintf(buffer, bufferSize, "%luh%lum", seconds / 3600, (seconds % 3600) / 60);
    }
}

void DisplayManager::drawBattery(int x, int y, int soc) {
    // Draw battery outline (20x10 pixels)
    display.drawRect(x, y, 18, 10, EPD_BLACK);
    display.fillRect(x + 18, y + 3, 2, 4, EPD_BLACK);  // Battery tip
    
    // Draw battery fill based on SOC (0, 25, 50, 75, 100)
    int fillWidth = 0;
    if (soc >= 100)  {
        fillWidth = 14;
    } else if (soc >= 75) {
        fillWidth = 10;
    } else if (soc >= 50) {
        fillWidth = 7;
    } else if (soc >= 25) {
        fillWidth = 4;
    }
    
    if (fillWidth > 0) {
        display.fillRect(x + 2, y + 2, fillWidth, 6, EPD_BLACK);
    }
}

void DisplayManager::drawTopBar(int batterySOC) {
    display.setTextSize(1);
    
    // Calculate positions from right edge
    int rightEdge = display.width();
    
    // Position battery icon at right edge (no percentage text)
    int batteryX = rightEdge - 24;
    drawBattery(batteryX, 0, batterySOC);
    
    // Title on left
    display.setCursor(5, 2);
    display.print("FGMon");
    
    // Separator line
    display.drawLine(0, 13, display.width() - 1, 13, EPD_BLACK);
}

void DisplayManager::drawSummaryScreen(DeviceManager& devices, int batterySOC, unsigned long currentMillis, unsigned long lastScanMillis,
                                       uint32_t sleepDuration) {
    if (lastScreenType != 1) {  // Transitioning from detail (or unknown) — pre-clear to prevent ghosting
        preDrawClear();
    }
    lastScreenType = 1;
    display.clearBuffer();
    display.setTextColor(EPD_BLACK);
    
    // Top bar
    drawTopBar(batterySOC);
    
    // Device list — adapt font and spacing to display height
    // Feather: 122px tall (landscape) → 12pt, 25px spacing, no scan-time line (matches FuelGaugeMon)
    // XIAO:    200px tall (square)    → 12pt, 28px spacing, scan-time line
    //          (18pt was too wide for the 200px wide display, causing right-edge overflow)
    bool isTall = (display.height() >= 150);
    const GFXfont* bodyFont = &FreeSans12pt7b;  // 12pt for all boards
    int lineSpacing = isTall ? 28 : 25;

    // Show scan time only on tall display (Feather has no room; FuelGaugeMon omitted it)
    if (isTall) {
        display.setFont();
        display.setCursor(5, 16);
        if (lastScanMillis > 0) {
            char timeStr[16];
            formatRelativeTime(timeStr, sizeof(timeStr), currentMillis, lastScanMillis);
            display.printf("Scan: %s ago", timeStr);
        } else {
            display.print("Scanning...");
        }
    }

    int leftMargin = 5;
    int yPos = isTall ? 45 : 35;  // 35 matches proven FuelGaugeMon Feather layout

    int deviceCount = devices.getDeviceCount();

    if (deviceCount == 0) {
        display.setFont(bodyFont);
        display.setCursor(leftMargin, yPos);
        display.println("No devices");
    } else {
        for (int i = 0; i < deviceCount; i++) {
            BLEDeviceInfo* dev = devices.getDevice(i);
            if (dev) {
                // Show device name and SOC
                display.setFont(bodyFont);
                display.setCursor(leftMargin, yPos);
                if (dev->hasData) {
                    display.printf("%s: %s%u%%", dev->name, dev->isSocEstimated() ? "~" : "", dev->getSOC_percent());
                } else {
                    display.printf("%s: --", dev->name);
                }

                // Show last seen time on same line in smaller font
                display.setFont();
                if (dev->lastScanTime > 0) {
                    char timeStr[16];
                    formatRelativeTime(timeStr, sizeof(timeStr), currentMillis, dev->lastScanTime);
                    display.printf(" %s", timeStr);
                } else {
                    display.print(" --");
                }

                yPos += lineSpacing;  // Move to next device line
            }
        }
    }
    
#if DEBUG >= 1
    // Show debug sleep info at bottom
    display.setFont();
    int debugY = display.height() - 15;
    display.setCursor(5, debugY);
    display.printf("Sleep: %lus", sleepDuration);
#endif
    
    display.setFont();
    display.display();
#if defined(BOARD_XIAO) || defined(SEEED_XIAO_NRF52840)
    delay(3000);  // Post-display settle for slow Waveshare XIAO panel
#endif
}

// One charge value in the large font with a small label after it, since "16.90 Ah used"
// in the large font is too wide. Leaves the large font selected.
void DisplayManager::drawAh(uint16_t hundredths, const char* label, int x, int baseline, bool rightAlign) {
    const int GAP = 4;
    const int labelWidth = 6 * strlen(label);   // built-in font is 6 pixels per character
    char buf[12];
    int16_t bx, by; uint16_t bw, bh;

    snprintf(buf, sizeof(buf), "%.2f", hundredths / 100.0);
    display.setFont(&FreeSans12pt7b);
    display.getTextBounds(buf, 0, 0, &bx, &by, &bw, &bh);
    int numberWidth = bx + bw;
    if (rightAlign) x = display.width() - 4 - labelWidth - GAP - numberWidth;

    display.setCursor(x, baseline);
    display.print(buf);
    display.setFont();
    display.setCursor(x + numberWidth + GAP, baseline - 7);   // built-in font draws down from the cursor
    display.print(label);
    display.setFont(&FreeSans12pt7b);
}

void DisplayManager::drawDetailScreen(BLEDeviceInfo* device, int batterySOC, unsigned long currentMillis) {
    if (!device) {
        return;
    }
    
#if DEBUG >= 1
    Serial.println("drawDetailScreen: clearBuffer");
    Serial.flush();
#endif
    
    if (lastScreenType != 2) {  // Transitioning from summary (or unknown) — pre-clear to prevent ghosting
        preDrawClear();
    }
    lastScreenType = 2;
    display.clearBuffer();
    display.setTextColor(EPD_BLACK);
    
    // Top bar
    display.setTextSize(1);
    
    // Battery indicator on right (icon only, no percentage)
    int rightEdge = display.width();
    int batteryX = rightEdge - 24;
    drawBattery(batteryX, 0, batterySOC);
    
    // Packet timestamp on left (absolute HH:MM:SS from bat RTC), and packet version
    display.setCursor(5, 2);
    uint32_t pktTs = device->getTimestamp();
    if (pktTs > 0 && device->hasData) {
        time_t t = (time_t)pktTs;
        struct tm* tm_info = gmtime(&t);
        if (device->getVersion() > 0) {
            display.printf("%02d:%02d:%02d v%u", tm_info->tm_hour, tm_info->tm_min, tm_info->tm_sec, device->getVersion());
        } else {
            display.printf("%02d:%02d:%02d", tm_info->tm_hour, tm_info->tm_min, tm_info->tm_sec);
        }
    } else if (device->lastScanTime > 0) {
        char timeStr[16];
        formatRelativeTime(timeStr, sizeof(timeStr), currentMillis, device->lastScanTime);
        display.printf("%s ago", timeStr);
    } else {
        display.print("--");
    }
    
    // Separator line
    display.drawLine(0, 13, display.width() - 1, 13, EPD_BLACK);
    
#if DEBUG >= 1
    Serial.println("drawDetailScreen: topbar done");
    Serial.flush();
#endif
    
    if (device->hasData) {
        int leftMargin = 5;
        int midpoint = display.width() / 2;
        int screenHeight = display.height();
        int topBarHeight = 14;
        int availableHeight = screenHeight - topBarHeight;
        
        int section1Y = topBarHeight + availableHeight / 4;
        
#if DEBUG >= 1
        Serial.println("drawDetailScreen: drawing name");
        Serial.flush();
#endif
        
        // LEFT SIDE: Device name and SOC
        display.setFont(&FreeSans9pt7b);
        display.setCursor(leftMargin, section1Y - 2);
        display.print(device->name);
        
#if DEBUG >= 1
        Serial.println("drawDetailScreen: drawing SOC box");
        Serial.flush();
#endif
        
        // Create inverted box for SOC
        int socYPos = topBarHeight + availableHeight / 2 + 18;
        int boxX = leftMargin - 2;
        int boxY = socYPos - 32 - 5;
        // FuelGaugeMon used narrower box (midpoint - leftMargin - 8) on Feather
        bool isTall = (display.height() >= 150);
        int boxWidth = isTall ? (midpoint - leftMargin + 4) : (midpoint - leftMargin - 8);
        int boxHeight = 50;
        
        display.fillRect(boxX, boxY, boxWidth, boxHeight, EPD_BLACK);
        
#if DEBUG >= 1
        Serial.println("drawDetailScreen: drawing SOC text");
        Serial.flush();
#endif
        
        // SOC in white on black
        // Largest font that fits: "~100%" is much wider than "52%"
        char socText[8];
        snprintf(socText, sizeof(socText), "%s%u%%", device->isSocEstimated() ? "~" : "", device->getSOC_percent());
        const GFXfont* socFonts[] = { &FreeSans24pt7b, &FreeSans18pt7b, &FreeSans12pt7b };
        for (const GFXfont* font : socFonts) {
            int16_t tx, ty; uint16_t tw, th;
            display.setFont(font);
            display.getTextBounds(socText, 0, 0, &tx, &ty, &tw, &th);
            if (tx + (int)tw <= boxWidth - 9) break;
        }
        display.setTextColor(EPD_WHITE);
        display.setCursor(leftMargin + 5, socYPos);
        display.print(socText);
        display.setTextColor(EPD_BLACK);

        // Status label below the SOC box
        display.setFont(&FreeSans9pt7b);
        display.setCursor(leftMargin, boxY + boxHeight + 20);
        display.print(device->getStatusString());
        
#if DEBUG >= 1
        Serial.println("drawDetailScreen: drawing right side data");
        Serial.flush();
#endif
        
        // RIGHT SIDE: Ah left, Ah used, Voltage, Temperature
        // Feather: left-aligned from midpoint (matches FuelGaugeMon)
        // XIAO:    right-justified against right edge
        display.setFont(&FreeSans12pt7b);
        char buf[24];
        int16_t bx, by; uint16_t bw, bh;

        // Text baselines of the four rows. On the XIAO both Ah rows sit above the SOC box.
        static const int ROWS_TALL[]  = {44, 78, 118, 158};
        static const int ROWS_SHORT[] = {34, 60, 86, 112};
        const int* rowY = isTall ? ROWS_TALL : ROWS_SHORT;

        drawAh(device->getAhHundredths(),     "Ah left", midpoint + 3, rowY[0], isTall);
        drawAh(device->getAhUsedHundredths(), "Ah used", midpoint + 3, rowY[1], isTall);

        if (isTall) {
            // XIAO — right-justified
            const int rightEdge = display.width() - 4;

            device->formatVoltageString(buf, sizeof(buf));  // Shows < or > if out of range
            display.getTextBounds(buf, 0, 0, &bx, &by, &bw, &bh);
            display.setCursor(rightEdge - bw, rowY[2]);
            display.print(buf);

            snprintf(buf, sizeof(buf), "%.1f C", device->getTemp_tenths() / 10.0);
            display.getTextBounds(buf, 0, 0, &bx, &by, &bw, &bh);
            display.setCursor(rightEdge - bw, rowY[3]);
            display.print(buf);
        } else {
            // Feather — left-aligned from midpoint (matches FuelGaugeMon)
            display.setCursor(midpoint + 3, rowY[2]);
            device->formatVoltageString(buf, sizeof(buf));  // Shows < or > if out of range
            display.print(buf);

            display.setCursor(midpoint + 3, rowY[3]);
            display.printf("%.1f C", device->getTemp_tenths() / 10.0);
        }

    } else {
        display.setFont(&FreeSans18pt7b);
        display.setCursor(10, 60);
        display.println("No Data");
    }
    
#if DEBUG >= 1
    Serial.println("drawDetailScreen: calling display.display()");
    Serial.flush();
#endif
    
    display.setFont();
    display.display();
#if defined(BOARD_XIAO) || defined(SEEED_XIAO_NRF52840)
    delay(3000);  // Post-display settle for slow Waveshare XIAO panel
#endif

#if DEBUG >= 1
    Serial.println("drawDetailScreen: done");
#endif
}
