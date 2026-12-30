// What the server changes must stay as the map moves along. The rest of this test in the usual version is about maps that are
// built ahead, which are not made here. Focus "ahead".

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
	bool pressed[5] = {0};
	pretendChange(NET_CHANGE_ADD, x, y, 10, TREE);
	gameFrames(100);
	int put = changeSeen(TREE, x, y, &pressed[0]);
	long swaps = mapSwaps;
	int during = 0, shifted = 0;
	for (int t = 0; t < 40000 && (mapSwaps < swaps + 1 || net_world_x(&net) < 3235); t += 100) {
		if (t % 1500 == 0) net_walk(&net, net_world_x(&net) + 15, 3525, true);
		gameFrames(100);
		if (mapThread && !mapJob->more && !during) { // a change while a map is built is shown as soon as its models are read
			during = 1;
			pretendChange(NET_CHANGE_ADD, x + 2, y, 10, TREE);
			gameFrames(400);
			if (changeSeen(TREE, x + 2, y, &pressed[1]) == 1 && pressed[1]) during = 2;
		}
		if (mapShiftX) shifted++;
	}
	gameFrames(500);
	int kept = changeSeen(TREE, x, y, &pressed[2]), both = changeSeen(TREE, x + 2, y, &pressed[3]);
	pretendChange(NET_CHANGE_RESET, x & ~7, y & ~7, 0, -1);
	gameFrames(100);
	int gone = changeSeen(TREE, x, y, &pressed[4]);
	bool ok = put == 1 && pressed[0] && during && shifted && mapSwaps > swaps && kept == 1 && pressed[2] && both == 1 && pressed[3] && gone == 0 && !pressed[4];
	fprintf(testOut, "ahead changes ok=%d put=%d,%d during=%d shifted=%d swaps=%ld kept=%d,%d both=%d,%d gone=%d,%d standing=%d at=%d,%d shift=%d,%d\n", ok, put, pressed[0], during, shifted, mapSwaps - swaps, kept, pressed[2], both, pressed[3], gone, pressed[4], standingCount, net_world_x(&net), net_world_y(&net), mapShiftX, mapShiftY);
	fflush(testOut);
	return ok;
}

static bool aheadFocusTest(void) {
	return aheadChanges() && meshCorrupt == 0 && guardDamage == 0;
}
