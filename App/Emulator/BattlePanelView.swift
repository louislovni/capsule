import SwiftUI

/// A 3DS Pokémon battle on one screen: the bottom screen's battle menus drawn under the top one (the same panel as
/// Capsule for Windows'): the active creature's moves (type, PP, effect on the foe), the bag's pockets, which creature
/// an item is for, the team to switch in, run. The bridge taps the bottom screen for each (lr_battle_action).
struct BattlePanelView: View {
    @ObservedObject var session: EmulatorSession

    private enum Page: Equatable { case main, bag, target(name: String, action: Int32), team }
    @State private var page: Page = .main
    @State private var pocket = 1

    // lr_3ds_screen.h's actions
    private static let actBack: Int32 = 7, actSwitch: Int32 = 0x100, actItem: Int32 = 0x10000
    private static let pockets: [(Int, String)] = [(1, "Soins PV/PP"), (2, "Balls"), (3, "Soins statut"), (4, "Objets combat")]

    private var menu: Int32 { session.battleMenu & 15 }
    private var busy: Bool { session.battleMenu & 32 != 0 }
    private var team: [AssistData.Mon] { session.assist?.team ?? [] }
    private var active: Int { team.firstIndex { !$0.egg && $0.hp > 0 } ?? 0 }

    var body: some View {
        VStack(spacing: 8) {
            if session.battleMenu & 64 != 0 {
                idle("Capsule n'a pas reconnu l'écran du bas (étape \((session.battleMenu >> 8) & 15)) : réessaie, ou touche-le en mode deux écrans")
            }
            if busy {
                idle("Capsule s'en occupe…")
            } else if menu >= 3 {
                idle("Un menu est ouvert sur l'écran du bas")
                HStack(spacing: 8) {
                    small("Retour au combat") { act(Self.actBack) }
                    small("Voir l'écran du bas") { session.pulse(PadKey.l3) }
                }
            } else {
                switch page {
                case .main: mainPage
                case .bag: bagPage
                case .target(let name, let action): targetPage(name, action)
                case .team: teamPage
                }
            }
        }
        .padding(8)
        .background(Color.black.opacity(0.85), in: RoundedRectangle(cornerRadius: 14))
        .onChange(of: menu) { m in if m == 0 { page = .main } }
    }

    private func act(_ action: Int32) {
        session.battleAction(action)
        page = .main
    }

    // MARK: the pages

    private var mainPage: some View {
        let moves = team.indices.contains(active) ? team[active].moves : []
        return VStack(spacing: 8) {
            LazyVGrid(columns: [GridItem(.flexible(), spacing: 8), GridItem(.flexible(), spacing: 8)], spacing: 8) {
                ForEach(0..<4, id: \.self) { i in
                    if i < moves.count { moveButton(moves[i], i) } else { moveSlot("—", Color.gray.opacity(0.3)) }
                }
            }
            HStack(spacing: 8) {
                small("Sac") { page = .bag }
                small("Pokémon") { page = .team }
                small("Fuite") { act(5) }
            }
        }
    }

    private var bagPage: some View {
        let items = (session.assist?.battleBag ?? []).filter { $0.pocket == pocket }
        return VStack(spacing: 8) {
            HStack(spacing: 6) {
                ForEach(Self.pockets, id: \.0) { p in
                    Button { pocket = p.0 } label: {
                        Text(p.1).font(.caption2.weight(.bold)).lineLimit(1).minimumScaleFactor(0.7)
                            .frame(maxWidth: .infinity).padding(.vertical, 6)
                            .background(p.0 == pocket ? Color.yellow : Color.white.opacity(0.12), in: Capsule())
                            .foregroundStyle(p.0 == pocket ? Color.black : Color.white)
                    }
                }
            }
            ScrollView {
                LazyVGrid(columns: [GridItem(.flexible(), spacing: 8), GridItem(.flexible(), spacing: 8)], spacing: 8) {
                    ForEach(items, id: \.index) { item in
                        Button {
                            let action = Self.actItem + Int32((pocket - 1) << 12) + Int32(item.index << 3)
                            if pocket == 1 || pocket == 3 { page = .target(name: item.name, action: action) } else { act(action + 7) }
                        } label: {
                            HStack {
                                Text(item.name).font(.subheadline.weight(.semibold)).lineLimit(1)
                                Spacer(minLength: 4)
                                Text("×\(item.count)").font(.caption.weight(.heavy))
                            }
                            .padding(.horizontal, 10).padding(.vertical, 8)
                            .foregroundStyle(Color.black)
                            .background(LinearGradient(colors: [Color(hex: "ffd85a"), Color(hex: "f0b21c")], startPoint: .top, endPoint: .bottom),
                                        in: RoundedRectangle(cornerRadius: 10))
                        }
                    }
                }
                if items.isEmpty {
                    Text(session.assist?.battleBag == nil ? "Le Sac se charge…" : "Rien dans cette poche")
                        .font(.footnote).foregroundStyle(.secondary).padding(.top, 8)
                }
            }
            small("Retour") { page = .main }
        }
    }

