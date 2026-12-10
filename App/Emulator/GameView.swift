import SwiftUI

/// The playing screen: picture on top, controller below, a thin bar of tools above.
struct GameView: View {
    @StateObject private var session: EmulatorSession
    @ObservedObject private var gamepad = GamepadInput.shared
    @ObservedObject private var padLayout = PadLayout.shared
    @Environment(\.dismiss) private var dismiss
    @Environment(\.scenePhase) private var scenePhase

    @State private var userPaused = false
    /// Sideways forced by the plein écran button (works with the rotation lock on).
    @State private var forcedLandscape = false
    @AppStorage(PadSkin.storageKey) private var skinName = PadSkin.capsule.rawValue
    @AppStorage(ScreenLook.storageKey) private var screenLook = ScreenLook.original.rawValue
    @AppStorage(ScreenLook.effectsKey) private var weatherEffects = true
    @AppStorage(BattleSprites.key) private var battleSprites = true
    @AppStorage(DSWeather.key) private var dsWeather = true
    /// A 3DS game on one screen at a time (its L3 swaps which)
    @AppStorage(EmulatorSession.oneScreenKey) private var threeDSOneScreen = false
    @AppStorage(Follower.key) private var follower = true
    @AppStorage(FFSound.key) private var ffSound = true
    @AppStorage(FFSprites.key) private var ffSprites = true
    @AppStorage(DynamicWeather.key) private var dynamicWeather = true
    @AppStorage(Nature.key) private var nature = true
    @AppStorage(Difficulty.key) private var difficulty = 0
    @AppStorage(Seasons.key) private var seasons = Seasons.blackWhite.rawValue
    @AppStorage(AssistData.teamStripKey) private var teamStrip = true
    @AppStorage(AssistData.hudKey) private var capsuleHud = true
    @AppStorage(HudPrefs.corner) private var hudCorner = HudPrefs.Corner.topTrailing.rawValue
    @State private var hudSettings = false
    @State private var showEvents = false
    @ObservedObject private var social = Social.shared
    @AppStorage(HudPrefs.size) private var hudSize = 1.0
    @AppStorage(EmulatorSession.zoomKey) private var pictureZoom = 0
    /// The assistant open, on which member.
    @State private var assistMon: Int?
    @State private var assistTab = 0
    /// The console turning on: black, a white glow, then the game.
    @State private var power = 0

    private var skin: PadSkin { PadSkin(rawValue: skinName) ?? .capsule }

    init(game: Game) {
        _session = StateObject(wrappedValue: EmulatorSession(game: game))
    }

