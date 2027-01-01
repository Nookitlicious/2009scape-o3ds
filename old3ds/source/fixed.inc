// What is over the game and mostly stays as it is: what a press would do, hitpoints and prayer, the hint, messages and the
// small buttons. Letters are many small blocks, so building them anew for every picture takes a while on this console. All
// that it is made from is added up into one number, and only when that changes is it built again.

static int fixedVerts = 0;
static bool fixedKnown = false;
static u32 fixedKey = 0;
static long fixedMade = 0, fixedLooks = 0; // for the self-test
static bool fixedAlways = false;           // the same: builds it every time

static u32 keyAdd(u32 key, u32 value) {
	return ((key ^ value) * 16777619u) ^ (key >> 15);
}

static u32 keyText(u32 key, const char* text) {
	for (; *text; text++) key = (key ^ (u8)*text) * 16777619u;
	return keyAdd(key, 0x100);
}

static u32 fixedKeyNow(int width) {
	const int over = !gameOnBottom && swapAt((int)cursorX, (int)cursorY);
	u32 key = keyAdd(2166136261u, (u32)width << 8 | (u32)over << 7 | (u32)swapWanted() << 6 | (u32)(prefs[PREF_LEFTPAW] != 0) << 5 | (u32)(rulesAsk() != NULL) << 4 | (u32)tip.shown << 3);
	if (tip.shown) {
		const MenuEntry* e = &tip.entry;
		key = keyAdd(keyAdd(keyText(key, e->label), (u32)e->nameAt << 8 | e->levelAt), (u32)tip.more);
		key = keyAdd(keyAdd(key, e->nameRgb), e->levelRgb);
	}
	static const int SCREENS[2] = {ORB_HITPOINTS_SCREEN, ORB_PRAYER_SCREEN}, SKILLS[2] = {3, 5};
	for (int i = 0; i < 2; i++) {
		const bool shown = net_interface_is_open(&net, SCREENS[i]) && !prefs[i ? PREF_NO_PRAYER : PREF_NO_HEALTH];
		key = keyAdd(key, shown ? (u32)net.skillLevel[SKILLS[i]] << 16 | ((u32)orbPercent(SKILLS[i]) & 0xFFFF) : 0xFFFFFFFFu);
	}
	if (orbHitpointsLow()) key = keyAdd(key, 1 + (u32)nowMs() / 20 % ORB_BEAT_TICKS / 8);
	// Where the server has something of its own, all this keeps clear of it.
	for (int i = 0; overlayPicture && i < overlayPartCount; i++) {
		const OverlayPart* p = &overlayParts[i];
		key = keyAdd(keyAdd(key, (u32)p->x << 16 ^ (u32)p->y), (u32)p->w << 16 ^ (u32)p->h);
	}
	if (dialogIsHint()) {
		key = keyAdd(key, prefs[PREF_HINT_FOLDED] ? 3 : 2);
		for (int i = 0; i < dialogRowCount; i++) key = keyAdd(keyText(key, dialogRows[i].text), dialogRows[i].title);
	}
	key = keyAdd(key, (u32)net_reboot_seconds(&net));
	for (int i = 0; i < overlayRowCount; i++) {
		const OverlayRow* row = &overlayRows[i];
		key = keyAdd(keyText(key, row->text), (u32)row->r << 16 | (u32)row->g << 8 | row->b);
	}
	key = keyAdd(key, 0x200);
	for (int i = 0; i < splitCount; i++) key = keyText(key, splitRows[i].text);
	return key;
}

static void fixedBuild(int width) {
	overlayVerts = 0;
	overlayMost = OVERLAY_VERTS;
	putTip(width);
	putOrbs(width);
	int rowsEnd = overlaysFloor() - 4, before = overlayVerts;
	rowsEnd -= putDialogHint(rowsEnd, width);
	overlayHintVerts = overlayVerts - before;
	int rowHeight = smallFont.lineHeight + 1, restart = net_reboot_seconds(&net);
	if (restart > 0) {
		char text[48];
		snprintf(text, sizeof(text), "System update in: %d:%02d", restart / 60, restart % 60);
		rowsEnd -= rowHeight;
		putText(&smallFont, text, footLeft(), rowsEnd, 255, 255, 0, width);
	}
	for (int i = 0; i < overlayRowCount; i++) {
		const OverlayRow* row = &overlayRows[i];
		putText(&smallFont, row->text, footLeft(), rowsEnd - (overlayRowCount - i) * rowHeight, row->r, row->g, row->b, width);
	}
	putSplit(rowsEnd - overlayRowCount * rowHeight - 2, width);
	putSwapButton(width);
	putRulesButton(width);
}

// Leaves what is being built for this picture as it was.
static void fixedUpdate(int width) {
	updateSplit(width);
	const u32 key = fixedKeyNow(width);
	fixedLooks++;
	// A press takes these two away until they are drawn again.
	if (fixedKnown && !fixedAlways && key == fixedKey && swapSpot.shown == swapWanted() && hintTab.shown == dialogIsHint()) return;
	u8* const out = overlayOut;
	const int verts = overlayVerts;
	overlayOut = overlayBuffer + OVERLAY_VERTS * VERT_SIZE;
	clipNone();
	fixedBuild(width);
	fixedVerts = overlayVerts;
	overlayOut = out;
	overlayVerts = verts;
	fixedKey = key;
	fixedKnown = true;
	fixedMade++;
}
