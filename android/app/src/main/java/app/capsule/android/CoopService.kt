package app.capsule.android

import android.content.Context
import android.net.nsd.NsdManager
import android.net.nsd.NsdServiceInfo
import android.net.wifi.WifiManager
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.os.SystemClock
import androidx.compose.runtime.mutableStateOf
import java.io.File
import java.net.Inet4Address
import java.net.InetAddress
import java.net.InetSocketAddress
import java.net.NetworkInterface
import java.net.ServerSocket
import java.net.Socket
import java.security.SecureRandom
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors

/** Core/coop through coop_jni.c. */
object CoopNative {
    init {
        System.loadLibrary("capsulejni")
    }

    const val PAIR_IDLE = 0
    const val PAIR_INVITING = 1
    const val PAIR_CONNECTING = 2
    const val PAIR_CONFIRM = 3
    const val PAIR_WAITING = 4
    const val PAIR_PAIRED = 5
    const val PAIR_FAILED = 6
    const val LINK_OFF = 0
    const val LINK_CONNECTING = 1
    const val LINK_CONNECTED = 2
    const val LINK_DISCONNECTED = 3
    const val FAIL_SAVE_ALREADY_PAIRED = 4

    @JvmStatic external fun create(secret: ByteArray, pairsPath: String, version: String, sink: Any): Long
    @JvmStatic external fun peerHex(h: Long): String
    @JvmStatic external fun lanName(h: Long): String
    @JvmStatic external fun lanUserData(h: Long): String
    @JvmStatic external fun setAddresses(h: Long, v4: ByteArray, port: Int)
    @JvmStatic external fun ticket(h: Long): String
    @JvmStatic external fun romAccepted(sha1: ByteArray): Boolean
    @JvmStatic external fun setGame(h: Long, sha1: ByteArray, save: ByteArray): Boolean
    @JvmStatic external fun accepted(h: Long, conn: Int, now: Long)
    @JvmStatic external fun dialed(h: Long, conn: Int, ok: Boolean, now: Long)
    @JvmStatic external fun data(h: Long, conn: Int, data: ByteArray, n: Int, now: Long)
    @JvmStatic external fun gone(h: Long, conn: Int, now: Long)
    @JvmStatic external fun lanSeen(h: Long, key: String, user: String, handle: Int)
    @JvmStatic external fun lanLost(h: Long, key: String)
    @JvmStatic external fun tick(h: Long, now: Long)
    @JvmStatic external fun pairOpen(h: Long, now: Long)
    @JvmStatic external fun roomOpen(h: Long, now: Long)
    @JvmStatic external fun roomIsOpen(h: Long): Boolean
    @JvmStatic external fun pairAuto(h: Long, on: Boolean)
    @JvmStatic external fun pairJoinLan(h: Long, key: String, now: Long): Boolean
    @JvmStatic external fun pairJoinTicket(h: Long, ticket: String, now: Long): Boolean
    @JvmStatic external fun pairAccept(h: Long, now: Long)
    @JvmStatic external fun pairDeny(h: Long, now: Long)
    @JvmStatic external fun pairClose(h: Long)
    @JvmStatic external fun setRelay(h: Long, on: Boolean)
    @JvmStatic external fun pairPartnerKey(h: Long): String
    @JvmStatic external fun pairsCurrentPartner(h: Long): String
    @JvmStatic external fun pairStep(h: Long): Int
    @JvmStatic external fun pairFail(h: Long): Int
    @JvmStatic external fun pairPartner(h: Long): String
    @JvmStatic external fun pairNearby(h: Long): String
    @JvmStatic external fun pairs(h: Long): String
    @JvmStatic external fun pairsRemove(h: Long, i: Int)
    @JvmStatic external fun pairsHasCurrent(h: Long): Boolean
    @JvmStatic external fun linkStart(h: Long, now: Long)
    @JvmStatic external fun linkStop(h: Long)
    @JvmStatic external fun linkState(h: Long): Int
    @JvmStatic external fun linkPartner(h: Long): String
    @JvmStatic external fun linkConnected(h: Long): Int
    @JvmStatic external fun linkFocusConnected(h: Long): Boolean
    @JvmStatic external fun linkSetFocus(h: Long, slot: Int)
    @JvmStatic external fun pairsCurrentCount(h: Long): Int
    @JvmStatic external fun pairsCurrentHas(h: Long, key: String): Boolean
    @JvmStatic external fun linkSendPresence(h: Long, data: ByteArray): Boolean
    @JvmStatic external fun linkSend(h: Long, type: Int, data: ByteArray): Boolean
    @JvmStatic external fun coreAvailable(core: Long): Boolean
    @JvmStatic external fun coreFrame(core: Long, now: Int): ByteArray?
    @JvmStatic external fun coreReceive(core: Long, data: ByteArray, now: Int)
    @JvmStatic external fun coreReceiveSlot(core: Long, slot: Int, data: ByteArray, now: Int)
    @JvmStatic external fun coreFocus(core: Long): Int
    @JvmStatic external fun coreStop(core: Long)
    @JvmStatic external fun coreBattleIn(core: Long, type: Int, data: ByteArray)
    @JvmStatic external fun coreBattleOut(core: Long): ByteArray?
    @JvmStatic external fun coreBattleLink(core: Long, connected: Boolean)
}