    var body: some View {
        GeometryReader { geometry in
            let isLandscape = geometry.size.width > geometry.size.height
            let topInset = geometry.safeAreaInsets.top
            let screenHeight = geometry.size.height + topInset + geometry.safeAreaInsets.bottom
            let pictureArea = portraitPictureArea(geometry.size, topInset: topInset, screenHeight: screenHeight)
            Group {
                if isLandscape {
                    landscapeLayout(bandsBeside: picturesLeavesBands(geometry), band: bandWidth(geometry))
                } else if skin == .capsule {
                    capsuleLayout(pictureArea: pictureArea, screenHeight: screenHeight, topInset: topInset)
                } else {
                    portraitLayout(pictureArea: pictureArea, screenHeight: screenHeight, topInset: topInset)
                }
            }
            .onAppear {
                SafetySave.refresh(session.game)
                SaveHistory.start(session.game)
                gamepad.onKeys = { [weak session] keys in session?.setControllerKeys(keys) }
                gamepad.sticksAnalog = session.game.is3DS
                gamepad.onSticks = { [weak session] lx, ly, rx, ry in session?.setControllerSticks(lx, ly, rx, ry) }
                gamepad.onSpeed = { [weak session] in session?.cycleSpeed() }
                session.start(landscape: isLandscape, pictureArea: isLandscape ? nil : pictureArea,
                              screenHeight: isLandscape || skin == .capsule ? nil : screenHeight, topInset: topInset)
            }
            .onChange(of: isLandscape) { session.setLandscape($0) }
            .onChange(of: geometry.size) { _ in updatePictureArea(geometry) }
            .onChange(of: skinName) { _ in updatePictureArea(geometry) }
            .onChange(of: gamepad.controllerName) { _ in updatePictureArea(geometry) }
        }
        .background(Color.black.ignoresSafeArea())
        .overlay(alignment: .topLeading) {
            // The assistant's team in small, top left of the picture (a tap opens it).
            if teamStrip, !padLayout.editing, let data = session.assist, !data.team.isEmpty || data.foe != nil {
                TeamStrip(data: data) { assistTab = 0; assistMon = $0 }
                    .padding(.leading, 8)
                    .padding(.top, 6)
            }
        }
        .overlay {
            // Capsule's HUD: the map and the buttons, in the player's corner (the core's own HUD hidden while it's on).
            if capsuleHud, !padLayout.editing, let data = session.assist {
                let corner = HudPrefs.Corner(rawValue: hudCorner) ?? .topTrailing
                CapsuleHud(data: data, map: session.assistMap, open: { tab in
                    assistTab = tab
                    assistMon = 0
                }, pc: { session.hudAction(1) })
                .padding(.horizontal, 8)
                // under the team at the top left; above the pad's bottom row at the bottom
                .padding(.top, corner == .topLeading && teamStrip ? 64 * hudSize : 6)
                .padding(.bottom, corner.top ? 0 : 150)
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: corner.alignment)
            }
        }
        .sheet(isPresented: $hudSettings) { HudSettingsView() }
        .sheet(isPresented: $showEvents) { EventsView(session: session) }
        .alert(social.incoming.map { "\($0.fromName) veut te rejoindre" } ?? "", isPresented: Binding(
            get: { social.incoming != nil },
            set: { _ in })
        ) {
            Button("Accepter") { social.answer(true) }
            Button("Refuser", role: .cancel) { social.answer(false) }
        } message: {
            Text(social.incoming.map { $0.already ? "Sur \($0.game). Il te rejoint dans ta partie." :
                "Sur \($0.game). Vos deux parties seront associées pour jouer à deux : vous vous verrez sur la carte." } ?? "")
        }
        .onChange(of: capsuleHud) { session.setCapsuleHud($0) }
        .sheet(isPresented: Binding(get: { assistMon != nil }, set: { if !$0 { assistMon = nil } })) {
            AssistantView(data: session.assist, map: session.assistMap, zoneAt: { x, y, done in session.assistZone(x: x, y: y, done: done) },
                          picked: assistMon ?? 0, tab: assistTab)
        }
        .onReceive(session.$assistRequest.compactMap { $0 }) { request in
            // X, a HUD part or the quick menu: the assistant on what was touched.
            session.assistRequest = nil
            assistTab = request.tab
            assistMon = request.slot
        }
        .onChange(of: assistMon) { mon in
            if mon != nil {
                session.refreshAssist() // the latest read and the map, even with the game waiting
            }
            session.setPaused(mon != nil || padLayout.editing || userPaused)
        }
        .overlay(alignment: .top) {
            // PERSONNALISER LES BOUTONS: the game waits while the controls are moved.
            if padLayout.editing {
                PadLayoutEditor(isDS: session.game.isDS)
                    .padding(.top, 24)
            }
        }
        .onChange(of: padLayout.editing) { editing in
            session.setPaused(editing || userPaused)
        }
        .preferredColorScheme(.dark)
        .overlay {
            ZStack {
                Color.black.opacity(power == 0 ? 1 : 0)
                Color.white.opacity(power == 1 ? 0.55 : 0)
            }
            .ignoresSafeArea()
            .allowsHitTesting(false)
        }
        .onAppear {
            withAnimation(.easeOut(duration: 0.14).delay(0.08)) { power = 1 }
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.24) {
                withAnimation(.easeOut(duration: 0.5)) { power = 2 }
            }
        }
        .statusBarHidden(true)
        .persistentSystemOverlays(.hidden)
        .onChange(of: gamepad.controllerName) { name in
            session.setControllerKeys(0)
            session.notice = name.map { "\($0) connectée" } ?? "Manette déconnectée"
        }
        .onDisappear {
            gamepad.onKeys = nil
            gamepad.onSticks = nil
            gamepad.sticksAnalog = false
            gamepad.onSpeed = nil
            session.stop()
            if forcedLandscape {
                Orientation.force(landscape: false)
            }
        }
        .onChange(of: scenePhase) { phase in
            if phase == .active {
                session.setPaused(userPaused)
            } else {
                session.setPaused(true)
            }
        }
    }

    // MARK: - Layouts

    /// Upright, the controls' own zone under the picture (points, without the home indicator's).
    private static func controlZoneHeight(_ height: CGFloat) -> CGFloat {
        min(max(height * 0.42, 300), 380)
    }

    /// The Capsule card's height, for the whole screen's height (points).
    private static func cardHeight(_ screenHeight: CGFloat) -> CGFloat {
        min(max(screenHeight * 0.51, 400), 440)
    }

    /// A game controller connected: no buttons on the screen, their room the picture's (the card's top row only, the
    /// plain skin's toolbar).
    private var padHidden: Bool { gamepad.controllerName != nil }
    private func cardHeightNow(_ screenHeight: CGFloat) -> CGFloat { padHidden ? 92 : Self.cardHeight(screenHeight) }
    private func controlZoneNow(_ height: CGFloat) -> CGFloat { padHidden ? 64 : Self.controlZoneHeight(height) }

    /// Black between the picture and the card, and around the card.
    private static let cardGap: CGFloat = 5

    /// Upright, the picture's room: the width of the screen, from its top edge (under the
    /// Dynamic Island too) down to the controls (the plain skin) or the card (Capsule's).
    private func portraitPictureArea(_ size: CGSize, topInset: CGFloat, screenHeight: CGFloat) -> CGSize {
        if skin == .capsule {
            let height = screenHeight - cardHeightNow(screenHeight) - 2 * Self.cardGap
            return CGSize(width: size.width, height: max(height, 100))
        }
        return CGSize(width: size.width, height: max(size.height + topInset - controlZoneNow(size.height), 100))
    }

    private func updatePictureArea(_ geometry: GeometryProxy) {
        let size = geometry.size
        guard size.width <= size.height else { return }
        let insets = geometry.safeAreaInsets
        let full = size.height + insets.top + insets.bottom
        session.setPictureArea(portraitPictureArea(size, topInset: insets.top, screenHeight: full),
                               screenHeight: skin == .capsule ? nil : full,
                               topInset: insets.top)
    }

    /// Upright with the Capsule skin: the picture in the black on top, the card below it.
    private func capsuleLayout(pictureArea: CGSize, screenHeight: CGFloat, topInset: CGFloat) -> some View {
        // A 3DS game: its top screen below the Dynamic Island (its picture is tall: it would start under it)
        let clear = session.game.is3DS ? topInset : 0
        return VStack(spacing: Self.cardGap) {
            Group {
                if session.loadFailed {
                    loadFailure
                } else if session.game.is3DS {
                    threeDSScreen(width: pictureArea.width, height: max(pictureArea.height - clear, 100))
                } else {
                    screen
                }
            }
            .frame(width: pictureArea.width, height: max(pictureArea.height - clear, 100))
            .padding(.top, clear)
            .clipped()
            CapsuleCard(session: session,
                        showsControls: !session.loadFailed && gamepad.controllerName == nil,
                        tools: wheelTools,
                        onQuit: { dismiss() },
                        menu: { moreMenu })
                .frame(height: cardHeightNow(screenHeight))
                .overlay { dockOverlay(handleOffset: -(Self.cardGap + 8)) }
                .padding(.horizontal, Self.cardGap)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
        .ignoresSafeArea()
    }

    /// The side wheel's tools. On a DS game, PokeDaisy's own buttons first: its DS core opens
    /// the companion on L2, the quick menu on SELECT + L2, steps the screen layouts on R2 and
    /// floats the touch screen in on SELECT + R2.
    private var wheelTools: [WheelTool] {
        var tools: [WheelTool] = []
        if session.game.isDS {
            tools += [
                WheelTool(id: "Assistant", short: "ASSIST.", icon: "sparkles") { assistTab = 0; assistMon = 0 },
                WheelTool(id: "Menu rapide", short: "MENU", icon: "square.grid.2x2") { session.pulse(PadKey.select | PadKey.l2) },
                WheelTool(id: "Disposition des écrans", short: "ÉCRANS", icon: "rectangle.split.1x2") { session.pulse(PadKey.r2) },
                WheelTool(id: "Écran tactile", short: "TACT.", icon: "hand.point.up.left") { session.pulse(PadKey.select | PadKey.r2) },
            ]
        }
        tools += [
            WheelTool(id: session.isPaused ? "Reprendre" : "Pause", short: session.isPaused ? "REPR." : "PAUSE", icon: session.isPaused ? "play.fill" : "pause.fill") {
                userPaused.toggle()
                session.setPaused(userPaused)
            },
            WheelTool(id: "Plein écran", short: "PLEIN", icon: "arrow.up.left.and.arrow.down.right") {
                forcedLandscape.toggle()
                Orientation.force(landscape: forcedLandscape)
            },
        ]
        return tools
    }

    /// Upright: the picture from the top, its HUD and the player in the part clear of the
    /// controls (PokeDaisy is told that part); a DS game's EXPAND runs on under the controls to
    /// the screen's bottom edge. The controls lie over it on a shade that darkens downwards.
    private func portraitLayout(pictureArea: CGSize, screenHeight: CGFloat, topInset: CGFloat) -> some View {
        // The controls set the layout (the clear part, then their zone, within the screen); the
        // picture lies behind as a background, so its height (the whole screen) can't push them out.
        VStack(spacing: 0) {
            Color.clear
                .frame(height: pictureArea.height)
                .overlay(alignment: .trailing) {
                    // The tools' wheel on the edge, solid black, half way down the picture: clear
                    // of PokeDaisy's minimap (top right) and its buttons (bottom right). Not on a DS
                    // game: its top screen fills the picture's width there, and the wheel hid its right
                    // edge (a battle's HP box, the dex's types); its tools are in the toolbar and ⋯.
                    // Not on a GBA game either now: it lay over the map's right edge (and a battle's grass), and its
                    // two tools (pause, full screen) are the toolbar's too.
                    if false && !session.loadFailed && !session.game.isDS {
                        CapsuleWheel(tint: session.pictureTint, tools: wheelTools)
                            .offset(y: 20)
                            .touchShield("wheel-upright")
                    }
                }
            ZStack(alignment: .top) {
                if !session.loadFailed && gamepad.controllerName == nil {
                    portraitPad
                }
                toolbar(compact: true)
                    .touchShield("toolbar-upright")
                    .padding(.top, 10)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .overlay { dockOverlay(handleOffset: -14).padding(.horizontal, Self.cardGap) }
            .background(alignment: .top) {
                // A shade that comes in gradually from above the controls, darkest at the bottom.
                LinearGradient(stops: [.init(color: .black.opacity(0), location: 0),
                                       .init(color: .black.opacity(0.35), location: 0.3),
                                       .init(color: .black.opacity(0.6), location: 1)],
                               startPoint: .top, endPoint: .bottom)
                    .padding(.top, -60)
                    .ignoresSafeArea(edges: .bottom)
                    // Only a shade: its top 60 points lie over the picture's bottom, where PokeDaisy's HUD has its
                    // buttons (WILD, PC, the bag...), and a hit-testable gradient took their taps.
                    .allowsHitTesting(false)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
        .ignoresSafeArea(edges: .top)
        .background(alignment: .top) {
            Group {
                if session.loadFailed {
                    loadFailure
                        .frame(width: pictureArea.width, height: pictureArea.height)
                        .frame(width: pictureArea.width, height: screenHeight, alignment: .top)
                } else if let tall = session.tallCanvas {
                    // A GBA / Game Boy canvas taller than the screen: its bottom part, to the bottom edge.
                    let points = tall.height / UIScreen.main.scale
                    screen
                        .frame(width: pictureArea.width, height: points)
                        .frame(width: pictureArea.width, height: screenHeight, alignment: .bottom)
                } else if session.game.is3DS {
                    // A 3DS game: both screens between the Dynamic Island and the controls (one: the battle panel under it)
                    threeDSScreen(width: pictureArea.width, height: max(pictureArea.height - topInset - 4, 100))
                        .padding(.top, topInset + 4)
                        .frame(width: pictureArea.width, height: screenHeight, alignment: .top)
                } else {
                    screen
                        .frame(width: pictureArea.width,
                               height: session.game.isDS ? screenHeight : pictureArea.height,
                               alignment: .top)
                        .frame(width: pictureArea.width, height: screenHeight, alignment: .top)
                }
            }
            .clipped()
            .ignoresSafeArea()
        }
    }

    /// Sideways, whether the picture (full height) leaves black bands wide enough for the controls.
    /// Sideways, the width of the black band each side of the picture (whole screen, points).
    private func bandWidth(_ geometry: GeometryProxy) -> CGFloat {
        let insets = geometry.safeAreaInsets
        let fullWidth = geometry.size.width + insets.leading + insets.trailing
        let fullHeight = geometry.size.height + insets.top + insets.bottom
        return max((fullWidth - fullHeight * session.screenAspect) / 2, 0)
    }

    private func picturesLeavesBands(_ geometry: GeometryProxy) -> Bool {
        let insets = geometry.safeAreaInsets
        let fullWidth = geometry.size.width + insets.leading + insets.trailing
        let fullHeight = geometry.size.height + insets.top + insets.bottom
        return (fullWidth - fullHeight * session.screenAspect) / 2 >= 120
    }

    /// Sideways: the picture as large as the screen allows, the controls over it (or beside it,
    /// in the bands a narrower picture leaves, such as a DS game's).
    private func landscapeLayout(bandsBeside: Bool, band: CGFloat) -> some View {
        let cards = skin == .capsule && bandsBeside && !session.loadFailed
        return ZStack {
            if cards {
                // Capsule sideways: a tinted card in each band, the controls on them.
                HStack(spacing: 0) {
                    bandCard(width: band - 2 * Self.cardGap)
                    Spacer(minLength: 0)
                    bandCard(width: band - 2 * Self.cardGap)
                }
                .padding(Self.cardGap)
                .ignoresSafeArea()
            }
            if session.loadFailed {
                loadFailure
            } else {
                screen
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .ignoresSafeArea()
                if gamepad.controllerName == nil {
                    PadRepresentable(isDS: session.game.isDS, is3DS: session.game.is3DS, pictureAspect: session.screenAspect,
                                     showsShortcuts: false, lightBackdrop: cards, onKeys: { [weak session] keys in
                        session?.setKeys(keys)
                    }, onStick: { [weak session] x, y in session?.setTouchStick(x, y) })
                    .ignoresSafeArea(edges: bandsBeside ? .all : .vertical)
                }
                if battlePanelShown {
                    // sideways, one screen: the battle panel over the picture's lower part, as wide as it
                    GeometryReader { g in
                        let width = min(g.size.width, g.size.height * 400 / 240)
                        BattlePanelView(session: session)
                            .frame(width: width, height: g.size.height * 0.46)
                            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .bottom)
                    }
                    .ignoresSafeArea()
                }
            }
            // The wheel comes down from the top edge, the tools in glass to its left: clear of R and of PokeDaisy's
            // minimap (top right), each in its own frame (an overlay pushed out of the wheel's frame only took a
            // tap now and then, and "…" none).
            VStack {
                if !session.loadFailed {
                    ZStack(alignment: .top) {
                        CapsuleWheel(tint: session.pictureTint, tools: wheelTools, horizontal: true)
                            .touchShield("wheel-sideways")
                        HStack(alignment: .top, spacing: 0) {
                            HStack(spacing: 0) {
                                Spacer(minLength: 0)
                                toolbar(compact: true)
                                    .padding(.horizontal, 14)
                                    .glassCapsule()
                                    .fixedSize()
                                    .touchShield("toolbar-sideways")
                                    .padding(.top, 8)
                                    .padding(.trailing, 164 / 2 + 10)
                            }
                            .frame(maxWidth: .infinity)
                            Color.clear.frame(maxWidth: .infinity, maxHeight: 0)
                        }
                    }
                } else {
                    toolbar(compact: false)
                        .glassCapsule()
                        .fixedSize()
                }
                Spacer()
            }
            .ignoresSafeArea(edges: .top)
        }
        .overlay {
            // Sideways: the panel in the middle, over the picture's lower part; its button at the bottom edge.
            GeometryReader { g in
                let height = g.size.height * 0.92
                let width = min(g.size.width * 0.62, height * 1.1)
                ZStack(alignment: .bottom) {
                    if session.dockOpen {
                        DockPanel(session: session, size: CGSize(width: width, height: height))
                            .frame(width: width, height: height)
                            .transition(.move(edge: .bottom).combined(with: .opacity))
                    } else if session.dockAvailable && !session.loadFailed {
                        DockHandleButton(session: session)
                            .padding(.bottom, 4)
                    }
                }
                .frame(width: g.size.width, height: g.size.height, alignment: .bottom)
            }
        }
    }

    /// Upright: PokeDaisy's menus in a panel over the controls (their room), or the button that opens it above them.
    private func dockOverlay(handleOffset: CGFloat) -> some View {
        GeometryReader { g in
            ZStack(alignment: .top) {
                if session.dockOpen {
                    DockPanel(session: session, size: g.size)
                        .transition(.move(edge: .bottom).combined(with: .opacity))
                } else if session.dockAvailable && !session.loadFailed {
                    DockHandleButton(session: session)
                        .offset(y: handleOffset)
                }
            }
            .frame(width: g.size.width, height: g.size.height, alignment: .top)
        }
    }

    private func bandCard(width: CGFloat) -> some View {
        TintedBackground(tint: session.pictureTint)
            .frame(width: max(width, 0))
            .clipShape(RoundedRectangle(cornerRadius: 40, style: .continuous))
    }


    /// A 3DS game on one screen in a battle: the battle panel (BattlePanelView) under the top screen, the room of the
    /// picture's area below it.
    private var battlePanelShown: Bool {
        guard session.game.is3DS, session.oneScreenOn else { return false }
        let m = session.battleMenu
        return m & 16 == 0 && (m & 32 != 0 || m & 15 >= 1)
    }

    @ViewBuilder
    private func threeDSScreen(width: CGFloat, height: CGFloat) -> some View {
        if battlePanelShown {
            let top = min(width * 240 / 400, height * 0.55)
            VStack(spacing: 6) {
                screen.frame(width: width, height: top)
                BattlePanelView(session: session)
                    .padding(.horizontal, 6)
                    .frame(width: width, height: max(height - top - 6, 120), alignment: .top)
            }
            .frame(width: width, height: height, alignment: .top)
        } else {
            screen.frame(width: width, height: height, alignment: .top)
        }
    }

    private var screen: some View {
        ScreenRepresentable(session: session)
            .aspectRatio(session.screenAspect, contentMode: .fit)
            .overlay(alignment: .bottom) { noticeBanner }
    }

    /// Upright, the DS shortcuts are on the wheel.
    private var portraitPad: some View {
        PadRepresentable(isDS: session.game.isDS, is3DS: session.game.is3DS, pictureAspect: session.screenAspect,
                         showsShortcuts: false, onKeys: { [weak session] keys in
            session?.setKeys(keys)
        }, onStick: { [weak session] x, y in session?.setTouchStick(x, y) })
    }

    // MARK: - Pieces

    /// Quit, plein écran, pause, speed and the menu. Compact upright: between L and R.
    private func toolbar(compact: Bool) -> some View {
        HStack(spacing: compact ? 14 : 18) {
            Button {
                dismiss()
            } label: {
                Label("Quitter", systemImage: "xmark")
                    .labelStyle(.iconOnly)
            }

            if !compact {
                Spacer()
            }

            Button {
                forcedLandscape.toggle()
                Orientation.force(landscape: forcedLandscape)
            } label: {
                Label(forcedLandscape ? "Quitter le plein écran" : "Plein écran",
                      systemImage: forcedLandscape ? "arrow.down.right.and.arrow.up.left" : "arrow.up.left.and.arrow.down.right")
                    .labelStyle(.iconOnly)
            }

            Button {
                userPaused.toggle()
                session.setPaused(userPaused)
            } label: {
                Label(session.isPaused ? "Reprendre" : "Pause", systemImage: session.isPaused ? "play.fill" : "pause.fill")
                    .labelStyle(.iconOnly)
            }

            if session.game.is3DS && session.oneScreenOn {
                // A 3DS game on one screen: the other one
                Button {
                    session.pulse(PadKey.l3)
                } label: {
                    Label("Changer d'écran", systemImage: "rectangle.2.swap")
                        .labelStyle(.iconOnly)
                }
            }

            if compact && session.game.isDS {
                // Upright on a DS game the wheel is off the picture: the assistant here.
                Button {
                    assistTab = 0
                    assistMon = 0
                } label: {
                    Label("Assistant", systemImage: "sparkles")
                        .labelStyle(.iconOnly)
                }
            }

            Button {
                session.cycleSpeed()
            } label: {
                Text("\(session.speed)×")
                    .font(.system(.body, design: .rounded).weight(.semibold))
                    .monospacedDigit()
                    .frame(minWidth: 30)
            }
            .accessibilityLabel("Vitesse \(session.speed) fois")


            Menu {
                moreMenu
            } label: {
                Label("Plus", systemImage: "ellipsis.circle")
                    .labelStyle(.iconOnly)
            }
        }
        .font(compact ? .body : .title3)
        .tint(.white)
        .padding(.horizontal, compact ? 0 : 18)
        .padding(.vertical, compact ? 6 : 8)
        .fixedSize()
    }

    /// The menu behind "…": the controller's look, restarting. No save states: one save per
    /// game, the game's own (the player's rule: the adventure as it is).
    @ViewBuilder
    private var moreMenu: some View {
        if let info = session.companionInfo {
            Section("Jeu") {
                Text(info)
            }
        }
        Group {
            Section {
                Button {
                    assistTab = 0
                    assistMon = 0
                } label: {
                    Label("Assistant", systemImage: "list.bullet.rectangle.portrait")
                }
                if session.game.isDS {
                    Button {
                        session.pulse(PadKey.select | PadKey.l2)
                    } label: {
                        Label("Menu rapide", systemImage: "square.grid.2x2")
                    }
                    Button {
                        session.pulse(PadKey.r2)
                    } label: {
                        Label("Disposition des écrans", systemImage: "rectangle.split.1x2")
                    }
                    Button {
                        session.pulse(PadKey.select | PadKey.r2)
                    } label: {
                        Label("Écran tactile", systemImage: "hand.point.up.left")
                    }
                }
                if session.game.is3DS {
                    Toggle(isOn: $threeDSOneScreen) {
                        Label("Un seul écran (en paysage)", systemImage: "rectangle")
                    }
                    .onChange(of: threeDSOneScreen) { one in session.setSingleScreen(one) }
                }
                Toggle(isOn: $teamStrip) {
                    Label("Équipe en petit à l'écran", systemImage: "person.3")
                }
                Button {
                    hudSettings = true
                } label: {
                    Label("Personnaliser le HUD", systemImage: "slider.horizontal.3")
                }
                Button {
                    showEvents = true
                } label: {
                    Label("Événements", systemImage: "ticket")
                }
            }
        }
        Section {
            Button("Redémarrer le jeu", role: .destructive) {
                session.reset()
            }
        }
        // The long settings live in two submenus, so the menu fits on a phone screen without scrolling.
        Section {
            Menu {
                graphicsMenu
            } label: {
                Label("Graphismes et effets", systemImage: "sparkles.tv")
            }
            Menu {
                padMenu
            } label: {
                Label("Manette", systemImage: "gamecontroller")
            }
        }
    }

    @ViewBuilder
    private var graphicsMenu: some View {
        Section {
            // Presets: everything about the look and the effects at once (one setting changed by hand: Personnalisé).
            Picker(selection: Binding(get: { currentPreset }, set: { applyPreset($0) })) {
                ForEach(GraphicsPreset.allCases) { preset in
                    Text(preset.title).tag(preset)
                }
                if currentPreset == .custom {
                    Text("Personnalisé").tag(GraphicsPreset.custom)
                }
            } label: {
                Label("Préréglage graphique", systemImage: "dial.medium")
            }
            .pickerStyle(.menu)
            if !session.game.isDS {
                Picker(selection: Binding(get: { pictureZoom }, set: { pictureZoom = $0; session.setZoom($0) })) {
                    ForEach(EmulatorSession.zooms, id: \.0) { Text($0.1).tag($0.0) }
                } label: {
                    Label("Zoom de l'image", systemImage: "plus.magnifyingglass")
                }
                .pickerStyle(.menu)
            }
            // The picture's look (Metal shaders).
            Picker(selection: Binding(get: { ScreenLook.current.rawValue }, set: { screenLook = $0 })) {
                ForEach(ScreenLook.choices) { look in
                    Text(look.title).tag(look.rawValue)
                }
            } label: {
                Label("Rendu de l'image", systemImage: "sparkles.tv")
            }
            .pickerStyle(.menu)
            do {
                // Black / White's animated battle pictures, from the player's own cart in the library (a GBA game's
                // battles, and a Gen 4 DS game's).
                Toggle(isOn: Binding(get: { battleSprites }, set: { on in
                    battleSprites = on
                    session.setBattleSprites(on)
                })) {
                    Label(BattleSprites.cartURL() == nil ? "Sprites animés (ajoute Noir/Blanc)" : "Sprites animés en combat",
                          systemImage: "figure.run")
                }
                .disabled(BattleSprites.cartURL() == nil)
            }
            // DIFFICULTÉ: the trainers' teams stronger (the GBA retail carts).
            if !session.game.isDS {
                Picker(selection: Binding(get: { min(max(difficulty, 0), 2) }, set: { level in
                    difficulty = level
                    session.setDifficulty(level)
                })) {
                    ForEach(0..<3, id: \.self) { level in
                        Text(Difficulty.titles[level]).tag(level)
                    }
                } label: {
                    Label("Difficulté des dresseurs", systemImage: "flame")
                }
                .pickerStyle(.menu)
            }
            // Fast-forward with the music (and on GBA the sounds) at their normal speed.
            Toggle(isOn: Binding(get: { ffSound }, set: { on in
                ffSound = on
                session.setFFSound(on)
            })) {
                Label("Son en accéléré", systemImage: "speaker.wave.2")
            }
            // Fast-forward with the animated battle pictures at their normal speed.
            Toggle(isOn: Binding(get: { ffSprites }, set: { on in
                ffSprites = on
                session.setFFSprites(on)
            })) {
                Label("Sprites en accéléré", systemImage: "figure.walk")
            }
            // AMBIANCE: everything about the world's look and life in one place.
            Menu {
                ambienceMenu
            } label: {
                Label("Ambiance", systemImage: "cloud.sun.rain")
            }
        }
    }

    @ViewBuilder
    private var padMenu: some View {
        Section {
            // One line that opens the choice, so the menu stays short.
            Picker(selection: $skinName) {
                ForEach(PadSkin.allCases) { skin in
                    Text(skin.title).tag(skin.rawValue)
                }
            } label: {
                Label("Apparence de la manette", systemImage: "gamecontroller")
            }
            .pickerStyle(.menu)
            // Move and size the on-screen buttons (each skin, each way of holding the phone, its own).
            Button {
                padLayout.editing = true
            } label: {
                Label("Personnaliser les boutons", systemImage: "slider.horizontal.3")
            }
        }
    }

    /// The preset the settings now match (Personnalisé when none).
    private var currentPreset: GraphicsPreset {
        GraphicsPreset.allCases.first { preset in
            let v = preset.values
            return v.look == ScreenLook.current.rawValue && v.sprites == battleSprites && v.effects == weatherEffects && v.dsWeather == dsWeather
                && v.dynamic == (dynamicWeather && dsWeather) && v.nature == nature && v.seasons == seasons && v.follower == follower
        } ?? .custom
    }

    private func applyPreset(_ preset: GraphicsPreset) {
        guard preset != .custom else { return }
        let v = preset.values
        screenLook = v.look
        weatherEffects = v.effects
        battleSprites = v.sprites
        dsWeather = v.dsWeather
        dynamicWeather = v.dynamic
        nature = v.nature
        seasons = v.seasons
        follower = v.follower
        session.setBattleSprites(v.sprites)
        session.setAmbience(dsWeather: v.dsWeather, seasons: Seasons(rawValue: v.seasons) ?? .off, dynamicWeather: v.dynamic)
        session.setNature(v.nature)
        session.setFollower(v.follower)
    }

    /// AMBIANCE's page: the weather and lights over the picture, HeartGold's weather (the game's own, or coming and going
    /// by itself), Black / White's seasons and the following creature.
    @ViewBuilder
    private var ambienceMenu: some View {
        let noCart = DSWeather.cartURL() == nil
        Toggle(isOn: $weatherEffects) {
            Label("Météo et lumières", systemImage: "sun.haze")
        }
        if session.game.isDS {
            // HeartGold / SoulSilver / Platinum: on the game's fine days outdoors, rain, storms or (in a winter) snow.
            Toggle(isOn: Binding(get: { dynamicWeather && dsWeather }, set: { on in
                dynamicWeather = on
                if on { dsWeather = true }
                session.setAmbience(dsWeather: dsWeather, seasons: Seasons(rawValue: seasons) ?? .off, dynamicWeather: on)
            })) {
                Label("Météo dynamique", systemImage: "cloud.bolt.rain")
            }
            // NATURE VIVANTE as on the GBA games: fireflies, stars, mist, sunrise and sunset, steps, birds, crickets, wind, the rain.
            Toggle(isOn: Binding(get: { nature }, set: { on in
                nature = on
                session.setNature(on)
            })) {
                Label("Nature vivante", systemImage: "sparkles")
            }
        } else {
            // HeartGold / SoulSilver's rain, snow and sand in place of the game's own; off, none of their weather at all.
            Toggle(isOn: Binding(get: { dsWeather }, set: { on in
                dsWeather = on
                session.setAmbience(dsWeather: on, seasons: Seasons(rawValue: seasons) ?? .off)
            })) {
                Label(noCart ? "Météo DS (ajoute HeartGold/SoulSilver)" : "Météo DS", systemImage: "cloud.snow")
            }
            .disabled(noCart)
            // Under MÉTÉO DS: on the game's fine days, rain, storms or (in a winter) snow come and go, each area its own sky.
            Toggle(isOn: Binding(get: { dynamicWeather && dsWeather }, set: { on in
                dynamicWeather = on
                session.setAmbience(dsWeather: dsWeather, seasons: Seasons(rawValue: seasons) ?? .off, dynamicWeather: on)
            })) {
                Label("Météo dynamique", systemImage: "cloud.bolt.rain")
            }
            .disabled(noCart || !dsWeather)
            // Fireflies, shooting stars, an autumn morning's mist, the rain and thunder heard.
            Toggle(isOn: Binding(get: { nature }, set: { on in
                nature = on
                session.setNature(on)
            })) {
                Label("Nature vivante", systemImage: "sparkles")
            }
            // Black / White's seasons: the map's colours and, on fine days, petals, leaves or snow.
            Picker(selection: Binding(get: { seasons }, set: { value in
                seasons = value
                session.setAmbience(dsWeather: dsWeather, seasons: Seasons(rawValue: value) ?? .off)
            })) {
                ForEach(Seasons.allCases) { season in
                    Text(season.title).tag(season.rawValue)
                }
            } label: {
                Label("Saisons", systemImage: "leaf")
            }
            .pickerStyle(.menu)
            // HeartGold / SoulSilver's following creature: the party's lead walks behind the player.
            Toggle(isOn: Binding(get: { follower }, set: { on in
                follower = on
                session.setFollower(on)
            })) {
                Label(noCart ? "Monstre qui suit (ajoute la cartouche DS)" : "Monstre qui suit", systemImage: "pawprint")
            }
            .disabled(noCart)
        }
    }

    @ViewBuilder
    private var noticeBanner: some View {
        if let notice = session.notice {
            Text(notice)
                .font(.footnote.weight(.medium))
                .padding(.horizontal, 12)
                .padding(.vertical, 6)
                .background(.black.opacity(0.7), in: RoundedRectangle(cornerRadius: 12))
                .foregroundStyle(.white)
                .padding(.bottom, 8)
                .multilineTextAlignment(.center)
                .padding(.horizontal, 12)
                .task(id: notice) {
                    // Long messages (PokeDaisy's verdict on the ROM) stay long enough to be read.
                    let seconds: UInt64 = notice.count > 60 ? 8 : 2
                    try? await Task.sleep(nanoseconds: seconds * 1_000_000_000)
                    if session.notice == notice {
                        session.notice = nil
                    }
                }
        }
    }

    private var loadFailure: some View {
        VStack(spacing: 12) {
            Image(systemName: "exclamationmark.triangle")
                .font(.largeTitle)
            Text("Ce fichier n'a pas pu être lancé")
                .font(.headline)
            Text("Vérifie qu'il s'agit bien d'une ROM GBA (.gba), Game Boy (.gb), Game Boy Color (.gbc) ou DS (.nds), non compressée.")
                .font(.subheadline)
                .multilineTextAlignment(.center)
                .foregroundStyle(.secondary)
            if !session.loadError.isEmpty {
                Text(session.loadError)
                    .font(.caption.monospaced())
                    .multilineTextAlignment(.center)
                    .foregroundStyle(.secondary)
                    .textSelection(.enabled)
                    .padding(.top, 8)
            }
        }
        .foregroundStyle(.white)
        .padding(32)
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }
}
