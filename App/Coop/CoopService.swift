import Foundation
import Network

/// Co-op ("Jouer ensemble"): PokeDaisy's co-op link, so two players of Emerald see each other on the map. The
/// protocol is in C (Core/coop, the same bytes as PokeDaisy's Android app); this class owns what C can't: the TCP
/// listener advertised on the Wi-Fi (Bonjour `_pdcoop._tcp`), the browser that finds the other devices, the
/// connections, and the hand-off of presence updates to and from the game's core.
///
/// Every call into the C host happens on `queue`.
final class CoopService: ObservableObject {
    static let shared = CoopService()

    struct Nearby: Identifiable, Hashable {
        let key: String
        let label: String
        var id: String { key }
    }

    struct Pair: Identifiable, Hashable {
        let index: Int
        let partner: String
        let current: Bool
        var id: Int { index }
    }

    // What the screens show (main thread).
    @Published private(set) var pairStep = Int32(COOP_PAIR_IDLE)
    @Published private(set) var pairFail = Int32(COOP_FAIL_NONE)
    @Published private(set) var partnerName = ""
    @Published private(set) var partnerTrainerId = 0
    @Published private(set) var nearby: [Nearby] = []
    @Published private(set) var pairs: [Pair] = []
    @Published private(set) var linkState = Int32(COOP_LINK_OFF)
    @Published private(set) var linkPartner = ""
    /// The partners connected now (a group: up to 3).
    @Published private(set) var linkedCount = 0
    /// The game picked for pairing (or being played) can do co-op.
    @Published private(set) var gameReady = false

    let queue = DispatchQueue(label: "capsule.coop")
    private var host: OpaquePointer?
    private var listener: NWListener?
    private var browser: NWBrowser?
    private var advertisedUserData = ""
    private var timer: DispatchSourceTimer?

    /// A connection: a TCP one on the Wi-Fi, or a WebSocket through the relay.
    private final class Conn {
        let connection: NWConnection?
        let socket: URLSessionWebSocketTask?
        let outgoing: Bool
        var ready = false
        var ended = false
        init(_ connection: NWConnection, outgoing: Bool) {
            self.connection = connection
            self.socket = nil
            self.outgoing = outgoing
        }
        init(socket: URLSessionWebSocketTask, outgoing: Bool) {
            self.connection = nil
            self.socket = socket
            self.outgoing = outgoing
        }
        func cancel() {
            connection?.cancel()
            socket?.cancel(with: .normalClosure, reason: nil)
        }
    }
    private var conns: [Int32: Conn] = [:]
    private var nextConn: Int32 = 1
    /// LAN devices: the frontend handle C dials them by (an address of family 0) and their Bonjour endpoint.
    private var lanHandles: [String: Int32] = [:]
    private var lanEndpoints: [Int32: NWEndpoint] = [:]
    private var nextHandle: Int32 = 1

    // Presence for the game being played (the emulation thread takes it).
    private let inboxLock = NSLock()
    private var inbox: [(Int32, [UInt8])] = [] // (the partner's slot, its update)
    private var linkingFlag = false
    private var focusLinkedFlag = false // the partner the battles and trades go with is connected

    /// A monotonic clock in ms, the same for the link and the core's presence.
    static var now: Int64 { Int64(DispatchTime.now().uptimeNanoseconds / 1_000_000) }

    private init() {}

    // MARK: - Starting

    private static var directory: URL {
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        return base.appendingPathComponent("Coop", isDirectory: true)
    }

    /// The device's co-op key: 32 random bytes made once, kept (never sent: only its public half is).
    private static func secretKey() -> [UInt8] {
        let url = directory.appendingPathComponent("secret.key")
        if let data = try? Data(contentsOf: url), data.count == 32 {
            return [UInt8](data)
        }
        try? FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        var key = [UInt8](repeating: 0, count: 32)
        _ = SecRandomCopyBytes(kSecRandomDefault, 32, &key)
        try? Data(key).write(to: url, options: [.atomic, .completeFileProtectionUntilFirstUserAuthentication])
        return key
    }

