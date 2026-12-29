// Notices when the game goes on but there is nothing to see of the world, which players have reported and nobody has
// explained. It writes down what the picture was made from, and builds the map again when none of it is drawn.

#define WATCH_EVERY_MS 500
#define WATCH_BAD 4             // looks in a row before it counts
#define WATCH_LONG 40            // and before a map that is already on the way is given up
#define WATCH_AGAIN_MS 60000    // between two maps built for this
#define WATCH_SAMPLES 16        // across and down

static bool watchTestLost = false; // for the self-test: draws none of the map
static bool watchTestOnly = false; // and this only looks, without building anything again
static long watchEmpties = 0, watchBlanks = 0, watchRebuilds = 0;
static bool watchRebuild = false;  // the map is to be built again

// Whether the last picture is one colour all over, going by some of it. Even a bare sky has the cursor and letters on it, but
// these are small, so they are mostly missed here.
static bool watchBlank(u32* colour) {
	const int width = gameOnBottom ? 320 : 400;
	u8* fb = gfxGetFramebuffer(gameOnBottom ? GFX_BOTTOM : GFX_TOP, GFX_LEFT, NULL, NULL);
	GSPGPU_InvalidateDataCache(fb, (u32)gameBytes());
	int other = 0;
	const u8* first = fb + (width / 2 * 240 + 120) * 3;
	for (int i = 0; i < WATCH_SAMPLES; i++)
		for (int k = 0; k < WATCH_SAMPLES; k++) {
			const u8* p = fb + ((width * (2 * i + 1) / (2 * WATCH_SAMPLES)) * 240 + 240 * (2 * k + 1) / (2 * WATCH_SAMPLES)) * 3;
			if (memcmp(p, first, 3) != 0) other++;
		}
	*colour = (u32)first[2] << 16 | (u32)first[1] << 8 | first[0];
	return other <= WATCH_SAMPLES * WATCH_SAMPLES / 50;
}

static void watchWrite(const char* what, u32 colour) {
	const View v = viewNow();
	int seen = 0;
	for (u32 i = 0; i < chunkCount; i++) if (chunks[i].seen) seen++;
	logLine("%s at %d,%d,%d, colour %06lX, map %d,%d shift %d,%d", what, net_world_x(&net), net_world_y(&net), net.plane, (unsigned long)colour, mapZoneX, mapZoneY, mapShiftX, mapShiftY);
	logLine(" drawn: %lu of %lu squares in view %d, %lu triangles, %lu draws, commands %.3f most %.3f, cut %ld", (unsigned long)chunkCount, (unsigned long)mesh.chunkCount, seen, (unsigned long)trisOfMap, (unsigned long)drawCalls,
		commandsLast, cmdPeak, cmdFramesCut);
	logLine(" view: eye %.2f,%.2f,%.2f to %.2f,%.2f,%.2f turn %.2f tilt %.2f zoom %.1f rise %.1f locked %d", v.eyeX, v.eyeY, v.eyeZ, targetX, targetH, targetZ, v.yaw, v.pitch, zoom, cameraRise, camera.locked);
	logLine(" light %.2f,%.2f,%.2f fog %.1f to %.1f sky %06lX, gpu %.1f ms, building %d moving %d", airNow.light.r, airNow.light.g, airNow.light.b, fogNear, fogEnd, (unsigned long)skyColour() >> 8, C3D_GetDrawingTime(), mapThread != NULL, settling);
	logMemory("then");
}

// After every picture.
static void watchTick(bool sceneReady) {
	static u32 last = 0;
	static int empties = 0, blanks = 0;
	static u32 rebuiltAt = 0;
	const u32 now = (u32)nowMs();
	if (!sceneReady || !mapVisible() || !mapLoaded) {
		empties = blanks = 0;
		return;
	}
	if (now - last < WATCH_EVERY_MS) return;
	last = now;
	const View v = viewNow();
	const bool lost = !isfinite(v.eyeX + v.eyeY + v.eyeZ + v.yaw + v.pitch);
	u32 colour = 0;
	const bool blank = watchBlank(&colour);
	blanks = blank ? blanks + 1 : 0;
	// A cutscene may look at nothing on purpose.
	empties = lost || (trisOfMap == 0 && !camera.locked) ? empties + 1 : 0;
	if (empties == WATCH_BAD) {
		watchEmpties++;
		watchWrite(lost ? "the view is lost" : "none of the world is drawn", colour);
	} else if (blanks == WATCH_BAD) {
		watchBlanks++;
		watchWrite("the picture is one colour", colour);
	}
	if (empties >= (mapThread && !mapDropping ? WATCH_LONG : WATCH_BAD) && !watchTestOnly && (!rebuiltAt || now - rebuiltAt >= WATCH_AGAIN_MS)) {
		rebuiltAt = now;
		watchRebuild = true;
	}
}

// Before the next picture. Returns false if the map could not be built.
static bool watchRepair(void) {
	watchRebuild = false;
	watchRebuilds++;
	logLine("the map is built again");
	yaw = isfinite(yaw) ? yaw : 0;
	pitch = isfinite(pitch) ? pitch : 0.6f;
	zoom = isfinite(zoom) ? zoom : 13.0f;
	if (!isfinite(cameraRise)) cameraRise = CAMERA_LOW;
	return loadFromServer(); // which also puts the view back on the player
}
