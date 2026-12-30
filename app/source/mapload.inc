// Builds the map. Long before the player gets to the edge of it, the next one is built on another processor core while the
// old one stays on screen, and the two change places in one frame. Both share the mesh pool: the old map is first trimmed to what can
// be seen near the player and packed at the start, a little in each frame, and the new one is built behind it.
//
// The server only names a new area when some 24 tiles are left, and a player can run that far while a map is built. So the
// game does not wait for it: a map is made where the player is going, and need not have its middle where the server's area
// has it. The server's coordinates are used for everything but the map itself, which is drawn with an offset.

#define MAP_THREAD_STACK (64 * 1024)
#define MAP_EARLY 33       // tiles past the view distance that must be left ahead of someone who runs, at most, or the next map is begun
#define MAP_EARLY_WALK 20  // the same for someone who walks, with some to spare in case they start to run
#define MAP_ASIDE 20       // and to the sides of someone on the move
#define MAP_GAIN 8         // a new map must reach this much further, or it is not worth making
#define MAP_STILL 24       // the same all round someone who stands still, since they may go any way next
#define MAP_COVER 2        // what there must be behind someone who is going the other way
#define MAP_RUN_MS 300     // for one tile
#define MAP_ROOM_ALWAYS_ENOUGH (34u * 1024 * 1024) // the largest map in the game is 33.4 MB
#define MAP_SETTLE_BYTES (768u * 1024) // of a map that move down in one frame
#define MAP_RESTING_BYTES (384u * 1024) // and while the GPU waits for it
#define MAP_HEAP_BUSY (17u * 1024 * 1024) // the builder needs up to 24 MB of the 56, so above this animations out of use are dropped first
#define MAP_NO_MEMORY -31
#define ANIMS_KEPT_MS 30000 // the others would only be read again, when there is the least room for it

typedef struct {
	Scene scene;
	Mesh mesh;
	PickObject* picks;
	RoofMap* roof;
	MovingSet moving;
	SceneSound* sounds;
	int soundCount;
	SceneState* states;
	int stateCount;
	MapLights* lights;
	int32_t varps[NET_MAX_VARPS]; // as they were when the build began, since they can change under it
	Minimap minimap;
	int pickCount;
	int zoneX, zoneY, keyCount;
	int32_t keys[NET_MAX_REGIONS][4];
	int32_t pieces[SCENE_LEVELS][WORLD_ZONES][WORLD_ZONES];
	bool useKeys, inPieces;
	bool behind; // the old map is still there, and it gets the rest of the pool once that is out of the way
	bool askedMore;
	bool asked; // the server has named a new area, so there must be a map soon
	u8* pool;
	size_t poolSize;
	WorldTiming timing;
	long minimapMs, meshMs, totalMs, heapKb, heapTopKb;
	long heapFreeKb, heapLargestKb; // in all, and in one piece, which is only looked at when it failed
	int rc, core;
	volatile int done;
} MapJob;

static MapJob* mapJob = NULL;
static Thread mapThread = NULL; // set while a map is being built in the background
static LightLock cacheLock;
static bool mapLoaded = false;
static Minimap minimap;       // every floor of the map on screen
static int minimapFloor = -1; // the one in mapImage
static int mapZoneX, mapZoneY;     // the zone the map on screen was built for
static int coordZoneX, coordZoneY; // the zone that picks and the player's view position are measured from
static bool mapInPieces = false; // the map on screen is a private area, made of these
static int32_t mapPieces[SCENE_LEVELS][WORLD_ZONES][WORLD_ZONES];
static int mapShiftX = 0, mapShiftY = 0; // added to a local tile to find it in the map on screen
static int keptMinX, keptMinY, keptMaxX, keptMaxY; // the part of the map on screen that is still there, in its own tiles
static bool mapAsked = false; // the server named a new area, and the map on screen will not do for it
static long mapTestLeastMs = 0; // for the self-test: a map built in the background takes at least this long
static size_t mapFullSize = 0;  // of the last map, before anything was cut from it
static bool mapTight = false;   // the last one had no room, so more of the old map has to go
static long mapDoneAt = 0;      // when the one being built was finished, if it was not needed at once
#define MAP_HOLD_MS 10000       // then it is kept for this long, in case the player goes on that way
static bool mapTightest = false; // no more could be cut from the old map for the one being built
static volatile int mapRoomAsked = 0; // the builder needs room, or more of it, and may wait: 1 until it has it
static bool changesDue = false; // the server's changes are to be done in this frame
static bool mapRoomComes = false; // all that may be cut for that was, and it is only left to move the rest out of the way
static int mapBuiltForX = 0, mapBuiltForY = 0; // the way the player went when the one being built was begun
static bool mapTurned = false;  // the build going on was already begun again once
static bool settling = false;   // the map on screen is being moved to the start of the pool
static u32 settleChunk;
static size_t settleUsed;
static bool settleStuck = false; // the next chunk can only be moved while the GPU rests
static bool mapTestFail = false; // for the self-test: the next build says it ran out of room
static bool mapTestFailBoth = false; // and so does the second try
static long mapFailedAt = 0; // when the game was left without a map, or 0
#define MAP_RETRY_MS 5000
static long mapStartedAt = 0, mapTrimMs = 0, mapFrameMaxAt = 0;
static long mapUsualMs = 8000; // what the last map took, for a guess at the next
static u32 mapPausedAt = 0; // when the last loading pause ended
#define MAP_ARRIVE_MS 3000 // the characters of a new place are loaded first, unless the player is off already
static long mapRooms = 0; // how often a builder was given more room
static long mapSwaps = 0, mapPauses = 0, mapCancels = 0, mapNoRoom = 0;
static double mapFrameMax = 0, mapFrameSum = 0;
static long mapFrames = 0;
static u64 mapFrameTick = 0;