    /// The host, the listener, the browser and the tick: once, on the queue.
    private func startIfNeeded() {
        guard host == nil else { return }
        let secret = Self.secretKey()
        let pairsPath = Self.directory.appendingPathComponent("pairs.txt").path
        let version = "capsule-ios-" + ((Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String) ?? "0")
        let me = Unmanaged.passUnretained(self).toOpaque()
        let io = coop_io(
            ctx: me,
            write: { ctx, conn, bytes, n in
                guard let ctx = ctx, let bytes = bytes else { return false }
                return Unmanaged<CoopService>.fromOpaque(ctx).takeUnretainedValue().write(conn, Data(bytes: bytes, count: n))
            },
            close: { ctx, conn in
                guard let ctx = ctx else { return }
                Unmanaged<CoopService>.fromOpaque(ctx).takeUnretainedValue().close(conn)
            },
            dial: { ctx, address in
                guard let ctx = ctx, let address = address else { return -1 }
                return Unmanaged<CoopService>.fromOpaque(ctx).takeUnretainedValue().dial(address.pointee)
            },
            presence: nil,
            message: { ctx, type, bytes, n in
                guard let ctx = ctx else { return }
                let payload = bytes.map { Array(UnsafeBufferPointer(start: $0, count: n)) } ?? []
                Unmanaged<CoopService>.fromOpaque(ctx).takeUnretainedValue().receivedBattle(Int32(type), payload)
            },
            presence_from: { ctx, slot, bytes, n in
                guard let ctx = ctx, let bytes = bytes else { return }
                Unmanaged<CoopService>.fromOpaque(ctx).takeUnretainedValue().received(slot, Array(UnsafeBufferPointer(start: bytes, count: n)))
            })
        host = secret.withUnsafeBufferPointer { coop_host_new($0.baseAddress, pairsPath, version, io) }
        startListener()
        startBrowser()
        if Relay.base != nil, let host = host {
            coop_host_set_relay(host, true)
            startRelay()
        }
        let t = DispatchSource.makeTimerSource(queue: queue)
        t.schedule(deadline: .now() + 0.2, repeating: 0.2)
        t.setEventHandler { [weak self] in self?.tick() }
        t.resume()
        timer = t
        publish()
    }

    private func cString(_ count: Int, _ body: (UnsafeMutablePointer<CChar>) -> Void) -> String {
        var buffer = [CChar](repeating: 0, count: count)
        buffer.withUnsafeMutableBufferPointer { body($0.baseAddress!) }
        return String(cString: buffer)
    }

    private var lanName: String { cString(18) { coop_host_lan_name(host, $0) } }
    private var peerHex: String { cString(65) { coop_host_peer_hex(host, $0) } }

    private func txtRecord() -> NWTXTRecord {
        var txt = NWTXTRecord()
        txt["k"] = peerHex
        if !advertisedUserData.isEmpty {
            txt["u"] = advertisedUserData
        }
        return txt
    }

    private func startListener() {
        guard let listener = try? NWListener(using: .tcp, on: .any) else { return }
        listener.service = NWListener.Service(name: lanName, type: "_pdcoop._tcp", domain: nil, txtRecord: txtRecord())
        listener.newConnectionHandler = { [weak self] connection in
            self?.accept(connection)
        }
        listener.stateUpdateHandler = { [weak self] state in
            if case .ready = state {
                self?.updateAddresses()
            }
        }
        listener.start(queue: queue)
        self.listener = listener
    }

    private func startBrowser() {
        let browser = NWBrowser(for: .bonjourWithTXTRecord(type: "_pdcoop._tcp", domain: nil), using: .tcp)
        browser.browseResultsChangedHandler = { [weak self] results, _ in
            self?.browsed(results)
        }
        browser.start(queue: queue)
        self.browser = browser
    }

    /// This device's Wi-Fi addresses and the listener's port: they go in its ticket.
    private func updateAddresses() {
        guard let host = host, let port = listener?.port?.rawValue else { return }
        var list: [coop_address] = []
        var ifaddr: UnsafeMutablePointer<ifaddrs>?
        if getifaddrs(&ifaddr) == 0 {
            var cursor = ifaddr
            while let entry = cursor, list.count < 4 {
                let name = String(cString: entry.pointee.ifa_name)
                if (name.hasPrefix("en") || name.hasPrefix("bridge")), let sa = entry.pointee.ifa_addr,
                   sa.pointee.sa_family == UInt8(AF_INET) {
                    var address = coop_address()
                    address.family = 4
                    let s = sa.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { $0.pointee.sin_addr.s_addr }
                    withUnsafeBytes(of: s) { src in
                        withUnsafeMutableBytes(of: &address.addr) { dst in dst.copyMemory(from: src) }
                    }
                    address.port = port
                    if address.addr.0 != 127 {
                        list.append(address)
                    }
                }
                cursor = entry.pointee.ifa_next
            }
            freeifaddrs(ifaddr)
        }
        list.withUnsafeBufferPointer { coop_host_set_addresses(host, $0.baseAddress, Int32($0.count)) }
    }

