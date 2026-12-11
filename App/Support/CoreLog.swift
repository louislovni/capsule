import Foundation

/// The cores write what they make of a game to the standard error stream
/// ("capsule: Unbound, sha1 … ", "Capsule DS: companion enabled…").
/// The app sends that stream to Documents/Settings/journal.txt (visible in
/// the Files app), and reads back what a core said about the game it just loaded.
enum CoreLog {
    static let url = Storage.settings.appendingPathComponent("journal.txt")
    /// The run before's journal: what happened before the app was opened again (a problem to tell about is usually
    /// there by the time the journal is looked at).
    static let previousURL = Storage.settings.appendingPathComponent("journal-precedent.txt")

    /// Starts a fresh journal for this run of the app, the last one kept beside it.
    static func start() {
        let fm = FileManager.default
        try? fm.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        if let size = (try? fm.attributesOfItem(atPath: url.path)[.size] as? NSNumber)?.intValue, size > 0 {
            try? fm.removeItem(at: previousURL)
            try? fm.moveItem(at: url, to: previousURL)
        }
        guard freopen(url.path, "w", stderr) != nil else { return }
        setvbuf(stderr, nil, _IONBF, 0)
    }

    /// Where the journal ends now: what comes after is the next game's.
    static func mark() -> UInt64 {
        fflush(stderr)
        let size = (try? FileManager.default.attributesOfItem(atPath: url.path)[.size] as? NSNumber)?.uint64Value
        return size ?? 0
    }

    /// The lines written since `mark`.
    static func lines(since mark: UInt64) -> [String] {
        fflush(stderr)
        guard let handle = try? FileHandle(forReadingFrom: url) else { return [] }
        defer { try? handle.close() }
        try? handle.seek(toOffset: mark)
        let data = (try? handle.readToEnd()) ?? Data()
        return String(decoding: data, as: UTF8.self)
            .split(whereSeparator: \.isNewline)
            .map(String.init)
    }

    /// The cores' reasons, in French.
    private static let reasons = [
        "Not a version the companion knows": "version que le compagnon ne connaît pas",
        "ROM hacks aren't supported on 3DS yet": "hack dont cette version n'est pas reconnue (Capsule identifie chaque hack par l'empreinte exacte de sa ROM)",
        "This revision isn't supported yet": "révision du jeu pas encore prise en charge",
        "Not a game the 3DS companion knows yet": "jeu que le compagnon ne connaît pas",
        "Not a Game Boy game the companion knows": "jeu Game Boy que le compagnon ne connaît pas",
        "Not a game the companion can read": "jeu sans équipe à lire",
        "Recognised, but its memory layout isn't mapped yet": "jeu reconnu mais pas encore pris en charge",
    ]

    /// What the core says about a game it just loaded, in French, or nil when it said nothing.
    static func companionStatus(lines: [String], isDS: Bool) -> (supported: Bool, text: String)? {
        if isDS {
            guard let line = lines.last(where: { $0.contains("Capsule DS: companion") || $0.contains("PokeDaisy DS: companion") }) else { return nil }
            return line.contains("enabled")
                ? (true, "Jeu reconnu : HUD et assistant actifs")
                : (false, "Capsule ne connaît pas cette cartouche : le jeu tourne sans HUD ni assistant")
        }
        // "capsule: TITLE, sha1 HEX" then " - REASON" when the companion can't read the game.
        guard let line = lines.last(where: { $0.hasPrefix("capsule: ") && $0.contains(", sha1 ") }) else { return nil }
        let body = line.dropFirst("capsule: ".count)
        let parts = body.components(separatedBy: ", sha1 ")
        let title = parts.first ?? ""
        let rest = parts.count > 1 ? parts[1] : ""
        let reasonParts = rest.components(separatedBy: " - ")
        let sha1 = reasonParts.first ?? ""
        if reasonParts.count > 1 {
            let reason = reasonParts.dropFirst().joined(separator: " - ")
            return (false, "HUD et assistant indisponibles pour cette ROM (\(title)) : \(reasons[reason] ?? reason). SHA-1 \(sha1)")
        }
        return (true, "Jeu reconnu : \(title)")
    }
}
