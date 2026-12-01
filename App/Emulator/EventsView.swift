import SwiftUI

/// ÉVÉNEMENTS: the old distribution events of a GBA game (pd_events.inc), long over: each one's ticket put in the bag
/// with the ferry's flag, as the distribution did. The trip itself is the game's (its port, after the League).
struct GameEvents: Decodable, Equatable {
    struct Event: Decodable, Equatable, Identifiable {
        let id: Int
        let item: String
        let monster: String
        let `where`: String
        let when: String
        let have: Bool
    }
    let events: [Event]
    let ready: Bool
}

struct EventsView: View {
    let session: EmulatorSession
    @Environment(\.dismiss) private var dismiss
    @State private var data: GameEvents?
    @State private var loaded = false
    @State private var message: String?

    var body: some View {
        NavigationStack {
            List {
                if !loaded {
                    ProgressView()
                } else if let data, !data.events.isEmpty {
                    Section {
                        ForEach(data.events) { event in
                            VStack(alignment: .leading, spacing: 4) {
                                HStack {
                                    Text(event.monster).font(.headline)
                                    Spacer()
                                    if event.have {
                                        Label("Reçu", systemImage: "checkmark.circle.fill")
                                            .labelStyle(.titleAndIcon)
                                            .foregroundStyle(.green)
                                    } else {
                                        Button("Recevoir") { give(event) }
                                            .buttonStyle(.borderedProminent)
                                            .disabled(!data.ready)
                                    }
                                }
                                Text(event.item).font(.subheadline)
                                Text("\(event.where) · \(event.when)")
                                    .font(.footnote)
                                    .foregroundStyle(.secondary)
                            }
                            .padding(.vertical, 2)
                        }
                    } footer: {
                        Text(data.ready ? "L'objet arrive dans ton sac (objets rares). Sauvegarde ensuite dans le jeu pour le garder." : "Reviens ici en te promenant (hors d'un combat ou d'un menu du jeu), une fois la partie lancée.")
                    }
                    if let message {
                        Section { Text(message) }
                    }
                } else {
                    Text("Pas d'événement pour ce jeu (les jeux GBA d'origine de la 3e génération et Platine en ont).")
                        .foregroundStyle(.secondary)
                }
            }
            .navigationTitle("Événements")
            .navigationBarTitleDisplayMode(.inline)
            .toolbar {
                ToolbarItem(placement: .confirmationAction) { Button("OK") { dismiss() } }
            }
        }
        .onAppear(perform: reload)
    }

    private func reload() {
        session.loadEvents { decoded in
            data = decoded
            loaded = true
        }
    }

    private func give(_ event: GameEvents.Event) {
        session.giveEvent(event.id) { code in
            switch code {
            case 0: message = "\(event.item) reçu. \(event.where)."
            case 1: message = "Tu l'as déjà."
            case 3: message = "Ta poche d'objets rares est pleine."
            case 2: message = "Pas maintenant : reviens en te promenant, hors d'un combat ou d'un menu."
            default: message = "Ce jeu n'a pas cet événement."
            }
            reload()
        }
    }
}