    // MARK: - Connections (on the queue)

    private func newId() -> Int32 {
        let id = nextConn
        nextConn = nextConn == Int32.max ? 1 : nextConn + 1
        return id
    }

    private func accept(_ connection: NWConnection) {
        let id = newId()
        let conn = Conn(connection, outgoing: false)
        conns[id] = conn
        connection.stateUpdateHandler = { [weak self] state in
            self?.stateChanged(id, state)
        }
        connection.start(queue: queue)
    }

    private func dial(_ address: coop_address) -> Int32 {
        if address.family == Int32(COOP_FAMILY_RELAY) {
            let box = withUnsafeBytes(of: address.addr) { $0.map { String(format: "%02x", $0) }.joined() }
            guard let url = Relay.socketURL("d/" + box) else { return -1 }
            let id = newId()
            openSocket(id, url, outgoing: true)
            return id
        }
        let endpoint: NWEndpoint
        if address.family == 0 {
            let handle = Int32(address.addr.0) | Int32(address.addr.1) << 8
            guard let known = lanEndpoints[handle] else { return -1 }
            endpoint = known
        } else {
            let bytes = withUnsafeBytes(of: address.addr) { Data($0) }
            let ip: NWEndpoint.Host
            if address.family == 6, let v6 = IPv6Address(bytes.prefix(16)) {
                ip = .ipv6(v6)
            } else if address.family == 4, let v4 = IPv4Address(bytes.prefix(4)) {
                ip = .ipv4(v4)
            } else {
                return -1
            }
            guard let port = NWEndpoint.Port(rawValue: address.port) else { return -1 }
            endpoint = .hostPort(host: ip, port: port)
        }
        let parameters = NWParameters.tcp
        parameters.prohibitedInterfaceTypes = [.cellular]
        let connection = NWConnection(to: endpoint, using: parameters)
        let id = newId()
        conns[id] = Conn(connection, outgoing: true)
        connection.stateUpdateHandler = { [weak self] state in
            self?.stateChanged(id, state)
        }
        connection.start(queue: queue)
        return id
    }

    private func stateChanged(_ id: Int32, _ state: NWConnection.State) {
        guard let host = host, let conn = conns[id], !conn.ended else { return }
        switch state {
        case .ready:
            guard !conn.ready else { return }
            conn.ready = true
            if conn.outgoing {
                coop_host_dialed(host, id, true, Self.now)
            } else {
                coop_host_accepted(host, id, Self.now)
            }
            receive(id)
        case .failed, .cancelled:
            end(id, report: true)
        case .waiting:
            // No route (another network): give up rather than wait.
            if conn.outgoing && !conn.ready {
                end(id, report: true)
            }
        default:
            break
        }
        publish()
    }

    private func receive(_ id: Int32) {
        guard let conn = conns[id] else { return }
        if conn.socket != nil {
            receiveSocket(id)
            return
        }
        guard let connection = conn.connection else { return }
        connection.receive(minimumIncompleteLength: 1, maximumLength: 65536) { [weak self] data, _, isComplete, error in
            guard let self = self, let host = self.host, let conn = self.conns[id], !conn.ended else { return }
            if let data = data, !data.isEmpty {
                data.withUnsafeBytes { raw in
                    coop_host_data(host, id, raw.bindMemory(to: UInt8.self).baseAddress, raw.count, Self.now)
                }
            }
            if isComplete || error != nil {
                self.end(id, report: true)
            } else if self.conns[id] != nil {
                self.receive(id)
            }
            self.publish()
        }
    }

    /// A connection ended by itself: C hears of it (a dial that failed, or a socket gone).
    private func end(_ id: Int32, report: Bool) {
        guard let conn = conns.removeValue(forKey: id), !conn.ended, let host = host else { return }
        conn.ended = true
        if let task = conn.socket {
            socketIds[task.taskIdentifier] = nil
        }
        conn.cancel()
        guard report else { return }
        if conn.outgoing && !conn.ready {
            coop_host_dialed(host, id, false, Self.now)
        } else if conn.ready {
            coop_host_gone(host, id, Self.now)
        }
    }

