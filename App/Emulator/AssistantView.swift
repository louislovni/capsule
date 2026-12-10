import SwiftUI

/// Capsule's own companion, the assistant: what the core reads of the running game (lr_assist's JSON, the same on
/// Android and PC) - the team with IVs / EVs / nature / stats, and the place's wild creature with their odds.
struct AssistData: Decodable, Equatable {
    struct Move: Decodable, Equatable {
        let name: String
        let pp: Int
        /// A 3DS game's: its max PP, type (name and 0-17), its effect on the foe in a battle (percent).
        let maxPp: Int?
        let type: String?
        let typeId: Int?
        let cat: Int?
        let x: Int?
    }

    /// A 3DS game's battle bag: pocket 1 Soins PV/PP, 2 Balls, 3 Soins statut, 4 Objets combat; its place in it.
    struct BattleItem: Decodable, Equatable {
        let pocket: Int
        let index: Int
        let name: String
        let count: Int
    }

    struct NextMove: Decodable, Equatable {
        let name: String
        let level: Int
    }

    struct Evolution: Decodable, Equatable {
        let name: String
        let national: Int
        let how: String
        let level: Int
    }

    struct Mon: Decodable, Equatable {
        let national: Int
        let name: String
        let nickname: String
        let level: Int
        let hp: Int
        let maxHp: Int
        let status: String
        let shiny: Bool
        let egg: Bool
        let item: String?
        let moves: [Move]
        let ivs: [Int]?
        let evs: [Int]?
        let stats: [Int]?
        let nature: String?
        let natureUp: Int?
        let natureDown: Int?
        let hiddenPower: String?
        /// What comes next: the moves at the levels ahead, and its evolutions.
        let nextMoves: [NextMove]?
        let evolutions: [Evolution]?
        /// A foe's types and what hits it how (x: percent of a normal hit: 400, 200, 50, 25, 0).
        let types: [String]?
        let weak: [Matchup]?
        let resist: [Matchup]?
        let immune: [Matchup]?

        var title: String { egg ? "Œuf" : (nickname.isEmpty ? name : nickname) }
        /// The IVs added up, out of 186 (6 x 31).
        var ivTotal: Int? { ivs.map { $0.reduce(0, +) } }
    }

    struct Matchup: Decodable, Equatable, Hashable {
        let type: String
        let x: Int
    }

    struct Item: Decodable, Equatable {
        let name: String
        let count: Int
    }

    struct Pocket: Decodable, Equatable {
        let pocket: String
        let items: [Item]
    }

    struct Wild: Decodable, Equatable {
        let national: Int
        let name: String
        let minLevel: Int
        let maxLevel: Int
        let percent: Int
        let caught: Bool
    }

    struct Method: Decodable, Equatable {
        let methodId: Int
        /// The core's own name for it (a DS game's methods are 100 and up, named by the core).
        let method: String?
        let mons: [Wild]
    }

    let place: String
    let money: Int
    let team: [Mon]
    let foe: Mon?
    /// In a battle: a wild one (false: a trainer's).
    let wildBattle: Bool?
    let wild: [Method]
    let bag: [Pocket]?
    let battleBag: [BattleItem]?
    /// The place's wild species not caught yet.
    let missing: Int?
    /// The game's PC can be opened from here; the REPEL's steps left; the balls in the bag.
    let pc: Bool?
    let repel: Int?
    let balls: Int?
    /// The map's items: on the ground, hidden, given by someone; and how many are still to take.
    let items: [ZoneItem]?
    let itemsLeft: Int?

    struct ZoneItem: Decodable, Equatable {
        let name: String
        let kind: String
        let got: Bool
    }

    /// A place picked on the map (lr_assist_zone): its wild monster and items.
    struct Zone: Decodable, Equatable {
        let place: String
        let here: Bool
        let wild: [Method]
        let items: [ZoneItem]
        let itemsLeft: Int
        let missing: Int
    }

    static let teamStripKey = "assistTeamStrip"
    /// Capsule's own HUD (the map and the buttons; the core's HUD hidden).
    static let hudKey = "capsuleHud"

    /// pd_guide.h's PD_WILD_METHODS, in French.
    static func methodName(_ method: Method) -> String {
        method.methodId >= 100 ? (method.method ?? "Autre") : methodName(method.methodId)
    }

    static func methodName(_ id: Int) -> String {
        let names = ["Herbes / grotte", "Surf", "Éclate-Roc", "Canne", "Super Canne", "Méga Canne", "Coup d'Boule", "Arbres rares"]
        return names.indices.contains(id) ? names[id] : "Autre"
    }

    /// The JSON's stats (HP, Atk, Def, Speed, Sp. Atk, Sp. Def) in the game summary's order.
    static let order = [0, 1, 2, 4, 5, 3]
    static let labels = ["PV", "Attaque", "Défense", "Atq. Spé.", "Déf. Spé.", "Vitesse"]
}

private func hpColor(_ f: Double) -> Color {
    f > 0.5 ? Color(red: 0.44, green: 0.83, blue: 0.44) : f > 0.2 ? Color(red: 0.95, green: 0.78, blue: 0.29) : Color(red: 0.9, green: 0.33, blue: 0.29)
}

