// Feet on bridges, on floors built like them, on rugs, and dropped items on furniture.

static bool floorPlace(const char* name, int x, int y, int kind) {
	char command[40], path[80];
	snprintf(command, sizeof(command), "tele %d %d 0", x, y);
	overCommand(command, 7000);
	int tx = net.localX + mapShiftX, ty = net.localY + mapShiftY;
	const TerrainScene* t = &scene.terrain;
	bool bridge = t->flags[1][tx][ty] & 2;
	int below = -t->heights[0][tx][ty], above = -t->heights[1][tx][ty], feet = (int)roundf(standHeight(net.plane, net.localX + 0.5f, net.localY + 0.5f) * 128.0f);
	int plain = (int)roundf(groundHeight(net.plane, net.localX + 0.5f, net.localY + 0.5f) * 128.0f), rugs = 0, shelves = 0, items = 0;
	for (int i = 0; i < SCENE_SIZE; i++) for (int j = 0; j < SCENE_SIZE; j++) {
		rugs += t->footing[0][i][j] != 0;
		shelves += t->shelf[0][i][j] != 0;
	}
	for (int i = 0; i < groundPileCount; i++) {
		int px = groundPiles[i].x + mapShiftX, py = groundPiles[i].y + mapShiftY;
		if (px >= 0 && py >= 0 && px < SCENE_SIZE && py < SCENE_SIZE && t->shelf[levelUnderfoot(net.plane, px, py)][px][py]) items++;
	}
	snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_floor_%s.bmp", name);
	float asked = pitch, near = zoom;
	pitch = 220 * CAMERA_TURN;
	zoom = 6;
	gameFrames(1500);
	capture(GFX_TOP, path);
	pitch = asked;
	zoom = near;
	int own = (int)roundf(playerViewH * 128.0f);
	fprintf(testOut, "floor %s at=%d,%d bridge=%d below=%d above=%d plain=%d feet=%d player=%d rugs=%d shelves=%d items_on_them=%d\n", name, net_world_x(&net), net_world_y(&net), bridge, below, above, plain, feet, own, rugs, shelves, items);
	fflush(testOut);
	if (abs(own - feet) > 1) return false;
	if (kind == 0) return bridge && plain > below && abs(plain - above) < 40;
	if (kind == 1) return feet > plain;
	return items > 0;
}

static bool floorTest(void) {
	overHome();
	bool bridge = floorPlace("bridge", 3237, 3262, 0), exchange = floorPlace("exchange", 3165, 3485, 0);
	bool rug = floorPlace("rug", 3185, 3437, 1), table = floorPlace("table", 3208, 3213, 2);
	overCommand("tele 3222 3218 0", 5000);
	fprintf(testOut, "floors bridge=%d exchange=%d rug=%d table=%d damage=%ld\n", bridge, exchange, rug, table, meshCorrupt);
	return bridge && exchange && rug && table && meshCorrupt == 0;
}

// The slabs of the bridge at Lumbridge stay when the server puts "nothing" on them, and go when it takes them away.
static int slabsSeen(void) {
	int seen = 0;
	for (u32 i = 0; i < mesh.objectCount; i++) {
		const MeshObject* o = &mesh.objects[i];
		if (o->id == 33905 && o->layer == 3 && !alreadyHidden(o)) seen++;
	}
	return seen;
}

static bool slabTest(void) {
	overHome();
	overCommand("tele 3248 3225 0", 9000);
	int before = slabsSeen();
	overCommand("ov nothing 3245 3226 7", 3000);
	int after = slabsSeen();
	capture(GFX_TOP, AUTOTEST_DIR "autotest_slabs.bmp");
	overCommand("ov gone 3245 3226 2", 3000);
	int taken = slabsSeen();
	fprintf(testOut, "slabs before=%d after=%d taken=%d damage=%ld\n", before, after, taken, meshCorrupt);
	return before == 22 && after == before && taken == before - 2 && meshCorrupt == 0;
}