static void resetChanges(void);
static void changesWait(void);
static void changesForget(void);
static void changesLeave(void);
static bool roofInit(void);
static bool roofStale;
static void movingInstall(MovingSet* from);
static void movingClear(void);
static void movingTrimmed(void);
static void audioInstall(const SceneSound* from, int count);
static void statesInstall(SceneState* from, int count);
static void audioMakeRoom(void);
static void audioResume(void);
static RoofMap* roofMap;
static void waitForGpu(void);
static void shadowsInstall(const TerrainScene* t, bool pieces);
static void shadowsFill(void);
static void shadowsBuild(const Mesh* m, const TerrainScene* t);
static void shadowsListObjects(void);
static void lampsInstall(MapLights* from);
static bool airJump;

static volatile int gameWantsCache = 0, loaderWantsCache = 0, soundWantsCache = 0;
static long cacheWaitMax = 0; // the longest the game has waited for another thread, in ms

// The lock alone does not take turns: the builder reads so often that it would get it back every time.
// The game goes first, then the loader of characters, then sound, then the builder.
static void cacheLockHook(int lock) {
	if (!lock) {
		LightLock_Unlock(&cacheLock);
		return;
	}
	if (cacheRank == 2) {
		while (gameWantsCache || loaderWantsCache || soundWantsCache) svcSleepThread(200 * 1000LL);
		LightLock_Lock(&cacheLock);
		return;
	}
	if (cacheRank == 3) {
		soundWantsCache = 1;
		while (gameWantsCache || loaderWantsCache) svcSleepThread(200 * 1000LL);
		LightLock_Lock(&cacheLock);
		soundWantsCache = 0;
		return;
	}
	if (cacheRank == 1) {
		loaderWantsCache = 1;
		while (gameWantsCache) svcSleepThread(200 * 1000LL);
		LightLock_Lock(&cacheLock);
		loaderWantsCache = 0;
		return;
	}
	if (!mapThread && !loaderThread) {
		LightLock_Lock(&cacheLock);
		return;
	}
	long t0 = nowMs();
	gameWantsCache = 1;
	LightLock_Lock(&cacheLock);
	gameWantsCache = 0;
	long waited = nowMs() - t0;
	if (waited > cacheWaitMax) cacheWaitMax = waited;
}

// Everything is set aside once at the start, so a build never has to find large blocks in a broken-up heap.
static int mapMoreRoom(Mesh* m);

static bool mapLoadInit(void) {
	LightLock_Init(&cacheLock);
	js5_lock_hook = cacheLockHook;
	mesh_room_hook = mapMoreRoom;
	scene_varbit_hook = cs2_varbit_in;
	mapJob = calloc(1, sizeof(MapJob));
	pickList = malloc(sizeof(PickObject) * MAX_PICK_OBJECTS);
	mapImage = calloc(MAP_TILES_PX * MAP_TILES_PX, sizeof(u16));
	if (!mapJob || !pickList || !mapImage) return false;
	mapJob->picks = malloc(sizeof(PickObject) * MAX_PICK_OBJECTS);
	return roofInit() && mapJob->picks && mesh_work_init() == 0 && terrain_reserve() == 0;
}

static int loadingStep = 0;
static bool loadingMap = false; // the player waits for this one, with nothing else to look at
static long loadingClock(void);

// On the thread that builds. Returns false if the map is not wanted any more.
static bool mapRoomWait(void) {
	while (mapRoomAsked == 1) {
		if (world.cancel) return false;
		svcSleepThread(2 * 1000000LL);
	}
	__dmb();
	return true;
}

// The largest block that could be had now, which can be far less than all that is free.
static long heapLargestKb(void) {
	size_t least = 0, most = __ctru_heap_size;
	while (most - least > 4096) {
		const size_t middle = (least + most) / 2;
		void* volatile p = malloc(middle); // or the compiler leaves it out
		free(p);
		if (p) least = middle;
		else most = middle;
	}
	return (long)(least >> 10);
}

// Runs on either core. It touches nothing the game is using: only the job, the cache behind its lock, and free pool.
static void mapJobRun(MapJob* job) {
	long t0 = nowMs();
	free(job->sounds);
	job->sounds = NULL;
	free(job->states);
	job->states = NULL;
	if (job->lights) free(job->lights->lamps);
	free(job->lights);
	job->lights = NULL;
	memset(&job->timing, 0, sizeof(job->timing));
	job->minimapMs = job->meshMs = 0;
	job->mesh.poolUsed = 0;
	model_short = 0;
	job->rc = world_build_zone(&world, &job->scene, job->zoneX, job->zoneY, job->useKeys ? (const int32_t (*)[4])job->keys : NULL, job->keyCount,
		job->inPieces ? (const int32_t (*)[WORLD_ZONES][WORLD_ZONES])job->pieces : NULL, loadingMap ? loadingClock : nowMs, &job->timing);
	if (job->rc == 0 && job->behind && model_short) job->rc = MAP_NO_MEMORY; // some of it is missing, and the old map is still there
	if (job->rc == 0) {
		long t1 = nowMs();
		job->pickCount = pick_build(&job->scene, job->picks, MAX_PICK_OBJECTS);
		minimap_build(&job->minimap, &job->scene);
		long t2 = nowMs();
		if (loadingMap) loadingTo("Building the scenery", NULL, 90);
		if (job->behind && !mapRoomWait()) job->rc = WORLD_CANCELLED; // it has no part of the pool, and must not write to it
		else job->rc = mesh_build(&job->mesh, &job->scene, world.palette, job->pool, job->poolSize);
		moving_free(&job->moving);
		if (job->rc == 0) {
			roof_build(job->roof, &job->scene);
			shadowsBuild(&job->mesh, &job->scene.terrain);
			moving_collect(&job->moving, &job->scene, &job->mesh, world.palette, -1);
		}
		job->minimapMs = t2 - t1;
		job->meshMs = nowMs() - t2;
	}
	struct mallinfo info = mallinfo();
	job->heapKb = (long)(info.uordblks >> 10);
	job->heapTopKb = (long)(info.arena >> 10); // the most the heap has ever grown to
	job->heapFreeKb = (long)((__ctru_heap_size - (size_t)info.arena + (size_t)info.fordblks) >> 10);
	job->heapLargestKb = job->rc == 0 || job->rc == WORLD_CANCELLED ? 0 : heapLargestKb();
	job->soundCount = job->scene.soundCount;
	job->sounds = job->scene.sounds; // taken over, for the game to pick up
	job->scene.sounds = NULL;
	job->stateCount = job->scene.stateCount;
	job->states = job->scene.states;
	job->scene.states = NULL;
	job->lights = job->scene.terrain.lights;
	job->scene.terrain.lights = NULL;
	scene_free(&job->scene);
	job->totalMs = nowMs() - t0;
}

