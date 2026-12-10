package app.capsule.android

/** lr_bridge.h, through capsule_jni.c: one core at a time, its handle a Long (0 = none). */
object Native {
    init {
        System.loadLibrary("capsulejni")
    }

    // Buttons, as bits of RETRO_DEVICE_ID_JOYPAD_* ids.
    const val KEY_B = 1 shl 0
    const val KEY_Y = 1 shl 1
    const val KEY_SELECT = 1 shl 2
    const val KEY_START = 1 shl 3
    const val KEY_UP = 1 shl 4
    const val KEY_DOWN = 1 shl 5
    const val KEY_LEFT = 1 shl 6
    const val KEY_RIGHT = 1 shl 7
    const val KEY_A = 1 shl 8
    const val KEY_X = 1 shl 9
    const val KEY_L = 1 shl 10
    const val KEY_R = 1 shl 11
    const val KEY_L2 = 1 shl 12 // a 3DS's ZL
    const val KEY_R2 = 1 shl 13 // a 3DS's ZR
    const val KEY_L3 = 1 shl 14 // a 3DS game on one screen: the other one
    const val KEY_R3 = 1 shl 15 // the right stick's click: a GBA game's ZOOM OUT in EXPAND (the bridge's)

    @JvmStatic external fun create(core: String, rom: String, save: String, data: String, panel: String): Long
    @JvmStatic external fun lastError(): String
    @JvmStatic external fun destroy(core: Long)
    @JvmStatic external fun setPanel(core: Long, panel: String)
    @JvmStatic external fun setLanguage(core: Long, code: String)
    @JvmStatic external fun runFrame(core: Long, discardAudio: Boolean)
    @JvmStatic external fun runFrameHidden(core: Long, discardAudio: Boolean, hideVideo: Boolean)
    @JvmStatic external fun setKeys(core: Long, keys: Int)
    /** A stick (0: a 3DS's circle pad, 1: its C-stick), -32767..32767 each axis, y down. */
    @JvmStatic external fun setAnalog(core: Long, stick: Int, x: Int, y: Int)
    /** A 3DS game on one screen at a time (KEY_L3 swaps which) or both; core 0: for the next game. */
    @JvmStatic external fun setSingleScreen(core: Long, one: Boolean)
    @JvmStatic external fun setPointer(core: Long, down: Boolean, x: Int, y: Int)
    @JvmStatic external fun videoWidth(core: Long): Int
    @JvmStatic external fun videoHeight(core: Long): Int
    @JvmStatic external fun copyVideo(core: Long, out: IntArray): Int
    @JvmStatic external fun audioRate(core: Long): Int
    @JvmStatic external fun frameRate(core: Long): Double
    @JvmStatic external fun audioRead(core: Long, out: ShortArray): Int
    @JvmStatic external fun audioQueued(core: Long): Int
    @JvmStatic external fun flushSave(core: Long): Boolean
    @JvmStatic external fun saveState(core: Long, path: String): Boolean
    @JvmStatic external fun loadState(core: Long, path: String): Boolean
    @JvmStatic external fun ffSound(core: Long, on: Boolean): Boolean
    @JvmStatic external fun ffSprites(core: Long, on: Boolean)
    @JvmStatic external fun ffAudio(core: Long)
    @JvmStatic external fun reset(core: Long)
    @JvmStatic external fun battleSprites(core: Long, ndsPath: String?)
    @JvmStatic external fun assist(core: Long): String?
    /** ÉVÉNEMENTS: the game's old distribution events (JSON), and one given (0 given, 1 had it, 2 not now, 3 full, 4 none). */
    @JvmStatic external fun events(core: Long): String?
    @JvmStatic external fun eventGive(core: Long, id: Int): Int
    /** PokeDaisy's companion off: X, the HUD and the quick menu ask for the assistant instead. */
    @JvmStatic external fun companionOff(core: Long, off: Boolean)
    /** The core's HUD hidden: the app draws its own (team, map, buttons). */
    @JvmStatic external fun hudHidden(core: Long, hidden: Boolean)
    @JvmStatic external fun zoom(core: Long, step: Int)
    /** The app's HUD buttons: 1 = the game's PC. Emulation thread. */
    @JvmStatic external fun action(core: Long, action: Int): Int
    /** What the core asked the assistant to open: tab * 16 + slot, or -1. Emulation thread. */
    @JvmStatic external fun assistRequest(core: Long): Int
    /** The assistant's map: [width, height, ARGB pixels...], or null. Emulation thread. */
    @JvmStatic external fun assistMap(core: Long): IntArray?
    /** A place on the assistant's map, at its picture's pixel (x, y): its wild monster and items as JSON, or null. */
    @JvmStatic external fun assistZone(core: Long, x: Int, y: Int): String?
    @JvmStatic external fun weatherCart(core: Long, ndsPath: String?)
    @JvmStatic external fun follower(core: Long, ndsPath: String?)
    @JvmStatic external fun ambience(core: Long, dsWeather: Boolean, seasons: Int)
    @JvmStatic external fun dynamicWeather(core: Long, on: Boolean)
    @JvmStatic external fun nature(core: Long, on: Boolean)
    /** DIFFICULTÉ (lr_difficulty): 0 normale, 1 difficile, 2 extrême. */
    @JvmStatic external fun difficulty(core: Long, level: Int)
}
