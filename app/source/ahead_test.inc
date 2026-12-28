// Running a long way must never bring the player to where the land ends, however slowly maps are built. Focus "ahead", some 13
// minutes. The test server needs the command "ov rested", from tools/test-server.

#define AHEAD_SLOW_MS 8000 // what a real 3DS may need for one map

static int landLeft(int wayX, int wayY) {
	int x = net.localX + mapShiftX, y = net.localY + mapShiftY;
	return wayX > 0 ? keptMaxX - x : wayX < 0 ? x - keptMinX : wayY > 0 ? keptMaxY - y : y - keptMinY;
}

// What was seen on the way. Before the first new map is there, what counts is where the player stood when they set off, so that
// is kept apart from the rest.
typedef struct {
	int least[2], leastAt[2];
	int shortFrames[2];
	int frames, energy;
	double worst;
	long swaps, pauses, noRoom, cancels, asked;
} AheadSeen;

static void aheadSeenBegin(AheadSeen* s) {
	*s = (AheadSeen){.least = {1000, 1000}, .energy = 100, .swaps = mapSwaps, .pauses = mapPauses, .noRoom = mapNoRoom, .cancels = mapCancels, .asked = net.rebuilds};
}

static void aheadFrame(AheadSeen* s, int left) {
	u64 tick = svcGetSystemTick();
	gameFrames(1);
	double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
	if (ms > s->worst) s->worst = ms;
	int part = mapSwaps > s->swaps;
	s->frames++;
	if (left < RADII[radiusIndex]) s->shortFrames[part]++;
	if (left < s->least[part]) {
		s->least[part] = left;
		s->leastAt[part] = net_world_x(&net);
	}
	if (net.runEnergy < s->energy) s->energy = net.runEnergy;
}

// Puts the player somewhere at rest, able to run, in the middle of a map made just now, so that every run starts alike.
// from must be too far away for the map there to do.
static bool aheadReady(int from, int x) {
	char command[40];
	for (int i = 0; i < 3; i++) {
		net_command(&net, "ov rested"); // on the test server: no way left to go, and all of the energy
		gameFrames(1300);
		snprintf(command, sizeof(command), "tele %d 3525 0", from);
		net_command(&net, command);
		gameFrames(3000);
		waitForMap(60000);
		long pauses = mapPauses;
		snprintf(command, sizeof(command), "tele %d 3525 0", x);
		net_command(&net, command);
		gameFrames(3000);
		waitForMap(60000);
		net_command(&net, "ov rested");
		gameFrames(5000); // so that it counts as standing still, and the characters are there
		waitForMap(60000);
		mapUsualMs = AHEAD_SLOW_MS;
		mapTight = false;
		mapRefusedAt = -1;
		if (net_world_x(&net) == x && net_world_y(&net) == 3525 && net.runEnergy >= 99 && !wayX && !wayY && mapPauses == pauses + 1 && landLeft(1, 0) >= 48 && landLeft(-1, 0) >= 48) return true;
		fprintf(testOut, "ahead not ready at=%d,%d wanted=%d energy=%d way=%d,%d paused=%ld left=%d,%d\n", net_world_x(&net), net_world_y(&net), x, net.runEnergy, wayX, wayY, mapPauses - pauses, landLeft(-1, 0), landLeft(1, 0));
	}
	return false;
}

// Runs to a place, and returns the ms it took. Gives up after a while.
static long aheadGo(AheadSeen* s, int toX, int most, bool eitherWay) {
	long start = nowMs(), asked = start - 5000;
	int way = toX > net_world_x(&net) ? 1 : -1;
	while (nowMs() - start < most && abs(toX - net_world_x(&net)) > 2) {
		int dx = toX - net_world_x(&net);
		if (nowMs() - asked > 1500) {
			net_walk(&net, net_world_x(&net) + (dx > 18 ? 18 : dx < -18 ? -18 : dx), 3525, true);
			asked = nowMs();
		}
		int left = landLeft(way, 0);
		if (eitherWay && landLeft(-way, 0) < left) left = landLeft(-way, 0);
		aheadFrame(s, left);
	}
	return nowMs() - start;
}