/**
 * Co-op ("Jouer ensemble"), as on iPhone (App/Coop/CoopService.swift): PokeDaisy's co-op link in C (Core/coop), and
 * here what C can't do - the TCP listener advertised on the Wi-Fi (NSD `_pdcoop._tcp`, TXT k and u), the discovery of
 * the other devices, the sockets, and the hand-off of presence and joined-battle messages to the game's core. So an
 * Android phone pairs and plays with an iPhone, a PC or another Android phone.
 *
 * Every call into the C host is on one thread ([handler]).
 */
object CoopService {
    /** Partners per save: a group of 4 players (COOP_GROUP_MAX). */
    const val GROUP_MAX = 3
    data class Nearby(val key: String, val label: String)
    data class Pair(val index: Int, val partner: String, val current: Boolean)
    data class State(
        val pairStep: Int = CoopNative.PAIR_IDLE, val pairFail: Int = 0, val partnerName: String = "", val partnerId: Int = 0,
        val nearby: List<Nearby> = emptyList(), val pairs: List<Pair> = emptyList(),
        val linkState: Int = CoopNative.LINK_OFF, val linkPartner: String = "", val ticket: String = "",
        val linkedCount: Int = 0, // the partners connected now (a group: up to 3)
        val roomOpen: Boolean = false, // this device's room is open
    )

    /** What the screens show (set from the co-op thread). */
    val state = mutableStateOf(State())
    /** The game picked for pairing (or being played) can do co-op. */
    val gameReady = mutableStateOf(false)

    private val thread = HandlerThread("capsule-coop").apply { start() }
    private val handler = Handler(thread.looper)
    private val main = Handler(Looper.getMainLooper())
    private lateinit var app: Context
    private var host = 0L

    private var server: ServerSocket? = null
    /** A connection: a TCP socket on the Wi-Fi, or a WebSocket through the relay ([ws]). */
    private class Conn(val socket: Socket?, val outgoing: Boolean) {
        @Volatile var ready = false
        @Volatile var ended = false
        @Volatile var ws: okhttp3.WebSocket? = null
        val writer: ExecutorService = Executors.newSingleThreadExecutor()
        fun shut() {
            runCatching { socket?.close() }
            ws?.close(1000, null)
        }
    }
    private val conns = HashMap<Int, Conn>()
    private var nextConn = 1

    private var nsd: NsdManager? = null
    private var registration: NsdManager.RegistrationListener? = null
    private var discovery: NsdManager.DiscoveryListener? = null
    private var multicast: WifiManager.MulticastLock? = null
    private var advertisedUser = ""
    private val lanHandles = HashMap<String, Int>()      // key -> handle
    private val lanEndpoints = HashMap<Int, InetSocketAddress>()
    private val lanNames = HashMap<String, String>()     // service name -> key
    private var nextHandle = 1
    private val resolving = ArrayDeque<NsdServiceInfo>()
    private var resolveBusy = false

