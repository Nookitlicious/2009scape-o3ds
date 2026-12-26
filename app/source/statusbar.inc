// The Status Bar plugin: Wi-Fi, the time and the battery in a thin strip over the top of the game. It is not from the PC
// client. Whatever else is at the top of the game moves down by barRoom() while it is there.

#define BAR_H 14
#define BAR_WIFI_MS 2000
#define BAR_BATTERY_MS 10000
#define BAR_BATTERY_W 20
#define BAR_BATTERY_LOW 20 // percent

static struct {
	int wifi;       // 0 to 3, as on the HOME Menu
	int percent;    // -1 when only the steps are known
	int steps;      // 0 to 5, -1 when nothing is known
	bool charging;
	u32 wifiAt, batteryAt;
	bool read;
	int verts;      // these are for the self-test
	bool shown, held;
} bar;

static int barRoom(void) {
	return prefs[PREF_STATUS] && mapVisible() ? BAR_H : 0;
}

// Few programs can use these services at once, so they are let go again right away, and a full one is not waited for.
static void barReadBattery(void) {
	u8 value = 0;
	bar.percent = bar.steps = -1;
	bar.charging = false;
	srvSetBlockingPolicy(true);
	if (R_SUCCEEDED(ptmuInit())) {
		if (R_SUCCEEDED(PTMU_GetBatteryLevel(&value)) && value <= 5) bar.steps = value;
		if (R_SUCCEEDED(PTMU_GetBatteryChargeState(&value))) bar.charging = value != 0;
		ptmuExit();
	}
	value = 0;
	if (R_SUCCEEDED(mcuHwcInit())) {
		// No game runs on an empty battery, so 0 is no answer.
		if (R_SUCCEEDED(MCUHWC_GetBatteryLevel(&value)) && value > 0) bar.percent = value > 100 ? 100 : value;
		mcuHwcExit();
	}
	srvSetBlockingPolicy(false);
}

static void barUpdate(void) {
	u32 now = (u32)nowMs();
	if (bar.held) return;
	if (!bar.read || now - bar.wifiAt >= BAR_WIFI_MS) {
		bar.wifi = osGetWifiStrength();
		if (bar.wifi > 3) bar.wifi = 3;
		bar.wifiAt = now;
	}
	if (!bar.read || now - bar.batteryAt >= BAR_BATTERY_MS) {
		barReadBattery();
		bar.batteryAt = now;
	}
	bar.read = true;
}

static void barClock(time_t now, char* out, size_t room) {
	struct tm at;
	out[0] = 0;
	if (!gmtime_r(&now, &at)) return; // the console's own time, which has no zone
	if (prefs[PREF_STATUS_CLOCK] == 1) snprintf(out, room, "%02d:%02d", at.tm_hour, at.tm_min);
	else snprintf(out, room, "%d:%02d %s", at.tm_hour % 12 ? at.tm_hour % 12 : 12, at.tm_min, at.tm_hour < 12 ? "AM" : "PM");
}

static void putStatusBar(int width) {
	const int before = overlayVerts, textY = (BAR_H - smallFont.lineHeight) / 2;
	char text[16];
	bar.shown = barRoom() > 0;
	bar.verts = 0;
	if (!bar.shown) {
		bar.read = bar.held; // it is looked up at once when it comes back
		return;
	}
	barUpdate();
	overlaySolid = 165;
	putBlock(0, 0, width, BAR_H, 30, 25, 18, width);
	overlaySolid = 255;
	for (int i = 0; i < 3; i++) {
		bool lit = i < bar.wifi;
		int h = 3 + i * 3;
		putBlock(6 + i * 4, BAR_H - 3 - h, 3, h, lit ? 255 : 95, lit ? 235 : 84, lit ? 190 : 66, width);
	}
	barClock(time(NULL), text, sizeof(text));
	putGlyphs(&smallFont, text, (width - font_width(&smallFont, text)) / 2, textY, 255, 255, 255, width);
	int full = bar.percent >= 0 ? bar.percent : bar.steps * 20;
	if (full >= 0) {
		bool low = full <= BAR_BATTERY_LOW && !bar.charging;
		u8 r = low ? 255 : bar.charging ? 90 : 255, g = low ? 70 : bar.charging ? 220 : 235, b = low ? 50 : bar.charging ? 90 : 190;
		int x = width - BAR_BATTERY_W - 8, inside = (BAR_BATTERY_W - 4) * full / 100;
		if (inside < 1) inside = 1;
		putBlock(x, 3, BAR_BATTERY_W, 1, 255, 235, 190, width);
		putBlock(x, BAR_H - 4, BAR_BATTERY_W, 1, 255, 235, 190, width);
		putBlock(x, 4, 1, BAR_H - 8, 255, 235, 190, width);
		putBlock(x + BAR_BATTERY_W - 1, 4, 1, BAR_H - 8, 255, 235, 190, width);
		putBlock(x + BAR_BATTERY_W, 5, 2, BAR_H - 10, 255, 235, 190, width);
		putBlock(x + 2, 5, inside, BAR_H - 10, r, g, b, width);
		// The steps are too rough to be called a percentage.
		if (bar.percent >= 0 && prefs[PREF_STATUS_BATTERY] == 0) {
			snprintf(text, sizeof(text), "%d%%", bar.percent);
			putGlyphs(&smallFont, text, x - 5 - font_width(&smallFont, text), textY, low ? r : 255, low ? g : 255, low ? b : 255, width);
		}
	}
	bar.verts = overlayVerts - before;
}