/// The team in small, in the HUD's pixel art: a Gen 3 menu frame, each one's picture and a pixel HP bar in the games'
/// colours (a tap opens the assistant on it); in a battle, the foe first in a red frame with its IVs added up. The HUD's
/// size and opacity apply.
struct TeamStrip: View {
    let data: AssistData
    let open: (Int) -> Void
    @AppStorage(HudPrefs.size) private var size = 1.0
    @AppStorage(HudPrefs.opacity) private var opacity = 0.85

    var body: some View {
        let p = Pixel.unit(size)
        HStack(spacing: p) {
            if let foe = data.foe, !foe.egg {
                // In a battle: the foe, with its IVs added up (a wild one's tell if it's worth catching).
                Button {
                    open(0)
                } label: {
                    VStack(spacing: 0) {
                        DexSprite(dex: foe.national, shiny: foe.shiny).frame(width: p * 15, height: p * 15)
                        Text(foe.ivTotal.map { "IV\($0)" } ?? "IV?")
                            .font(.system(size: 4.5 * p, weight: .heavy, design: .monospaced))
                            .foregroundStyle(Pixel.ink)
                            .lineLimit(1)
                            .minimumScaleFactor(0.7)
                    }
                    .frame(width: p * 18)
                    .padding(p * 2)
                    .background(PixelFrame(p: p, rim: Color(red: 0.88, green: 0.5, blue: 0.47), fill: Color(red: 0.98, green: 0.87, blue: 0.84)))
                }
                .buttonStyle(.plain)
            }
            HStack(spacing: p) {
                ForEach(Array(data.team.enumerated()), id: \.offset) { index, mon in
                    Button {
                        open(index)
                    } label: {
                        VStack(spacing: p) {
                            Group {
                                if mon.egg || mon.national <= 0 {
                                    Text("🥚").font(.system(size: 7.5 * p))
                                } else {
                                    DexSprite(dex: mon.national, shiny: mon.shiny)
                                }
                            }
                            .frame(width: p * 15, height: p * 15)
                            PixelHPBar(f: mon.maxHp > 0 ? Double(mon.hp) / Double(mon.maxHp) : 0, p: p)
                        }
                        .frame(width: p * 17)
                        .contentShape(Rectangle())
                    }
                    .buttonStyle(.plain)
                }
            }
            .padding(.horizontal, p * 3)
            .padding(.vertical, p * 3)
            .background(PixelFrame(p: p))
        }
        .opacity(opacity)
    }
}

/// A Gen 3 HP bar in pixels: a dark outline, the empty part dark green, the HP green, yellow below half, red below a fifth.
struct PixelHPBar: View {
    let f: Double
    let p: CGFloat

    var body: some View {
        Canvas { ctx, _ in
            func px(_ x: CGFloat, _ y: CGFloat, _ w: CGFloat, _ h: CGFloat, _ c: Color) {
                ctx.fill(Path(CGRect(x: x * p, y: y * p, width: w * p, height: h * p)), with: .color(c))
            }
            px(1, 0, 14, 4, Pixel.ink)
            px(0, 1, 16, 2, Pixel.ink)
            px(1, 1, 14, 2, Color(red: 0.31, green: 0.41, blue: 0.35))
            let fill = (14 * max(0, min(1, f))).rounded(.up)
            let c = f > 0.5 ? Color(red: 0.44, green: 0.97, blue: 0.66) : f > 0.2 ? Color(red: 0.97, green: 0.88, blue: 0.22)
                : Color(red: 0.97, green: 0.35, blue: 0.22)
            if fill > 0 { px(1, 1, fill, 2, c) }
        }
        .frame(width: p * 16, height: p * 4)
    }
}