// Whether what was seen says anything: someone who walked, or was held up, needs less land.
static bool aheadFair(int went, long ms) {
	return went > 0 && ms / went < 345; // running is 300, and it takes a moment to set off
}

static int aheadUnfair = 0;

static bool aheadRun(const char* name, int fromX, int toX) {
	if (!aheadReady(toX, fromX)) {
		aheadUnfair++;
		fprintf(testOut, "ahead %s view=%d unfair start\n", name, RADII[radiusIndex]);
		return true;
	}
	AheadSeen s;
	int startLeft = landLeft(toX > fromX ? 1 : -1, 0);
	aheadSeenBegin(&s);
	long ms = aheadGo(&s, toX, 150000, false);
	int went = abs(net_world_x(&net) - fromX), most = abs(toX - fromX);
	bool fair = went >= most - 2 && aheadFair(went, ms);
	if (!fair) aheadUnfair++;
	int view = RADII[radiusIndex];
	bool ok = s.shortFrames[1] == 0 && s.least[1] >= view && mapPauses == s.pauses;
	fprintf(testOut, "ahead %s view=%d fair=%d ok=%d start_left=%d first_least=%d first_short=%d least=%d at=%d short=%d frames=%d went=%d tile_ms=%ld energy=%d swaps=%ld cancels=%ld asked=%ld pauses=%ld no_room=%ld worst_frame=%.0f corrupt=%ld\n", name, view, fair, ok, startLeft,
		s.least[0], s.shortFrames[0], s.least[1], s.leastAt[1], s.shortFrames[1], s.frames, went, ms / (went ? went : 1), s.energy, mapSwaps - s.swaps, mapCancels - s.cancels, net.rebuilds - s.asked, mapPauses - s.pauses, mapNoRoom - s.noRoom, s.worst, meshCorrupt);
	fflush(testOut);
	return ok || !fair;
}

// Back and forth, turning at the worst moments. The places are fixed, since where one turns decides which maps are made.
static bool aheadTurns(void) {
	static const int TO[] = {3230, 3196, 3236, 3216, 3241, 3181, 3241, 0, 3196};
	int view = RADII[radiusIndex], went = 0;
	if (!aheadReady(3085, 3200)) {
		aheadUnfair++;
		fprintf(testOut, "ahead turns view=%d unfair start\n", view);
		return true;
	}
	AheadSeen s;
	aheadSeenBegin(&s);
	long ms = 0;
	for (u32 i = 0; i < sizeof(TO) / sizeof(TO[0]); i++) {
		if (!TO[i]) {
			for (long t = nowMs(); nowMs() - t < 12000;) aheadFrame(&s, landLeft(1, 0) < landLeft(-1, 0) ? landLeft(1, 0) : landLeft(-1, 0));
			continue;
		}
		int from = net_world_x(&net);
		ms += aheadGo(&s, TO[i], 30000, true);
		went += abs(net_world_x(&net) - from);
	}
	bool fair = s.energy > 0 && went > 250; // each turn costs a step, so the time says less here
	if (!fair) aheadUnfair++;
	int least = s.least[0] < s.least[1] ? s.least[0] : s.least[1];
	bool ok = least >= view - 4 && mapPauses == s.pauses; // someone who never stops turning may outrun it a little
	fprintf(testOut, "ahead turns view=%d fair=%d ok=%d least=%d at=%d short=%d frames=%d went=%d tile_ms=%ld energy=%d swaps=%ld cancels=%ld pauses=%ld no_room=%ld worst_frame=%.0f\n", view, fair, ok, least, s.least[0] < s.least[1] ? s.leastAt[0] : s.leastAt[1],
		s.shortFrames[0] + s.shortFrames[1], s.frames, went, ms / (went ? went : 1), s.energy, mapSwaps - s.swaps, mapCancels - s.cancels, mapPauses - s.pauses, mapNoRoom - s.noRoom, s.worst);
	fflush(testOut);
	return ok || !fair;
}

static void pretendChange(int kind, int worldX, int worldY, int shape, int id) {
	int x = worldX - (net.zoneX - 6) * 8, y = worldY - (net.zoneY - 6) * 8;
	net.changes[(net.changeHead + net.changeCount++) % NET_MAX_CHANGES] = (NetLocChange){(u8)kind, (u8)x, (u8)y, (u8)net.plane, (u8)shape, 0, id};
}