    // The game being played: presence and battle messages for the emulation thread.
    private val inboxLock = Any()
    private val inbox = ArrayList<kotlin.Pair<Int, ByteArray>>() // (the partner's slot, its update)
    private val battleInbox = ArrayList<kotlin.Pair<Int, ByteArray>>()
    @Volatile var isLinked = false
        private set
    /** The partner the joined battles and trades go with (a group: one at a time) is connected. */
    @Volatile var isFocusLinked = false
        private set

    val now: Long get() = SystemClock.elapsedRealtime()

    private fun post(body: () -> Unit) = handler.post { if (host != 0L) body() }

    // ---- Starting

    /** The host, the listener, the Wi-Fi advertising and discovery, and the tick: once. */
    fun start(context: Context) {
        handler.post {
            if (host != 0L) return@post
            app = context.applicationContext
            val dir = File(app.filesDir, "Coop").apply { mkdirs() }
            val keyFile = File(dir, "secret.key")
            val secret = keyFile.takeIf { it.length() == 32L }?.readBytes()
                ?: ByteArray(32).also { SecureRandom().nextBytes(it); keyFile.writeBytes(it) }
            host = CoopNative.create(secret, File(dir, "pairs.txt").path, "capsule-android-" + BuildConfig.VERSION_NAME, this)
            if (host == 0L) return@post
            startListener()
            startLan()
            if (Relay.BASE.isNotEmpty()) {
                CoopNative.setRelay(host, true)
                listenAtRelay()
            }
            handler.postDelayed(::tickLoop, 200)
            publish()
        }
    }

    private fun tickLoop() {
        if (host == 0L) return
        CoopNative.tick(host, now)
        friendTick()
        val user = CoopNative.lanUserData(host)
        if (user != advertisedUser) {
            advertisedUser = user
            advertise()
        }
        isLinked = CoopNative.linkState(host) == CoopNative.LINK_CONNECTED
        isFocusLinked = CoopNative.linkFocusConnected(host)
        publish()
        handler.postDelayed(::tickLoop, 200)
    }

    private fun startListener() {
        val s = runCatching { ServerSocket(0) }.getOrNull() ?: return
        server = s
        Thread({
            while (!s.isClosed) {
                val socket = runCatching { s.accept() }.getOrNull() ?: break
                runCatching { socket.tcpNoDelay = true }
                handler.post { accept(socket) }
            }
        }, "capsule-coop-listen").start()
        updateAddresses()
    }

    /** This device's Wi-Fi addresses and the listener's port: they go in its ticket. */
    private fun updateAddresses() {
        val port = server?.localPort ?: return
        val list = ArrayList<Byte>()
        runCatching {
            for (nif in NetworkInterface.getNetworkInterfaces()) {
                if (!nif.isUp || nif.isLoopback) continue
                if (!(nif.name.startsWith("wlan") || nif.name.startsWith("eth") || nif.name.startsWith("ap") || nif.name.startsWith("swlan"))) continue
                for (a in nif.inetAddresses) if (a is Inet4Address && !a.isLoopbackAddress && list.size < 16) list.addAll(a.address.toList())
            }
        }
        CoopNative.setAddresses(host, list.toByteArray(), port)
    }

    // ---- The Wi-Fi (NSD)

    private const val TYPE = "_pdcoop._tcp"

    private fun startLan() {
        val m = app.getSystemService(Context.NSD_SERVICE) as? NsdManager ?: return
        nsd = m
        runCatching {
            multicast = (app.getSystemService(Context.WIFI_SERVICE) as WifiManager).createMulticastLock("capsule-coop").apply {
                setReferenceCounted(false); acquire()
            }
        }
        advertise()
        val d = object : NsdManager.DiscoveryListener {
            override fun onDiscoveryStarted(serviceType: String) {}
            override fun onDiscoveryStopped(serviceType: String) {}
            override fun onStartDiscoveryFailed(serviceType: String, errorCode: Int) {}
            override fun onStopDiscoveryFailed(serviceType: String, errorCode: Int) {}
            override fun onServiceFound(info: NsdServiceInfo) {
                handler.post { queueResolve(info) }
            }
            override fun onServiceLost(info: NsdServiceInfo) {
                handler.post {
                    val key = lanNames.remove(info.serviceName) ?: return@post
                    lanHandles.remove(key)?.let { lanEndpoints.remove(it) }
                    CoopNative.lanLost(host, key)
                    publish()
                }
            }
        }
        discovery = d
        runCatching { m.discoverServices(TYPE, NsdManager.PROTOCOL_DNS_SD, d) }
    }