/// The assistant: ÉQUIPE (each member's IVs, EVs, nature, stats, moves) and ZONE (the place's wild creature and odds).
struct AssistantView: View {
    let data: AssistData?
    let map: CGImage?
    /// A tap on the map: what's at that pixel of it (its wild monster and items), nil = nothing there.
    var zoneAt: ((Int, Int, @escaping (AssistData.Zone?) -> Void) -> Void)? = nil
    @State var zonePicked: AssistData.Zone? = nil
    @State var zoneEmpty = false
    @State var picked: Int
    @State var tab = 0

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 12) {
                Text("Assistant").font(.system(size: 30, weight: .heavy)).foregroundStyle(Color.capsuleCream)
                Picker("", selection: $tab) {
                    Text("Équipe").tag(0)
                    Text("Zone").tag(1)
                    Text("Sac").tag(2)
                    Text("Carte").tag(3)
                }
                .pickerStyle(.segmented)
                if let data = data {
                    Text(data.place.isEmpty ? "Lieu inconnu" : data.place + (data.money >= 0 ? " · \(data.money) ¥" : ""))
                        .smallCaps(.capsuleCream, opacity: 0.55)
                    switch tab {
                    case 0: team(data)
                    case 1: zone(data)
                    case 2: bag(data)
                    default: mapPage()
                    }
                } else {
                    Text("Pas de données pour ce jeu (pour l'instant : les jeux GBA et DS).")
                        .foregroundStyle(Color.capsuleCream.opacity(0.6))
                }
            }
            .padding(18)
        }
        .background(Color.capsuleBlack.ignoresSafeArea())
        .presentationDetents([.large, .medium])
    }

    @ViewBuilder private func team(_ data: AssistData) -> some View {
        if let foe = data.foe {
            // In a battle the foe comes first: a wild one's IVs say if it's worth catching.
            Text(data.wildBattle == true ? "Sauvage" : "Adversaire").smallCaps(.capsuleCream)
            MonCard(mon: foe)
            Text("Ton équipe").smallCaps(.capsuleCream).padding(.top, 4)
        }
        if data.team.isEmpty {
            Text("Pas encore de monstre dans l'équipe.").foregroundStyle(Color.capsuleCream.opacity(0.6))
        } else {
            let index = max(0, min(picked, data.team.count - 1))
            HStack(spacing: 6) {
                ForEach(Array(data.team.enumerated()), id: \.offset) { k, mon in
                    Button {
                        picked = k
                    } label: {
                        Group {
                            if mon.egg || mon.national <= 0 { Text("🥚") } else { DexSprite(dex: mon.national, shiny: mon.shiny) }
                        }
                        .frame(width: 46, height: 46)
                        .background(k == index ? Color.capsuleAccent.opacity(0.35) : Color.capsulePanel,
                                    in: RoundedRectangle(cornerRadius: 14, style: .continuous))
                    }
                    .buttonStyle(.plain)
                }
            }
            MonCard(mon: data.team[index])
        }
    }

    @ViewBuilder private func bag(_ data: AssistData) -> some View {
        if let items = data.items, !items.isEmpty {
            itemList(items, left: data.itemsLeft ?? 0, here: true)
            Text("Sac").smallCaps(.capsuleCream).padding(.top, 10)
        }
        bagPockets(data)
    }

    /// A place's items, those still to take first ([here]: the player's place, said so).
    @ViewBuilder private func itemList(_ items: [AssistData.ZoneItem], left: Int, here: Bool) -> some View {
        if items.isEmpty {
            Text(here ? "Pas d'objet repéré ici." : "Pas d'objet repéré.").foregroundStyle(Color.capsuleCream.opacity(0.6))
        } else {
            Text(left == 0 ? "Tous les objets" + (here ? " d'ici" : "") + " sont pris !" : (left == 1 ? "1 objet à récupérer" : "\(left) objets à récupérer") + (here ? " ici" : ""))
                .font(.system(size: 15, weight: .heavy))
                .foregroundStyle(left == 0 ? Color(red: 0.5, green: 0.85, blue: 0.5) : Color.capsuleAccent)
            VStack(spacing: 0) {
                ForEach(Array(items.enumerated()), id: \.offset) { k, item in
                    HStack {
                        Text(item.name).font(.system(size: 15, weight: .semibold))
                            .foregroundStyle(Color.capsuleCream.opacity(item.got ? 0.4 : 1))
                            .strikethrough(item.got, color: Color.capsuleCream.opacity(0.4))
                        Spacer()
                        Text(item.got ? "pris" : item.kind).smallCaps(.capsuleCream, opacity: item.got ? 0.35 : 0.6)
                    }
                    .padding(.horizontal, 14)
                    .padding(.vertical, 9)
                    if k < items.count - 1 {
                        Divider().overlay(Color.capsuleCream.opacity(0.08))
                    }
                }
            }
            .background(Color.capsulePanel, in: RoundedRectangle(cornerRadius: 18, style: .continuous))
        }
    }

    @ViewBuilder private func bagPockets(_ data: AssistData) -> some View {
        let pockets = (data.bag ?? []).filter { !$0.items.isEmpty }
        if pockets.isEmpty {
            Text("Le sac est vide.").foregroundStyle(Color.capsuleCream.opacity(0.6))
        } else {
            ForEach(Array(pockets.enumerated()), id: \.offset) { _, pocket in
                Text(pocket.pocket).smallCaps(.capsuleCream).padding(.top, 6)
                VStack(spacing: 0) {
                    ForEach(Array(pocket.items.enumerated()), id: \.offset) { k, item in
                        HStack {
                            Text(item.name).font(.system(size: 15, weight: .semibold)).foregroundStyle(Color.capsuleCream)
                            Spacer()
                            Text("× \(item.count)").font(.system(size: 15, weight: .heavy)).foregroundStyle(Color.capsuleCream.opacity(0.7))
                        }
                        .padding(.horizontal, 14)
                        .padding(.vertical, 9)
                        if k < pocket.items.count - 1 {
                            Divider().overlay(Color.capsuleCream.opacity(0.08))
                        }
                    }
                }
                .background(Color.capsulePanel, in: RoundedRectangle(cornerRadius: 18, style: .continuous))
            }
        }
    }

    @ViewBuilder private func mapPage() -> some View {
        if let map = map {
            GeometryReader { geo in
                Image(decorative: map, scale: 1)
                    .interpolation(.none)
                    .resizable()
                    .aspectRatio(contentMode: .fit)
                    .frame(width: geo.size.width, height: geo.size.width * CGFloat(map.height) / CGFloat(max(map.width, 1)))
                    .clipShape(RoundedRectangle(cornerRadius: 16, style: .continuous))
                    .contentShape(Rectangle())
                    .onTapGesture(coordinateSpace: .local) { point in
                        let scale = CGFloat(map.width) / max(geo.size.width, 1)
                        zoneAt?(Int(point.x * scale), Int(point.y * scale)) { zone in
                            zonePicked = zone
                            zoneEmpty = zone == nil
                        }
                    }
            }
            .aspectRatio(CGFloat(map.width) / CGFloat(max(map.height, 1)), contentMode: .fit)
            Text(zoneAt == nil ? "Ta tête marque où tu es." : "Ta tête marque où tu es. Touche un endroit : ses Pokémon et ses objets.")
                .smallCaps(.capsuleCream, opacity: 0.4)
            if let zone = zonePicked {
                Text(zone.place + (zone.here ? " · tu es ici" : ""))
                    .font(.system(size: 18, weight: .heavy)).foregroundStyle(Color.capsuleCream).padding(.top, 4)
                wildList(zone.wild, missing: zone.missing, here: false)
                itemList(zone.items, left: zone.itemsLeft, here: false)
            } else if zoneEmpty {
                Text("Rien de connu à cet endroit.").foregroundStyle(Color.capsuleCream.opacity(0.6))
            }
        } else {
            Text("Pas de carte pour ce jeu.").foregroundStyle(Color.capsuleCream.opacity(0.6))
        }
    }

    @ViewBuilder private func zone(_ data: AssistData) -> some View {
        wildList(data.wild, missing: data.missing, here: true)
    }

    /// The wild monster of a place, by way of meeting them ([here]: the player's place, said so).
    @ViewBuilder private func wildList(_ wild: [AssistData.Method], missing: Int?, here: Bool) -> some View {
        if let missing = missing, !wild.isEmpty {
            Text(missing == 0 ? "Tout est attrapé" + (here ? " ici !" : " !") : (missing == 1 ? "1 monstre pas encore attrapé" : "\(missing) monstres pas encore attrapés") + (here ? " ici" : ""))
                .font(.system(size: 16, weight: .heavy))
                .foregroundStyle(missing == 0 ? Color(red: 0.5, green: 0.85, blue: 0.5) : Color.capsuleAccent)
        }
        if wild.isEmpty {
            Text(here ? "Pas de monstres sauvages ici." : "Pas de monstres sauvages.").foregroundStyle(Color.capsuleCream.opacity(0.6))
        } else {
            ForEach(wild, id: \.methodId) { method in
                Text(AssistData.methodName(method)).smallCaps(.capsuleCream).padding(.top, 6)
                ForEach(Array(method.mons.enumerated()), id: \.offset) { _, wild in
                    HStack(spacing: 10) {
                        DexSprite(dex: wild.national).frame(width: 48, height: 48)
                        VStack(alignment: .leading, spacing: 2) {
                            Text(wild.name + (wild.caught ? "  ●" : ""))
                                .font(.system(size: 15, weight: .semibold)).foregroundStyle(Color.capsuleCream)
                            Text(wild.minLevel == wild.maxLevel ? "N. \(wild.minLevel)" : "N. \(wild.minLevel)–\(wild.maxLevel)")
                                .smallCaps(.capsuleCream, opacity: 0.5)
                        }
                        Spacer()
                        VStack(alignment: .trailing, spacing: 4) {
                            Text("\(wild.percent) %").font(.system(size: 17, weight: .heavy)).foregroundStyle(Color.capsuleCream)
                            Capsule().fill(.white.opacity(0.1)).frame(width: 70, height: 5)
                                .overlay(alignment: .leading) {
                                    Capsule().fill(Color.capsuleAccent).frame(width: 70 * Double(max(0, min(100, wild.percent))) / 100, height: 5)
                                }
                        }
                    }
                    .padding(8)
                    .background(Color.capsulePanel, in: RoundedRectangle(cornerRadius: 18, style: .continuous))
                }
            }
            Text("● = déjà attrapé").smallCaps(.capsuleCream, opacity: 0.4)
        }
    }
}

