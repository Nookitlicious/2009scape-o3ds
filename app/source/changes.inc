// Applies the server's object changes, such as a door opening, to the world already on screen. They are also remembered, since
// the server tells of each only once, and every new map begins as the map files have it.
//
// Places are measured from the corner of the map on screen here. Only the list of what can be pressed is in the server's
// coordinates, and mapShiftX and mapShiftY are between the two.

#define DYNAMIC_POOL_SIZE (2u * 1024 * 1024)
#define MAX_DYNAMIC 256
#define MAX_HIDDEN 2048

static const u8 SHAPE_LAYERS[23] = {0,0,0,0,1,1,1,1,1,2,2,2,2,2,2,2,2,2,2,2,2,2,3};

typedef struct {
	const MeshObject* object;
	u16* saved;
} HiddenObject;

static HiddenObject hiddenObjects[MAX_HIDDEN];
static int hiddenCount = 0;
static u8* dynamicPool = NULL;
static size_t dynamicUsed = 0;

// Forgets how to bring hidden objects back, without bringing them back.
static void forgetHidden(void) {
	for (int i = 0; i < hiddenCount; i++) free(hiddenObjects[i].saved);
	hiddenCount = 0;
}

static void resetChanges(void) {
	forgetHidden();
	dynamicCount = 0;
	dynamicUsed = 0;
}

// A bridge moves a tile down one level, so the server's plane and the stored level can differ.
static int actualLevel(int plane, int x, int y) {
	return plane < 3 && scene.terrain.flags[1][x][y] & 2 ? plane + 1 : plane;
}

static void audioAppend(const Scene* from);
static void audioRemoveAt(int level, int x, int y, int layer, const ObjectSounds* only);
static void statesAppend(const Scene* from);
static void statesRemoveAt(int level, int x, int y, int layer);
static void statesResetChunk(int chunkX, int chunkY);
static void audioResetChunk(int chunkX, int chunkY);
static void shadowsTouch(int x, int y);
static MovingSet movingExtra; // animated objects from the server
static void movingRemoveAt(int level, int x, int y, int layer, int id);
static void movingResetChunk(int chunkX, int chunkY);
static void movingAppend(int dynamic, int object, int seq);
static void movingOnce(int seq, int level, int x, int y, int layer, int shape, int rotation);

static void hideObject(const MeshObject* o) {
	if (hiddenCount >= MAX_HIDDEN) return;
	const MeshChunk* chunk = &mesh.chunks[o->chunk];
	HiddenObject* h = &hiddenObjects[hiddenCount++];
	h->object = o;
	size_t bytes = (size_t)o->count * 2;
	u16* range = chunk->indices + o->start;
	h->saved = malloc(bytes);
	if (h->saved) memcpy(h->saved, range, bytes);
	memset(range, 0, bytes); // every triangle collapses to a point and draws nothing
	meshMarkChanged(range, bytes);
	GSPGPU_FlushDataCache(range, (u32)bytes);
}

static void restoreHidden(int index) {
	HiddenObject* h = &hiddenObjects[index];
	const MeshObject* o = h->object;
	const MeshChunk* chunk = &mesh.chunks[o->chunk];
	if (h->saved) {
		u16* range = chunk->indices + o->start;
		memcpy(range, h->saved, (size_t)o->count * 2);
		meshMarkChanged(range, (size_t)o->count * 2);
		GSPGPU_FlushDataCache(range, (u32)o->count * 2);
		free(h->saved);
	}
	*h = hiddenObjects[--hiddenCount];
}

static bool alreadyHidden(const MeshObject* o) {
	for (int i = 0; i < hiddenCount; i++) if (hiddenObjects[i].object == o) return true;
	return false;
}

// With id other than -1, only that object goes, and anything else in the same place stays.
static void takeAway(int level, int x, int y, int layer, int id) {
	shadowsTouch(x, y);
	movingRemoveAt(level, x, y, layer, id); // before the rest, since it puts back the still copy that is hidden next
	for (u32 i = 0; i < mesh.objectCount; i++) {
		const MeshObject* o = &mesh.objects[i];
		if (o->level == level && o->x == x && o->y == y && o->layer == layer && (id == -1 || o->id == id) && !alreadyHidden(o)) hideObject(o);
	}
	for (int i = 0; i < dynamicCount; i++) {
		DynamicObject* d = &dynamicObjects[i];
		if (d->level == level && d->x == x && d->y == y && d->layer == layer && (id == -1 || d->id == id)) d->vertexCount = 0;
	}
	for (int i = 0; i < pickCount; i++) {
		PickObject* p = &pickList[i];
		if (p->level == level && p->tileX == x - mapShiftX && p->tileY == y - mapShiftY && p->layer == layer && (id == -1 || p->id == id)) p->hidden = 1;
	}
}