    private func write(_ id: Int32, _ data: Data) -> Bool {
        guard let conn = conns[id], conn.ready, !conn.ended else { return false }
        if let task = conn.socket {
            task.send(.data(data)) { [weak self] error in
                if error != nil {
                    self?.queue.async { self?.end(id, report: true) }
                }
            }
            return true
        }
        conn.connection?.send(content: data, completion: .contentProcessed { [weak self] error in
            if error != nil {
                self?.queue.async { self?.end(id, report: true) }
            }
        })
        return true
    }

    /// C closed it: what was queued goes out first.
    private func close(_ id: Int32) {
        guard let conn = conns.removeValue(forKey: id) else { return }
        conn.ended = true
        if let task = conn.socket {
            socketIds[task.taskIdentifier] = nil
            task.cancel(with: .normalClosure, reason: nil)
        } else if conn.ready, let connection = conn.connection {
            connection.send(content: nil, contentContext: .finalMessage, isComplete: true, completion: .contentProcessed { _ in
                connection.cancel()
            })
        } else {
            conn.cancel()
        }
    }

    private func browsed(_ results: Set<NWBrowser.Result>) {
        guard let host = host else { return }
        let own = peerHex
        var seen = Set<String>()
        for result in results {
            guard case .bonjour(let txt) = result.metadata, let key = txt["k"], key.count == 64, key != own else { continue }
            seen.insert(key)
            let handle: Int32
            if let known = lanHandles[key] {
                handle = known
            } else {
                handle = nextHandle
                nextHandle += 1
                lanHandles[key] = handle
            }
            lanEndpoints[handle] = result.endpoint
            var address = coop_address()
            address.family = 0
            address.addr.0 = UInt8(handle & 0xFF)
            address.addr.1 = UInt8((handle >> 8) & 0xFF)
            coop_host_lan_seen(host, key, txt["u"] ?? "", &address)
        }
        for (key, handle) in lanHandles where !seen.contains(key) {
            coop_host_lan_lost(host, key)
            lanEndpoints[handle] = nil
            lanHandles[key] = nil
        }
        publish()
    }

    private func tick() {
        guard let host = host else { return }
        coop_host_tick(host, Self.now)
        friendTick(host)
        let user = cString(256) { coop_host_lan_user_data(host, $0, 256) }
        if user != advertisedUserData, let listener = listener {
            advertisedUserData = user
            listener.service = NWListener.Service(name: lanName, type: "_pdcoop._tcp", domain: nil, txtRecord: txtRecord())
        }
        let linking = coop_link_state(host) == Int32(COOP_LINK_CONNECTED)
        let focusLinked = coop_link_slot_state(host, coop_link_focus(host)) == Int32(COOP_LINK_CONNECTED)
        inboxLock.lock()
        linkingFlag = linking
        focusLinkedFlag = focusLinked
        inboxLock.unlock()
        publish()
    }

    /// What the screens show, read on the queue and handed to the main thread.
    private func publish() {
        guard let host = host else { return }
        let step = coop_pair_step(host)
        let fail = coop_pair_fail(host)
        var tid: Int32 = 0
        let partner = cString(64) { coop_pair_partner(host, $0, 64, &tid) }
        var near: [Nearby] = []
        let count = coop_pair_nearby_count(host)
        for i in 0..<count {
            var key = [CChar](repeating: 0, count: 65)
            var label = [CChar](repeating: 0, count: 64)
            coop_pair_nearby(host, i, &key, &label, 64)
            near.append(Nearby(key: String(cString: key), label: String(cString: label)))
        }
        var list: [Pair] = []
        for i in 0..<coop_pairs_count(host) {
            var current = false
            let name = cString(64) { coop_pairs_get(host, i, $0, 64, &current) }
            list.append(Pair(index: Int(i), partner: name, current: current))
        }
        let room = coop_room_is_open(host)
        let link = coop_link_state(host)
        let linkName = cString(200) { coop_link_partner(host, $0, 200) }
        var connected = 0
        for slot in 0..<coop_link_count(host) where coop_link_slot_state(host, slot) == Int32(COOP_LINK_CONNECTED) {
            connected += 1
        }
        DispatchQueue.main.async {
            if self.pairStep != step { self.pairStep = step }
            if self.pairFail != fail { self.pairFail = fail }
            if self.partnerName != partner { self.partnerName = partner }
            if self.partnerTrainerId != Int(tid) { self.partnerTrainerId = Int(tid) }
            if self.nearby != near { self.nearby = near }
            if self.pairs != list { self.pairs = list }
            if self.linkState != link { self.linkState = link }
            if self.linkPartner != linkName { self.linkPartner = linkName }
            if self.linkedCount != connected { self.linkedCount = connected }
            if self.roomOpen != room { self.roomOpen = room }
        }
    }

