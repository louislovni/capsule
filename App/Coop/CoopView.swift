import SwiftUI

/// "Jouer ensemble": pick your Emerald (or FireRed / LeafGreen: seeing each other and trades) game, pair it with a player nearby (both on the same Wi-Fi), then play: each sees
/// the other's hero on the map. PokeDaisy's co-op, so it also pairs with its Android app.
struct CoopView: View {
    let games: [Game]

    @ObservedObject private var coop = CoopService.shared
    @State private var candidates: [Game] = []
    @State private var checked = false
    @State private var picked: Game?
    @State private var pairing = false
    @State private var codeInput = ""
    @State private var joined = false // this player came in with a code or from the list (not the room's host)

    var body: some View {
        List {
            Section {
                VStack(alignment: .leading, spacing: 6) {
                    Label("Jusqu'à 4 joueurs : vous vous voyez sur la carte, chacun dans sa propre partie", systemImage: "person.3")
                    Label("Avec « Monstre qui suit », chacun voit aussi celui qui suit les autres (ta cartouche DS de 4e génération sert à les dessiner)", systemImage: "pawprint")
                    Label("Un combat qui commence près de l'autre (8 pas au plus) peut se faire à deux : il est invité à le rejoindre", systemImage: "bolt.horizontal")
                    Label("Champions et dresseurs de l'histoire : tenez-vous tous les deux devant lui, puis chacun lui parle", systemImage: "trophy")
                    Label("Échanges : menu rapide > ÉCHANGE, avec le joueur le plus proche de toi sur la carte, aussi avec Android", systemImage: "arrow.left.arrow.right")
                    Label("Un jeu GBA compatible avec le jeu à deux, le même des deux côtés (français ou anglais) : voir « Jeux compatibles »", systemImage: "gamecontroller")
                    if coop.remoteAvailable {
                        Label("Sur le même Wi-Fi, ou à distance (4G, autre Wi-Fi) avec un code", systemImage: "globe")
                    } else {
                        Label("Sur le même Wi-Fi pour l'instant", systemImage: "wifi")
                    }
                }
                .font(.footnote)
                .foregroundStyle(.secondary)
            }

            Section("Ta partie") {
                if !checked {
                    HStack(spacing: 8) {
                        ProgressView().controlSize(.small)
                        Text("Recherche des jeux compatibles dans tes jeux…").foregroundStyle(.secondary)
                    }
                } else if candidates.isEmpty {
                    Text("Aucun jeu compatible avec le jeu à deux dans tes jeux (la cartouche d'origine, en français ou en anglais : voir « Jeux compatibles »).")
                        .foregroundStyle(.secondary)
                } else {
                    ForEach(candidates) { game in
                        Button {
                            pick(game)
                        } label: {
                            HStack {
                                Text(GameTitles.shared.title(for: game))
                                Spacer()
                                if picked == game {
                                    Image(systemName: "checkmark").foregroundStyle(Color.capsuleAccent)
                                }
                            }
                        }
                    }
                    if picked != nil && !coop.gameReady {
                        Text("Lance d'abord cette partie et sauvegarde une fois : il faut un dresseur dans la sauvegarde.")
                            .font(.footnote)
                            .foregroundStyle(.secondary)
                    }
                }
            }

            let group = coop.pairs.filter { $0.current }
            if let first = group.first, picked != nil {
                Section(group.count > 1 ? "Ton groupe" : "Ton partenaire") {
                    ForEach(group) { pair in
                        Label(pair.partner, systemImage: "person.fill.checkmark")
                    }
                    Text(coop.remoteAvailable ? "Lancez le jeu chacun de votre côté, où que vous soyez : vous vous verrez sur la carte. Les échanges marchent sur les jeux compatibles, avec le joueur le plus proche ; les combats à deux, sur certains jeux seulement (voir « Jeux compatibles »)." : "Lancez le jeu chacun de votre côté, sur le même Wi-Fi : vous vous verrez sur la carte. Les échanges marchent sur les jeux compatibles, avec le joueur le plus proche ; les combats à deux, sur certains jeux seulement (voir « Jeux compatibles »).")
                        .font(.footnote)
                        .foregroundStyle(.secondary)
                    Button(group.count > 1 ? "Quitter le groupe" : "Oublier ce partenaire", role: .destructive) {
                        coop.forget(first)
                    }
                }
                if group.count < Int(COOP_GROUP_MAX) && coop.gameReady {
                    roomSections
                }
            } else if picked != nil && coop.gameReady {
                roomSections
            }

            let others = coop.pairs.filter { !$0.current }
            if !others.isEmpty {
                Section("Autres partenaires") {
                    ForEach(others) { pair in
                        HStack {
                            Text(pair.partner)
                            Spacer()
                            Button("Oublier", role: .destructive) { coop.forget(pair) }
                                .buttonStyle(.borderless)
                        }
                    }
                }
            }
        }
        .navigationTitle("Jouer ensemble")
        .capsuleScreen()
        .task { await findGames() }
        .onDisappear {
            if pairing {
                coop.closePairing()
            }
        }
        .alert("Jouer avec \(coop.partnerName) ?", isPresented: Binding(
            get: { coop.pairStep == Int32(COOP_PAIR_CONFIRM) },
            set: { _ in })
        ) {
            Button("Accepter") { coop.accept() }
            Button("Refuser", role: .cancel) { coop.deny() }
        } message: {
            Text("Dresseur \(coop.partnerName), ID \(String(format: "%05d", coop.partnerTrainerId)). Accepte seulement si c'est bien la personne avec qui tu veux jouer.")
        }
    }

