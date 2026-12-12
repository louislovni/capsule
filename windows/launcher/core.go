package main

// gameCore: a game running on PokeDaisy's libretro core through Capsule's bridge (Core/bridge/lr_bridge.h), as the
// iPhone and Android apps run it. Capsule.exe loads capsule_bridge.dll itself (core_windows.go); the tests load the
// host's build with cgo (core_cgo.go, -tags lrcgo). Every call but setKeys / setPointer from one OS thread (player.go).
// scale3DS: a 3DS game's 3D at 1x, 2x or 3x (lr_set_3ds_scale), given to the bridge before it starts the game
var scale3DS = 1

type gameCore interface {
	runFrame(discardAudio bool)
	// video: the last frame, w x h pixels of R, G, B, unused (valid until the next frame).
	video() (w, h int, px []byte)
	audioRate() int
	frameRateMilli() int
	// audioRead: interleaved stereo samples into out (len(out) / 2 frames); how many frames.
	audioRead(out []int16) int
	setKeys(keys uint32)
	setPointer(down bool, x, y int)
	// setAnalog: a stick (0 left: a 3DS's circle pad, 1 right: its C-stick), -32767..32767 each axis, y down
	setAnalog(stick, x, y int)
	// setSingleScreen: a 3DS game on one screen at a time (L3 swaps which) or both
	setSingleScreen(single bool)
	// battleAction: a Pokémon 3DS battle, from the page's panel over the top screen: 0-3 a move, 4 bag, 5 run, 6 Pokémon
	battleAction(action int)
	// battleMenu: the battle's menu on the bottom screen: 0 none, 1 the battle's, 2 its moves (+4: the bottom screen shown)
	battleMenu() int
	// debugDump: F9 in a 3DS game: its memory and screens next to the core log (diagnostics)
	debugDump()
	setPanel(panel string)
	setLanguage(code string)
	flushSave() bool
	// assist: the assistant's JSON (lr_assist) into buf; its length, -1 = none, > len(buf) - 1 = too small.
	assist(buf []byte) int
	// assistMap: the assistant's map (lr_assist_map: the region map with the player) into out, 0xAARRGGBB; its size,
	// 0, 0 = none (or out too small: w x h is what it needs, drawn false)
	assistMap(out []uint32) (w, h int, drawn bool)
	// assistZone: a place on that map, at its pixel (x, y): its wild monster and items (lr_assist_zone's JSON)
	assistZone(x, y int, buf []byte) int
	// (X, the HUD's parts and the quick menu ask for Capsule's assistant - assistRequest: 1 = asked, tab 0 team (+ slot),
	// 1 the place's wild creature, 2 the bag, 3 the map.)
	// hudHidden: the core's own HUD (its team, map and buttons over the picture) off: the page shows its own
	hudHidden(hidden bool)
	// dsLayout: a DS game's screens (lr_ds_layout): the touch screen small in the bottom right corner, else one screen
	dsLayout(small bool)
	// zoom: the picture's zoom (lr_zoom: a GBA game's map), whole scales closer (+) or farther (-), 0 = as it fills
	zoom(step int)
	// difficulty: the trainers' teams stronger (lr_difficulty: 0 normal, 1 difficile, 2 extrême)
	difficulty(level int)
	assistRequest() (asked bool, tab, slot int)
	saveState(path string) bool
	loadState(path string) bool
	// The DS carts' extras (lr_battle_sprites, lr_weather_cart, lr_ambience, lr_dynamic_weather, lr_nature,
	// lr_follower): a cart's path, "" for none.
	battleSprites(nds string)
	weatherCart(nds string)
	ambience(dsWeather bool, seasons int)
	dynamicWeather(on bool)
	nature(on bool)
	follower(nds string)
	// scene: lr_scene's values after a frame into out (how many; 0 = none), lights: lr_lights' 5 floats a light
	// (how many lights) - the page's weather and night lights follow them.
	// ÉVÉNEMENTS (lr_events, lr_event_give): the old distribution events as JSON ("" none), one given (its code)
	events() string
	eventGive(id int) int
	scene(out []int32) int
	lights(out []float32) int
	// relief: VUE 3D's map relief (lr_relief) into out, its size and the frame's 0..1 it covers; 0 x 0: none
	relief(out []byte, rect *[4]float32) (int, int)
	// reset: the game started again (REDÉMARRER: what wasn't saved in the game is lost)
	reset()
	// action: the HUD's buttons (lr_action: 1 = the game's PC, where the game allows it); 1 = started, 0 = not here
	action(a int) int
	// SON EN ACCÉLÉRÉ (lr_ff_sound, lr_ff_audio): before a batch of fast frames, whether the game's sound can stay at
	// 1x (true: the fast frames run without theirs, then ffAudio queues one frame's at the normal pace)
	ffSound(on bool) bool
	ffAudio()
	// SPRITES EN ACCÉLÉRÉ (lr_ff_sprites): the animated battle pictures by the clock (as at 1x when fast), or by frame
	ffSprites(on bool)
	destroy()
}

// The bridge's buttons (lr_bridge.h's LR_KEY_*).
const (
	keyB      = 1 << 0
	keyY      = 1 << 1
	keySelect = 1 << 2
	keyStart  = 1 << 3
	keyUp     = 1 << 4
	keyDown   = 1 << 5
	keyLeft   = 1 << 6
	keyRight  = 1 << 7
	keyA      = 1 << 8
	keyX      = 1 << 9
	keyL      = 1 << 10
	keyR      = 1 << 11
	keyL2     = 1 << 12
	keyR2     = 1 << 13
)