static void mapLog(const MapJob* job) {
	char how[24] = "built";
	if (job->rc) snprintf(how, sizeof(how), "FAILED %d", job->rc);
	logLine("map %d,%d%s: %s, %ld ms, %.1f MB, heap %ld KB", job->zoneX, job->zoneY, job->inPieces ? " (private)" : "", how, job->totalMs, job->mesh.poolUsed / 1048576.0, job->heapKb);
	if (job->rc && job->rc != WORLD_CANCELLED) logLine(" heap free %ld KB, the largest piece %ld KB, room for the map %lu KB", job->heapFreeKb, job->heapLargestKb, (unsigned long)(job->poolSize >> 10));
}

// The builder has filled what was left of the pool. Rather than give up, it waits while the game cuts more from the old map.
static int mapMoreRoom(Mesh* m) {
	if (!mapJob->behind || mapJob->askedMore) return 0;
	mapJob->askedMore = true;
	__dmb();
	mapRoomAsked = 1;
	if (!mapRoomWait()) return 0;
	mesh_move_down(m, mapJob->pool);
	return 1;
}

static void mapThreadMain(void* arg) {
	MapJob* job = arg;
	cacheRank = 2;
	mapJobRun(job);
	while (!world.cancel && job->totalMs < mapTestLeastMs) {
		svcSleepThread(50 * 1000000LL);
		job->totalMs += 50;
	}
	if (!world.cancel) mapLog(job); // here, since the card is too slow for the game to wait for
	__dmb();
	job->done = 1;
}

// Stops a background build, if there is one. It gives up within a few objects.
static bool mapDropping = false; // the map being built is not wanted any more, and its thread has yet to notice

static void mapCancel(void) {
	if (!mapThread) return;
	world.cancel = 1;
	threadJoin(mapThread, U64_MAX);
	threadFree(mapThread);
	mapThread = NULL;
	world.cancel = 0;
	mapDropping = false;
	mapCancels++;
}

// The same without waiting, since the thread can take a third of a second to notice. mapFinishBackground clears up after it.
static void mapDrop(void) {
	if (!mapThread) return;
	world.cancel = 1;
	mapDropping = true;
}

typedef const int32_t (*MapPieces)[WORLD_ZONES][WORLD_ZONES];

// What the server last asked for, or NULL for the ordinary map.
static MapPieces serverPieces(void) {
	return net.inPieces ? (MapPieces)net.pieces : NULL;
}

static void mapJobSet(int zoneX, int zoneY, const int32_t (*keys)[4], int keyCount, MapPieces pieces) {
	mapJob->zoneX = zoneX;
	mapJob->zoneY = zoneY;
	mapJob->useKeys = keys != NULL;
	mapJob->asked = false;
	world.strict = online && !keys;
	mapJob->keyCount = keyCount > NET_MAX_REGIONS ? NET_MAX_REGIONS : keyCount;
	if (keys) memcpy(mapJob->keys, keys, sizeof(mapJob->keys[0]) * (size_t)mapJob->keyCount);
	mapJob->inPieces = pieces != NULL;
	if (pieces) memcpy(mapJob->pieces, pieces, sizeof(mapJob->pieces));
	memcpy(mapJob->varps, net.varps, sizeof(mapJob->varps));
	world.varps = mapJob->varps;
	mapJob->done = 0;
}

// Makes the draw list from the mesh.
static void mapListChunks(void) {
	for (u32 i = 0; i < mesh.chunkCount; i++) {
		const MeshChunk* m = &mesh.chunks[i];
		Chunk* c = &chunks[i];
		memset(c, 0, sizeof(*c));
		c->verts = m->vertices;
		c->indices = m->indices;
		c->runs = m->runs;
		c->runCount = m->runCount;
		c->boxes = m->boxes;
		float baseX = (m->sector % MESH_SECTOR_GRID) * 8.0f, baseZ = (m->sector / MESH_SECTOR_GRID) * 8.0f;
		for (int n = 0; n < 16; n++) {
			const MeshCell* w = &m->cells[n];
			Cell* cell = &c->cells[n];
			int cx = (n & 1) | ((n >> 2 & 1) << 1), cz = (n >> 1 & 1) | ((n >> 3 & 1) << 1);
			cell->nomX = baseX + cx * 2 + 1.0f;
			cell->nomZ = -(baseZ + cz * 2 + 1.0f);
			if (!w->used) continue;
			cell->start = w->start;
			cell->count[0] = w->count;
			cell->count[1] = w->mainCount;
			boundsToCell(cell, w->minX, w->maxX, w->minZ, w->maxZ, w->minY, w->maxY);
		}
	}
	chunkCount = mesh.chunkCount;
	roofStale = true;
}

// Moves the list of objects to other coordinates. The ones too far away to be seen are dropped, which keeps the numbers small.
static void picksMove(int dx, int dy) {
	int count = 0;
	for (int i = 0; i < pickCount; i++) {
		PickObject p = pickList[i];
		int x = p.tileX - dx, y = p.tileY - dy;
		if (x < -SCENE_SIZE || y < -SCENE_SIZE || x >= 2 * SCENE_SIZE || y >= 2 * SCENE_SIZE) continue;
		p.tileX = (int16_t)x;
		p.tileY = (int16_t)y;
		p.minX = (int16_t)(p.minX - dx * 128);
		p.maxX = (int16_t)(p.maxX - dx * 128);
		p.minZ = (int16_t)(p.minZ - dy * 128);
		p.maxZ = (int16_t)(p.maxZ - dy * 128);
		pickList[count++] = p;
	}
	pickCount = count;
}