// Sergeant Damien's event: his head has to fit its place while he talks, and the exercise he wants has to be seen on its
// board. Then what lies flat on the ground: his mats, the tutors' circles and the circle of the home teleport.
static int pictureEdge(const u32* p, int size) {
	int found = 0;
	for (int i = 0; i < size; i++) found += (p[i] != 0) + (p[(size - 1) * size + i] != 0) + (p[i * size] != 0) + (p[i * size + size - 1] != 0);
	return found;
}

static void groundShot(const char* name, float near, int turns) {
	char path[80];
	float asked = pitch, askedZoom = zoom, askedYaw = yaw;
	for (int i = 0; i < turns; i++) {
		pitch = (i & 1 ? 200 : 330) * CAMERA_TURN;
		zoom = near;
		yaw = i * 1.1f;
		gameFrames(700);
		snprintf(path, sizeof(path), AUTOTEST_DIR "autotest_drill_%s%d.bmp", name, i);
		capture(GFX_TOP, path);
	}
	pitch = asked;
	zoom = askedZoom;
	yaw = askedYaw;
}

static bool drillTest(void) {
	overCommand("tele 3222 3218 0", 6000);
	char command[64];
	snprintf(command, sizeof(command), "revent -p %s -e DRILL_DEMON", username);
	net_command(&net, command);
	int edge = -1, board = -1, red = 0;
	bool item = false, cleared = false;
	for (int t = 0; t < 400 && !item; t++) {
		gameFrames(100);
		if (!dialogActive()) continue;
		if (headShown() && headDrawnFrame >= 0 && edge < 0 && net.headNpc == 2790) {
			gameFrames(600);
			edge = pictureEdge(headPixels, HEAD_SIZE);
			dialogShot(AUTOTEST_DIR "autotest_drill_head.bmp");
			fprintf(testOut, "drill head seq=%d edge=%d\n", headSeq, edge);
		}
		for (int i = 0; i < dialogTileCount; i++) if (dialogTiles[i].id >= 10946 && dialogTiles[i].id <= 10949) {
			item = true;
			board = dialogTiles[i].id;
		}
		if (!item && !dialogWaiting) {
			dialogPressFirst();
			gameFrames(500);
		}
	}
	gameFrames(1000);
	cleared = item && !headShown();
	const CachedIcon* icon = item ? findIcon(board, iconStack(board, 1)) : NULL;
	for (int i = 0; icon && i < ICON_W * ICON_H; i++) {
		u32 p = icon->pixels[i];
		red += (p >> 16 & 255) > (p >> 8 & 255) * 2 + 40;
	}
	dialogReport("drill");
	dialogShot(AUTOTEST_DIR "autotest_drill_item.bmp");
	for (int t = 0; t < 20 && dialogActive(); t++) {
		if (!dialogWaiting) dialogPressFirst();
		gameFrames(300);
	}
	groundShot("mats", 7, 4);
	fprintf(testOut, "drill edge=%d board=%d red=%d cleared=%d\n", edge, board, red, cleared);
	fflush(testOut);
	return edge >= 0 && edge < 6 && red > 25 && cleared;
}

static bool circlesTest(void) {
	overCommand("tele 3210 3252 0", 7000);
	groundShot("melee", 7, 4);
	overCommand("tele 3213 3254 0", 3000);
	groundShot("magic", 7, 4);
	overCommand("tele 3222 3218 0", 5000);
	net_command(&net, "gfx 1703");
	int drawn = 0;
	for (int t = 0; t < 40 && !drawn; t++) {
		gameFrames(50);
		drawn = effectDraws;
	}
	pitch = 330 * CAMERA_TURN;
	zoom = 6;
	gameFrames(300);
	capture(GFX_TOP, AUTOTEST_DIR "autotest_drill_home.bmp");
	fprintf(testOut, "circles effect=%d id=%d\n", drawn, net.self.effectId);
	return drawn > 0;
}
