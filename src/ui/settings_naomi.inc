/*
 * NaomiStation - Settings' rows (from StubStation's), included by settings_screen.c (STATION_SETTINGS_INC in the profile):
 * the starting point of a new system's (tools/new-station.py copies it as settings_<system>.inc).
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A system's rows: STATION_SWAPS (SwanStationPS5's rows taken out, and the ones put in their places) and STATION_ADDS
 * (rows added at the start or the end of a tab), which station_rows (settings_screen.c) applies to each tab. A row:
 *   {section (a heading above it, or NULL), name, help, kind (K_TOGGLE, K_CHOICE, K_SLIDER, K_INFO, K_ACTION),
 *    when it applies (APPLY_NOW, APPLY_NEXT_GAME), special (SP_NONE, or a screen it opens), per-game (false) or
 *    global (true), the Settings field (BOOL_FIELD(x), INT_FIELD(x): src/SwanStationPS5.h, read and written by
 *    src/config.c), the choices' names and their count, a slider's base, and an order for the choices (or NULL)}
 * A system's settings reach its core as libretro options in src/core/host.c (apply_pce_options is TurboStation's).
 * settings_pce.inc and settings_saturn.inc are the two full examples.
 */

static const Row NAOMI_PADS[] = {
    {NULL, "Left stick as D-pad", "The left stick moves the D-pad too.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, INT_FIELD(stick_dpad), STATION_STICK, 2, 0, STATION_STICK_ORDER},
};

static const char *const NAOMI_RES_NAMES[] = {"Automatic", "Native (640x480)", "2x (1280x960)", "1440x1080", "3x (1920x1440)"};

/* (MULTIBOARD_*, src/core/host.h) */
static const char *const NAOMI_F355_VIEWS[] = {"Cabinet", "Cabinet, closer", "In a row, with gaps", "In a row", "Middle screen only"};

static const char *const NAOMI_F355_SEATS[] = {"Automatic", "One player", "Two players"};

static const Row NAOMI_RES[] = {
    {NULL, "Internal resolution", "How sharply Flycast draws the game. 1440x1080 is the sharpest that fits the screen, but it is not a whole multiple of the original 640x480, so some 2D games (Street Fighter Zero 3 Upper, for one) can show thin lines between their sprites and tiles. Native or 2x keeps them clean. Automatic picks 2x for the 2D games and 1440x1080 for the 3D ones.",
     K_CHOICE, APPLY_NEXT_GAME, SP_NONE, false, INT_FIELD(flycast_res), NAOMI_RES_NAMES, 5, 0, NULL},
    {NULL, "F355 Challenge screens", "F355 Challenge Deluxe and F355 Challenge 2 run on three screens. Cabinet: as they stand in the arcade, the side ones turned towards the driver, with a gap between. Cabinet, closer: a larger middle screen, and the side ones run past the TV's edges. The game menu's Screens changes it too.",
     K_CHOICE, APPLY_NOW, SP_NONE, false, INT_FIELD(f355_view), NAOMI_F355_VIEWS, 5, 0, NULL},
    {NULL, "Split screen", "For two players, each with their own screen side by side on the TV and their own controller: F355 Challenge Twin, Virtual-On, Spikers Battle and OutTrigger against each other, SlashOut together, Spawn either way. Automatic: two players when a second controller is on as the game starts.",
     K_CHOICE, APPLY_NEXT_GAME, SP_NONE, false, INT_FIELD(f355_seats), NAOMI_F355_SEATS, 3, 0, NULL},
};

/* The adaptive triggers: Off, or On (trigger_effects' Automatic) */
static const char *const NAOMI_TRIGGER_FEELS[] = {"Off", "On"};
static const Row NAOMI_TRIGGERS[] = {
    {NULL, "Adaptive triggers", "The DualSense's adaptive triggers. On: with a light gun, {R2} resists, then gives way, like a gun's trigger, and in the driving games {L2} and {R2} firm up like a brake and a gas pedal. Off: the triggers always move freely.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, INT_FIELD(trigger_effects), NAOMI_TRIGGER_FEELS, 2, 0, NULL},
};

static const char *const NAOMI_GUN_SHIFT[] = {"%+d px"}; /* the slider's label: pixels */

/* the light gun and touchscreen games (controls_gun_for), with the crosshair the app draws where each player aims */
static const Row NAOMI_AIM[] = {
    {NULL, "Light gun", "Light gun and touchscreen games (Confidential Mission, The House of the Dead 2, Manic Panic Ghosts...): point the controller at the screen to aim (motion sensor), {R2} fires or touches, {L2} or {Square} shoots off the screen to reload, {L3} re-centres. Player 2 aims with the second controller. Automatic turns it on in those games.",
     K_CHOICE, APPLY_NOW, SP_NONE, false, INT_FIELD(lightgun), LIGHTGUNS, 3, 0, NULL},
    {NULL, "Move shots left or right", "Atomiswave light gun games (Sega Clay Challenge, Sports Shooting USA, Ranger Mission, Extreme Hunting): when shots land beside the crosshair, move them left (-) or right (+), a pixel of the game at a time. Set it in the game: choose This game first, so each game keeps its own.",
     K_SLIDER, APPLY_NOW, SP_NONE, false, INT_FIELD(gun_shift), NAOMI_GUN_SHIFT, 2 * GUN_SHIFT_MAX + 1, -GUN_SHIFT_MAX, NULL},
    {NULL, "Touchpad for touchscreen games", "Manic Panic Ghosts, Touch de Zunou, Touch de Uno...: touch the {Touchpad} where you want to touch the screen, instead of aiming with the motion sensor. Pressing the {Touchpad} down still puts in a coin.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, BOOL_FIELD(touchpad_aim), OFF_ON, 2, 0, NULL},
    STATION_CROSSHAIR_ROWS,
};

/* a Logitech G29 in the driving games (src/platform/ps5_wheel_game.c) */
static const char *const NAOMI_WHEEL_RANGES[] = {"180°", "270°", "360°", "540°", "900°"};
static const Row NAOMI_WHEEL[] = {
    {"Steering wheel", "Logitech G29", "Driving games (Crazy Taxi, Initial D, 18 Wheeler...): a Logitech G29 plugged into the PS5 steers, its pedals are the gas and the brake, its paddles change gear, and a press of its red dial puts in a coin. The controller works too.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, BOOL_FIELD(wheel), OFF_ON, 2, 0, NULL},
    {NULL, "Steering range", "How far the wheel turns from full left to full right in the game. An arcade cabinet's turns about 270°: less steers more sharply, more steers more gently.",
     K_CHOICE, APPLY_NOW, SP_NONE, false, INT_FIELD(wheel_range), NAOMI_WHEEL_RANGES, 5, 0, NULL},
    {NULL, "Force feedback", "How hard the wheel pulls and shakes, in the games whose cabinet did. In a game, the wheel's red dial changes it too. 0% turns it off.",
     K_SLIDER, APPLY_NOW, SP_NONE, false, INT_FIELD(wheel_force), NULL, 101, 0, NULL},
    {NULL, "Reverse force feedback", "Turn this on if the wheel pulls away from the middle, or the wrong way in a turn.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, BOOL_FIELD(wheel_force_invert), OFF_ON, 2, 0, NULL},
};

/* Samba de Amigo's maracas (src/core/naomi_maracas.c) */
static const char *const NAOMI_DEGREES[] = {"%d°"}, *const NAOMI_PLAIN[] = {"%d"};
static const Row NAOMI_MARACAS[] = {
    {"Maracas", "Controllers as maracas", "Samba de Amigo with a controller in each hand, its back in your palm, sticks and buttons facing down. Tilt it up for high, level for the middle and down for low, and shake it to play. The first two controllers are player 1's left and right hands, the next two player 2's (Player order changes which is which). Each needs its own signed-in user. Hold {L3} for a second to make how you hold it the middle. Off: the sticks, {Cross} and {Circle}.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, BOOL_FIELD(maracas), OFF_ON, 2, 0, NULL},
    {NULL, "High angle", "How far up a controller points, from level, before it counts as high. Lower it if high is hard to reach.",
     K_SLIDER, APPLY_NOW, SP_NONE, false, INT_FIELD(maraca_high), NAOMI_DEGREES, 81, 0, NULL},
    {NULL, "Low angle", "How far down a controller points, from level, before it counts as low. Lower it if low is hard to reach.",
     K_SLIDER, APPLY_NOW, SP_NONE, false, INT_FIELD(maraca_low), NAOMI_DEGREES, 81, 0, NULL},
    {NULL, "Reach the other side", "Some notes want both maracas on one side: point a controller across, towards the other hand's side, to play there. Off: each hand always plays its own side.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, BOOL_FIELD(maraca_cross), OFF_ON, 2, 0, NULL},
    {NULL, "Side angle", "How far across a controller points before it plays the other side. Raise it if a hand changes sides by itself, lower it if the other side is hard to reach. Hold {L3} for a second, pointing ahead, to set ahead again.",
     K_SLIDER, APPLY_NOW, SP_NONE, false, INT_FIELD(maraca_side), NAOMI_DEGREES, 51, 10, NULL},
    {NULL, "Shake sensitivity", "How gentle a shake counts, 1 to 10. Raise it if shakes are missed, lower it if moving your hands sets one off.",
     K_SLIDER, APPLY_NOW, SP_NONE, false, INT_FIELD(maraca_shake), NAOMI_PLAIN, 10, 1, NULL},
    {NULL, "Reverse high and low", "Turn this on if raising a controller plays the low notes.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, BOOL_FIELD(maraca_reverse), OFF_ON, 2, 0, NULL},
    {NULL, "Shake sound", "A rattle from the speaker of each controller as you shake it.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, BOOL_FIELD(maraca_sound), OFF_ON, 2, 0, NULL},
    {NULL, "Show maraca heights", "Each controller's height and angle at the bottom of the screen, yellow as it shakes: for setting the angles above.",
     K_TOGGLE, APPLY_NOW, SP_NONE, false, BOOL_FIELD(maraca_show), OFF_ON, 2, 0, NULL},
};

static const char *const NAOMI_HELP_TIMES[] = {"Off", "3 seconds", "5 seconds", "10 seconds", "15 seconds"};

static const Row NAOMI_HELP[] = {
    {NULL, "Help when a game starts", "The buttons, shown at the bottom left as each game starts: the game menu's combination, the {Touchpad} for a coin, {Options} for Start, and with Enable Test Menu on in the game menu {Up} for Test and {Down} for Service. How long it stays, or Off.",
     K_CHOICE, APPLY_NOW, SP_NONE, true, INT_FIELD(game_help), NAOMI_HELP_TIMES, 5, 0, NULL},
};

static const Row NAOMI_VERSION[] = {
    {SwanStationPS5_TITLE, "Version", SwanStationPS5_TITLE "-PS5 by JJBurtenshaw: Sega Naomi, Naomi 2 and Sammy Atomiswave games on Flycast.",
     K_INFO, APPLY_NOW, SP_VERSION, true, NO_FIELD, NULL, 0, 0, NULL},
};

static const Row NAOMI_PEOPLE[] = {
    {"People", "Who's playing", "Profiles: each person keeps their own saves, save states, settings, play time and favourites. Games and covers are shared.",
     K_ACTION, APPLY_NOW, SP_WHO, true, NO_FIELD, NULL, 0, 0, NULL},
};

static const StationSwap STATION_SWAPS[] = {
    DROP(DISPLAY, "Load HD textures"),
    /* Flycast draws through Vulkan, so the CPU prescalers never see its picture: Internal resolution is the sharpness
     * control, as in ChihiroStation */
    DROP(DISPLAY, "Upscale filter"),
    DROP(DISPLAY, "Black frame insertion"), /* no black frame insertion until a fixed 120 Hz is known to work */
    DROP(DISPLAY, "BFI intensity"),
    /* Graphics: SwanStation's renderer and its enhancements, and the CPU Upscale (see Upscale filter above) */
    DROP(GRAPHICS, "Renderer"),
    SWAP(GRAPHICS, "Internal resolution", NAOMI_RES),
    DROP(GRAPHICS, "Precise geometry (PGXP)"),
    DROP(GRAPHICS, "True colour"),
    DROP(GRAPHICS, "Supersampling"),
    DROP(GRAPHICS, "Upscale"),
    /* Controls: no rumble (Flycast's libretro core sends none for the arcade boards) */
    DROP(CONTROLS, "Controller"),
    SWAP(CONTROLS, "Left stick as D-pad", NAOMI_PADS),
    DROP(CONTROLS, "Vibration"),
    SWAP(CONTROLS, "Light bar", STATION_LIGHTBAR),
    DROP(CONTROLS, "Players"), /* no multitap: players 3 and 4 are on the cabinets made for four (Flycast reads all four pads) */
    DROP(CONTROLS, "Rumble feel"),
    SWAP(CONTROLS, "Trigger effects", NAOMI_TRIGGERS), /* On / Off, as MegaStation's and CycleStation's */
    DROP(CONTROLS, "Swap {R2} / {L2} with {Cross} / {Square}"),
    DROP(CONTROLS, "NeGcon in compatible games"),
    DROP(CONTROLS, "Touchpad as a mouse"),
    SWAP(CONTROLS, "Light gun", NAOMI_AIM),
    DROP(CONTROLS, "Stick response"),
    DROP(CONTROLS, "Touchpad shortcuts"),
    DROP(LIBRARY, "Memory cards"), /* no Saves screen (STATION_NO_SAVES_SCREEN): Flycast keeps its own */
    /* the arcade shelf (Supermodel-PS5's): title screens as posters, no discs or cases */
    DROP(LIBRARY, "Disc animation"),
    DROP(LIBRARY, "Disc in tray"),
    DROP(LIBRARY, "Jewel cases"),
    DROP(LIBRARY, "Case size"),
    DROP(LIBRARY, "Box backs"),
    DROP(LIBRARY, "Game logos"), /* (the title screens have the logo) */
    DROP(LIBRARY, "Spines"),
    DROP(LIBRARY, "Cover lighting"),
    DROP(SYSTEM, "Start BIOS"),
    DROP(SYSTEM, "Region"), /* a new system's emulation rows go in its place: SWAP(SYSTEM, "Region", ...) */
    DROP(SYSTEM, "Fast CD loading"),
    DROP(SYSTEM, "PS1 startup intro"),
    DROP(SYSTEM, "Known game fixes"),
    DROP(SYSTEM, "Rewind"),
    DROP(SYSTEM, "Run-ahead"),
    DROP(SYSTEM, "Ask when a disc is put in"),
    DROP(SYSTEM, "Install to external memory"),
    SWAP(SYSTEM, "Who's playing", NAOMI_PEOPLE),
    SWAP(ABOUT, "Version", NAOMI_VERSION),
    DROP(ABOUT, "BIOS"),
    DROP(ABOUT, "Created by"),
    DROP(ABOUT, "Check for updates"),
    DROP(ABOUT, "Check when " SwanStationPS5_TITLE " starts"),
};

static const StationAdd STATION_ADDS[] = {
    ADD(ABOUT, true, STATION_CREDITS_FIRST),
    ADD(DISPLAY, true, STATION_PICTURE),
    ADD(CONTROLS, false, NAOMI_WHEEL),
    ADD(CONTROLS, false, NAOMI_MARACAS),
    ADD(CONTROLS, false, STATION_GAME_MENU),
    ADD(CONTROLS, false, NAOMI_HELP),
};
