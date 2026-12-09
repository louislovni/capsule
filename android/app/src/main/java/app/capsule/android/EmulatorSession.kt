package app.capsule.android

import android.content.Context
import android.graphics.Bitmap
import android.media.AudioAttributes
import android.media.AudioFormat
import android.media.AudioTrack
import android.os.Handler
import android.os.Looper
import java.io.File
import java.util.Locale

/**
 * A game running: the emulation thread (the core made, frames paced to the game's rate, the battery save written
 * every two seconds) and the audio thread (the bridge's ring buffer into an AudioTrack), as the iPhone app's
 * EmulatorSession and AudioOutput. The picture comes out as a Bitmap through [onFrame] on the main thread.
 */
class EmulatorSession(private val context: Context, val game: Game, private val library: GameLibrary) {
    @Volatile var speed = 1
    @Volatile var ffSound = true
    @Volatile var ffSprites = true
    @Volatile var paused = false
    @Volatile private var alive = true
    @Volatile private var core = 0L
    @Volatile private var panel = "auto"
    private var keys = 0
    private val pending = ArrayList<(Long) -> Unit>()
    private val main = Handler(Looper.getMainLooper())

    var onFrame: ((Bitmap) -> Unit)? = null
    var onError: ((String) -> Unit)? = null
    var onNotice: ((String) -> Unit)? = null

    private var thread: Thread? = null
    private var audioThread: Thread? = null

    fun start(initialPanel: String) {
        panel = initialPanel
        thread = Thread({ run() }, "capsule-emulation").apply {
            priority = Thread.MAX_PRIORITY
            start()
        }
    }

    /** The picture area changed (the phone turned): the GBA core lays its canvas out for it. */
    fun setPanel(p: String) {
        if (p == panel) return
        panel = p
        perform { Native.setPanel(it, p) }
    }

    /** A 3DS game on one screen (or both). */
    fun setSingleScreen(one: Boolean) {
        val c = core
        Native.setSingleScreen(c, one)
    }

    fun setKeys(k: Int) {
        keys = k
        val c = core
        if (c != 0L) Native.setKeys(c, k)
    }

    private val sticks = IntArray(4)

    /** A stick (0: a 3DS's circle pad, 1: its C-stick), -1..1 each axis, y down. */
    fun setAnalog(stick: Int, x: Float, y: Float) {
        val ix = (x.coerceIn(-1f, 1f) * 32767).toInt()
        val iy = (y.coerceIn(-1f, 1f) * 32767).toInt()
        if (sticks[stick * 2] == ix && sticks[stick * 2 + 1] == iy) return
        sticks[stick * 2] = ix
        sticks[stick * 2 + 1] = iy
        val c = core
        if (c != 0L) Native.setAnalog(c, stick, ix, iy)
    }

    fun setPointer(down: Boolean, x: Int, y: Int) {
        val c = core
        if (c != 0L) Native.setPointer(c, down, x, y)
    }

    /** Runs [body] on the emulation thread between two frames. */
    /** A place on the assistant's map, at its picture's pixel (x, y): its wild monster and items, on the main thread. */
    fun assistZone(x: Int, y: Int, done: (Assist.Zone?) -> Unit) = perform { core ->
        val json = Native.assistZone(core, x, y)
        val zone = json?.let { Assist.parseZone(it) }
        android.os.Handler(android.os.Looper.getMainLooper()).post { done(zone) }
    }

    fun perform(body: (Long) -> Unit) {
        synchronized(pending) { pending.add(body) }
    }

    fun saveState(slot: Int = 0) = perform {
        val ok = Native.saveState(it, library.stateFile(game, slot).path)
        notice(if (ok) "État sauvegardé" else "L'état n'a pas pu être sauvegardé")
    }

    fun loadState(slot: Int = 0) = perform {
        val f = library.stateFile(game, slot)
        val ok = f.exists() && Native.loadState(it, f.path)
        notice(if (ok) "État chargé" else "Aucun état sauvegardé")
    }

    fun hasState(slot: Int = 0) = library.stateFile(game, slot).exists()