    private fun advertise() {
        val m = nsd ?: return
        val port = server?.localPort ?: return
        registration?.let { runCatching { m.unregisterService(it) } }
        val name = CoopNative.lanName(host)
        val key = CoopNative.peerHex(host)
        val info = NsdServiceInfo().apply {
            serviceName = name
            serviceType = TYPE
            setPort(port)
            setAttribute("k", key)
            if (advertisedUser.isNotEmpty()) setAttribute("u", advertisedUser)
        }
        val r = object : NsdManager.RegistrationListener {
            override fun onServiceRegistered(info: NsdServiceInfo) {}
            override fun onRegistrationFailed(info: NsdServiceInfo, errorCode: Int) {}
            override fun onServiceUnregistered(info: NsdServiceInfo) {}
            override fun onUnregistrationFailed(info: NsdServiceInfo, errorCode: Int) {}
        }
        registration = r
        runCatching { m.registerService(info, NsdManager.PROTOCOL_DNS_SD, r) }
    }

    /** Resolved one at a time (NsdManager takes one at once); a TXT change is seen when found again. */
    private fun queueResolve(info: NsdServiceInfo) {
        if (info.serviceName == CoopNative.lanName(host)) return
        resolving.removeAll { it.serviceName == info.serviceName }
        resolving.addLast(info)
        resolveNext()
    }

    @Suppress("DEPRECATION")
    private fun resolveNext() {
        if (resolveBusy) return
        val info = resolving.removeFirstOrNull() ?: return
        val m = nsd ?: return
        resolveBusy = true
        val done = { handler.post { resolveBusy = false; resolveNext() } }
        runCatching {
            m.resolveService(info, object : NsdManager.ResolveListener {
                override fun onResolveFailed(info: NsdServiceInfo, errorCode: Int) { done() }
                override fun onServiceResolved(info: NsdServiceInfo) {
                    handler.post { resolved(info) }
                    done()
                }
            })
        }.onFailure { resolveBusy = false }
    }

    @Suppress("DEPRECATION")
    private fun resolved(info: NsdServiceInfo) {
        val attrs = info.attributes
        val key = attrs["k"]?.let { String(it) } ?: return
        if (key.length != 64 || key == CoopNative.peerHex(host)) return
        val user = attrs["u"]?.let { String(it) } ?: ""
        val address = info.host ?: return
        val handle = lanHandles.getOrPut(key) { nextHandle++ }
        lanEndpoints[handle] = InetSocketAddress(address, info.port)
        lanNames[info.serviceName] = key
        CoopNative.lanSeen(host, key, user, handle)
        publish()
    }

    /** Found again now and then, so a device that opened pairing (its TXT u) is seen. */
    private fun rediscover() {
        val m = nsd ?: return
        val d = discovery ?: return
        runCatching { m.stopServiceDiscovery(d) }
        handler.postDelayed({ runCatching { m.discoverServices(TYPE, NsdManager.PROTOCOL_DNS_SD, d) } }, 300)
    }

    // ---- Connections (the co-op thread)

    private fun newId(): Int = nextConn.also { nextConn = if (nextConn == Int.MAX_VALUE) 1 else nextConn + 1 }

    private fun accept(socket: Socket) {
        val id = newId()
        val c = Conn(socket, outgoing = false).apply { ready = true }
        conns[id] = c
        CoopNative.accepted(host, id, now)
        read(id, c)
        publish()
    }