private struct MonCard: View {
    let mon: AssistData.Mon

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 10) {
                if !mon.egg && mon.national > 0 {
                    DexSprite(dex: mon.national, shiny: mon.shiny).frame(width: 72, height: 72)
                }
                VStack(alignment: .leading, spacing: 3) {
                    Text(mon.title + (mon.shiny ? " ✦" : "")).font(.system(size: 20, weight: .heavy)).foregroundStyle(Color.capsuleCream)
                    Text([mon.nickname.isEmpty || mon.nickname == mon.name ? nil : mon.name, "N. \(mon.level)", "PV \(mon.hp)/\(mon.maxHp)",
                          mon.status.isEmpty ? nil : mon.status].compactMap { $0 }.joined(separator: " · "))
                        .smallCaps(.capsuleCream, opacity: 0.55)
                    if let nature = mon.nature {
                        Text("Nature \(nature)" + (mon.hiddenPower.map { " · Puissance Cachée \($0)" } ?? ""))
                            .font(.footnote).foregroundStyle(Color.capsuleCream.opacity(0.75))
                    }
                    if let item = mon.item {
                        Text("Objet : \(item)").font(.footnote).foregroundStyle(Color.capsuleCream.opacity(0.75))
                    }
                }
            }
            if let types = mon.types, !types.isEmpty {
                MatchupsView(mon: mon)
            }
            if mon.ivs != nil || mon.evs != nil || mon.stats != nil {
                HStack {
                    Spacer().frame(width: 78)
                    head("Stat").frame(width: 44, alignment: .leading)
                    head("IV").frame(maxWidth: .infinity, alignment: .leading)
                    head("EV").frame(maxWidth: .infinity, alignment: .leading)
                }
                ForEach(Array(AssistData.order.enumerated()), id: \.offset) { row, s in
                    let up = mon.natureUp == s, down = mon.natureDown == s
                    HStack(spacing: 6) {
                        Text(AssistData.labels[row] + (up ? " +" : down ? " −" : ""))
                            .font(.footnote)
                            .foregroundStyle(up ? Color(red: 1, green: 0.54, blue: 0.4) : down ? Color(red: 0.39, green: 0.71, blue: 0.96) : Color.capsuleCream.opacity(0.8))
                            .frame(width: 78, alignment: .leading)
                        Text(mon.stats.flatMap { $0.indices.contains(s) ? "\($0[s])" : nil } ?? "–")
                            .font(.subheadline.weight(.bold)).foregroundStyle(Color.capsuleCream)
                            .frame(width: 44, alignment: .leading)
                        bar(mon.ivs.flatMap { $0.indices.contains(s) ? $0[s] : nil }, max: 31, color: Color(red: 0.5, green: 0.78, blue: 0.52))
                        bar(mon.evs.flatMap { $0.indices.contains(s) ? $0[s] : nil }, max: 252, color: Color(red: 0.39, green: 0.71, blue: 0.96))
                    }
                }
                Text([mon.ivTotal.map { "IV : \($0) / 186" }, mon.evs.map { "EV : \($0.reduce(0, +)) / 510" }]
                        .compactMap { $0 }.joined(separator: " · "))
                    .smallCaps(.capsuleCream, opacity: 0.45)
            }
            if !mon.moves.isEmpty {
                LazyVGrid(columns: [GridItem(.flexible(), spacing: 6), GridItem(.flexible(), spacing: 6)], spacing: 6) {
                    ForEach(Array(mon.moves.enumerated()), id: \.offset) { _, move in
                        HStack {
                            Text(move.name).font(.footnote).foregroundStyle(Color.capsuleCream).lineLimit(1)
                            Spacer(minLength: 4)
                            Text("\(move.pp) PP").font(.caption).foregroundStyle(Color.capsuleCream.opacity(0.5))
                        }
                        .padding(.horizontal, 10)
                        .padding(.vertical, 8)
                        .background(Color(red: 0.15, green: 0.13, blue: 0.12), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                    }
                }
            }
            if !(mon.nextMoves ?? []).isEmpty || !(mon.evolutions ?? []).isEmpty {
                head("Prochains paliers").padding(.top, 4)
                ForEach(steps, id: \.id) { step in
                    HStack(spacing: 10) {
                        Text(step.when).font(.caption.weight(.bold)).foregroundStyle(Color.capsuleCream.opacity(0.6))
                            .frame(width: 48, alignment: .leading)
                        if let dex = step.dex {
                            DexSprite(dex: dex).frame(width: 28, height: 28)
                        }
                        Text(step.what).font(.footnote.weight(step.dex == nil ? .regular : .bold))
                            .foregroundStyle(step.dex == nil ? Color.capsuleCream : Color.capsuleAccent).lineLimit(1)
                        Spacer(minLength: 4)
                        if let how = step.how {
                            Text(how).font(.caption).foregroundStyle(Color.capsuleCream.opacity(0.55)).lineLimit(1)
                        }
                    }
                    .padding(.horizontal, 10)
                    .padding(.vertical, step.dex == nil ? 7 : 4)
                    .background(Color(red: 0.15, green: 0.13, blue: 0.12), in: RoundedRectangle(cornerRadius: 12, style: .continuous))
                }
            }
        }
        .padding(16)
        .background(Color.capsulePanel, in: RoundedRectangle(cornerRadius: 24, style: .continuous))
    }

    /// The moves ahead and the evolutions in one list by level (an evolution without a level - a stone, a trade - last).
    private struct Step { let id: Int; let level: Int; let when: String; let what: String; let how: String?; let dex: Int? }
    private var steps: [Step] {
        var all: [Step] = []
        for (i, m) in (mon.nextMoves ?? []).enumerated() {
            all.append(Step(id: i, level: m.level, when: "N. \(m.level)", what: m.name, how: nil, dex: nil))
        }
        for (i, e) in (mon.evolutions ?? []).enumerated() {
            all.append(Step(id: 100 + i, level: e.level > 0 ? e.level : 999, when: e.level > 0 ? "N. \(e.level)" : "Évol.",
                            what: "→ \(e.name)", how: e.level > 0 && e.how == "N. \(e.level)" ? nil : e.how,
                            dex: e.national > 0 ? e.national : nil))
        }
        return all.sorted { ($0.level, $0.id) < ($1.level, $1.id) }
    }

    private func head(_ text: String) -> some View {
        Text(text.uppercased()).font(.system(size: 10)).tracking(1.2).foregroundStyle(Color.capsuleCream.opacity(0.45))
    }

    private func bar(_ value: Int?, max: Int, color: Color) -> some View {
        HStack(spacing: 4) {
            GeometryReader { g in
                Capsule().fill(.white.opacity(0.1))
                    .overlay(alignment: .leading) {
                        if let value = value {
                            Capsule().fill(max == 31 && value == 31 ? Color(red: 1, green: 0.84, blue: 0.31) : color)
                                .frame(width: g.size.width * Double(Swift.max(0, Swift.min(max, value))) / Double(max))
                        }
                    }
            }
            .frame(height: 6)
            Text(value.map { "\($0)" } ?? "–").font(.caption).foregroundStyle(Color.capsuleCream).frame(width: 28, alignment: .leading)
        }
        .frame(maxWidth: .infinity)
    }
}