    // MARK: - The game

    /// The ROM's SHA-1 as bytes, nil for a bad string.
    private static func bytes(hex: String) -> [UInt8]? {
        guard hex.count == 40 else { return nil }
        var out: [UInt8] = []
        var index = hex.startIndex
        while index < hex.endIndex {
            let next = hex.index(index, offsetBy: 2)
            guard let byte = UInt8(hex[index..<next], radix: 16) else { return nil }
            out.append(byte)
            index = next
        }
        return out
    }

    /// Picks [game] for co-op (pairing or playing): its ROM's fingerprint and its save. The answer through `gameReady`.
    func use(_ game: Game, then: ((Bool) -> Void)? = nil) {
        Task.detached(priority: .utility) {
            let hex = await RomIdentity.sha1(of: game.romURL)
            let save = try? Data(contentsOf: game.saveURL)
            self.queue.async {
                self.startIfNeeded()
                var ok = false
                if let host = self.host, let hex = hex, let sha = Self.bytes(hex: hex), let save = save {
                    ok = sha.withUnsafeBufferPointer { s in
                        save.withUnsafeBytes { raw in
                            coop_host_set_game(host, s.baseAddress, raw.bindMemory(to: UInt8.self).baseAddress, raw.count)
                        }
                    }
                }
                self.publish()
                DispatchQueue.main.async {
                    self.gameReady = ok
                    then?(ok)
                }
            }
        }
    }

    /// Whether [game] could be co-op's (Emerald, FireRed, LeafGreen, Unbound, Origin HeartGold by its fingerprint), off
    /// the main thread.
    static func isCoopGame(_ game: Game) async -> Bool {
        guard ["gba", "nds"].contains(game.romURL.pathExtension.lowercased()), let hex = await RomIdentity.sha1(of: game.romURL),
              let sha = bytes(hex: hex) else { return false }
        return sha.withUnsafeBufferPointer { coop_rom_accepted($0.baseAddress) }
    }

    /// A GBA game starts: if its save has a partner, the link starts with it.
    func gameStarted(_ game: Game) {
        use(game) { [weak self] ok in
            guard ok, let self = self else { return }
            self.queue.async {
                guard let host = self.host, coop_pairs_has_current(host) else { return }
                coop_link_start(host, Self.now)
                self.publish()
            }
        }
    }

    func gameStopped() {
        queue.async {
            guard let host = self.host else { return }
            coop_link_stop(host)
            self.inboxLock.lock()
            self.inbox.removeAll()
            self.battleInbox.removeAll()
            self.linkingFlag = false
            self.focusLinkedFlag = false
            self.inboxLock.unlock()
            self.publish()
        }
    }

    // MARK: - Presence (the emulation thread)

    /// The link is up: the emulation thread runs the core's presence.
    var isLinked: Bool {
        inboxLock.lock()
        defer { inboxLock.unlock() }
        return linkingFlag
    }

    /// The partner the joined battles and trades go with is connected (a group: one of them at a time).
    var isFocusLinked: Bool {
        inboxLock.lock()
        defer { inboxLock.unlock() }
        return focusLinkedFlag
    }

    private func received(_ slot: Int32, _ bytes: [UInt8]) {
        inboxLock.lock()
        if inbox.count < 192 {
            inbox.append((slot, bytes))
        }
        inboxLock.unlock()
    }

    /// The game's core picked another partner for the battles and trades (the nearest one): its messages go there from now
    /// on, in order with them (one serial queue), and what the last one sent and wasn't taken yet goes.
    func setFocus(_ slot: Int32) {
        inboxLock.lock()
        battleInbox.removeAll()
        inboxLock.unlock()
        queue.async {
            guard let host = self.host else { return }
            coop_link_set_focus(host, slot)
            let focusLinked = coop_link_slot_state(host, slot) == Int32(COOP_LINK_CONNECTED)
            self.inboxLock.lock()
            self.focusLinkedFlag = focusLinked
            self.inboxLock.unlock()
        }
    }