    private fun read(id: Int, c: Conn) {
        Thread({
            val buf = ByteArray(65536)
            val input = runCatching { c.socket!!.getInputStream() }.getOrNull()
            while (input != null) {
                val n = runCatching { input.read(buf) }.getOrDefault(-1)
                if (n <= 0) break
                val chunk = buf.copyOf(n)
                handler.post { if (conns[id] === c && !c.ended) { CoopNative.data(host, id, chunk, n, now); publish() } }
            }
            handler.post { end(id, c) }
        }, "capsule-coop-read").start()
    }

    /** A connection ended by itself: C hears of it. */
    private fun end(id: Int, c: Conn) {
        if (conns[id] !== c || c.ended) return
        conns.remove(id)
        c.ended = true
        c.shut()
        c.writer.shutdown()
        if (c.ready) CoopNative.gone(host, id, now) else if (c.outgoing) CoopNative.dialed(host, id, false, now)
        publish()
    }

    // Called by C (on the co-op thread).

    @Suppress("unused") fun ioWrite(conn: Int, bytes: ByteArray): Boolean {
        val c = conns[conn] ?: return false
        if (!c.ready || c.ended) return false
        c.ws?.let { ws ->
            if (!ws.send(okio.ByteString.of(*bytes))) handler.post { end(conn, c) }
            return true
        }
        val socket = c.socket ?: return false
        c.writer.execute {
            val ok = runCatching { socket.getOutputStream().apply { write(bytes); flush() } }.isSuccess
            if (!ok) handler.post { end(conn, c) }
        }
        return true
    }

    @Suppress("unused") fun ioClose(conn: Int) {
        val c = conns.remove(conn) ?: return
        c.ended = true
        c.ws?.close(1000, null)
        // What was queued goes out first.
        c.socket?.let { socket -> c.writer.execute { runCatching { socket.shutdownOutput() }; runCatching { socket.close() } } }
        c.writer.shutdown()
    }

    @Suppress("unused") fun ioDial(family: Int, addr: ByteArray, port: Int): Int {
        if (family == Relay.FAMILY) {
            if (Relay.BASE.isEmpty()) return -1
            val id = newId()
            openSocket(id, "d/" + addr.joinToString("") { "%02x".format(it.toInt() and 0xFF) }, outgoing = true)
            return id
        }
        val target: InetSocketAddress = when (family) {
            0 -> lanEndpoints[(addr[0].toInt() and 0xFF) or ((addr[1].toInt() and 0xFF) shl 8)] ?: return -1
            4 -> InetSocketAddress(InetAddress.getByAddress(addr.copyOf(4)), port)
            6 -> InetSocketAddress(InetAddress.getByAddress(addr.copyOf(16)), port)
            else -> return -1
        }
        val id = newId()
        val socket = Socket()
        val c = Conn(socket, outgoing = true)
        conns[id] = c
        Thread({
            val ok = runCatching { socket.connect(target, 5000); socket.tcpNoDelay = true }.isSuccess
            handler.post {
                if (conns[id] !== c || c.ended) { runCatching { socket.close() }; return@post }
                if (ok) {
                    c.ready = true
                    CoopNative.dialed(host, id, true, now)
                    read(id, c)
                } else {
                    end(id, c)
                }
                publish()
            }
        }, "capsule-coop-dial").start()
        return id
    }

    @Suppress("unused") fun ioPresence(slot: Int, bytes: ByteArray) {
        synchronized(inboxLock) { if (inbox.size < 192) inbox.add(slot to bytes) }
    }

    @Suppress("unused") fun ioMessage(type: Int, bytes: ByteArray) {
        synchronized(inboxLock) { if (battleInbox.size < 1024) battleInbox.add(type to bytes) }
    }

    // ---- The relay (players far apart; relay/ in the repository)

    private val http by lazy { okhttp3.OkHttpClient.Builder().pingInterval(25, java.util.concurrent.TimeUnit.SECONDS).build() }
    private var relayListen: okhttp3.WebSocket? = null
    private var relayRetry = 1000L