/// The HUD's choices (HudSettingsView): which parts show, their size, how see-through, which corner.
enum HudPrefs {
    static let map = "hudMap", pc = "hudPC", bag = "hudBag", zone = "hudZone", repel = "hudRepel"
    static let size = "hudSize", opacity = "hudOpacity", corner = "hudCorner"

    enum Corner: Int, CaseIterable {
        case topTrailing, topLeading, bottomTrailing, bottomLeading
        var alignment: Alignment {
            switch self {
            case .topTrailing: return .topTrailing
            case .topLeading: return .topLeading
            case .bottomTrailing: return .bottomTrailing
            case .bottomLeading: return .bottomLeading
            }
        }
        var name: String {
            switch self {
            case .topTrailing: return "En haut à droite"
            case .topLeading: return "En haut à gauche"
            case .bottomTrailing: return "En bas à droite"
            case .bottomLeading: return "En bas à gauche"
            }
        }
        var leading: Bool { self == .topLeading || self == .bottomLeading }
        var top: Bool { self == .topLeading || self == .topTrailing }
    }
}

/// Capsule's HUD: the region map with the player (a tap: the assistant's map), small round buttons - the game's PC, the
/// bag (its balls), the place's wild creature (how many are left to catch) - and the REPEL's steps. Minimal: icons,
/// a number where there's one. Each part, the size, the opacity and the corner are the player's (HudSettingsView).
struct CapsuleHud: View {
    let data: AssistData
    let map: CGImage?
    let open: (Int) -> Void
    let pc: () -> Void
    @AppStorage(HudPrefs.map) private var showMap = true
    @AppStorage(HudPrefs.pc) private var showPC = true
    @AppStorage(HudPrefs.bag) private var showBag = true
    @AppStorage(HudPrefs.zone) private var showZone = true
    @AppStorage(HudPrefs.repel) private var showRepel = true
    @AppStorage(HudPrefs.size) private var size = 1.0
    @AppStorage(HudPrefs.opacity) private var opacity = 0.85
    @AppStorage(HudPrefs.corner) private var cornerRaw = HudPrefs.Corner.topTrailing.rawValue

