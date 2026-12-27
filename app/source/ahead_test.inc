// Running a long way must never bring the player to where the land ends, however slowly maps are built. Focus "ahead".

#define AHEAD_SLOW_MS 8000 // what a real 3DS may need for one map

static int landLeft(int wayX, int wayY) {
	int x = net.localX + mapShiftX, y = net.localY + mapShiftY;
	return wayX > 0 ? keptMaxX - x : wayX < 0 ? x - keptMinX : wayY > 0 ? keptMaxY - y : y - keptMinY;
}

static bool aheadRun(const char* name, int fromX, int fromY, int toX, int toY) {
	char command[40];
	gameFrames(6000); // so that nobody is still walking when they arrive
	snprintf(command, sizeof(command), "tele %d %d 0", fromX, fromY);
	net_command(&net, command);
	gameFrames(3000);
	fprintf(testOut, "ahead came to %d\n", net_world_x(&net));
	waitForMap(60000);
	gameFrames(500);
	fprintf(testOut, "ahead starts at %d, wanted %d, left=%d building=%d\n", net_world_x(&net), fromX, (int)landLeft((toX > fromX) - (toX < fromX), 0), mapThread != NULL);
	int wayTestX = (toX > fromX) - (toX < fromX), wayTestY = (toY > fromY) - (toY < fromY);
	long swaps = mapSwaps, pauses = mapPauses, noRoom = mapNoRoom, rebuilds = net.rebuilds, start = nowMs(), asked = 0, frames = 0;
	int least = 1000, leastAt = 0, startX = net_world_x(&net), startY = net_world_y(&net), short20 = 0;
	double worst = 0;
	while (nowMs() - start < 150000) {
		int x = net_world_x(&net), y = net_world_y(&net);
		if (abs(x - toX) + abs(y - toY) <= 2) break;
		if (nowMs() - asked > 1500) {
			int stepX = toX - x, stepY = toY - y;
			if (abs(stepX) > 18) stepX = stepX > 0 ? 18 : -18;
			if (abs(stepY) > 18) stepY = stepY > 0 ? 18 : -18;
			net_walk(&net, x + stepX, y + stepY, true);
			asked = nowMs();
		}
		u64 tick = svcGetSystemTick();
		gameFrames(1);
		double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
		if (ms > worst) worst = ms;
		frames++;
		int left = landLeft(wayTestX, wayTestY);
		if (left < RADII[radiusIndex]) short20++;
		if (left < least) {
			least = left;
			leastAt = wayTestX ? net_world_x(&net) : net_world_y(&net);
		}
	}
	int went = abs(net_world_x(&net) - startX) + abs(net_world_y(&net) - startY);
	long ms = nowMs() - start;
	waitForMap(60000);
	bool ok = went > 100 && least >= RADII[radiusIndex] && mapPauses == pauses;
	fprintf(testOut, "ahead %s ok=%d went=%d in_ms=%ld least_left=%d at=%d short_frames=%d of %ld view=%d swaps=%ld server_asked=%ld pauses=%ld no_room=%ld worst_frame=%.0f corrupt=%ld\n# %s\n", name, ok, went, ms, least, leastAt, short20, frames, RADII[radiusIndex],
		mapSwaps - swaps, net.rebuilds - rebuilds, mapPauses - pauses, mapNoRoom - noRoom, worst, meshCorrupt, loadReport);
	fflush(testOut);
	return ok;
}

// Back and forth, turning at the worst moments, to the side as well.
static bool aheadTurns(void) {
	static const int LEGS[][2] = {{30, 0}, {-34, 0}, {40, 0}, {-20, 0}, {25, 0}, {-60, 0}, {60, 0}, {0, 0}, {-45, 0}};
	net_command(&net, "tele 3200 3525 0");
	gameFrames(3000);
	waitForMap(60000);
	int least = 1000, most = 0, frames = 0, bad = 0;
	long swaps = mapSwaps, cancels = mapCancels, pauses = mapPauses;
	double worst = 0;
	for (u32 i = 0; i < sizeof(LEGS) / sizeof(LEGS[0]); i++) {
		int toX = net_world_x(&net) + LEGS[i][0], toY = net_world_y(&net) + LEGS[i][1];
		long start = nowMs(), asked = 0;
		while (nowMs() - start < (LEGS[i][0] ? 25000 : 12000)) {
			int dx = toX - net_world_x(&net), dy = toY - net_world_y(&net);
			if (LEGS[i][0] && abs(dx) + abs(dy) <= 2) break;
			if (LEGS[i][0] && (u32)nowMs() - (u32)asked > 1500) {
				net_walk(&net, net_world_x(&net) + (dx > 18 ? 18 : dx < -18 ? -18 : dx), toY, true);
				asked = nowMs();
			}
			u64 tick = svcGetSystemTick();
			gameFrames(1);
			double ms = (svcGetSystemTick() - tick) / (double)CPU_TICKS_PER_MSEC;
			if (ms > worst) worst = ms;
			int left = landLeft(1, 0), other = landLeft(-1, 0);
			if (other < left) left = other;
			if (left < least) least = left;
			if (left < RADII[radiusIndex]) bad++;
			frames++;
		}
		most = i + 1;
	}
	bool ok = least >= RADII[radiusIndex] - 4 && mapPauses == pauses; // someone who never stops turning may outrun it a little
	fprintf(testOut, "ahead turns ok=%d legs=%d least_left=%d short_frames=%d of %d swaps=%ld cancels=%ld worst_frame=%.0f at=%d,%d\n", ok, most, least, bad, frames, mapSwaps - swaps, mapCancels - cancels, worst, net_world_x(&net), net_world_y(&net));
	fflush(testOut);
	return ok;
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
	for (int t = 0; t < 40000 && (mapSwaps < swaps + 2 || net_world_x(&net) < 3235); t += 100) {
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
	bool ok = put == 1 && pressed[0] && during == 2 && shifted && mapSwaps >= swaps + 2 && kept == 1 && pressed[2] && both == 1 && pressed[3] && gone == 0 && !pressed[4];
	fprintf(testOut, "ahead changes ok=%d put=%d,%d during=%d shifted=%d swaps=%ld kept=%d,%d both=%d,%d gone=%d,%d standing=%d at=%d,%d shift=%d,%d\n", ok, put, pressed[0], during, shifted, mapSwaps - swaps, kept, pressed[2], both, pressed[3], gone, pressed[4], standingCount, net_world_x(&net), net_world_y(&net), mapShiftX, mapShiftY);
	fflush(testOut);
	return ok;
}

static bool aheadFocusTest(void) {
	bool changes = aheadChanges();
	mapTestLeastMs = AHEAD_SLOW_MS;
	bool ok = aheadRun("east", 3140, 3525, 3255, 3525);
	ok &= aheadRun("west", 3255, 3525, 3085, 3525);
	ok &= aheadTurns();
	mapTestLeastMs = 0;
	return ok && changes && meshCorrupt == 0 && guardDamage == 0;
}