    /** Listens at this device's box: the dials taken there are connections like the Wi-Fi's (the co-op thread). */
    private fun listenAtRelay() {
        val box = CoopNative.peerHex(host).take(32)
        val request = okhttp3.Request.Builder().url(Relay.url("l/$box")).build()
        var mine: okhttp3.WebSocket? = null
        mine = http.newWebSocket(request, object : okhttp3.WebSocketListener() {
            override fun onOpen(webSocket: okhttp3.WebSocket, response: okhttp3.Response) {
                handler.post { relayRetry = 1000L }
            }
            override fun onMessage(webSocket: okhttp3.WebSocket, text: String) {
                if (text.startsWith("c ")) handler.post { if (host != 0L) openSocket(newId(), "a/$box/" + text.drop(2), outgoing = false) }
            }
            override fun onClosed(webSocket: okhttp3.WebSocket, code: Int, reason: String) = again()
            override fun onFailure(webSocket: okhttp3.WebSocket, t: Throwable, response: okhttp3.Response?) = again()
            fun again() {
                handler.post {
                    if (relayListen !== mine) return@post
                    relayListen = null
                    // Listen again, waiting longer each time (a minute at most).
                    handler.postDelayed({ if (relayListen == null && host != 0L) listenAtRelay() }, relayRetry)
                    relayRetry = minOf(relayRetry * 2, 60_000L)
                }
            }
        })
        relayListen = mine
    }

    private fun openSocket(id: Int, path: String, outgoing: Boolean) {
        val c = Conn(null, outgoing)
        conns[id] = c
        c.ws = http.newWebSocket(okhttp3.Request.Builder().url(Relay.url(path)).build(), object : okhttp3.WebSocketListener() {
            override fun onOpen(webSocket: okhttp3.WebSocket, response: okhttp3.Response) {
                handler.post {
                    if (conns[id] !== c || c.ended) return@post
                    c.ready = true
                    if (outgoing) CoopNative.dialed(host, id, true, now) else CoopNative.accepted(host, id, now)
                    publish()
                }
            }
            override fun onMessage(webSocket: okhttp3.WebSocket, bytes: okio.ByteString) {
                val chunk = bytes.toByteArray()
                handler.post { if (conns[id] === c && !c.ended) { CoopNative.data(host, id, chunk, chunk.size, now); publish() } }
            }
            override fun onClosed(webSocket: okhttp3.WebSocket, code: Int, reason: String) { handler.post { end(id, c) } }
            override fun onFailure(webSocket: okhttp3.WebSocket, t: Throwable, response: okhttp3.Response?) { handler.post { end(id, c) } }
        })
    }

    /** The code for the other player while inviting ("" while it comes, null when the relay can't be reached). */
    val remoteCode = mutableStateOf<String?>("")
    val remoteError = mutableStateOf<String?>(null)
    val remoteAvailable get() = Relay.BASE.isNotEmpty()

    fun makeCode() = post {
        val key = CoopNative.peerHex(host)
        main.post { remoteCode.value = ""; remoteError.value = null }
        Thread {
            val code = Relay.makeCode(http, key)
            main.post {
                remoteCode.value = code
                remoteError.value = if (code == null) "Le serveur ne répond pas. Vérifie ta connexion Internet." else null
            }
        }.start()
    }

    /** A room: the invitation stays open for up to 3 players, its code made at the relay (far apart). */
    fun openRoom() {
        post { updateAddresses(); CoopNative.roomOpen(host, now); rediscover(); publish() }
        if (remoteAvailable) makeCode()
    }

    /** Into the room whose code this is (or listed on the Wi-Fi, [key]): no question on either side. */
    fun joinRoom(code: String) {
        Thread {
            val key = Relay.key(http, code)
            when {
                key == null -> main.post { remoteError.value = "Le serveur ne répond pas. Vérifie ta connexion Internet." }
                key.isEmpty() -> main.post { remoteError.value = "Ce code n'existe pas ou a expiré (15 minutes)." }
                else -> {
                    main.post { remoteError.value = null }
                    joinRoomKey(key)
                }
            }
        }.start()
    }