static void removeAt(int level, int x, int y, int layer) {
	audioRemoveAt(level, x, y, layer, NULL);
	statesRemoveAt(level, x, y, layer);
	takeAway(level, x, y, layer, -1);
}

// Drops what the server took away again, so that hours in one busy place cannot fill the list. The GPU must be idle.
static void compactChanges(void) {
	int kept = 0;
	size_t used = 0;
	for (int i = 0; i < dynamicCount; i++) {
		DynamicObject d = dynamicObjects[i];
		if (d.vertexCount == 0) continue;
		size_t bytes = (size_t)d.vertexCount * MESH_VERTEX_SIZE;
		if (d.vertices != dynamicPool + used) memmove(dynamicPool + used, d.vertices, bytes);
		d.vertices = dynamicPool + used;
		used += (bytes + 15) & ~(size_t)15;
		for (int n = 0; n < movingExtra.placeCount; n++) if (!movingExtra.places[n].gone && movingExtra.places[n].dynamic == i) movingExtra.places[n].dynamic = kept;
		dynamicObjects[kept++] = d;
	}
	dynamicCount = kept;
	dynamicUsed = used;
	GSPGPU_FlushDataCache(dynamicPool, (u32)used);
	if (menuOpen) return; // it points into the list below
	kept = 0;
	for (int i = 0; i < pickCount; i++) if (!pickList[i].dynamic || !pickList[i].hidden) pickList[kept++] = pickList[i];
	pickCount = kept;
}

static void addAt(int id, int level, int plane, int x, int y, int shape, int rotation) {
	if (dynamicCount >= MAX_DYNAMIC || dynamicUsed > DYNAMIC_POOL_SIZE * 3 / 4) compactChanges(); // changes are only applied while the GPU is idle
	if (dynamicCount >= MAX_DYNAMIC) return;
	LocPlacement placement = {id, shape, rotation, level, x, y};
	scene_add_loc(&scene, &placement);
	audioAppend(&scene);
	statesAppend(&scene);
	scene_merge(&scene);
	scene_resolve_dynamic(&scene);
	size_t room = (DYNAMIC_POOL_SIZE - dynamicUsed) / MESH_VERTEX_SIZE;
	u8* vertices = dynamicPool + dynamicUsed;
	DynamicObject* made = &dynamicObjects[dynamicCount];
	MeshPiece pieces[MESH_PIECES];
	int pieceCount;
	u32 count = (u32)mesh_emit_tile(&scene, world.palette, level, x, y, vertices, room, pieces, &pieceCount);
	if (count) {
		GSPGPU_FlushDataCache(vertices, count * MESH_VERTEX_SIZE);
		dynamicUsed += ((size_t)count * MESH_VERTEX_SIZE + 15) & ~(size_t)15;
		dynamicObjects[dynamicCount++] = (DynamicObject){vertices, count, level, x, y, SHAPE_LAYERS[shape], id, false, false, 1, 1, 0, {{0}}};
		const LocDef *d = scene_get_loc(&scene, id), *shown = d ? scene_shown_loc(&scene, d) : NULL;
		if (d) {
			made->casts = (shown ? shown : d)->castshadow;
			if (SHAPE_LAYERS[shape] == 2) {
				made->width = (u8)(rotation & 1 ? d->length : d->width);
				made->length = (u8)(rotation & 1 ? d->width : d->length);
			}
			shadowsTouch(x, y);
		}
		memcpy(made->pieces, pieces, sizeof(pieces));
		made->pieceCount = pieceCount;
		movingAppend(dynamicCount - 1, -1, -1);
	}
	if (pickCount < MAX_PICK_OBJECTS) {
		int added = pick_build(&scene, pickList + pickCount, MAX_PICK_OBJECTS - pickCount);
		for (int i = 0; i < added; i++) {
			PickObject* p = &pickList[pickCount + i];
			p->dynamic = 1;
			p->tileX = (int16_t)(p->tileX - mapShiftX);
			p->tileY = (int16_t)(p->tileY - mapShiftY);
			p->minX = (int16_t)(p->minX - mapShiftX * 128);
			p->maxX = (int16_t)(p->maxX - mapShiftX * 128);
			p->minZ = (int16_t)(p->minZ - mapShiftY * 128);
			p->maxZ = (int16_t)(p->maxZ - mapShiftY * 128);
		}
		pickCount += added;
	}
	(void)plane;
	scene_free(&scene);
}

