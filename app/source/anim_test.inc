// Animations must go on during a long walk, however little memory the map builder leaves. Focus "anims". Building with
// EXTRA_CFLAGS=-DRS3DS_LESS_HEAP=<KB> takes that much of the heap away, as a crowded place would.

static long animHeapLeft(void) {
	struct mallinfo info = mallinfo();
	return (long)__ctru_heap_size - (long)info.arena + (long)info.fordblks;
}

// Whether what someone is doing is shown without any movement, since its frames are thought to be empty.
static bool animBlank(const NetNpc* n) {
	return n->hasModel && ((n->moveSeq >= 0 && anim_seq_ready(n->moveSeq) && anim_frame_blank(anim_get_seq(n->moveSeq), n->moveFrame)) ||
		(n->seqId >= 0 && anim_seq_ready(n->seqId) && anim_frame_blank(anim_get_seq(n->seqId), n->seqFrame)));
}

static bool animsFocusTest(void) {
	static const int ROUTE[][2] = {{3222, 3218}, {3234, 3224}, {3233, 3260}, {3238, 3295}, {3215, 3340}, {3211, 3380}, {3211, 3424}, {3183, 3430}, {3165, 3455}, {3165, 3485}};
	enum { STOPS = sizeof(ROUTE) / sizeof(ROUTE[0]) };
	char command[40];
	net_command(&net, "tele 3222 3218 0");
	gameFrames(3000);
	waitForMap(60000);
	long frames = 0, selfBlank = 0, selfStill = 0, othersBlank = 0, least = animHeapLeft(), swaps = mapSwaps, jumps = 0, failsBefore = framesFailed;
	int end = 0;
	const u8* last = NULL;
	long lastChange = nowMs(), longest = 0;
	for (int i = 1; i < STOPS; i++) {
		long asked = 0, moved = nowMs();
		int wasX = 0, wasY = 0;
		while (net.connected) {
			int x = net_world_x(&net), y = net_world_y(&net), dx = ROUTE[i][0] - x, dy = ROUTE[i][1] - y;
			if (abs(dx) + abs(dy) <= 3) break;
			if (x != wasX || y != wasY) moved = nowMs();
			wasX = x;
			wasY = y;
			if (nowMs() - moved > 6000) { // something is in the way
				snprintf(command, sizeof(command), "tele %d %d 0", ROUTE[i][0], ROUTE[i][1]);
				net_command(&net, command);
				jumps++;
				gameFrames(2000);
				break;
			}
			if (nowMs() - asked > 1500) {
				net_walk(&net, x + (dx > 15 ? 15 : dx < -15 ? -15 : dx), y + (dy > 15 ? 15 : dy < -15 ? -15 : dy), false);
				asked = nowMs();
			}
			gameFrames(1);
			frames++;
			long left = animHeapLeft();
			if (left < least) least = left;
			if (animBlank(&net.self)) selfBlank++;
			for (int k = 0; k < net.npcCount; k++) if (animBlank(&net.npcs[k])) othersBlank++;
			// The pose changes all the time while someone walks.
			if (net.self.pose != last || net.self.pathCount == 0) {
				last = net.self.pose;
				lastChange = nowMs();
			} else if (nowMs() - lastChange > longest) longest = nowMs() - lastChange;
			if (nowMs() - lastChange > 1000) selfStill++;
		}
		fprintf(testOut, "anims at %d,%d frames=%ld self_blank=%ld self_still=%ld longest_ms=%ld others_blank=%ld heap_least_kb=%ld failed=%ld swaps=%ld jumps=%ld\n", net_world_x(&net), net_world_y(&net), frames, selfBlank, selfStill, longest, othersBlank, least >> 10, framesFailed - failsBefore, mapSwaps - swaps, jumps);
		fflush(testOut);
	}
	waitForMap(60000);
	long failed = framesFailed - failsBefore;
	forgetAnimations();
	framesTestFail = 10; // and all of them must come back
	for (int t = 0; t < 100; t++) { // long enough for whatever failed to be read again
		gameFrames(100);
		int missing;
		end = animBlank(&net.self) || !anim_frame_ready(anim_get_seq(net.self.moveSeq), net.self.moveFrame, &missing);
		for (int k = 0; k < net.npcCount; k++) end += animBlank(&net.npcs[k]);
	}
	capture(gameScreen(), AUTOTEST_DIR "autotest_anims.bmp");
	bool ok = framesTestFail == 0 && framesFailed - failsBefore >= failed + 10 && anim_seq_ready(net.self.moveSeq) && net.connected && frames > 500 && mapSwaps - swaps >= 3 && selfBlank == 0 && othersBlank == 0 && selfStill == 0 && end == 0;
	fprintf(testOut, "anims ok=%d blank_at_end=%d npcs=%d heap_top_kb=%ld\n", ok, end, net.npcCount, mapJob->heapTopKb);
	return ok;
}