    func takePresence() -> [(Int32, [UInt8])] {
        inboxLock.lock()
        defer { inboxLock.unlock() }
        let taken = inbox
        inbox.removeAll()
        return taken
    }

    // MARK: - Joined battles (the emulation thread)

    private var battleInbox: [(Int32, [UInt8])] = []

    private func receivedBattle(_ type: Int32, _ bytes: [UInt8]) {
        inboxLock.lock()
        if battleInbox.count < 1024 {
            battleInbox.append((type, bytes))
        }
        inboxLock.unlock()
    }

    func takeBattle() -> [(Int32, [UInt8])] {
        inboxLock.lock()
        defer { inboxLock.unlock() }
        let taken = battleInbox
        battleInbox.removeAll()
        return taken
    }

    /// Sent in order (one serial queue).
    func sendBattle(_ type: Int32, _ bytes: [UInt8]) {
        queue.async {
            guard let host = self.host else { return }
            _ = bytes.withUnsafeBufferPointer { coop_link_send(host, type, $0.baseAddress, $0.count) }
        }
    }

    func sendPresence(_ bytes: [UInt8]) {
        queue.async {
            guard let host = self.host else { return }
            _ = bytes.withUnsafeBufferPointer { coop_link_send_presence(host, $0.baseAddress, $0.count) }
        }
    }

    // MARK: - The relay (players far apart; relay/ in the repository)

    /// The relay's WebSockets: their delegate calls come on `queue`.
    private lazy var relaySession: URLSession = {
        let operations = OperationQueue()
        operations.underlyingQueue = queue
        operations.maxConcurrentOperationCount = 1
        let configuration = URLSessionConfiguration.default
        configuration.waitsForConnectivity = false
        return URLSession(configuration: configuration, delegate: relayEvents, delegateQueue: operations)
    }()
    private let relayEvents = RelayEvents()
    private var socketIds: [Int: Int32] = [:]
    private var relayListen: URLSessionWebSocketTask?
    private var relayRetry = 1.0
    private var relayPing: DispatchSourceTimer?

    /// Listens at this device's box: the dials taken there are connections like the Wi-Fi's.
    private func startRelay() {
        relayEvents.opened = { [weak self] task in self?.socketOpened(task) }
        relayEvents.completed = { [weak self] task, _ in self?.socketCompleted(task) }
        listenAtRelay()
        let ping = DispatchSource.makeTimerSource(queue: queue)
        ping.schedule(deadline: .now() + 25, repeating: 25)
        ping.setEventHandler { [weak self] in
            guard let self = self else { return }
            self.relayListen?.send(.string("p")) { _ in }
            for conn in self.conns.values where conn.ready {
                conn.socket?.send(.string("p")) { _ in }
            }
        }
        ping.resume()
        relayPing = ping
    }

    private func listenAtRelay() {
        guard host != nil, let url = Relay.socketURL("l/" + String(peerHex.prefix(32))) else { return }
        let task = relaySession.webSocketTask(with: url)
        relayListen = task
        task.resume()
    }

    private func listenNext() {
        guard let task = relayListen else { return }
        task.receive { [weak self] result in
            guard let self = self else { return }
            self.queue.async {
                guard task === self.relayListen else { return }
                if case .success(.string(let text)) = result, text.hasPrefix("c "),
                   let url = Relay.socketURL("a/" + String(self.peerHex.prefix(32)) + "/" + text.dropFirst(2)) {
                    self.openSocket(self.newId(), url, outgoing: false)
                }
                if case .success = result {
                    self.listenNext()
                }
            }
        }
    }

    private func openSocket(_ id: Int32, _ url: URL, outgoing: Bool) {
        let task = relaySession.webSocketTask(with: url)
        task.maximumMessageSize = 1 << 20
        conns[id] = Conn(socket: task, outgoing: outgoing)
        socketIds[task.taskIdentifier] = id
        task.resume()
    }

    private func socketOpened(_ task: URLSessionWebSocketTask) {
        if task === relayListen {
            relayRetry = 1
            listenNext()
            return
        }
        guard let host = host, let id = socketIds[task.taskIdentifier], let conn = conns[id], !conn.ended, !conn.ready else { return }
        conn.ready = true
        if conn.outgoing {
            coop_host_dialed(host, id, true, Self.now)
        } else {
            coop_host_accepted(host, id, Self.now)
        }
        receiveSocket(id)
        publish()
    }

