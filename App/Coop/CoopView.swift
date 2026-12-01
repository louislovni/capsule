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
                    pairingSection
                    if coop.remoteAvailable && coop.pairStep == Int32(COOP_PAIR_INVITING) {
                        remoteSection
                    }
                }
            } else if picked != nil && coop.gameReady {
                pairingSection
                if coop.remoteAvailable && coop.pairStep == Int32(COOP_PAIR_INVITING) {
                    remoteSection
                }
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

    @ViewBuilder private var pairingSection: some View {
        Section(coop.pairs.contains { $0.current } ? "Ajouter un joueur (4 au plus)" : "Associer avec un joueur proche") {
            switch coop.pairStep {
            case Int32(COOP_PAIR_INVITING):
                Text("Sur l'autre appareil, ouvre aussi « Jouer ensemble » avec le même jeu. Il apparaît ici : touche-le pour l'inviter, ou attends qu'il te choisisse.")
                    .font(.footnote)
                    .foregroundStyle(.secondary)
                if coop.nearby.isEmpty {
                    HStack(spacing: 8) {
                        ProgressView().controlSize(.small)
                        Text("Recherche sur le Wi-Fi…").foregroundStyle(.secondary)
                    }
                }
                ForEach(coop.nearby) { player in
                    Button {
                        coop.join(player)
                    } label: {
                        Label(player.label.isEmpty ? "Joueur" : player.label, systemImage: "person.wave.2")
                    }
                }
            case Int32(COOP_PAIR_CONNECTING):
                HStack(spacing: 8) {
                    ProgressView().controlSize(.small)
                    Text("Connexion…")
                }
            case Int32(COOP_PAIR_CONFIRM):
                Text("Réponds à la question.")
            case Int32(COOP_PAIR_WAITING):
                HStack(spacing: 8) {
                    ProgressView().controlSize(.small)
                    Text("En attente de \(coop.partnerName)…")
                }
            case Int32(COOP_PAIR_PAIRED):
                Label("Associé avec \(coop.partnerName)", systemImage: "checkmark.circle.fill")
                    .foregroundStyle(.green)
                if coop.pairs.filter({ $0.current }).count < Int(COOP_GROUP_MAX) {
                    Button {
                        start()
                    } label: {
                        Label("Ajouter un autre joueur", systemImage: "person.badge.plus")
                    }
                }
            case Int32(COOP_PAIR_FAILED):
                Text(failText).foregroundStyle(.secondary)
                Button("Réessayer") { start() }
            default:
                Button {
                    start()
                } label: {
                    Label("Associer", systemImage: "link")
                }
            }
        }
    }

    /// Pairing far apart: this device's code to give, or the other player's to type.
    @ViewBuilder private var remoteSection: some View {
        Section {
            HStack {
                Text("Ton code")
                Spacer()
                if let code = coop.remoteCode {
                    Text(code)
                        .font(.system(.title2, design: .monospaced).weight(.bold))
                        .textSelection(.enabled)
                    ShareLink(item: "Mon code pour jouer à deux sur Capsule : \(code)") {
                        Image(systemName: "square.and.arrow.up")
                    }
                    .buttonStyle(.borderless)
                } else if coop.remoteError == nil {
                    ProgressView().controlSize(.small)
                }
            }
            HStack {
                TextField("Code de l'autre joueur", text: $codeInput)
                    .textInputAutocapitalization(.characters)
                    .autocorrectionDisabled()
                    .font(.system(.body, design: .monospaced))
                Button("Rejoindre") {
                    coop.join(code: codeInput)
                }
                .disabled(codeInput.filter { $0.isLetter || $0.isNumber }.count < 6)
            }
            if let error = coop.remoteError {
                Text(error).font(.footnote).foregroundStyle(.red)
            }
        } header: {
            Text("À distance")
        } footer: {
            Text("Donne ton code à l'autre joueur, ou tape le sien. Il marche 15 minutes. Ensuite, vous vous retrouvez à chaque partie, même loin l'un de l'autre.")
        }
    }

    private var failText: String {
        switch coop.pairFail {
        case Int32(COOP_FAIL_VERSION): return "L'autre appareil a une version de la coop différente : mets à jour les deux apps."
        case Int32(COOP_FAIL_DIFFERENT_ROM): return "L'autre joueur n'a pas le même jeu (ou pas la même version)."
        case Int32(COOP_FAIL_SAME_SAVE): return "C'est la même sauvegarde des deux côtés : chacun doit avoir sa propre partie."
        case Int32(COOP_FAIL_SAVE_ALREADY_PAIRED): return "Le groupe est complet (4 joueurs au plus)."
        case Int32(COOP_FAIL_DENIED): return "L'association a été refusée."
        case Int32(COOP_FAIL_TIMEOUT): return "Pas de réponse à temps."
        case Int32(COOP_FAIL_NO_GAME): return "Choisis d'abord ta partie."
        default: return coop.remoteAvailable ? "La connexion n'a pas abouti. À distance : l'autre joueur doit avoir « Jouer ensemble » ouvert sur l'invitation." : "La connexion n'a pas abouti. Vérifiez que vous êtes sur le même Wi-Fi."
        }
    }

    private func start() {
        pairing = true
        coop.openPairing()
        if coop.remoteAvailable {
            codeInput = ""
            coop.makeCode()
        }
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
