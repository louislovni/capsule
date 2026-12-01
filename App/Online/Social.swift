import Combine
import Foundation

/// Friends in play: who is online and on what game (presence/UID, written every minute while the app is open), and
/// asking a friend to join their game (joins/ID: asked, then accepted or declined by them). Accepted, the two devices
/// pair their co-op saves through the relay if they aren't already (CoopService.pairWithFriend), then each sees the other
/// in the game. See firebase/firestore.rules.
@MainActor
final class Social: ObservableObject {
    static let shared = Social()

    /// A friend's last word: where they are, what they play.
    struct Status: Equatable {
        let at: Date
        let game: String
        let console: String
        /// The ROM's SHA-1 and the device's co-op key, when the game can do co-op.
        let rom: String
        let coopKey: String
        let playing: Bool
        var online: Bool { at.timeIntervalSinceNow > -150 }
    }

    /// A friend asking to join the game being played here.
    struct Request: Identifiable, Equatable {
        let id: String
        let fromName: String
        let fromKey: String
        let game: String
        /// The two saves are partners already: nothing to pair.
        let already: Bool
    }

    /// This device's own request to a friend.
    enum Outgoing: Equatable {
        case waiting(friend: String)
        case pairing(friend: String)
        case ready(friend: String, game: Game)
        case failed(String)
    }

    @Published private(set) var statuses: [String: Status] = [:]
    @Published private(set) var incoming: Request?
    @Published private(set) var outgoing: Outgoing?

    private weak var account: AccountStore?
    /// The game being played here (nil: on the games list).
    private var playing: (title: String, console: String, rom: String, coop: Bool)?
    private var coopKey = ""
    private var beat: Task<Void, Never>?
    private var watch: Task<Void, Never>?
    private var answered = Set<String>()

    private init() {}

    private var db: Firestore? { account?.database }
    private var uid: String? { account?.user?.uid }

    func attach(account: AccountStore) {
        self.account = account
        CoopService.shared.key { [weak self] key in self?.coopKey = key }
        appActive(true)
    }

    // MARK: - Presence

    /// The app comes to the front (or leaves it): the heartbeat runs while it's in front.
    func appActive(_ active: Bool) {
        beat?.cancel()
        beat = nil
        if active {
            beat = Task { [weak self] in
                while !Task.isCancelled {
                    await self?.writePresence(online: true)
                    try? await Task.sleep(nanoseconds: 60_000_000_000)
                }
            }
        } else {
            Task { await writePresence(online: false) }
        }
    }

    func gameStarted(_ game: Game) {
        Task {
            let rom = await RomIdentity.sha1(of: game.romURL) ?? ""
            let coop = await CoopService.isCoopGame(game)
            playing = (GameTitles.shared.title(for: game), game.platformLabel, coop ? rom : "", coop)
            await writePresence(online: true)
            if coop { watchRequests() }
        }
    }

    func gameStopped() {
        playing = nil
        watch?.cancel()
        watch = nil
        incoming = nil
        Task { await writePresence(online: true) }
    }

    private func writePresence(online: Bool) async {
        guard let db = db, let uid = uid else { return }
        let now = Date()
        let fields: [String: FieldValue] = [
            "name": .string(account?.name ?? ""),
            "at": .timestamp(online ? now : now.addingTimeInterval(-3600)),
            "game": .string(playing?.title ?? ""),
            "console": .string(playing?.console ?? ""),
            "rom": .string(playing?.rom ?? ""),
            "coopKey": .string(playing?.coop == true ? coopKey : ""),
            "playing": .bool(playing != nil),
        ]
        try? await db.set("presence/\(uid)", fields: fields)
    }

    /// The friends' statuses, read again (the Amis screen, every 20 seconds while open).
    func refresh(_ friends: [Friend]) async {
        guard let db = db else { return }
        var found: [String: Status] = [:]
        for friend in friends where friend.accepted {
            guard let doc = try? await db.get("presence/\(friend.uid)") else { continue }
            found[friend.uid] = Status(at: doc["at"].dateValue ?? .distantPast, game: doc["game"].stringValue ?? "",
                                       console: doc["console"].stringValue ?? "", rom: doc["rom"].stringValue ?? "",
                                       coopKey: doc["coopKey"].stringValue ?? "", playing: doc["playing"].boolValue ?? false)
        }
        statuses = found
    }