    /// A room: one player creates it (a code, and listed on the Wi-Fi), up to 3 others come in with it, no questions
    /// asked. The group is kept: the next games find each other without a code.
    @ViewBuilder private var roomSections: some View {
        let members = coop.pairs.filter { $0.current }.count
        if coop.roomOpen {
            Section {
                if coop.remoteAvailable {
                    HStack {
                        Text("Code de la salle")
                        Spacer()
                        if let code = coop.remoteCode {
                            Text(code)
                                .font(.system(.title2, design: .monospaced).weight(.bold))
                                .textSelection(.enabled)
                            ShareLink(item: "Le code de ma salle pour jouer ensemble sur Capsule : \(code)") {
                                Image(systemName: "square.and.arrow.up")
                            }
                            .buttonStyle(.borderless)
                        } else if coop.remoteError == nil {
                            ProgressView().controlSize(.small)
                        }
                    }
                    if let error = coop.remoteError {
                        Text(error).font(.footnote).foregroundStyle(.red)
                    }
                }
                Label("Joueurs : \(members + 1) / 4", systemImage: "person.3")
                HStack(spacing: 8) {
                    ProgressView().controlSize(.small)
                    Text("En attente des joueurs…").foregroundStyle(.secondary)
                }
                Button("Fermer la salle", role: .destructive) { close() }
            } header: {
                Text("Ta salle")
            } footer: {
                Text(coop.remoteAvailable ? "Donne le code aux autres joueurs (il marche 15 minutes) : chacun le tape dans « Rejoindre une salle ». Sur le même Wi-Fi, ta salle apparaît aussi chez eux. Garde cet écran ouvert pendant qu'ils arrivent." : "Sur le même Wi-Fi, ta salle apparaît chez les autres joueurs. Garde cet écran ouvert pendant qu'ils arrivent.")
            }
        } else {
            switch coop.pairStep {
            case Int32(COOP_PAIR_CONNECTING), Int32(COOP_PAIR_CONFIRM), Int32(COOP_PAIR_WAITING):
                Section("Rejoindre une salle") {
                    HStack(spacing: 8) {
                        ProgressView().controlSize(.small)
                        Text(coop.partnerName.isEmpty ? "Connexion à la salle…" : "Entrée dans la salle de \(coop.partnerName)…")
                    }
                    Button("Annuler", role: .cancel) { close() }
                }
            case Int32(COOP_PAIR_PAIRED) where !coop.partnerName.isEmpty && joined:
                Section("Rejoindre une salle") {
                    Label("Tu es dans la salle de \(coop.partnerName)", systemImage: "checkmark.circle.fill")
                        .foregroundStyle(.green)
                }
            case Int32(COOP_PAIR_FAILED):
                Section("Salle") {
                    Text(failText).foregroundStyle(.secondary)
                    Button("OK") { close() }
                }
            default:
                Section {
                    Button {
                        openRoom()
                    } label: {
                        Label(members == 0 ? "Créer une salle" : "Ouvrir la salle à d'autres joueurs", systemImage: "door.left.hand.open")
                    }
                } footer: {
                    Text("Tu crées la salle, les autres la rejoignent avec son code : jusqu'à 4 joueurs.")
                }
                Section("Rejoindre une salle") {
                    if coop.remoteAvailable {
                        HStack {
                            TextField("Code de la salle", text: $codeInput)
                                .textInputAutocapitalization(.characters)
                                .autocorrectionDisabled()
                                .font(.system(.body, design: .monospaced))
                            Button("Rejoindre") {
                                joined = true
                                pairing = true
                                coop.joinRoom(code: codeInput)
                            }
                            .disabled(codeInput.filter { $0.isLetter || $0.isNumber }.count < 6)
                        }
                        if let error = coop.remoteError {
                            Text(error).font(.footnote).foregroundStyle(.red)
                        }
                    }
                    if coop.nearby.isEmpty {
                        Text("Les salles ouvertes sur ton Wi-Fi apparaissent ici.")
                            .font(.footnote)
                            .foregroundStyle(.secondary)
                    }
                    ForEach(coop.nearby) { player in
                        Button {
                            joined = true
                            pairing = true
                            coop.joinRoom(player)
                        } label: {
                            Label("Salle de \(player.label.isEmpty ? "un joueur" : player.label)", systemImage: "wifi")
                        }
                    }
                }
            }
        }
    }