// The server is about to resend this chunk, so it returns to how the map files describe it.
static void resetChunk(int chunkX, int chunkY) {
	audioResetChunk(chunkX, chunkY);
	statesResetChunk(chunkX, chunkY);
	movingResetChunk(chunkX, chunkY);
	for (int i = hiddenCount - 1; i >= 0; i--) {
		const MeshObject* o = hiddenObjects[i].object;
		if (o->x >= chunkX && o->x < chunkX + 8 && o->y >= chunkY && o->y < chunkY + 8) {
			shadowsTouch(o->x, o->y);
			restoreHidden(i);
		}
	}
	for (int i = 0; i < dynamicCount; i++) {
		DynamicObject* d = &dynamicObjects[i];
		if (d->x >= chunkX && d->x < chunkX + 8 && d->y >= chunkY && d->y < chunkY + 8) {
			if (d->vertexCount) shadowsTouch(d->x, d->y);
			d->vertexCount = 0;
		}
	}
	for (int i = 0; i < pickCount; i++) {
		PickObject* p = &pickList[i];
		int x = p->tileX + mapShiftX, y = p->tileY + mapShiftY;
		if (x >= chunkX && x < chunkX + 8 && y >= chunkY && y < chunkY + 8) p->hidden = p->dynamic;
	}
}

// ---- what the server has changed so far ----

#define MAX_STANDING 1024
#define CHANGES_MS_A_FRAME 6 // the last one may go over it
#define STANDING_MS_A_FRAME 4 // for those out of sight

typedef struct {
	int id;       // or -1 if the place was emptied
	u16 x, y;     // in the world
	u8 plane, shape, rotation;
	bool waiting; // not yet done to the map on screen
	bool doubted; // the server is telling anew what has changed there, and has not come to this one
} StandingChange;

static StandingChange standing[MAX_STANDING];
static int standingCount = 0;
static bool standingWaits = false; // any of them may be waiting
static long standingLost = 0;
static bool changesIdle = false; // the GPU has been waited for in this frame
static long changesSince = 0; // when this frame began with them
static long changesKept = 0; // that the server told again, and that were there already

static void changesHold(void) {
	if (!changesIdle) waitForGpu();
	changesIdle = true;
}

// Every change has to be done again, on a map that has none of them.
static void changesWait(void) {
	for (int i = 0; i < standingCount; i++) standing[i].waiting = true;
	standingWaits = standingCount > 0;
}

static void changesForget(void) {
	standingCount = 0;
	standingWaits = false;
}

// The server's area has moved. What is outside it now, the server tells again once it comes back, so until then it is as the
// map files have it.
static void changesLeave(void) {
	changesIdle = false;
	int west = (net.zoneX - 6) * 8, south = (net.zoneY - 6) * 8, kept = 0, chunk = -1;
	for (int i = 0; i < standingCount; i++) {
		StandingChange s = standing[i];
		if (s.x >= west && s.y >= south && s.x < west + SCENE_SIZE && s.y < south + SCENE_SIZE) {
			standing[kept++] = s;
			continue;
		}
		int x = (s.x >> 3) - (mapZoneX - 6), y = (s.y >> 3) - (mapZoneY - 6);
		if (!mapLoaded || x < 0 || y < 0 || x >= WORLD_ZONES || y >= WORLD_ZONES || chunk == (x << 8 | y)) continue;
		chunk = x << 8 | y;
		changesHold();
		resetChunk(x * 8, y * 8);
	}
	standingCount = kept;
}

static StandingChange* standingAt(int x, int y, int plane, int layer) {
	for (int i = 0; i < standingCount; i++) {
		StandingChange* s = &standing[i];
		if (s->x == x && s->y == y && s->plane == plane && SHAPE_LAYERS[s->shape] == layer) return s;
	}
	return NULL;
}

// Returns NULL if it is known already, and nothing has to be done.
static StandingChange* changeRemember(const NetLocChange* c) {
	int x = (net.zoneX - 6) * 8 + c->x, y = (net.zoneY - 6) * 8 + c->y, id = c->kind == NET_CHANGE_ADD ? c->id : -1;
	StandingChange* known = standingAt(x, y, c->plane, SHAPE_LAYERS[c->shape]);
	if (known && known->doubted && known->id == id && (id == -1 || (known->shape == c->shape && known->rotation == c->rotation))) {
		known->doubted = false;
		changesKept++;
		return NULL;
	}
	int at = known ? (int)(known - standing) : standingCount;
	if (at == MAX_STANDING) { // the oldest has to go
		memmove(standing, standing + 1, sizeof(standing) - sizeof(standing[0]));
		standingCount = --at;
		standingLost++;
	}
	if (at == standingCount) standingCount++;
	standing[at] = (StandingChange){id, (u16)x, (u16)y, c->plane, c->shape, c->rotation, true, false};
	return &standing[at];
}