// Puts a finished build on screen, for the area with this zone in the middle. Nothing may be drawing.
static void mapInstall(int zoneX, int zoneY) {
	resetChanges();
	changesWait(); // what the server changed has to be done again
	MeshObject* oldObjects = mesh.objects; // the lists take turns
	MeshParts* oldParts = mesh.parts;
	RoofMap* oldRoof = roofMap;
	roofMap = mapJob->roof;
	mapJob->roof = oldRoof;
	mesh = mapJob->mesh;
	mapJob->mesh.objects = oldObjects;
	mapJob->mesh.parts = oldParts;
	movingInstall(&mapJob->moving);
	PickObject* oldPicks = pickList;
	pickList = mapJob->picks;
	mapJob->picks = oldPicks;
	pickCount = mapJob->pickCount;
	Minimap oldMap = minimap;
	minimap = mapJob->minimap;
	mapJob->minimap = oldMap;
	minimap_clear(&mapJob->minimap);
	minimapFloor = -1;
	// Heights place characters and new objects, and the flags mark bridges. The rest is only for building.
	const TerrainScene* t = &mapJob->scene.terrain;
	memcpy(scene.terrain.heights, t->heights, sizeof(t->heights));
	memcpy(scene.terrain.flags, t->flags, sizeof(t->flags));
	memcpy(scene.terrain.footing, t->footing, sizeof(t->footing));
	memcpy(scene.terrain.shelf, t->shelf, sizeof(t->shelf));
	scene.terrain.originX = t->originX;
	scene.terrain.originY = t->originY;
	audioInstall(mapJob->sounds, mapJob->soundCount);
	statesInstall(mapJob->states, mapJob->stateCount);
	mapJob->states = NULL;
	lampsInstall(mapJob->lights);
	mapJob->lights = NULL;
	scene.varps = net.varps;
	scene.cache = &world.cache;
	scene.types = &world.types;
	GSPGPU_FlushDataCache(mesh.pool, mesh.poolUsed);
	mapListChunks();
	mapZoneX = mapJob->zoneX;
	mapZoneY = mapJob->zoneY;
	coordZoneX = zoneX;
	coordZoneY = zoneY;
	mapInPieces = mapJob->inPieces;
	if (mapInPieces) memcpy(mapPieces, mapJob->pieces, sizeof(mapPieces));
	mapShiftX = (zoneX - mapZoneX) * 8;
	mapShiftY = (zoneY - mapZoneY) * 8;
	if (mapShiftX || mapShiftY) picksMove(mapShiftX, mapShiftY);
	keptMinX = keptMinY = 0;
	keptMaxX = keptMaxY = SCENE_SIZE - 1;
	mapLoaded = true;
	mapFullSize = mesh.poolUsed;
	mapTight = mapTurned = settleStuck = false;
	settling = mesh.pool != meshPool;
	settleChunk = 0;
	settleUsed = 0;
	shadowsInstall(t, mapInPieces);
}

static void mapReport(const char* name, const char* how) {
	const WorldTiming* t = &mapJob->timing;
	snprintf(loadReport, sizeof(loadReport), "%s total_ms=%ld terrain_ms=%ld locs_ms=%ld tiles_ms=%ld merge_ms=%ld map_ms=%ld mesh_ms=%ld objects=%ld triangles=%ld mesh_mb=%.1f heap_mb=%.1f heap_top_mb=%.1f %s",
		name, mapJob->totalMs, t->readMs, t->locsMs, t->tilesMs, t->mergeMs, mapJob->minimapMs, mapJob->meshMs, t->objects, mesh.triangles, mesh.poolUsed / 1048576.0, mapJob->heapKb / 1024.0, mapJob->heapTopKb / 1024.0, how);
}

static float groundHeight(int plane, float x, float y);

// Builds a whole scene while everything waits, for the first map and for long teleports.
static bool loadZone(int zoneX, int zoneY, const int32_t (*keys)[4], int keyCount, MapPieces pieces, int localX, int localY, int plane, const char* name) {
	mapCancel();
	const bool nothingYet = !mapLoaded || !mapVisible();
	waitForGpu(); // the old map is about to be overwritten, and the last frame may still be drawing it
	chunkCount = 0;
	mapLoaded = settling = settleStuck = mapRoomComes = false;
	resetChanges(); // these belong to the old map
	movingClear();
	statesInstall(NULL, 0);
	mapShiftX = mapShiftY = 0;
	mapJobSet(zoneX, zoneY, keys, keyCount, pieces);
	mapJob->behind = false;
	mapJob->pool = meshPool;
	mapJob->poolSize = meshPoolSize;
	loadingStep = 0;
	loadingMap = nothingYet;
	mapJobRun(mapJob);
	loadingMap = false;
	if (mapTestFail) mapJob->rc = -99;
	mapTestFail = false;
	mapLog(mapJob);
	if (mapJob->rc != 0) {
		audioMakeRoom();
		mapJobRun(mapJob);
		if (mapTestFailBoth) mapJob->rc = -99;
		mapTestFailBoth = false;
		audioResume();
		mapLog(mapJob);
	}
	if (mapJob->rc != 0) {
		snprintf(statusLine, sizeof(statusLine), "map build failed: %d, used %luMB", mapJob->rc, (unsigned long)(mapJob->mesh.poolUsed >> 20));
		return false;
	}
	mapInstall(zoneX, zoneY);
	mapAsked = false;
	airJump = true;
	meshHashAll();
	mapPauses++;
	mapPausedAt = (u32)nowMs();
	targetX = localX + 0.5f;
	targetZ = -(localY + 0.5f);
	targetH = groundHeight(plane, localX + 0.5f, localY + 0.5f);
	shadowsFill();
	mapReport(name, "paused");
	snprintf(statusLine, sizeof(statusLine), "Loaded in %ld ms", mapJob->totalMs);
	return true;
}

// Moves everything measured in local tiles to the area the server now speaks of.
static void mapMoveCoordinates(int zoneX, int zoneY) {
	int dx = (zoneX - coordZoneX) * 8, dy = (zoneY - coordZoneY) * 8;
	coordZoneX = zoneX;
	coordZoneY = zoneY;
	mapShiftX = (zoneX - mapZoneX) * 8;
	mapShiftY = (zoneY - mapZoneY) * 8;
	if (dx == 0 && dy == 0) return;
	playerViewX -= dx;
	playerViewZ += dy;
	targetX -= dx;
	targetZ += dy;
	if (walkFlagX >= 0) {
		walkFlagX -= dx;
		walkFlagY -= dy;
		if (walkFlagX < 0 || walkFlagY < 0 || walkFlagX >= SCENE_SIZE || walkFlagY >= SCENE_SIZE) walkFlagX = walkFlagY = -1;
	}
	picksMove(dx, dy); // objects of the old map stay usable
}