    fun joinRoomKey(key: String) = post {
        CoopNative.pairOpen(host, now)
        CoopNative.pairAuto(host, true)
        CoopNative.pairJoinLan(host, key, now)
        publish()
    }

    fun joinCode(code: String) {
        Thread {
            val key = Relay.key(http, code)
            when {
                key == null -> main.post { remoteError.value = "Le serveur ne répond pas. Vérifie ta connexion Internet." }
                key.isEmpty() -> main.post { remoteError.value = "Ce code n'existe pas ou a expiré (15 minutes)." }
                else -> {
                    main.post { remoteError.value = null }
                    post { CoopNative.pairJoinLan(host, key, now); publish() }
                }
            }
        }.start()
    }

    // ---- Joining a friend (Friends.kt): pairing with a known device, no questions asked

    private var friendKey: String? = null
    private var friendDone: ((Boolean) -> Unit)? = null
    private var friendInGame = false
    private var friendDeadline = 0L

    /** This device's co-op key (64 hex), on the main thread. */
    fun key(context: Context, then: (String) -> Unit) {
        start(context)
        handler.post { val k = if (host != 0L) CoopNative.peerHex(host) else ""; main.post { then(k) } }
    }

    /** Whether [game]'s save can play with the device [key] (on the main thread): null when co-op can't use the game. */
    enum class GroupRoom { ALREADY, ROOM, FULL }
    fun groupRoom(context: Context, game: Game, key: String, then: (GroupRoom?) -> Unit) {
        use(context, game) { ok ->
            if (!ok) then(null) else post {
                val r = when {
                    CoopNative.pairsCurrentHas(host, key) -> GroupRoom.ALREADY
                    CoopNative.pairsCurrentCount(host) >= GROUP_MAX -> GroupRoom.FULL
                    else -> GroupRoom.ROOM
                }
                main.post { then(r) }
            }
        }
    }

    /** The friend who asked to join is let in: this device waits for theirs and pairs with it (during the game). */
    fun pairWithFriend(waitingFor: String, inGame: Boolean, then: (Boolean) -> Unit) = post {
        friendKey = waitingFor; friendDone = then; friendInGame = inGame; friendDeadline = now + 90_000
        CoopNative.pairOpen(host, now)
        publish()
    }

    /** The other way: this device dials the friend's (who said yes) and pairs with it, [game]'s save set first. */
    fun pairWithFriend(context: Context, dialing: String, game: Game, then: (Boolean) -> Unit) {
        use(context, game) { ok ->
            if (!ok) then(false) else post {
                friendKey = dialing; friendDone = then; friendInGame = false; friendDeadline = now + 90_000
                CoopNative.pairOpen(host, now)
                CoopNative.pairJoinLan(host, dialing, now)
                publish()
            }
        }
    }

    private fun friendTick() {
        val key = friendKey ?: return
        val step = CoopNative.pairStep(host)
        if (step == CoopNative.PAIR_CONFIRM) {
            if (CoopNative.pairPartnerKey(host) == key) CoopNative.pairAccept(host, now) else CoopNative.pairDeny(host, now)
        }
        val paired = step == CoopNative.PAIR_PAIRED
        if (paired || step == CoopNative.PAIR_FAILED || now > friendDeadline) {
            val done = friendDone
            friendKey = null; friendDone = null
            CoopNative.pairClose(host)
            if (friendInGame) CoopNative.linkStart(host, now) // with the new partner (or the old link back)
            main.post { done?.invoke(paired) }
        }
    }

    // ---- What the screens show

    private fun publish() {
        if (host == 0L) return
        val partner = CoopNative.pairPartner(host).split('\u001f')
        val near = CoopNative.pairNearby(host).lines().filter { it.isNotEmpty() }.map {
            val f = it.split('\u001f'); Nearby(f[0], f.getOrElse(1) { "" })
        }
        val pairs = CoopNative.pairs(host).lines().filter { it.isNotEmpty() }.mapIndexed { i, line ->
            val f = line.split('\u001f'); Pair(i, f[0], f.getOrElse(1) { "0" } == "1")
        }
        val s = State(CoopNative.pairStep(host), CoopNative.pairFail(host), partner[0], partner.getOrElse(1) { "0" }.toIntOrNull() ?: 0,
            near, pairs, CoopNative.linkState(host), CoopNative.linkPartner(host), CoopNative.ticket(host),
            CoopNative.linkConnected(host), CoopNative.roomIsOpen(host))
        main.post { if (state.value != s) state.value = s }
    }