// The server is about to tell again what has changed in a chunk. Most of it is usually what is known already, and that is not
// taken down only to be put up again. What it does not come back to goes in changesDoubted. Returns false if nothing was known.
static bool changesReset(int chunkX, int chunkY) {
	int x = (net.zoneX - 6) * 8 + chunkX, y = (net.zoneY - 6) * 8 + chunkY;
	bool any = false;
	for (int i = 0; i < standingCount; i++)
		if (standing[i].x >= x && standing[i].x < x + 8 && standing[i].y >= y && standing[i].y < y + 8) any = standing[i].doubted = true;
	return any;
}

// What the server did not tell again is gone. Only a whole chunk can go back to the way the map files have it, so the others
// in it are then done anew.
static void changesDoubted(void) {
	for (int i = 0; i < standingCount; i++) {
		if (!standing[i].doubted) continue;
		int chunkX = standing[i].x >> 3, chunkY = standing[i].y >> 3, kept = 0, x = chunkX - (mapZoneX - 6), y = chunkY - (mapZoneY - 6);
		if (x >= 0 && y >= 0 && x < WORLD_ZONES && y < WORLD_ZONES) {
			changesHold();
			resetChunk(x * 8, y * 8);
		}
		for (int k = 0; k < standingCount; k++) {
			StandingChange s = standing[k];
			if (s.x >> 3 == chunkX && s.y >> 3 == chunkY) {
				if (s.doubted) continue;
				s.waiting = standingWaits = true;
			}
			standing[kept++] = s;
		}
		standingCount = kept;
		i = -1;
	}
}

// Does one to the map on screen, if there is a map at that place.
static void changeShow(StandingChange* s) {
	int x = s->x - (mapZoneX - 6) * 8, y = s->y - (mapZoneY - 6) * 8;
	if (x < keptMinX || y < keptMinY || x > keptMaxX || y > keptMaxY) return; // it waits for the next map
	s->waiting = false;
	int level = actualLevel(s->plane, x, y);
	if (level >= SCENE_LEVELS) return;
	changesHold();
	removeAt(level, x, y, SHAPE_LAYERS[s->shape]);
	if (s->id != -1) addAt(s->id, level, s->plane, x, y, s->shape, s->rotation);
	panelDirty = true;
}

// What can be seen comes first, and the rest after it. A few at a time, since each is made from its models.
static void changesCatchUp(void) {
	if (!standingWaits) return;
	standingWaits = false;
	int hereX = net_world_x(&net), hereY = net_world_y(&net), near = RADII[radiusIndex] + 4;
	for (int pass = 0; pass < 2; pass++)
		for (int i = 0; i < standingCount; i++) {
			StandingChange* s = &standing[i];
			if (!s->waiting) continue;
			if (pass == 0 && (abs(s->x - hereX) > near || abs(s->y - hereY) > near)) continue;
			if (nowMs() - changesSince >= (pass ? STANDING_MS_A_FRAME : CHANGES_MS_A_FRAME)) {
				standingWaits = true;
				return;
			}
			changeShow(s);
		}
}

// While a map is built there may be next to nothing left, and then changes wait a few frames.
#define CHANGES_ROOM (1024 * 1024)
static bool changesNoMemory(void) {
	if (!mapThread || (net.changeCount == 0 && !standingWaits)) return false;
	struct mallinfo info = mallinfo();
	return (long)__ctru_heap_size - (long)info.arena + (long)info.fordblks < CHANGES_ROOM;
}

static void applyChanges(void) {
	NetLocChange c;
	changesIdle = false;
	changesSince = nowMs();
	scene.keepModels = 1; // the same few are asked for again and again
	while (net_next_change(&net, &c)) {
		if (c.x >= SCENE_SIZE || c.y >= SCENE_SIZE || c.shape > 22) continue;
		int x = c.x + mapShiftX, y = c.y + mapShiftY;
		bool here = x >= keptMinX && y >= keptMinY && x <= keptMaxX && y <= keptMaxY;
		if (c.kind == NET_CHANGE_RESET) {
			if (changesReset(c.x, c.y) || !standingLost) continue;
			changesHold();
			resetChunk(x, y);
			continue;
		}
		if (c.kind == NET_CHANGE_ANIM) {
			int level = here ? actualLevel(c.plane, x, y) : SCENE_LEVELS;
			if (level >= SCENE_LEVELS) continue;
			StandingChange* s = standingAt((net.zoneX - 6) * 8 + c.x, (net.zoneY - 6) * 8 + c.y, c.plane, SHAPE_LAYERS[c.shape]);
			if (s && s->waiting) changeShow(s); // or there would be nothing to move
			changesHold();
			movingOnce(c.id, level, x, y, SHAPE_LAYERS[c.shape], c.shape, c.rotation);
			continue;
		}
		StandingChange* s = changeRemember(&c);
		changesApplied++;
		if (!s) continue;
		if (nowMs() - changesSince < CHANGES_MS_A_FRAME) changeShow(s);
		else standingWaits = true;
	}
	changesDoubted();
	changesCatchUp();
}
