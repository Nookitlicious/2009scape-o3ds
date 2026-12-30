// Walks round the Grand Exchange, over the edges of maps, and looks whether the world stays in view. Then it takes the world
// away, which has to be noticed, written down and put right. Focus "watch".

static bool watchFocusTest(void) {
	static const int ROUTE[][2] = {{3164, 3466}, {3164, 3492}, {3142, 3488}, {3183, 3492}, {3183, 3460}, {3164, 3440}, {3164, 3470}};
	enum { STOPS = sizeof(ROUTE) / sizeof(ROUTE[0]), ROUNDS = 3 };
	char command[40];
	net_command(&net, "ov rested");
	net_command(&net, "tele 3165 3470 0");
	gameFrames(3000);
	waitForMap(60000);
	for (int k = 0; k < 90; k++) { // each on a tile of their own, since only one of those who share a tile is drawn
		snprintf(command, sizeof(command), "ov one %d %d %d", k % 2 ? 1 : 21, k % 10 * 2 - 9, k / 10 * 2 + 2);
		net_command(&net, command);
		gameFrames(60);
	}
	gameFrames(4000);
	const long swaps = mapSwaps, noRoom = mapNoRoom;
	long jumps = 0;
	for (int i = 0; i < STOPS * ROUNDS && net.connected; i++) {
		const int* to = ROUTE[i % STOPS];
		long asked = 0, moved = nowMs();
		int wasX = 0, wasY = 0;
		while (net.connected) {
			int x = net_world_x(&net), y = net_world_y(&net), dx = to[0] - x, dy = to[1] - y;
			if (abs(dx) + abs(dy) <= 3) break;
			if (x != wasX || y != wasY) moved = nowMs();
			wasX = x;
			wasY = y;
			if (nowMs() - moved > 5000) { // something is in the way
				snprintf(command, sizeof(command), "tele %d %d 0", to[0], to[1]);
				net_command(&net, command);
				jumps++;
				gameFrames(2000);
				break;
			}
			if (nowMs() - asked > 1500) {
				net_walk(&net, x + (dx > 15 ? 15 : dx < -15 ? -15 : dx), y + (dy > 15 ? 15 : dy < -15 ? -15 : dy), true);
				asked = nowMs();
			}
			yaw += 0.02f;
			gameFrames(1);
		}
		fprintf(testOut, "watch at %d,%d swaps=%ld no_room=%ld jumps=%ld players=%d npcs=%d cmd=%.3f most=%.3f cut=%ld draws=%lu empties=%ld blanks=%ld\n", net_world_x(&net), net_world_y(&net), mapSwaps - swaps, mapNoRoom - noRoom, jumps,
			net.playerCount, net.npcCount, commandsLast, cmdPeak, cmdFramesCut, (unsigned long)drawCallsPeak, watchEmpties, watchBlanks);
		fflush(testOut);
		if (i == 1) capture(gameScreen(), AUTOTEST_DIR "autotest_watch_ge.bmp");
	}
	waitForMap(60000);
	const bool steady = net.connected && mapSwaps - swaps >= 3 && watchEmpties == 0 && watchBlanks == 0 && watchRebuilds == 0;
	watchTestLost = true;
	for (int t = 0; t < 60 && !watchRebuild && !watchRebuilds; t++) {
		if (t == 10) capture(gameScreen(), AUTOTEST_DIR "autotest_watch_lost.bmp");
		gameFrames(100);
	}
	watchTestLost = false;
	gameFrames(3000);
	const bool found = watchEmpties == 1 && watchRebuilds == 1, back = trisOfMap > 0;
	capture(gameScreen(), AUTOTEST_DIR "autotest_watch_back.bmp");
	// Both tries at a map fail, which used to leave nothing on screen until the server named another area.
	mapTestFail = mapTestFailBoth = true;
	net_command(&net, "tele 3222 3218 0");
	bool gone = false;
	for (int t = 0; t < 300 && !(gone && mapVisible() && mapLoaded); t++) {
		if (mapFailedAt) gone = true;
		gameFrames(100);
	}
	gameFrames(1000);
	const bool again = gone && !mapFailedAt && mapLoaded && trisOfMap > 0;
	const bool ok = steady && found && back && again;
	fprintf(testOut, "watch failed_twice seen=%d again=%d\n", gone, again);
	fprintf(testOut, "watch ok=%d steady=%d found=%d back=%d empties=%ld blanks=%ld rebuilds=%ld\n", ok, steady, found, back, watchEmpties, watchBlanks, watchRebuilds);
	return ok;
}

// Short teleports, turns and long ones, by chance but the same each time, while maps are being built. Says how long there was
// no ground under the player or nothing of the map was drawn. Focus "roam".
static bool roamFocusTest(void) {
	char command[40];
#ifndef RS3DS_ROAM_SEED
#define RS3DS_ROAM_SEED 12345
#endif
	u32 dice = RS3DS_ROAM_SEED;
	watchTestOnly = true;
	net_command(&net, "ov rested");
	net_command(&net, "tele 3165 3470 0");
	gameFrames(3000);
	waitForMap(60000);
	long longest = 0, times = 0, total = 0;
	for (int i = 0; i < 70 && net.connected; i++) {
		dice = dice * 1103515245u + 12345u;
		const int what = dice >> 16 & 3, x = net_world_x(&net), y = net_world_y(&net);
		int toX = 3165, toY = 3470;
		dice = dice * 1103515245u + 12345u;
		int dx = (int)(dice >> 16 & 127) % 91 - 45;
		dice = dice * 1103515245u + 12345u;
		int dy = (int)(dice >> 16 & 127) % 91 - 45;
		if (abs(x + dx - 3165) < 90 && abs(y + dy - 3470) < 90) toX = x + dx, toY = y + dy;
		const long rebuilds = net.rebuilds;
		if (what == 0) net_walk(&net, x + (dx > 15 ? 15 : dx < -15 ? -15 : dx), y + (dy > 15 ? 15 : dy < -15 ? -15 : dy), true);
		else {
			snprintf(command, sizeof(command), "tele %d %d 0", toX, toY);
			net_command(&net, command);
		}
		dice = dice * 1103515245u + 12345u;
		const long wait = 800 + (long)(dice >> 16 & 7) * 900, start = nowMs();
		long since = 0, most = 0;
		while (nowMs() - start < wait || since) {
			gameFrames(1);
			const bool bare = trisOfMap == 0 || !mapHasPlayer();
			if (!bare) since = 0;
			else if (!since) since = nowMs();
			if (since && nowMs() - since > most) most = nowMs() - since;
			if (most > 40000) break;
		}
		if (!most) continue;
		times++;
		total += most;
		fprintf(testOut, "roam %d what=%d from %d,%d to %d,%d area_new=%ld bare_ms=%ld kept=%d-%d,%d-%d chunks=%lu thread=%d swaps=%ld pauses=%ld\n", i, what, x, y, net_world_x(&net), net_world_y(&net), net.rebuilds - rebuilds, most, keptMinX, keptMaxX, keptMinY, keptMaxY,
			(unsigned long)chunkCount, mapThread != NULL, mapSwaps, mapPauses);
		fflush(testOut);
		if (most > longest) longest = most;
		if (most > 40000) break;
	}
	watchTestOnly = false;
	const bool ok = net.connected && longest < 14000 && watchEmpties == 0; // as long as the slowest map takes, after which it has to be there
	fprintf(testOut, "roam ok=%d times=%ld longest_ms=%ld total_ms=%ld empties=%ld blanks=%ld\n", ok, times, longest, total, watchEmpties, watchBlanks);
	return ok;
}