    var body: some View {
        let corner = HudPrefs.Corner(rawValue: cornerRaw) ?? .topTrailing
        let side: HorizontalAlignment = corner.leading ? .leading : .trailing
        VStack(alignment: side, spacing: 5 * size) {
            if !corner.top { buttons; repelLine }
            if showMap, let map {
                Button {
                    open(3)
                } label: {
                    Image(decorative: map, scale: 1)
                        .interpolation(.none)
                        .resizable()
                        .aspectRatio(contentMode: .fit)
                        .frame(width: 96 * size)
                        .padding(Pixel.unit(size) * 3)
                        .background(PixelFrame(p: Pixel.unit(size)))
                }
                .buttonStyle(.plain)
            }
            if corner.top { buttons; repelLine }
        }
        .opacity(opacity)
    }

    @ViewBuilder private var buttons: some View {
        HStack(spacing: 5 * size) {
            if showPC, data.pc == true {
                HudButton(icon: Pixel.pc, badge: nil, size: size, action: pc)
            }
            if showBag {
                HudButton(icon: Pixel.ball, badge: data.itemsLeft.flatMap { $0 > 0 ? "\($0)" : nil },
                          done: data.itemsLeft == 0 && !(data.items ?? []).isEmpty, size: size) { open(2) }
            }
            if showZone, !data.wild.isEmpty {
                HudButton(icon: Pixel.grass, badge: data.missing.flatMap { $0 > 0 ? "\($0)" : nil },
                          done: data.missing == 0, size: size) { open(1) }
            }
        }
    }

    @ViewBuilder private var repelLine: some View {
        if false, showRepel, let repel = data.repel, repel > 0 { // Capsule: no REPEL in the HUD (the player asked)
            let p = Pixel.unit(size)
            HStack(spacing: p * 2) {
                PixelIcon(rows: Pixel.repel, p: p)
                Text("\(repel)")
                    .font(.system(size: 11 * size, weight: .heavy, design: .monospaced))
                    .foregroundStyle(Pixel.ink)
            }
            .padding(.horizontal, p * 4)
            .padding(.vertical, p * 3)
            .background(PixelFrame(p: p))
        }
    }
}