    // MARK: - Asking to join

    /// Asks [friend] to join their game with [game] (the same ROM here).
    func askToJoin(_ friend: Friend, status: Status, with game: Game) async {
        guard let db = db, let uid = uid, let account = account else { return }
        outgoing = .waiting(friend: friend.name)
        // Already partners (these two saves): nothing to pair, the game is enough. A group holds 4 players at most.
        let room = await withCheckedContinuation { done in CoopService.shared.groupRoom(of: game, for: status.coopKey) { done.resume(returning: $0) } }
        guard let room = room else {
            outgoing = .failed("Cette partie ne peut pas jouer à deux (lance-la et sauvegarde une fois).")
            return
        }
        if room == .full {
            outgoing = .failed("Ta partie a déjà 3 partenaires (4 joueurs au plus). Quitte le groupe dans « Jouer ensemble », ou prends une autre partie.")
            return
        }
        let already = room == .already
        guard let doc = try? await db.create("joins", id: nil, fields: [
            "from": .string(uid), "to": .string(friend.uid), "members": .strings([uid, friend.uid]),
            "pair": .string(friend.id), "fromName": .string(account.name), "fromKey": .string(coopKey),
            "game": .string(GameTitles.shared.title(for: game)), "rom": .string(status.rom),
            "already": .bool(already), "status": .string("asked"), "at": .timestamp(Date()),
        ]) else {
            outgoing = .failed("La demande n'est pas partie. Vérifie ta connexion.")
            return
        }
        // Their answer (two minutes at most).
        for _ in 0..<60 {
            try? await Task.sleep(nanoseconds: 2_000_000_000)
            guard case .waiting = outgoing, let now = try? await db.get("joins/\(doc.id)") else {
                if outgoing == nil { try? await db.delete("joins/\(doc.id)") }
                return
            }
            switch now["status"].stringValue {
            case "accepted":
                try? await db.delete("joins/\(doc.id)")
                if already {
                    outgoing = .ready(friend: friend.name, game: game)
                    return
                }
                outgoing = .pairing(friend: friend.name)
                CoopService.shared.pairWithFriend(dialing: status.coopKey, game: game) { [weak self] ok in
                    self?.outgoing = ok ? .ready(friend: friend.name, game: game)
                        : .failed("La connexion avec \(friend.name) n'a pas abouti. Réessaie dans un instant.")
                }
                return
            case "declined":
                try? await db.delete("joins/\(doc.id)")
                outgoing = .failed("\(friend.name) a refusé.")
                return
            default:
                continue
            }
        }
        try? await db.delete("joins/\(doc.id)")
        outgoing = .failed("\(friend.name) n'a pas répondu.")
    }

    func clearOutgoing() {
        outgoing = nil
    }

    /// While a co-op game is played: the requests to join it, every 5 seconds.
    private func watchRequests() {
        watch?.cancel()
        watch = Task { [weak self] in
            while !Task.isCancelled {
                await self?.checkRequests()
                try? await Task.sleep(nanoseconds: 5_000_000_000)
            }
        }
    }

    private func checkRequests() async {
        guard incoming == nil, let db = db, let uid = uid, let playing = playing,
              let rows = try? await db.query("joins", arrayField: "members", contains: uid) else { return }
        for doc in rows where doc["to"].stringValue == uid && doc["status"].stringValue == "asked" && !answered.contains(doc.id) {
            let at = doc["at"].dateValue ?? .distantPast
            guard at.timeIntervalSinceNow > -120, doc["rom"].stringValue == playing.rom else { continue }
            incoming = Request(id: doc.id, fromName: doc["fromName"].stringValue ?? "Un ami",
                               fromKey: doc["fromKey"].stringValue ?? "", game: doc["game"].stringValue ?? playing.title,
                               already: doc["already"].boolValue ?? false)
            return
        }
    }

    /// The answer to the request shown in the game.
    func answer(_ accept: Bool) {
        guard let request = incoming, let db = db else { return }
        incoming = nil
        answered.insert(request.id)
        Task {
            try? await db.update("joins/\(request.id)", fields: ["status": .string(accept ? "accepted" : "declined")])
            guard accept, !request.already, request.fromKey.count == 64 else { return }
            CoopService.shared.pairWithFriend(waitingFor: request.fromKey, inGame: true) { _ in }
        }
    }
}
