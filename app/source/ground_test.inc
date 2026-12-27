// Items on the ground must stay when the map around the player is built again. Focus "ground". The place is Lumbridge kitchen.

typedef struct { int id, x, y; bool model; } KitchenItem;

static int kitchenItems(KitchenItem* out, int max) {
	int count = 0;
	for (int i = 0; i < net.groundCount && count < max; i++) {
		const NetGround* g = &net.ground[i];
		int x = (net.zoneX - 6) * 8 + g->x, y = (net.zoneY - 6) * 8 + g->y;
		if (g->plane != 0 || x < 3205 || x > 3213 || y < 3209 || y > 3218) continue;
		bool drawn = false;
		for (int k = 0; k < groundPileCount; k++) {
			const NpcModel* m = groundPiles[k].x == g->x && groundPiles[k].y == g->y ? findNpcModel(groundPiles[k].key) : NULL;
			if (m && m->indexCount) drawn = true;
		}
		out[count++] = (KitchenItem){g->id, x, y, drawn};
	}
	return count;
}

static bool kitchenSame(const char* label, const KitchenItem* want, int wanted) {
	KitchenItem now[32];
	int count = kitchenItems(now, 32), found = 0, models = 0;
	for (int i = 0; i < wanted; i++)
		for (int k = 0; k < count; k++) if (now[k].id == want[i].id && now[k].x == want[i].x && now[k].y == want[i].y) {
			found++;
			break;
		}
	for (int k = 0; k < count; k++) models += now[k].model;
	bool ok = wanted > 0 && count == wanted && found == wanted && models == wanted;
	fprintf(testOut, "ground %s ok=%d items=%d of %d in_place=%d models=%d all=%d rebuilds=%ld at=%d,%d,%d\n", label, ok, count, wanted, found, models, net.groundCount, net.rebuilds, net_world_x(&net), net_world_y(&net), net.plane);
	fflush(testOut);
	return ok;
}

static void groundGo(const char* command) {
	net_command(&net, command);
	gameFrames(3000);
	waitForMap(60000);
	gameFrames(1500);
}

static bool groundFocusTest(void) {
	KitchenItem fresh[32];
	groundGo("tele 2965 3380 0");
	groundGo("tele 3212 3214 0");
	int wanted = kitchenItems(fresh, 32), all = net.groundCount;
	bool ok = kitchenSame("fresh", fresh, wanted);
	groundGo("tele 2965 3380 0");
	ok &= net.groundCount < all;

	// On foot, from where the kitchen can only just be reached without a new map.
	groundGo("tele 3240 3219 0");
	ok &= kitchenSame("from_afar", fresh, wanted);
	long rebuilds = net.rebuilds;
	net_walk(&net, 3215, 3219, 0);
	for (int t = 0; t < 40000 && net.rebuilds == rebuilds; t += 100) gameFrames(100);
	bool walked = net.rebuilds == rebuilds + 1;
	fprintf(testOut, "ground walked=%d\n", walked);
	ok &= walked;
	gameFrames(300);
	ok &= kitchenSame("just_rebuilt", fresh, wanted);
	waitForMap(60000);
	gameFrames(1500);
	ok &= kitchenSame("walked_there", fresh, wanted);

	// There and back a few times: none may be lost, or come twice.
	for (int i = 0; i < 3; i++) {
		groundGo("tele 3250 3214 0");
		groundGo("tele 3212 3214 0");
	}
	ok &= kitchenSame("back_and_forth", fresh, wanted);
	fprintf(testOut, "ground total=%d fresh=%d\n", net.groundCount, all);
	ok &= net.groundCount == all;
	yaw = 0;
	pitch = 0.9f;
	zoom = 9.0f;
	groundGo("tele 3209 3213 0");
	capture(gameScreen(), AUTOTEST_DIR "autotest_ground_kept.bmp");

	// One that was carried over must still go when it is taken.
	const int POT = 1931;
	const KitchenItem* pot = NULL;
	for (int i = 0; i < wanted; i++) if (fresh[i].id == POT) pot = &fresh[i];
	bool taken = false;
	if (pot) {
		int before = net.groundCount;
		net_ground_action(&net, 2, POT, pot->x, pot->y);
		for (int t = 0; t < 8000 && findInBag(POT) < 0; t += 100) gameFrames(100);
		gameFrames(1000);
		taken = findInBag(POT) >= 0 && net.groundCount == before - 1;
	}
	fprintf(testOut, "ground taken=%d\n", taken);
	return ok && taken && guardDamage == 0;
}