/// The HUD's pixel art: the frames of the Gen 3 menus (a dark edge, a light rim, a cream inside, corners in steps) and
/// icons drawn pixel by pixel, so the buttons look like they belong to the game.
enum Pixel {
    static let ink = Color(red: 0.19, green: 0.22, blue: 0.25)
    static let rim = Color(red: 0.66, green: 0.72, blue: 0.82)
    static let paper = Color(red: 0.97, green: 0.97, blue: 0.94)
    static let palette: [Character: Color] = [
        "k": ink, "w": Color(red: 0.97, green: 0.97, blue: 0.97), "r": Color(red: 0.88, green: 0.25, blue: 0.22),
        "b": Color(red: 0.35, green: 0.56, blue: 0.88), "g": Color(red: 0.35, green: 0.72, blue: 0.28),
        "p": Color(red: 0.56, green: 0.35, blue: 0.75),
    ]
    /// One game pixel in points, on whole screen pixels so the edges stay sharp.
    static func unit(_ size: Double) -> CGFloat {
        let scale = UIScreen.main.scale
        return max(1, (2 * size * scale).rounded()) / scale
    }

    static let ball = [
        "...kkkk...",
        ".kkrrrrkk.",
        ".krrwrrrk.",
        "krrrrrrrrk",
        "kkkkwwkkkk",
        "kwwkwwkwwk",
        "kwwwkkwwwk",
        ".kwwwwwwk.",
        ".kkwwwwkk.",
        "...kkkk...",
    ]
    static let pc = [
        "kkkkkkkkkk",
        "kbbbbbbbbk",
        "kbwwbbbbbk",
        "kbwbbbbbbk",
        "kbbbbbbbbk",
        "kbbbbbbbbk",
        "kkkkkkkkkk",
        "....kk....",
        "..kkkkkk..",
        "..........",
    ]
    static let grass = [
        "....k.....",
        "...kgk..k.",
        ".k.kgk.kgk",
        "kgkkgkkggk",
        "kgkgggkggk",
        "kggggggggk",
        "kggggggggk",
        "kgggwggggk",
        "kkkkkkkkkk",
        "..........",
    ]
    static let repel = [
        "....kk....",
        "...kwwk...",
        "...kkkk...",
        "..kppppk..",
        "..kpwppk..",
        "..kpwppk..",
        "..kppppk..",
        "..kppppk..",
        "..kkkkkk..",
        "..........",
    ]
}

/// A Gen 3 menu frame filling its space: `p` points a pixel; the edge, the rim and the inside each a stepped rectangle.
struct PixelFrame: View {
    let p: CGFloat
    var edge = Pixel.ink
    var rim: Color? = Pixel.rim
    var fill = Pixel.paper

    var body: some View {
        Canvas { ctx, size in
            let w = (size.width / p).rounded(.down), h = (size.height / p).rounded(.down)
            func stepped(_ i: CGFloat, _ color: Color) {
                let x = i, y = i, ww = w - 2 * i, hh = h - 2 * i
                guard ww >= 2, hh >= 2 else { return }
                for r in [CGRect(x: x + 2, y: y, width: max(0, ww - 4), height: hh), CGRect(x: x, y: y + 2, width: ww, height: max(0, hh - 4)),
                          CGRect(x: x + 1, y: y + 1, width: ww - 2, height: hh - 2)] where r.width > 0 && r.height > 0 {
                    ctx.fill(Path(CGRect(x: r.minX * p, y: r.minY * p, width: r.width * p, height: r.height * p)), with: .color(color))
                }
            }
            stepped(0, edge)
            if let rim {
                stepped(1, rim)
                stepped(2, fill)
            } else {
                stepped(1, fill)
            }
        }
    }
}

/// A pixel icon from rows of palette letters ("." clear).
struct PixelIcon: View {
    let rows: [String]
    let p: CGFloat

    var body: some View {
        Canvas { ctx, _ in
            for (y, row) in rows.enumerated() {
                for (x, c) in row.enumerated() {
                    guard let color = Pixel.palette[c] else { continue }
                    ctx.fill(Path(CGRect(x: CGFloat(x) * p, y: CGFloat(y) * p, width: p, height: p)), with: .color(color))
                }
            }
        }
        .frame(width: CGFloat(rows.first?.count ?? 0) * p, height: CGFloat(rows.count) * p)
    }
}

/// A HUD button: a 16-pixel Gen 3 frame with its pixel icon, a number in a small red frame at its top right (a count), or
/// a green pixel square (all done).
private struct HudButton: View {
    let icon: [String]
    let badge: String?
    var done = false
    var size = 1.0
    let action: () -> Void