// How often an object the server put there is on the map, and whether it can be pressed at the right place.
static int changeSeen(int id, int worldX, int worldY, bool* pressed) {
	int count = 0;
	*pressed = false;
	for (int i = 0; i < dynamicCount; i++) {
		const DynamicObject* d = &dynamicObjects[i];
		if (d->vertexCount && d->id == id && d->x + (mapZoneX - 6) * 8 == worldX && d->y + (mapZoneY - 6) * 8 == worldY) count++;
	}
	for (int i = 0; i < pickCount; i++) {
		const PickObject* p = &pickList[i];
		if (!p->hidden && p->id == id && p->tileX + (net.zoneX - 6) * 8 == worldX && p->tileY + (net.zoneY - 6) * 8 == worldY && p->minX >= (p->tileX - 3) * 128 && p->maxX <= (p->tileX + 5) * 128) *pressed = true;
	}
	return count;
}

// What the server changed must still be there on the next map, since it does not say so again.
static bool aheadChanges(void) {
	enum { TREE = 1276 };
	net_command(&net, "tele 3200 3525 0");
	gameFrames(3000);
	waitForMap(60000);
	gameFrames(500);
	int x = 3203, y = 3527;
	bool pressed[5];
	pretendChange(NET_CHANGE_ADD, x, y, 10, TREE);
	gameFrames(100);
	int put = changeSeen(TREE, x, y, &pressed[0]);
	mapTestLeastMs = 3000;
	long swaps = mapSwaps;
	int during = 0, shifted = 0;
	for (int t = 0; t < 40000 && (mapSwaps < swaps + 1 || net_world_x(&net) < 3235); t += 100) {
		if (t % 1500 == 0) net_walk(&net, net_world_x(&net) + 15, 3525, true);
		gameFrames(100);
		if (mapThread && !during) { // a change while a map is built is shown at once
			during = 1;
			pretendChange(NET_CHANGE_ADD, x + 2, y, 10, TREE);
			gameFrames(100);
			if (changeSeen(TREE, x + 2, y, &pressed[1]) == 1 && pressed[1]) during = 2;
		}
		if (mapShiftX) shifted++;
	}
	gameFrames(500);
	int kept = changeSeen(TREE, x, y, &pressed[2]), both = changeSeen(TREE, x + 2, y, &pressed[3]);
	pretendChange(NET_CHANGE_RESET, x & ~7, y & ~7, 0, -1);
	gameFrames(100);
	int gone = changeSeen(TREE, x, y, &pressed[4]);
	bool ok = put == 1 && pressed[0] && during == 2 && shifted && mapSwaps > swaps && kept == 1 && pressed[2] && both == 1 && pressed[3] && gone == 0 && !pressed[4];
	fprintf(testOut, "ahead changes ok=%d put=%d,%d during=%d shifted=%d swaps=%ld kept=%d,%d both=%d,%d gone=%d,%d standing=%d at=%d,%d shift=%d,%d\n", ok, put, pressed[0], during, shifted, mapSwaps - swaps, kept, pressed[2], both, pressed[3], gone, pressed[4], standingCount, net_world_x(&net), net_world_y(&net), mapShiftX, mapShiftY);
	fflush(testOut);
	return ok;
}

static bool aheadFocusTest(void) {
	bool ok = aheadChanges();
	int was = radiusIndex;
	mapTestLeastMs = AHEAD_SLOW_MS;
	for (int i = 0; i < 4; i++) { // both view distances in turn, so that whatever changes with time touches both
		radiusIndex = 1 + i % 2;
		ok &= aheadRun("east", 3140, 3255);
		ok &= aheadRun("west", 3255, 3135); // further on there is something in the way
		if (i < 2) ok &= aheadTurns();
	}
	mapTestLeastMs = 0;
	radiusIndex = was;
	fprintf(testOut, "ahead unfair=%d\n", aheadUnfair);
	return ok && aheadUnfair <= 2 && meshCorrupt == 0 && guardDamage == 0;
}