    // ---- The game

    private fun sha1Bytes(hex: String): ByteArray? =
        if (hex.length != 40) null else runCatching { ByteArray(20) { hex.substring(it * 2, it * 2 + 2).toInt(16).toByte() } }.getOrNull()

    /** Whether [game] could be co-op's (Emerald, FireRed, LeafGreen, Unbound, Origin HeartGold by its fingerprint). */
    fun isCoopGame(game: Game): Boolean =
        (game.console == "GBA" || game.console == "NDS") && sha1Bytes(game.sha1)?.let { CoopNative.romAccepted(it) } == true

    /** Picks [game] for co-op (pairing or playing): its fingerprint and its save. */
    fun use(context: Context, game: Game, then: ((Boolean) -> Unit)? = null) {
        start(context)
        val save = GameLibrary(context).saveFile(game).takeIf { it.isFile }?.readBytes()
        handler.post {
            val sha = sha1Bytes(game.sha1)
            val ok = host != 0L && sha != null && save != null && CoopNative.setGame(host, sha, save)
            publish()
            main.post { gameReady.value = ok; then?.invoke(ok) }
        }
    }

    /** A GBA game starts: if its save has a partner, the link starts with it. */
    fun gameStarted(context: Context, game: Game) {
        use(context, game) { ok ->
            if (ok) post {
                if (CoopNative.pairsHasCurrent(host)) {
                    updateAddresses()
                    CoopNative.linkStart(host, now)
                    publish()
                }
            }
        }
    }

    fun gameStopped() = post {
        CoopNative.linkStop(host)
        synchronized(inboxLock) { inbox.clear(); battleInbox.clear() }
        isLinked = false
        isFocusLinked = false
        publish()
    }

    fun takePresence(): List<kotlin.Pair<Int, ByteArray>> = synchronized(inboxLock) { ArrayList(inbox).also { inbox.clear() } }

    /** The game's core picked another partner for the battles and trades (the nearest one): its messages go there from
     * now on, in order with them (one handler thread), and what the last one sent and wasn't taken yet goes. */
    fun setFocus(slot: Int) {
        synchronized(inboxLock) { battleInbox.clear() }
        post { CoopNative.linkSetFocus(host, slot); isFocusLinked = CoopNative.linkFocusConnected(host) }
    }
    fun takeBattle(): List<kotlin.Pair<Int, ByteArray>> = synchronized(inboxLock) { ArrayList(battleInbox).also { battleInbox.clear() } }
    fun sendPresence(bytes: ByteArray) = post { CoopNative.linkSendPresence(host, bytes) }
    fun sendBattle(type: Int, bytes: ByteArray) = post { CoopNative.linkSend(host, type, bytes) }

    // ---- Pairing (the screen's buttons)

    fun openPairing() = post { updateAddresses(); CoopNative.pairOpen(host, now); rediscover(); publish() }
    fun join(player: Nearby) = post { CoopNative.pairJoinLan(host, player.key, now); publish() }
    fun joinTicket(text: String, then: (Boolean) -> Unit) = post {
        val ok = CoopNative.pairJoinTicket(host, text.trim(), now)
        publish()
        main.post { then(ok) }
    }
    fun accept() = post { CoopNative.pairAccept(host, now); publish() }
    fun deny() = post { CoopNative.pairDeny(host, now); publish() }
    fun closePairing() = post {
        CoopNative.pairClose(host)
        main.post { remoteCode.value = ""; remoteError.value = null }
        publish()
    }
    fun forget(pair: Pair) = post { CoopNative.pairsRemove(host, pair.index); publish() }
    fun refreshNearby() = post { rediscover() }
}