    private var failText: String {
        switch coop.pairFail {
        case Int32(COOP_FAIL_VERSION): return "L'autre appareil a une version de la coop différente : mets à jour les deux apps."
        case Int32(COOP_FAIL_DIFFERENT_ROM): return "L'autre joueur n'a pas le même jeu (ou pas la même version)."
        case Int32(COOP_FAIL_SAME_SAVE): return "C'est la même sauvegarde des deux côtés : chacun doit avoir sa propre partie."
        case Int32(COOP_FAIL_SAVE_ALREADY_PAIRED): return "La salle est complète (4 joueurs au plus)."
        case Int32(COOP_FAIL_DENIED): return "L'association a été refusée."
        case Int32(COOP_FAIL_TIMEOUT): return "Pas de réponse à temps."
        case Int32(COOP_FAIL_NO_GAME): return "Choisis d'abord ta partie."
        default: return coop.remoteAvailable ? "La connexion n'a pas abouti. À distance : l'autre joueur doit avoir « Jouer ensemble » ouvert sur l'invitation." : "La connexion n'a pas abouti. Vérifiez que vous êtes sur le même Wi-Fi."
        }
    }

    private func openRoom() {
        pairing = true
        joined = false
        coop.openRoom()
    }

    private func close() {
        pairing = false
        joined = false
        coop.closePairing()
    }

    private func pick(_ game: Game) {
        if pairing {
            coop.closePairing()
            pairing = false
        }
        picked = game
        coop.use(game)
    }

    private func findGames() async {
        var found: [Game] = []
        for game in games where await CoopService.isCoopGame(game) {
            found.append(game)
        }
        candidates = found
        checked = true
        if picked == nil, let first = found.first {
            pick(first)
        }
    }
}