    private func targetPage(_ name: String, _ action: Int32) -> some View {
        VStack(spacing: 8) {
            Text("\(name) : sur quel Pokémon ?").font(.subheadline.weight(.bold)).foregroundStyle(.white)
            monGrid { i, _ in (false, "", { act(action + Int32(i)) }) }
            small("Retour") { page = .bag }
        }
    }

    private var teamPage: some View {
        VStack(spacing: 8) {
            Text("Quel Pokémon envoyer ?").font(.subheadline.weight(.bold)).foregroundStyle(.white)
            monGrid { i, mon in
                (i == active || mon.hp == 0, i == active ? "au combat" : mon.hp == 0 ? "K.O." : "", { act(Self.actSwitch + Int32(i)) })
            }
            small("Retour") { page = .main }
        }
    }

    // MARK: the pieces

    private func monGrid(_ what: @escaping (Int, AssistData.Mon) -> (disabled: Bool, note: String, action: () -> Void)) -> some View {
        ScrollView {
            LazyVGrid(columns: [GridItem(.flexible(), spacing: 8), GridItem(.flexible(), spacing: 8)], spacing: 8) {
                ForEach(Array(team.enumerated()), id: \.offset) { i, mon in
                    if !mon.egg {
                        let w = what(i, mon)
                        Button(action: w.action) {
                            VStack(alignment: .leading, spacing: 3) {
                                Text(mon.title).font(.subheadline.weight(.bold)).lineLimit(1)
                                Text("N. \(mon.level) · \(mon.hp)/\(mon.maxHp) PV" + (w.note.isEmpty ? "" : " · \(w.note)"))
                                    .font(.caption2)
                                ProgressView(value: Double(mon.hp), total: Double(max(mon.maxHp, 1)))
                                    .tint(mon.hp * 2 > mon.maxHp ? .green : mon.hp * 5 > mon.maxHp ? .yellow : .red)
                            }
                            .frame(maxWidth: .infinity, alignment: .leading)
                            .padding(8)
                            .foregroundStyle(.white)
                            .background(LinearGradient(colors: [Color(hex: "4fbf56"), Color(hex: "2f8f3a")], startPoint: .top, endPoint: .bottom),
                                        in: RoundedRectangle(cornerRadius: 10))
                            .opacity(w.disabled ? 0.45 : 1)
                        }
                        .disabled(w.disabled)
                    }
                }
            }
        }
    }

    private func moveButton(_ move: AssistData.Move, _ i: Int) -> some View {
        let colour = move.typeId.map { DexView.typeColors[$0 % 18] } ?? Color.gray
        return Button { act(Int32(i)) } label: {
            VStack(alignment: .leading, spacing: 2) {
                HStack(alignment: .top) {
                    Text(move.name).font(.subheadline.weight(.heavy)).lineLimit(1).minimumScaleFactor(0.7)
                    Spacer(minLength: 2)
                    if let x = move.x, let fx = Self.effect(x) {
                        Text(fx.0).font(.system(size: 9, weight: .heavy)).padding(.horizontal, 5).padding(.vertical, 2)
                            .background(fx.1, in: Capsule())
                    }
                }
                HStack(spacing: 6) {
                    if let type = move.type { Text(type.uppercased()).font(.caption2.weight(.bold)) }
                    Text("PP \(move.pp)" + (move.maxPp.map { "/\($0)" } ?? "")).font(.caption2)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.horizontal, 10).padding(.vertical, 8)
            .foregroundStyle(.white)
            .background(LinearGradient(colors: [colour.opacity(0.95), colour.opacity(0.75)], startPoint: .top, endPoint: .bottom),
                        in: RoundedRectangle(cornerRadius: 10))
            .opacity(move.pp == 0 ? 0.45 : 1)
        }
        .disabled(move.pp == 0)
    }

    private func moveSlot(_ text: String, _ colour: Color) -> some View {
        Text(text).frame(maxWidth: .infinity, minHeight: 44).foregroundStyle(.white.opacity(0.5))
            .background(colour, in: RoundedRectangle(cornerRadius: 10))
    }

    private static func effect(_ x: Int) -> (String, Color)? {
        switch x {
        case 0: return ("Aucun effet", Color.black.opacity(0.5))
        case 1..<100: return ("Pas très efficace", Color.black.opacity(0.4))
        case 101...: return (x >= 400 ? "Super efficace ×4" : "Super efficace", Color.green)
        default: return nil
        }
    }

    private func small(_ title: String, _ action: @escaping () -> Void) -> some View {
        Button(action: action) {
            Text(title).font(.subheadline.weight(.bold)).frame(maxWidth: .infinity).padding(.vertical, 8)
                .foregroundStyle(.white).background(Color.white.opacity(0.16), in: RoundedRectangle(cornerRadius: 10))
        }
    }

    private func idle(_ text: String) -> some View {
        Text(text).font(.footnote).foregroundStyle(.white.opacity(0.6)).frame(maxWidth: .infinity, minHeight: 60)
    }
}