    private func socketCompleted(_ task: URLSessionTask) {
        if task === relayListen {
            // The relay dropped us (or isn't reachable): listen again, waiting longer each time (a minute at most).
            relayListen = nil
            queue.asyncAfter(deadline: .now() + relayRetry) { [weak self] in
                guard let self = self, self.relayListen == nil else { return }
                self.listenAtRelay()
            }
            relayRetry = min(relayRetry * 2, 60)
            return
        }
        if let id = socketIds[task.taskIdentifier] {
            end(id, report: true)
            publish()
        }
    }

    private func receiveSocket(_ id: Int32) {
        guard let task = conns[id]?.socket else { return }
        task.receive { [weak self] result in
            guard let self = self else { return }
            self.queue.async {
                guard let host = self.host, let conn = self.conns[id], !conn.ended else { return }
                switch result {
                case .success(.data(let data)):
                    data.withUnsafeBytes { raw in
                        coop_host_data(host, id, raw.bindMemory(to: UInt8.self).baseAddress, raw.count, Self.now)
                    }
                    self.receiveSocket(id)
                case .success:
                    self.receiveSocket(id)
                case .failure:
                    self.end(id, report: true)
                }
                self.publish()
            }
        }
    }

    /// Whether players far apart can pair (a relay is set up in this build).
    var remoteAvailable: Bool { Relay.base != nil }
    @Published private(set) var remoteCode: String?
    /// This device's room is open (players come in with its code, or from the Wi-Fi list).
    @Published private(set) var roomOpen = false
    @Published private(set) var remoteError: String?

    /// While inviting: a code for the other player, standing for this device's key at the relay for 15 minutes.
    func makeCode() {
        queue.async {
            guard self.host != nil else { return }
            let key = self.peerHex
            Task {
                let code = try? await Relay.makeCode(key: key)
                await MainActor.run {
                    self.remoteCode = code
                    self.remoteError = code == nil ? "Le serveur ne répond pas. Vérifie ta connexion Internet." : nil
                }
            }
        }
    }

    /// A room: the invitation stays open for up to 3 players, its code made at the relay (far apart).
    func openRoom() {
        DispatchQueue.main.async { self.remoteCode = nil; self.remoteError = nil }
        queue.async {
            guard let host = self.host else { return }
            coop_room_open(host, Self.now)
            self.updateAddresses()
            self.publish()
        }
        if remoteAvailable {
            makeCode()
        }
    }

    /// Into the room whose code this is: no question on either side.
    func joinRoom(code: String) {
        Task {
            do {
                let key = try await Relay.key(for: code)
                await MainActor.run { self.remoteError = nil }
                queue.async {
                    guard let host = self.host else { return }
                    coop_pair_open(host, Self.now)
                    coop_pair_auto(host, true)
                    _ = coop_pair_join_lan(host, key, Self.now)
                    self.publish()
                }
            } catch Relay.Failure.unknownCode {
                await MainActor.run { self.remoteError = "Ce code n'existe pas ou a expiré (15 minutes)." }
            } catch {
                await MainActor.run { self.remoteError = "Le serveur ne répond pas. Vérifie ta connexion Internet." }
            }
        }
    }

    /// Into a room listed on the Wi-Fi.
    func joinRoom(_ player: Nearby) {
        queue.async {
            guard let host = self.host else { return }
            coop_pair_open(host, Self.now)
            coop_pair_auto(host, true)
            _ = coop_pair_join_lan(host, player.key, Self.now)
            self.publish()
        }
    }

    /// Joins the player whose code this is.
    func join(code: String) {
        Task {
            do {
                let key = try await Relay.key(for: code)
                await MainActor.run { self.remoteError = nil }
                queue.async {
                    guard let host = self.host else { return }
                    _ = coop_pair_join_lan(host, key, Self.now)
                    self.publish()
                }
            } catch Relay.Failure.unknownCode {
                await MainActor.run { self.remoteError = "Ce code n'existe pas ou a expiré (15 minutes)." }
            } catch {
                await MainActor.run { self.remoteError = "Le serveur ne répond pas. Vérifie ta connexion Internet." }
            }
        }
    }

    // MARK: - Joining a friend (Social): pairing with a known device, no questions asked

    /// The friend's device key being paired with (its confirmation is the join request already answered), what to do
    /// once done, whether the game is running here (then the link starts again after), and when to give up.
    private var friendKey: String?
    private var friendDone: ((Bool) -> Void)?
    private var friendInGame = false
    private var friendDeadline: Int64 = 0

