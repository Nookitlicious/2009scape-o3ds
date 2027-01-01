// Which button does what. Each action has one button and each button one action, so choosing a button that is taken
// gives its action the old one. All the rest of the game knows buttons only by what they do at first: they are changed
// into that here. This console has no ZL, ZR or C-stick, but they stay in the list, since what they do at first can be given to
// another button. So the camera has the D-pad, L and R from the start, and the two for the tabs have no button. The Circle Pad, the stylus and Start, which quits, are always the same, and so are the buttons of lists, maps and books.

static bool bookOpen(void); // in screens.inc
static bool paperMoves(void);
static bool pageTurns(void);
static bool controlsScroll(int step);

static const struct {
	const char* name;
	u32 key;                // what it is at first, and what the rest of the game takes for the action
	const char *picture, *says; // of that button
} BINDS[] = {
	{"Left click", KEY_A, "A", "A"},
	{"Left click 2", KEY_ZR, "None", "no button"},
	{"Right click", KEY_Y, "Y", "Y"},
	{"Right click 2", KEY_ZL, "None", "no button"},
	{"Cancel", KEY_B, "B", "B"},
	{"Quick Reply", KEY_X, "X", "X"},
	{"Previous tab", KEY_L, "L", "L"},
	{"Next tab", KEY_R, "R", "R"},
	{"Zoom in", KEY_DUP, "DU", "D-pad up"},
	{"Zoom out", KEY_DDOWN, "DD", "D-pad down"},
	{"Turn left", KEY_DLEFT, "DL", "D-pad left"},
	{"Turn right", KEY_DRIGHT, "DR", "D-pad right"},
	{"Turn left 2", KEY_CSTICK_LEFT, "None", "no button"},
	{"Turn right 2", KEY_CSTICK_RIGHT, "None", "no button"},
	{"Tilt up", KEY_CSTICK_UP, "None", "no button"},
	{"Tilt down", KEY_CSTICK_DOWN, "None", "no button"},
	{"Swap screens", KEY_SELECT, "SELECT", "Select"},
};
#define BIND_COUNT ((int)(sizeof(BINDS) / sizeof(BINDS[0])))
#define BINDS_FILE AUTOTEST_DIR "buttons-old.txt"

#define BIND_REPLY 5 // a plugin of the usual version. Here it only holds a button that does nothing
static bool bindsAsNew = false; // for the self-test, which mostly has the buttons of a New 3DS

// Second ones, which only make sense for buttons that are not there, and what this version does not have.
static bool bindHidden(int action) {
	return action == 1 || action == 3 || action == 12 || action == 13 || (action == BIND_REPLY && !bindsAsNew);
}


#define BIND_TILT_UP 14
#define BIND_TILT_DOWN 15
static const u8 BINDS_FIRST[BIND_COUNT] = {0, 1, 2, 3, 4, 5, BIND_TILT_UP, BIND_TILT_DOWN, 7, 6, 10, 11, 12, 13, 8, 9, 16};
static u8 binds[BIND_COUNT]; // for each action, whose button it has
static int bindAsked = -1;     // the action that waits for a button
static u32 bindLetGo = 0;      // the button that was chosen, which does nothing until it is let go
static bool bindSure = false;  // the reset was pressed once
static char bindSays[96] = ""; // what the last choice did

static void bindsReset(void) {
	for (int i = 0; i < BIND_COUNT; i++) binds[i] = bindsAsNew ? (u8)i : BINDS_FIRST[i];
}

static void bindsLoad(void) {
	bindsReset();
	FILE* f = fopen(BINDS_FILE, "r");
	if (!f) return;
	u32 seen = 0;
	for (int i = 0; i < BIND_COUNT; i++) {
		int v;
		if (fscanf(f, "%d", &v) != 1 || v < 0 || v >= BIND_COUNT) break;
		binds[i] = (u8)v;
		seen |= 1u << v;
	}
	fclose(f);
	if (seen != (1u << BIND_COUNT) - 1) bindsReset(); // each has to be there once
}

static void bindsSave(void) {
	FILE* f = fopen(BINDS_FILE, "w");
	if (!f) return;
	for (int i = 0; i < BIND_COUNT; i++) fprintf(f, "%d\n", binds[i]);
	fclose(f);
}

static void bindSet(int action, int button) {
	int other = 0;
	while (binds[other] != button) other++;
	if (other == action) snprintf(bindSays, sizeof(bindSays), "%s is still %s.", BINDS[action].name, BINDS[button].says);
	else if (bindHidden(other)) snprintf(bindSays, sizeof(bindSays), "%s: %s. Nothing uses %s now.", BINDS[action].name, BINDS[button].says, BINDS[binds[action]].says);
	else snprintf(bindSays, sizeof(bindSays), "%s: %s. %s: %s.", BINDS[action].name, BINDS[button].says, BINDS[other].name, BINDS[binds[action]].says);
	binds[other] = binds[action];
	binds[action] = (u8)button;
	bindsSave();
}

// Buttons as they are, into what they do. Those in fixed are themselves, and nothing else does what they do.
static u32 bindsTurn(u32 keys, u32 fixed) {
	u32 out = keys;
	for (int i = 0; i < BIND_COUNT; i++) out &= ~BINDS[i].key;
	for (int i = 0; i < BIND_COUNT; i++) {
		u32 button = BINDS[binds[i]].key;
		if (!(keys & button)) continue;
		if (button & fixed) out |= button;
		else if (!(BINDS[i].key & fixed)) out |= BINDS[i].key;
	}
	return out;
}

// The buttons that belong to what is open now.
static u32 bindsFixed(void) {
	if (!online) return 0;
	if (net.inLobby) return KEY_L | KEY_R | KEY_DUP | KEY_DDOWN; // the update log
	if (menuOpen) return KEY_DUP | KEY_DDOWN;
	u32 fixed = worldMapShows() ? KEY_L | KEY_R | KEY_DUP | KEY_DDOWN : 0;
	if (bookOpen() || paperMoves() || controlsScroll(0)) fixed |= KEY_DUP | KEY_DDOWN;
	if (pageTurns()) fixed |= KEY_DLEFT | KEY_DRIGHT;
	return fixed;
}

// While an action waits for its button. True if the buttons were for this.
static bool bindInput(u32 down) {
	if (bindAsked < 0) return false;
	if (controlsScroll(0)) {
		for (int i = 0; i < BIND_COUNT; i++) if (down & BINDS[i].key) {
			bindSet(bindAsked, i);
			bindLetGo = BINDS[i].key;
			bindAsked = -1;
			panelDirty = true;
			return true;
		}
		if (down & KEY_START) {
			snprintf(bindSays, sizeof(bindSays), "Start is always Quit. Press another button.");
			panelDirty = true;
		}
		if (!(down & KEY_TOUCH)) return true;
	}
	bindAsked = -1; // a press elsewhere, or the page is gone
	bindSays[0] = 0;
	panelDirty = true;
	return false;
}