    /** Redémarrer le jeu: what isn't saved in the game is lost. */
    fun reset() = perform { Native.reset(it) }

    /** The menu's look-and-feel settings, as the iPhone app gives them to the core (EmulatorSession.swift): the battle
     * sprites' cart, MÉTÉO DS / DYNAMIQUE / NATURE VIVANTE / SAISONS / MONSTER QUI SUIT. Emulation thread. */
    private fun applyAmbience(c: Long) {
        val s = Settings(context)
        Native.battleSprites(c, if (s.battleSprites) Carts.blackWhite(library)?.path else null)
        val hg = Carts.heartGold(library)?.path
        if (s.dsWeather && hg != null) Native.weatherCart(c, hg)
        Native.ambience(c, s.dsWeather, if (game.isDS) 0 else s.seasons)
        Native.dynamicWeather(c, s.dynamicWeather)
        Native.nature(c, s.nature)
        if (!game.isDS) Native.difficulty(c, s.difficulty)
        if (!game.isDS) Native.follower(c, if (s.follower) hg else null)
    }

    /** A setting changed in the menu: from the next frame. */
    fun ambienceChanged() = perform { applyAmbience(it) }

    /** Writes the battery save and stops (the thread finishes it). */
    fun stop() {
        alive = false
    }

    /** The assistant's latest read (main thread). */
    var onAssist: ((Assist.Data) -> Unit)? = null
    /** Capsule's own HUD on: the core's hidden, and the map read every two seconds for it. */
    @Volatile private var hudOn = true

    fun setZoom(step: Int) = perform { Native.zoom(it, step) }

    fun setCapsuleHud(on: Boolean) {
        hudOn = on
        perform { core -> Native.hudHidden(core, on); if (on) postMap(core) }
    }

    /** A HUD button: 1 = the game's PC. */
    fun hudAction(action: Int) = perform { core -> Native.action(core, action) }

    private fun postMap(core: Long) {
        val px = Native.assistMap(core)
        val bmp = if (px != null && px.size > 2 && px[0] > 0 && px[1] > 0)
            Bitmap.createBitmap(px, 2, px[0], px[0], px[1], Bitmap.Config.ARGB_8888) else null
        main.post { onAssistMap?.invoke(bmp) }
    }

    /** The core asks for the assistant (X, a HUD part, the quick menu): its tab and the team member. */
    var onAssistRequest: ((tab: Int, slot: Int) -> Unit)? = null

    /** The assistant's map (the region map with the player), read when the assistant opens. */
    var onAssistMap: ((Bitmap?) -> Unit)? = null

    /** The assistant opens: a fresh read of the game and its map, on the emulation thread (also while paused). */
    fun refreshAssist() = perform { core ->
        Native.assist(core)?.let { json -> Assist.parse(json)?.let { d -> main.post { onAssist?.invoke(d) } } }
        postMap(core)
    }

    private fun notice(text: String) = main.post { onNotice?.invoke(text) }

    private fun corePath(): String {
        val dir = context.applicationInfo.nativeLibraryDir
        return File(dir, when {
            game.is3DS -> "libcapsule_3ds.so" // Azahar's (.github/workflows/core3ds.yml)
            game.isDS -> "libpokedaisy_ds_libretro.so"
            else -> "libpokedaisy_gbc_libretro.so"
        }).path
    }