// Whether the new area shows the same land where it overlaps the map on screen. A private area can take the place of
// another, or change while someone is in it, and then the old map must not stay in view.
static bool mapSameLand(void) {
	if (mapInPieces != (net.inPieces != 0)) return false;
	if (!mapInPieces) return true;
	int dx = net.zoneX - mapZoneX, dy = net.zoneY - mapZoneY;
	for (int level = 0; level < SCENE_LEVELS; level++)
		for (int x = 0; x < WORLD_ZONES; x++)
			for (int y = 0; y < WORLD_ZONES; y++) {
				int oldX = x + dx, oldY = y + dy;
				if (oldX < 0 || oldY < 0 || oldX >= WORLD_ZONES || oldY >= WORLD_ZONES) continue;
				if (mapPieces[level][oldX][oldY] != net.pieces[level][x][y]) return false;
			}
	return true;
}

// Which way the player has been going of late, as -1, 0 or 1 for each axis.
#define WAY_EVERY_MS 600
#define WAY_POINTS 5
#define WAY_DETOUR_MS 6000
#define WAY_LEAST 3 // tiles in the 2.4 s these cover. Someone walking does 4
static int wayX = 0, wayY = 0;
static bool wayFast = false; // faster than anyone walks
static bool wayJumped = false; // they were put somewhere else, and have not been seen on the map since

static void wayUpdate(void) {
	static int x[WAY_POINTS], y[WAY_POINTS], count = 0;
	static u32 since = 0;
	int nowX = net_world_x(&net), nowY = net_world_y(&net);
	if (count && abs(nowX - x[0]) <= 8 && abs(nowY - y[0]) <= 8 && (u32)nowMs() - since < WAY_EVERY_MS) return;
	if (count && (abs(nowX - x[0]) > 8 || abs(nowY - y[0]) > 8)) { // a teleport
		count = 0;
		wayJumped = true;
	}
	since = (u32)nowMs();
	memmove(x + 1, x, sizeof(x) - sizeof(x[0]));
	memmove(y + 1, y, sizeof(y) - sizeof(y[0]));
	x[0] = nowX;
	y[0] = nowY;
	if (count < WAY_POINTS) count++;
	int dx = nowX - x[count - 1], dy = nowY - y[count - 1];
	wayFast = (abs(dx) > abs(dy) ? abs(dx) : abs(dy)) > count; // walking is one for each of the times between
	static u32 sinceX = 0, sinceY = 0;
	int goingX = dx >= WAY_LEAST ? 1 : dx <= -WAY_LEAST ? -1 : 0, goingY = dy >= WAY_LEAST ? 1 : dy <= -WAY_LEAST ? -1 : 0;
	if (goingX) sinceX = since;
	if (goingY) sinceY = since;
	// Going round something is not a change of mind.
	if (goingX || !goingY || since - sinceX > WAY_DETOUR_MS) wayX = goingX;
	if (goingY || !goingX || since - sinceY > WAY_DETOUR_MS) wayY = goingY;
}

// Whether the player would run if they went on now.
static bool mapRunning(void) {
	return wayFast || (runMode && net.runEnergy > 0);
}

// How far the map must reach beyond the player on one side. ahead is 1 on the side they are going to.
static int mapNeeded(int ahead) {
	int past = ahead < 0 ? MAP_COVER : wayX || wayY ? MAP_ASIDE : MAP_STILL;
	if (ahead > 0) {
		// What they cover while a map is built and room is made for it, and a little more.
		bool runs = mapRunning();
		int most = runs ? MAP_EARLY : MAP_EARLY_WALK;
		past = ((int)(mapUsualMs < 6000 ? 6000 : mapUsualMs) + 1500) / (runs ? MAP_RUN_MS : 2 * MAP_RUN_MS) + (runs ? 2 : 6);
		if (past > most) past = most;
	}
	return RADII[radiusIndex] + past;
}

static bool mapReaches(int x, int y, int minX, int minY, int maxX, int maxY, int goingX, int goingY) {
	return x - minX >= mapNeeded(-goingX) && maxX - x >= mapNeeded(goingX) && y - minY >= mapNeeded(-goingY) && maxY - y >= mapNeeded(goingY);
}

// Whether the player is on what is left of the map on screen.
static bool mapHasPlayer(void) {
	int x = net.localX + (net.zoneX - mapZoneX) * 8, y = net.localY + (net.zoneY - mapZoneY) * 8;
	return mapLoaded && x >= keptMinX && y >= keptMinY && x <= keptMaxX && y <= keptMaxY;
}

// Whether they were put outside it, with no map on the way that has them on it. A short teleport stays inside the server's area,
// so the server names no new one, but the part of the map it leads to may have been cut away for the next map. Someone who runs
// off the end of the land is not lost: the next map is nearly there, and to begin again would only take longer.
static bool mapPlayerLost(void) {
	if (mapHasPlayer()) wayJumped = false;
	if (!wayJumped) return false;
	if (!mapThread || mapDropping || (mapJob->done && mapJob->rc != 0)) return true;
	const int x = net_world_x(&net) - (mapJob->zoneX - 6) * 8, y = net_world_y(&net) - (mapJob->zoneY - 6) * 8, least = RADII[radiusIndex], last = SCENE_SIZE - 1;
	return x < least || y < least || last - x < least || last - y < least;
}