    /// This device's co-op key (64 hex), on the main thread.
    func key(_ then: @escaping (String) -> Void) {
        queue.async {
            self.startIfNeeded()
            let key = self.host == nil ? "" : self.peerHex
            DispatchQueue.main.async { then(key) }
        }
    }

    /// Whether [game]'s save can play with the device [key] (on the main thread): nil when co-op can't use the game,
    /// .already when it is in the save's group already, .full when the group has 4 players, else .room.
    enum GroupRoom { case already, room, full }
    func groupRoom(of game: Game, for key: String, _ then: @escaping (GroupRoom?) -> Void) {
        use(game) { ok in
            guard ok else { then(nil); return }
            self.queue.async {
                var room: GroupRoom? = nil
                if let host = self.host {
                    if coop_pairs_current_has(host, key) {
                        room = .already
                    } else {
                        room = coop_pairs_current_count(host) >= Int32(COOP_GROUP_MAX) ? .full : .room
                    }
                }
                DispatchQueue.main.async { then(room) }
            }
        }
    }

    /// The friend who asked to join is let in: this device waits for theirs and pairs with it (during the game).
    func pairWithFriend(waitingFor key: String, inGame: Bool, then: @escaping (Bool) -> Void) {
        queue.async {
            guard let host = self.host else { DispatchQueue.main.async { then(false) }; return }
            self.friendKey = key
            self.friendDone = then
            self.friendInGame = inGame
            self.friendDeadline = Self.now + 90_000
            coop_pair_open(host, Self.now)
            self.publish()
        }
    }

    /// The other way: this device dials the friend's (who said yes) and pairs with it, [game]'s save set first.
    func pairWithFriend(dialing key: String, game: Game, then: @escaping (Bool) -> Void) {
        use(game) { ok in
            self.queue.async {
                guard ok, let host = self.host else { DispatchQueue.main.async { then(false) }; return }
                self.friendKey = key
                self.friendDone = then
                self.friendInGame = false
                self.friendDeadline = Self.now + 90_000
                coop_pair_open(host, Self.now)
                _ = coop_pair_join_lan(host, key, Self.now)
                self.publish()
            }
        }
    }

    private func friendTick(_ host: OpaquePointer) {
        guard let key = friendKey else { return }
        let step = coop_pair_step(host)
        var out = [CChar](repeating: 0, count: 65)
        coop_pair_partner_key(host, &out)
        let partner = String(cString: out)
        if step == Int32(COOP_PAIR_CONFIRM) && partner == key {
            coop_pair_accept(host, Self.now)
        } else if step == Int32(COOP_PAIR_CONFIRM) {
            coop_pair_deny(host, Self.now) // someone else: not now
        }
        let paired = step == Int32(COOP_PAIR_PAIRED)
        if paired || step == Int32(COOP_PAIR_FAILED) || Self.now > friendDeadline {
            let done = friendDone
            friendKey = nil
            friendDone = nil
            coop_pair_close(host)
            if friendInGame {
                coop_link_start(host, Self.now) // with the new partner (or the old link back)
            }
            DispatchQueue.main.async { done?(paired) }
        }
    }

    // MARK: - Pairing (the screen's buttons)

    func openPairing() {
        queue.async {
            guard let host = self.host else { return }
            coop_pair_open(host, Self.now)
            self.updateAddresses()
            self.publish()
        }
    }

    func join(_ player: Nearby) {
        queue.async {
            guard let host = self.host else { return }
            _ = coop_pair_join_lan(host, player.key, Self.now)
            self.publish()
        }
    }

    func accept() {
        queue.async {
            guard let host = self.host else { return }
            coop_pair_accept(host, Self.now)
            self.publish()
        }
    }

    func deny() {
        queue.async {
            guard let host = self.host else { return }
            coop_pair_deny(host, Self.now)
            self.publish()
        }
    }

    func closePairing() {
        DispatchQueue.main.async {
            self.remoteCode = nil
            self.remoteError = nil
        }
        queue.async {
            guard let host = self.host else { return }
            coop_pair_close(host)
            self.publish()
        }
    }

    func forget(_ pair: Pair) {
        queue.async {
            guard let host = self.host else { return }
            coop_pairs_remove(host, Int32(pair.index))
            self.publish()
        }
    }
}