    var body: some View {
        let p = Pixel.unit(size)
        Button(action: action) {
            PixelIcon(rows: icon, p: p)
                .frame(width: p * 16, height: p * 16)
                .background(PixelFrame(p: p))
                .overlay(alignment: .topTrailing) {
                    if let badge {
                        Text(badge)
                            .font(.system(size: 9 * size, weight: .heavy, design: .monospaced))
                            .foregroundStyle(.white)
                            .padding(.horizontal, p * 2.5)
                            .padding(.vertical, p * 1.5)
                            .background(PixelFrame(p: p, rim: nil, fill: Pixel.palette["r"]!))
                            .offset(x: p * 4, y: -p * 3)
                    } else if done {
                        PixelFrame(p: p, rim: nil, fill: Pixel.palette["g"]!)
                            .frame(width: p * 6, height: p * 6)
                            .offset(x: p * 2, y: -p * 2)
                    }
                }
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
    }
}

/// The HUD's customisation: each part on or off, the size, the opacity, the corner.
struct HudSettingsView: View {
    @AppStorage(AssistData.hudKey) private var hud = true
    @AppStorage(AssistData.teamStripKey) private var teamStrip = true
    @AppStorage(HudPrefs.map) private var showMap = true
    @AppStorage(HudPrefs.pc) private var showPC = true
    @AppStorage(HudPrefs.bag) private var showBag = true
    @AppStorage(HudPrefs.zone) private var showZone = true
    @AppStorage(HudPrefs.repel) private var showRepel = true
    @AppStorage(HudPrefs.size) private var size = 1.0
    @AppStorage(HudPrefs.opacity) private var opacity = 0.85
    @AppStorage(HudPrefs.corner) private var corner = HudPrefs.Corner.topTrailing.rawValue
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        NavigationStack {
            Form {
                Section {
                    Toggle("HUD de Capsule", isOn: $hud)
                } footer: {
                    Text("Coupé, c'est le HUD d'origine du jeu qui revient.")
                }
                Section("À l'écran") {
                    Toggle(isOn: $teamStrip) { Label("Équipe", systemImage: "person.3") }
                    Toggle(isOn: $showMap) { Label("Carte", systemImage: "map") }
                    Toggle(isOn: $showPC) { Label("PC", systemImage: "desktopcomputer") }
                    Toggle(isOn: $showBag) { Label("Sac (Balls)", systemImage: "bag") }
                    Toggle(isOn: $showZone) { Label("Zone (à attraper)", systemImage: "leaf") }
                }
                .disabled(!hud)
                Section("Apparence") {
                    Picker("Taille", selection: $size) {
                        Text("Petite").tag(0.8)
                        Text("Normale").tag(1.0)
                        Text("Grande").tag(1.25)
                    }
                    .pickerStyle(.segmented)
                    VStack(alignment: .leading) {
                        Text("Opacité : \(Int(opacity * 100)) %")
                        Slider(value: $opacity, in: 0.3...1, step: 0.05)
                    }
                    Picker("Coin", selection: $corner) {
                        ForEach(HudPrefs.Corner.allCases, id: \.rawValue) { Text($0.name).tag($0.rawValue) }
                    }
                }
                .disabled(!hud)
            }
            .navigationTitle("HUD")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) { Button("OK") { dismiss() } }
            }
        }
    }
}


/// A foe's types and what hits it how: coloured chips, a row each (Type, Faible à, Résiste à, Immunisé).
private struct MatchupsView: View {
    let mon: AssistData.Mon

    static let colours: [String: Color] = {
        let hex: [String: UInt32] = [
            "Normal": 0x9A9A7A, "Combat": 0xB8392F, "Fighting": 0xB8392F, "Vol": 0x8F7FE0, "Flying": 0x8F7FE0,
            "Poison": 0x9545A0, "Sol": 0xC9A24E, "Ground": 0xC9A24E, "Roche": 0xA8923A, "Rock": 0xA8923A,
            "Insecte": 0x93A51F, "Bug": 0x93A51F, "Spectre": 0x6A5594, "Ghost": 0x6A5594, "Acier": 0x9A9AB8,
            "Steel": 0x9A9AB8, "Feu": 0xE8732A, "Fire": 0xE8732A, "Eau": 0x5B84E6, "Water": 0x5B84E6, "Plante": 0x62B24A,
            "Grass": 0x62B24A, "Électrik": 0xE3B81C, "Electric": 0xE3B81C, "Psy": 0xE8507A, "Psychic": 0xE8507A,
            "Glace": 0x7FC9C9, "Ice": 0x7FC9C9, "Dragon": 0x6A3EE8, "Ténèbres": 0x6A5446, "Dark": 0x6A5446,
            "Fée": 0xE08FB0, "Fairy": 0xE08FB0,
        ]
        return hex.mapValues { Color(red: Double($0 >> 16 & 255) / 255, green: Double($0 >> 8 & 255) / 255, blue: Double($0 & 255) / 255) }
    }()

    var body: some View {
        VStack(alignment: .leading, spacing: 6) {
            row("Type", (mon.types ?? []).map { ($0, nil) })
            row("Faible à", (mon.weak ?? []).map { ($0.type, $0.x) })
            row("Résiste à", (mon.resist ?? []).map { ($0.type, $0.x) })
            row("Immunisé", (mon.immune ?? []).map { ($0.type, nil) })
        }
    }

    @ViewBuilder
    private func row(_ label: String, _ chips: [(String, Int?)]) -> some View {
        if !chips.isEmpty {
            HStack(alignment: .top, spacing: 8) {
                Text(label).font(.caption).foregroundStyle(Color.capsuleCream.opacity(0.55)).frame(width: 66, alignment: .leading)
                    .padding(.top, 3)
                LazyVGrid(columns: [GridItem(.adaptive(minimum: 74), spacing: 4)], alignment: .leading, spacing: 4) {
                    ForEach(Array(chips.enumerated()), id: \.offset) { _, chip in
                        Text(chip.0 + (chip.1.map { " ×" + ($0 == 25 ? "¼" : $0 == 50 ? "½" : "\($0 / 100)") } ?? ""))
                            .font(.system(size: 11.5, weight: .bold)).foregroundStyle(.white)
                            .lineLimit(1).minimumScaleFactor(0.7)
                            .padding(.horizontal, 8).padding(.vertical, 3)
                            .background(Self.colours[chip.0] ?? .gray, in: Capsule())
                    }
                }
            }
        }
    }
}