// Moves the map on screen to the start of the pool a little at a time, so that the next can be built behind it without a pause.
// The GPU may still be drawing the last picture from it. So a chunk only goes where nothing has been since that picture was
// begun, and one with too little room below it for that waits until the GPU rests.
static void mapSettle(bool resting) {
	if (!settling) return;
	const size_t most = resting ? MAP_RESTING_BYTES : MAP_SETTLE_BYTES;
	const u8* lowest = NULL; // where the first one moved now was
	size_t moved = 0;
	settleStuck = false;
	while (settleChunk < mesh.chunkCount && moved < most) {
		MeshChunk* m = &mesh.chunks[settleChunk];
		u8* to = meshPool + settleUsed;
		if (to != m->vertices) {
			size_t size = mesh_chunk_size(m);
			if (!lowest) lowest = m->vertices;
			if (!resting && to + size > lowest) {
				settleStuck = moved == 0;
				break;
			}
			moved += size;
		}
		Chunk* c = &chunks[settleChunk++];
		settleUsed += mesh_move_chunk(m, to);
		c->verts = m->vertices;
		c->indices = m->indices;
		c->runs = m->runs;
		c->boxes = m->boxes;
	}
	// The end of the next picture sends all of it to memory.
	if (settleChunk < mesh.chunkCount) {
		meshHashNone();
		return;
	}
	mesh.pool = meshPool;
	mesh.poolUsed = settleUsed;
	settling = false;
	meshHashLater();
}

// Tiles past the view distance that are kept of the old map, from the most to the least, and all round someone who stands still.
// The last is for when the new map is half done, and the old one will not be needed for much longer.
static const struct { int ahead, aside, behind, still; } MAP_KEEP[] = {{28, 28, 28, 28}, {32, 18, 16, 18}, {32, 8, 6, 14}, {20, 8, 6, 8}};
#define MAP_KEEPS 4

// Cuts from the map on screen what is not needed to leave this much room, as far as may. What is left is then packed.
static void mapCut(size_t need, bool halfDone) {
	int x = net.localX + mapShiftX, y = net.localY + mapShiftY, view = RADII[radiusIndex], minX = 0, minY = 0, maxX = 0, maxY = 0;
	const int tries = halfDone ? MAP_KEEPS : MAP_KEEPS - 1;
	for (int i = 0; i < tries; i++) {
		int ahead = view + MAP_KEEP[i].ahead, aside = view + (wayX || wayY ? MAP_KEEP[i].aside : MAP_KEEP[i].still), behind = view + MAP_KEEP[i].behind;
		mapTightest = i == tries - 1;
		minX = x - (wayX < 0 ? ahead : wayX > 0 ? behind : aside);
		maxX = x + (wayX > 0 ? ahead : wayX < 0 ? behind : aside);
		minY = y - (wayY < 0 ? ahead : wayY > 0 ? behind : aside);
		maxY = y + (wayY > 0 ? ahead : wayY < 0 ? behind : aside);
		if (meshPoolSize - mesh_trimmed_size(&mesh, minX, minY, maxX, maxY) >= need) break;
	}
	mesh_drop(&mesh, minX, minY, maxX, maxY);
	if (minX > keptMinX) keptMinX = minX;
	if (minY > keptMinY) keptMinY = minY;
	if (maxX < keptMaxX) keptMaxX = maxX;
	if (maxY < keptMaxY) keptMaxY = maxY;
	movingTrimmed();
	forgetHidden(); // what was hidden stays blank, but its place in the list has moved
	mapListChunks();
	shadowsListObjects();
	meshHashNone();
	settling = true;
	settleChunk = 0;
	settleUsed = 0;
}

// Makes room for the next map. All of the old one stays if that seems to leave enough, and otherwise as much as may.
static void mapMakeRoom(void) {
	size_t need = mapFullSize + mapFullSize / 4 + 4 * 1024 * 1024; // the next may be more crowded
	if (mapTight || need > MAP_ROOM_ALWAYS_ENOUGH) need = MAP_ROOM_ALWAYS_ENOUGH;
	mapTightest = false;
	if (meshPoolSize - mesh.poolUsed < need) mapCut(need, false);
}

// Called every frame, before anything of the old map is moved in it. Gives the builder its part of the pool.
static void mapGiveRoom(void) {
	if (!mapThread || mapRoomAsked != 1 || mapDropping) return;
	if (!mapRoomComes) { // it has filled what it got
		mapCut(MAP_ROOM_ALWAYS_ENOUGH, true);
		mapRoomComes = true;
		mapRooms++;
	}
	if (settling) return;
	// The picture the GPU is on was begun after the last chunk was moved, so nothing reads the rest any more.
	mapRoomComes = false;
	mapJob->pool = meshPool + mesh.poolUsed;
	mapJob->poolSize = meshPoolSize - mesh.poolUsed;
	__dmb();
	mapRoomAsked = 0;
}

// Starts building the map around a zone behind the old map. Moving that out of the way goes on meanwhile, since the pool is
// only needed for the last half of the work. Without keys, the ones known so far are used. Returns false
// if no thread could be had, and then the map must be loaded the slow way.
static bool mapBegin(int zoneX, int zoneY, const int32_t (*keys)[4], int keyCount, MapPieces pieces) {
	struct mallinfo info = mallinfo();
	if (info.uordblks > MAP_HEAP_BUSY) anim_drop_unused(ANIMS_KEPT_MS);
	mapStartedAt = nowMs();
	if (selfTest) {
		char line[160];
		int x = net.localX + mapShiftX, y = net.localY + mapShiftY;
		snprintf(line, sizeof(line), "map begins %d,%d from %d,%d at %d,%d way=%d,%d left=%d,%d,%d,%d asked=%d", zoneX, zoneY, mapZoneX, mapZoneY, net_world_x(&net), net_world_y(&net), wayX, wayY, x - keptMinX, keptMaxX - x, y - keptMinY, keptMaxY - y, mapAsked);
		testLog(line);
	}
	mapMakeRoom();
	mapTrimMs = nowMs() - mapStartedAt;
	mapRoomAsked = 1;
	mapRoomComes = true;
	mapJobSet(zoneX, zoneY, keys, keyCount, pieces);
	mapJob->asked = mapAsked;
	mapDoneAt = 0;
	mapBuiltForX = wayX;
	mapBuiltForY = wayY;
	mapJob->behind = true;
	mapJob->askedMore = false;
	mapFrameMax = mapFrameSum = 0;
	cacheWaitMax = 0;
	mapFrames = 0;
	mapFrameTick = svcGetSystemTick();
	s32 priority = 0x30;
	svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
	mapJob->core = SPARE_CORE;
	if (spareCoreAllowed()) mapThread = threadCreate(mapThreadMain, mapJob, MAP_THREAD_STACK, priority, SPARE_CORE, false);
	if (!mapThread) {
		// Below the loader, which is itself below the game.
		mapJob->core = 0;
		mapThread = threadCreate(mapThreadMain, mapJob, MAP_THREAD_STACK, priority + 3, -2, false);
	}
	return mapThread != NULL;
}

