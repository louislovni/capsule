import Foundation

/// Where everything lives. The Documents folder is visible in the Files app
/// ("Sur mon iPhone > Capsule"), so ROMs and saves can be dropped in from there.
enum Storage {
    static let documents = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    static let roms = documents.appendingPathComponent("ROMs", isDirectory: true)
    static let saves = documents.appendingPathComponent("Saves", isDirectory: true)
    static let states = documents.appendingPathComponent("States", isDirectory: true)
    static let bank = documents.appendingPathComponent("Bank", isDirectory: true)
    static let backups = documents.appendingPathComponent("Backups", isDirectory: true)
    /// The cores' own files (the companion's settings: capsule/, capsule-ds/) and the journal.
    static let settings = documents.appendingPathComponent("Settings", isDirectory: true)

    static func prepare() {
        migrateOldNames()
        for directory in [roms, saves, states, bank, backups, settings] {
            try? FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
        }
    }

    /// The names the app had from PokeDaisy, moved over once to Capsule's: Documents/PokeDaisy became Settings, and in
    /// it pokedaisy/ and pokedaisy-ds/ became capsule/ and capsule-ds/ (before a core or the app writes the new ones).
    private static func migrateOldNames() {
        let fm = FileManager.default
        let old = documents.appendingPathComponent("PokeDaisy", isDirectory: true)
        if fm.fileExists(atPath: old.path) {
            if !fm.fileExists(atPath: settings.path) {
                try? fm.moveItem(at: old, to: settings)
            } else if let items = try? fm.contentsOfDirectory(atPath: old.path) {
                for item in items where !fm.fileExists(atPath: settings.appendingPathComponent(item).path) {
                    try? fm.moveItem(at: old.appendingPathComponent(item), to: settings.appendingPathComponent(item))
                }
                if (try? fm.contentsOfDirectory(atPath: old.path))?.isEmpty ?? false { try? fm.removeItem(at: old) }
            }
        }
        for (from, to) in [("pokedaisy", "capsule"), ("pokedaisy-ds", "capsule-ds")] {
            let a = settings.appendingPathComponent(from, isDirectory: true)
            let b = settings.appendingPathComponent(to, isDirectory: true)
            if fm.fileExists(atPath: a.path) && !fm.fileExists(atPath: b.path) { try? fm.moveItem(at: a, to: b) }
        }
    }

    static func modificationDate(of url: URL) -> Date? {
        let values = try? url.resourceValues(forKeys: [.contentModificationDateKey])
        return values?.contentModificationDate
    }
}

/// One ROM in the library, with the files that go with it.
struct Game: Identifiable, Hashable {
    let romURL: URL

    var id: URL { romURL }
    var name: String { romURL.deletingPathExtension().lastPathComponent }
    var saveURL: URL { Storage.saves.appendingPathComponent(name + ".sav") }

    func stateURL(slot: Int) -> URL {
        Storage.states.appendingPathComponent("\(name).ss\(slot)")
    }

    var hasSave: Bool { FileManager.default.fileExists(atPath: saveURL.path) }

    static let romExtensions: Set<String> = ["gba", "gb", "gbc", "nds"]
    /// The 3DS's games (Azahar's core, capsule_3ds.framework): played, not hashed or synced (gigabytes; the core keeps
    /// its own saves).
    static let threeDSExtensions: Set<String> = ["3ds", "cci", "cxi", "3dsx"]
    static func isGameFile(_ url: URL) -> Bool {
        let ext = url.pathExtension.lowercased()
        return romExtensions.contains(ext) || threeDSExtensions.contains(ext)
    }

    var platformLabel: String {
        switch romURL.pathExtension.lowercased() {
        case "gb": return "Game Boy"
        case "gbc": return "Game Boy Color"
        case "nds": return "DS"
        case "3ds", "cci", "cxi", "3dsx": return "3DS"
        default: return "GBA"
        }
    }

    var isDS: Bool { romURL.pathExtension.lowercased() == "nds" }
    var is3DS: Bool { Self.threeDSExtensions.contains(romURL.pathExtension.lowercased()) }

    /// The creature bank knows every game here: generations 1 to 5.
    var supportsMonTools: Bool { Self.romExtensions.contains(romURL.pathExtension.lowercased()) }

    /// The core for this game: a framework inside the app.
    var coreURL: URL? {
        let name = is3DS ? "capsule_3ds" : isDS ? "pokedaisy_ds" : "pokedaisy_gbc"
        return Bundle.main.privateFrameworksURL?
            .appendingPathComponent("\(name).framework", isDirectory: true)
            .appendingPathComponent(name)
    }

    /// Remembers when creature were last moved between this game's save and the bank,
    /// so that loading an older save state can be flagged.
    private var transferKey: String { "lastBankTransfer." + name }

    var lastBankTransfer: Date? {
        UserDefaults.standard.object(forKey: transferKey) as? Date
    }

    func markBankTransfer() {
        UserDefaults.standard.set(Date(), forKey: transferKey)
    }
}