    private fun run() {
        Cloud.awaitIdle() // a save coming down from the account is written before the game opens it
        runCatching { library.prepareCompanionSettings() }
        if (game.is3DS) Native.setSingleScreen(0L, Settings(context).oneScreen3DS)
        val made = Native.create(corePath(), game.file.path, library.saveFile(game).path, library.dataDir.path, panel)
        if (made == 0L) {
            val why = Native.lastError()
            main.post { onError?.invoke(why.ifEmpty { "Le jeu n'a pas pu démarrer" }) }
            return
        }
        core = made
        Native.setLanguage(made, if (Locale.getDefault().language == "fr") "fr" else "en")
        Native.companionOff(made, true) // Capsule's assistant in place of PokeDaisy's companion
        Native.hudHidden(made, hudOn) // Capsule's own HUD (CapsuleHud) in place of the core's
        Native.zoom(made, Settings(context).zoom)
        Native.setKeys(made, keys)
        applyAmbience(made)
        // Co-op (Emerald, FireRed, LeafGreen, Unbound, Origin HeartGold): with a partner paired to this save, the link starts.
        val coopReady = CoopNative.coreAvailable(made)
        if (coopReady) CoopService.gameStarted(context, game)
        Friends.gameStarted(context, game)
        var coopWasLinked = false
        var coopLastState = CoopNative.LINK_OFF
        var coopLastCount = 0
        val audio = startAudio(made)
        val frameNanos = (1e9 / Native.frameRate(made).coerceIn(30.0, 120.0)).toLong()
        val rate = Native.audioRate(made)
        val audioTarget = rate / 20 // about 50 ms queued
        var deadline = System.nanoTime()
        var frameCost = 0L // one emulated frame's time on this phone (averaged)
        var restCost = 0L  // the rest of a tick
        var frames = 0
        var pixels = IntArray(0)
        var bitmaps = arrayOfNulls<Bitmap>(2)
        var which = 0
        while (alive) {
            val work = synchronized(pending) { ArrayList(pending).also { pending.clear() } }
            for (body in work) body(made)
            if (paused) {
                Thread.sleep(20)
                deadline = System.nanoTime()
                continue
            }
            // Fast: as many frames as fit in one frame's time on this phone (up to the speed asked), so the picture and
            // the music (SON EN ACCÉLÉRÉ: one frame's sound a tick) keep their pace on a phone that can't run x4.
            val s = if (speed > 1 && frameCost > 0) ((frameNanos * 85 / 100 - restCost) / frameCost).toInt().coerceIn(1, speed) else speed
            val coop = coopReady && CoopService.isLinked
            val steady = Native.ffSound(made, ffSound && s > 1)
            Native.ffSprites(made, ffSprites)
            val ran = System.nanoTime()
            for (i in 0 until s) {
                Native.runFrameHidden(made, s > 1, i < s - 1) // only the last fast frame is drawn
                if (coop) coopFrame(made)
            }
            val ranFor = System.nanoTime() - ran
            frameCost = if (frameCost == 0L) ranFor / s else (frameCost * 7 + ranFor / s) / 8
            if (steady) Native.ffAudio(made)
            if (coopWasLinked && !coop) CoopNative.coreStop(made) // the partner goes from the map with the link
            // A joined battle waits for the link, or is undone: the link to the partner it goes with (a group: the core's
            // focus; told each frame, the core moves it down itself when the focus changes).
            if (coopReady) CoopNative.coreBattleLink(made, coop && CoopService.isFocusLinked)
            coopWasLinked = coop
            if (coopReady && frames % 30 == 0) {
                val st = CoopService.state.value
                val joined = st.linkState == CoopNative.LINK_CONNECTED
                if (st.linkState != coopLastState || (joined && st.linkedCount != coopLastCount)) {
                    if (joined) notice(
                        if (st.linkedCount < coopLastCount && coopLastState == st.linkState) "Un joueur a quitté la partie"
                        else if (st.linkedCount > 1) "Vous jouez à ${st.linkedCount + 1}" else "${st.linkPartner} joue avec toi")
                    else if (coopLastState == CoopNative.LINK_CONNECTED) notice("Connexion perdue avec ${st.linkPartner}")
                    coopLastState = st.linkState
                    coopLastCount = if (joined) st.linkedCount else 0
                }
            }

            // The picture: two bitmaps in turn, so the one on screen is never the one being written.
            val w = Native.videoWidth(made)
            val h = Native.videoHeight(made)
            if (w > 0 && h > 0) {
                if (pixels.size < w * h) pixels = IntArray(w * h)
                if (Native.copyVideo(made, pixels) > 0) {
                    var bmp = bitmaps[which]
                    if (bmp == null || bmp.width != w || bmp.height != h) {
                        bmp = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888)
                        bitmaps[which] = bmp
                    }
                    bmp!!.setPixels(pixels, 0, w, 0, 0, w, h)
                    val shown: Bitmap = bmp
                    which = 1 - which
                    main.post { onFrame?.invoke(shown) }
                }
            }

            frames++
            // The assistant: the core's read of the game, twice a second (GBA and DS games).
            Native.assistRequest(made).takeIf { it >= 0 }?.let { r -> main.post { onAssistRequest?.invoke(r / 16, r % 16) } }
            if (frames % 30 == 0) Native.assist(made)?.let { json ->
                Assist.parse(json)?.let { d -> main.post { onAssist?.invoke(d) } }
            }
            if (frames % 120 == 0 && !Native.flushSave(made)) notice("La sauvegarde n'a pas pu être écrite")
            if (hudOn && frames % 120 == 60) postMap(made) // the HUD's map, every two seconds

            // the rest of the tick (the picture, the assistant): what's left for the fast frames
            val rest = System.nanoTime() - ran - ranFor
            restCost = if (restCost == 0L) rest else (restCost * 7 + rest) / 8
            // Paced to the game's rate, nudged by the sound queued (too much: wait a little longer).
            deadline += frameNanos
            val queued = Native.audioQueued(made)
            if (s == 1 && queued > audioTarget * 2) deadline += frameNanos / 4
            val now = System.nanoTime()
            val wait = deadline - now
            if (wait > 0) Thread.sleep(wait / 1_000_000, (wait % 1_000_000).toInt())
            else if (wait < -frameNanos * 4) deadline = now
        }
        Native.flushSave(made)
        if (coopReady) CoopService.gameStopped()
        Friends.gameStopped()
        audio?.let { it.second.interrupt(); it.second.join(500); it.first.release() }
        core = 0L
        Native.destroy(made)
    }

    private var coopFocus = 0 // the core's pick for the battles and trades (CoopService.setFocus)

    /** One frame of co-op: the partner's presence and battle messages into the core, the player's out of it. */
    private fun coopFrame(made: Long) {
        val now = CoopService.now.toInt()
        for ((slot, m) in CoopService.takePresence()) CoopNative.coreReceiveSlot(made, slot, m, now)
        CoopNative.coreFrame(made, now)?.let { CoopService.sendPresence(it) }
        val focus = CoopNative.coreFocus(made)
        if (focus != coopFocus) {
            coopFocus = focus
            CoopService.setFocus(focus)
        }
        for ((type, bytes) in CoopService.takeBattle()) CoopNative.coreBattleIn(made, type, bytes)
        while (true) {
            val out = CoopNative.coreBattleOut(made) ?: break
            val type = (out[0].toInt() and 0xFF) or ((out[1].toInt() and 0xFF) shl 8) or ((out[2].toInt() and 0xFF) shl 16) or (out[3].toInt() shl 24)
            CoopService.sendBattle(type, out.copyOfRange(4, out.size))
        }
    }

    private fun startAudio(made: Long): Pair<AudioTrack, Thread>? {
        val rate = Native.audioRate(made)
        if (rate <= 0) return null
        val min = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_STEREO, AudioFormat.ENCODING_PCM_16BIT)
        val track = AudioTrack.Builder()
            .setAudioAttributes(AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setAudioFormat(AudioFormat.Builder().setSampleRate(rate).setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).build())
            .setBufferSizeInBytes(maxOf(min, rate / 10 * 4))
            .setTransferMode(AudioTrack.MODE_STREAM)
            .setPerformanceMode(AudioTrack.PERFORMANCE_MODE_LOW_LATENCY)
            .build()
        track.play()
        val t = Thread({
            val buf = ShortArray(1024 * 2)
            val silence = ShortArray(256 * 2)
            while (!Thread.currentThread().isInterrupted && alive) {
                val n = Native.audioRead(made, buf)
                if (n > 0) track.write(buf, 0, n * 2)
                else if (paused) Thread.sleep(10)
                else track.write(silence, 0, silence.size) // the queue ran dry: a moment of silence, not a stall
            }
            runCatching { track.stop() }
        }, "capsule-audio")
        t.priority = Thread.MAX_PRIORITY
        t.start()
        return track to t
    }
}