// How far the map on screen and the one being built reach on the side the player is going to, or on their nearest side for
// someone who stands still.
static void mapCompare(int* now, int* then) {
	int x = net.localX + mapShiftX, y = net.localY + mapShiftY;
	int jobX = net_world_x(&net) - (mapJob->zoneX - 6) * 8, jobY = net_world_y(&net) - (mapJob->zoneY - 6) * 8, last = SCENE_SIZE - 1;
	const int here[4] = {x - keptMinX, keptMaxX - x, y - keptMinY, keptMaxY - y}, there[4] = {jobX, last - jobX, jobY, last - jobY};
	const bool counts[4] = {wayX < 0, wayX > 0, wayY < 0, wayY > 0};
	*now = *then = SCENE_SIZE;
	for (int i = 0; i < 4; i++) {
		if ((wayX || wayY) && !counts[i]) continue;
		if (here[i] < *now) *now = here[i];
		if (there[i] < *then) *then = there[i];
	}
}

// Whether the map being built should be finished, for a player who goes on running the way they do now, rather than begun again
// further that way. What counts is how near they would come to where the land ends.
static bool mapWorthFinishing(int now) {
	int usual = mapUsualMs < 4000 ? 4000 : mapUsualMs > 9000 ? 9000 : (int)mapUsualMs, rest = usual - (int)(nowMs() - mapStartedAt);
	int run = usual / MAP_RUN_MS, left = rest > 0 ? rest / MAP_RUN_MS : 0;
	int kept = now - left; // before this one is there
	// And before the one after it is. A way that only came up since is as likely to be a step round something, so it counts half.
	if (wayX) {
		int jobX = net_world_x(&net) - (mapJob->zoneX - 6) * 8, reach = (wayX < 0 ? jobX : SCENE_SIZE - 1 - jobX) - (left + run) / (mapBuiltForX || !wayY ? 1 : 2);
		if (reach < kept) kept = reach;
	}
	if (wayY) {
		int jobY = net_world_y(&net) - (mapJob->zoneY - 6) * 8, reach = (wayY < 0 ? jobY : SCENE_SIZE - 1 - jobY) - (left + run) / (mapBuiltForY || !wayX ? 1 : 2);
		if (reach < kept) kept = reach;
	}
	return kept >= RADII[radiusIndex] || kept >= now - run;
}

static long mapRefusedAt = -1; // the server's area for which a map begun early had no room, so that it is not tried over and over

// The server has moved us to a new area. Returns false if the player is not on the map on screen, or if no thread could be
// had, and then the map must be loaded the slow way.
static bool mapEnterArea(void) {
	bool pieces = mapInPieces || net.inPieces;
	if (!pieces) world_learn_keys(&world, net.zoneX, net.zoneY, (const int32_t (*)[4])net.keys, net.regionCount);
	if (pieces || !mapHasPlayer()) mapCancel();
	if (pieces) changesForget(); // copies of land may have changed places
	else changesLeave();
	if (!mapHasPlayer() || !mapSameLand()) return false;
	mapMoveCoordinates(net.zoneX, net.zoneY);
	mapAsked = true;
	if (net.inPieces) return mapBegin(net.zoneX, net.zoneY, (const int32_t (*)[4])net.keys, net.regionCount, serverPieces());
	if (mapThread && !mapDropping) {
		// One that was begun early is most likely what is needed now.
		int x = net.localX + (net.zoneX - mapJob->zoneX) * 8, y = net.localY + (net.zoneY - mapJob->zoneY) * 8;
		int least = RADII[radiusIndex] + MAP_COVER, last = SCENE_SIZE - 1;
		if (x < least || y < least || last - x < least || last - y < least) mapDrop();
	}
	return true;
}

// Which map to build next for someone at this place on the one on screen. Returns false if it would reach no further than that.
static bool mapChooseNext(int x, int y, int* nextX, int* nextY) {
	// Its middle is ahead of the player, as far as leaves enough behind them.
	int hereX = net.zoneX - 6 + (net.localX >> 3), hereY = net.zoneY - 6 + (net.localY >> 3), step = RADII[radiusIndex] > 25 || (RADII[radiusIndex] > 20 && !mapRunning()) ? 2 : 3;
	while (step > 0 && !world_can_read(&world, hereX + wayX * step, hereY + wayY * step)) step--;
	*nextX = hereX + wayX * step;
	*nextY = hereY + wayY * step;
	if (!world_can_read(&world, *nextX, *nextY)) { // only the server knows how to read what is here
		*nextX = net.zoneX;
		*nextY = net.zoneY;
	}
	int thenX = net_world_x(&net) - (*nextX - 6) * 8, thenY = net_world_y(&net) - (*nextY - 6) * 8, last = SCENE_SIZE - 1;
	return (x - keptMinX < mapNeeded(-wayX) && thenX >= x - keptMinX + MAP_GAIN) || (keptMaxX - x < mapNeeded(wayX) && last - thenX >= keptMaxX - x + MAP_GAIN) ||
		(y - keptMinY < mapNeeded(-wayY) && thenY >= y - keptMinY + MAP_GAIN) || (keptMaxY - y < mapNeeded(wayY) && last - thenY >= keptMaxY - y + MAP_GAIN);
}

// Called every frame. Begins the next map if the one on screen will not do for much longer. Returns false if that could not
// be done, and the player needs it.
static bool mapLookAhead(void) {
	wayUpdate();
	if (!mapLoaded) return true;
	mapGiveRoom();
	mapSettle(false);
	if (mapInPieces || net.inPieces || net.zoneX != coordZoneX || net.zoneY != coordZoneY) return true;
	if (mapPlayerLost()) {
		logLine("moved off the map at %d,%d, map %d,%d", net_world_x(&net), net_world_y(&net), mapZoneX, mapZoneY);
		return false; // everything waits for a new one, as after a long teleport
	}
	if (mapDropping) return true;
	if (mapThread) {
		int now, then;
		mapCompare(&now, &then);
		bool still = !wayX && !wayY;
		if (mapJob->done) { // it is waiting to see where the player goes, since the present map is better so far
			if (mapJob->rc != 0 || then >= now || (u32)nowMs() - (u32)mapDoneAt < (still ? MAP_HOLD_MS : 0)) return true;
		} else if (still || (then >= now && (mapTurned || mapWorthFinishing(now)))) {
			return true;
		}
		// Someone who turned round near the end of the land still needs it. To drop it would only begin the same one again.
		int x = net.localX + mapShiftX, y = net.localY + mapShiftY, zoneX, zoneY;
		if (!mapReaches(x, y, keptMinX, keptMinY, keptMaxX, keptMaxY, wayX, wayY) && mapChooseNext(x, y, &zoneX, &zoneY) &&
			zoneX == mapJob->zoneX && zoneY == mapJob->zoneY) return true;
		mapDrop(); // it is for where the player was going before
		mapTurned = true;
		return true;
	}
	int x = net.localX + mapShiftX, y = net.localY + mapShiftY;
	if (mapReaches(x, y, keptMinX, keptMinY, keptMaxX, keptMaxY, wayX, wayY)) {
		mapAsked = false;
		return true;
	}
	if (mapRefusedAt == net.rebuilds && !mapAsked) return true;
	if (!wayX && !wayY && !mapAsked && (u32)nowMs() - mapPausedAt < MAP_ARRIVE_MS) return true;
	int zoneX, zoneY;
	if (!mapChooseNext(x, y, &zoneX, &zoneY)) {
		mapAsked = false;
		return true;
	}
	bool begun;
	if (zoneX == net.zoneX && zoneY == net.zoneY) begun = mapBegin(zoneX, zoneY, (const int32_t (*)[4])net.keys, net.regionCount, NULL);
	else begun = mapBegin(zoneX, zoneY, NULL, 0, NULL);
	if (!begun) mapRefusedAt = net.rebuilds;
	return begun || !mapAsked;
}

static bool mapHold = false; // for the self-test, to look at the old map once more

// Called every frame. Returns 0 while there is nothing to do, 1 once a new map is on screen, and -1 if the build
// failed, so that it must be loaded the slow way. With hold set, a finished map waits.
static int mapFinishBackground(bool hold) {
	if (!mapThread) return 0;
	u64 tick = svcGetSystemTick();
	double frameMs = (tick - mapFrameTick) / (double)CPU_TICKS_PER_MSEC;
	mapFrameTick = tick;
	mapFrames++;
	mapFrameSum += frameMs;
	if (frameMs > mapFrameMax) {
		mapFrameMax = frameMs;
		mapFrameMaxAt = nowMs() - mapStartedAt;
	}
	if (mapDropping) {
		if (mapJob->done) mapCancel(); // which is at once by now
		return 0;
	}
	if (!mapJob->done || hold || mapHold) return 0;
	if (mapJob->rc == 0 && !mapJob->inPieces) {
		int now, then;
		mapCompare(&now, &then);
		if (!mapDoneAt) mapDoneAt = nowMs();
		if (then < now) return 0; // mapLookAhead sees to it
	}
	threadJoin(mapThread, U64_MAX);
	threadFree(mapThread);
	mapThread = NULL;
	if (mapJob->rc != 0) {
		char line[96];
		snprintf(line, sizeof(line), "map background failed rc=%d kept_mb=%.1f heap_mb=%.1f", mapJob->rc, mesh.poolUsed / 1048576.0, mapJob->heapKb / 1024.0);
		testLog(line);
		if (mapJob->rc == WORLD_NO_KEY) return 0; // which is remembered, so the next one is made elsewhere
		mapNoRoom++;
		if (!mapTight && !mapTightest && mapJob->poolSize < MAP_ROOM_ALWAYS_ENOUGH) {
			mapTight = true; // once more, with less of the old map
			if (!mapInPieces) return 0;
		}
		if (mapJob->asked) return -1;
		mapRefusedAt = net.rebuilds; // it was early, so wait until the server asks for one
		return 0;
	}
	long t0 = nowMs();
	double kept = mesh.poolUsed / 1048576.0;
	int x = net.localX + mapShiftX, y = net.localY + mapShiftY, left = x - keptMinX; // tiles to the nearest edge of the old map
	if (keptMaxX - x < left) left = keptMaxX - x;
	if (y - keptMinY < left) left = y - keptMinY;
	if (keptMaxY - y < left) left = keptMaxY - y;
	waitForGpu();
	mapUsualMs = mapJob->totalMs;
	mapInstall(net.zoneX, net.zoneY);
	mapAsked = false;
	meshHashLater();
	mapSwaps++;
	char name[32], how[224];
	snprintf(name, sizeof(name), "zone_%d_%d", mapZoneX, mapZoneY);
	snprintf(how, sizeof(how), "background core=%d shift=%d,%d left=%d waited_ms=%ld trim_ms=%ld swap_ms=%ld kept_mb=%.1f rooms=%ld frames=%ld frame_avg=%.1f frame_max=%.1f at_ms=%ld cache_wait_ms=%ld",
		mapJob->core, mapShiftX, mapShiftY, left, nowMs() - mapStartedAt, mapTrimMs, nowMs() - t0, kept, mapRooms, mapFrames, mapFrameSum / mapFrames, mapFrameMax, mapFrameMaxAt, cacheWaitMax);
	mapReport(name, how);
	testLog(loadReport);
	return 1;
}

// The session is over, so whatever is on screen no longer belongs to anything.
static void mapForget(void) {
	mapCancel();
	changesForget();
	changesDue = false;
	mapAsked = settling = settleStuck = mapRoomComes = false;
	mapRefusedAt = -1;
	mapFailedAt = 0;
	mapLoaded = false;
	mapShiftX = mapShiftY = 0;
}
