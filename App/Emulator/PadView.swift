import SwiftUI
import UIKit

/// The on-screen controller. Plain UIKit touch handling: every touch that is down
/// contributes its keys, so holding a direction while pressing A or B just works.
final class PadView: UIView {
    var onKeys: ((UInt32) -> Void)?
    /// A 3DS game: the round pad is its circle pad, where the thumb is (-1...1, y down), instead of directions.
    var onStick: ((CGFloat, CGFloat) -> Void)?
    private var stick = CGPoint.zero

    /// A 3DS game: the circle pad (a knob that follows the thumb) and ZL / ZR (shown on a 3DS game only).
    var is3DS = false {
        didSet {
            guard is3DS != oldValue else { return }
            for key in [PadKey.l2, PadKey.r2] {
                if let label = button(key) {
                    label.isHidden = !is3DS
                    glass(for: label)?.isHidden = !is3DS
                }
            }
            for chevron in chevrons { chevron.isHidden = is3DS }
            if !is3DS, stick != .zero { stick = .zero; onStick?(0, 0) }
            setNeedsLayout()
        }
    }

    /// L and R can be hidden; PokeDaisy's companion uses them on every console, so they show by default.
    var showsShoulders = true {
        didSet {
            guard showsShoulders != oldValue else { return }
            for key in [PadKey.l, PadKey.r] {
                if let label = button(key) {
                    label.isHidden = !showsShoulders
                    glass(for: label)?.isHidden = !showsShoulders
                }
            }
            setNeedsLayout()
        }
    }

    private struct PadButton {
        let key: UInt32
        let view: UILabel
        /// The small shortcut pills (DS only).
        var isShortcut = false
    }

    /// On a DS game, the face buttons are the game's own and PokeDaisy's tools move
    /// to a row of shortcuts: its DS core opens the companion on L2, the quick
    /// menu on SELECT + L2, steps the screen layouts on R2 and floats the touch
    /// screen in on SELECT + R2.
    var isDS = false {
        didSet {
            guard isDS != oldValue else { return }
            for item in buttons where item.isShortcut {
                item.view.isHidden = !(isDS && showsShortcuts)
                glass(for: item.view)?.isHidden = item.view.isHidden
            }
            setNeedsLayout()
        }
    }

    /// Width / height of the game picture. Sideways, when it leaves black bands on both
    /// sides (a DS game: 4:3 on a long phone), the controls move into them, off the game.
    var pictureAspect: CGFloat = 1.5 {
        didSet {
            if abs(pictureAspect - oldValue) > 0.001 {
                setNeedsLayout()
            }
        }
    }

    private static let shortcuts: [(String, UInt32)] = [
        ("ASSISTANT", PadKey.l2), // the DS core asks the app for its assistant (PokeDaisy's companion is off)
        ("MENU", PadKey.select | PadKey.l2),
        ("ÉCRANS", PadKey.r2),
        ("TACTILE", PadKey.select | PadKey.r2),
    ]

    /// Upright with the side wheel, the DS shortcuts are on the wheel and leave the pad.
    var showsShortcuts = true {
        didSet {
            guard showsShortcuts != oldValue else { return }
            for item in buttons where item.isShortcut {
                item.view.isHidden = !(isDS && showsShortcuts)
                glass(for: item.view)?.isHidden = item.view.isHidden
            }
            setNeedsLayout()
        }
    }

    /// Over a light card (Capsule sideways): dark letters, which read on its light glass.
    var lightBackdrop = false {
        didSet {
            guard lightBackdrop != oldValue else { return }
            applyInk()
        }
    }

    private var ink: UIColor {
        lightBackdrop ? UIColor(red: 0.094, green: 0.141, blue: 0.114, alpha: 1) : UIColor(white: 1, alpha: 0.95)
    }

    private func applyInk() {
        for item in buttons {
            item.view.textColor = ink
            item.view.layer.shadowOpacity = lightBackdrop ? 0 : 0.35
        }
        dpadThumb.backgroundColor = lightBackdrop ? ink : UIColor(white: 1, alpha: 0.9)
        dpadThumb.layer.shadowColor = (lightBackdrop ? UIColor.white : UIColor.white).cgColor
        setNeedsLayout()
    }

    private var buttons: [PadButton] = []
    private let dpad = UIView()
    /// Liquid Glass behind each button (iOS 26; a dark blur before), kept beside its label.
    private var glassViews: [ObjectIdentifier: UIVisualEffectView] = [:]
    private let dpadGlass = PadView.makeGlass()
    private let dpadThumb = UIView()
    private var chevrons: [UIImageView] = []
    private var activeTouches = Set<UITouch>()
    private var layoutObserver: NSObjectProtocol?
    private var editTouch: UITouch?
    private var currentKeys: UInt32 = 0
    private let feedback = UIImpactFeedbackGenerator(style: .light)

    /// A pane of Liquid Glass (iOS 26), else a dark blur with a light rim; a white sheen
    /// inside it (tag 7) lights up while pressed.
    static func makeGlass() -> UIVisualEffectView {
        let view: UIVisualEffectView
        if #available(iOS 26.0, *) {
            view = UIVisualEffectView(effect: UIGlassEffect())
        } else {
            view = UIVisualEffectView(effect: UIBlurEffect(style: .systemUltraThinMaterialDark))
            view.layer.borderWidth = 1
            view.layer.borderColor = UIColor(white: 1, alpha: 0.35).cgColor
        }
        view.isUserInteractionEnabled = false
        view.clipsToBounds = true
        let sheen = UIView()
        sheen.backgroundColor = .white
        sheen.alpha = 0
        sheen.tag = 7
        sheen.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.contentView.addSubview(sheen)
        return view
    }

    private func glass(for label: UILabel) -> UIVisualEffectView? {
        glassViews[ObjectIdentifier(label)]
    }

    private func addGlass(under label: UILabel) {
        let pane = Self.makeGlass()
        pane.isHidden = label.isHidden
        insertSubview(pane, belowSubview: label)
        glassViews[ObjectIdentifier(label)] = pane
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        setUp()
    }

    required init?(coder: NSCoder) {
        super.init(coder: coder)
        setUp()
    }

    private func setUp() {
        // PERSONNALISER LES BOUTONS: a group moved or sized, the editor opened or closed.
        layoutObserver = NotificationCenter.default.addObserver(forName: PadLayout.changed, object: nil, queue: .main) { [weak self] _ in
            guard let self = self else { return }
            if PadLayout.shared.editing { self.releaseAll() }
            self.setNeedsLayout()
        }
        isMultipleTouchEnabled = true
        backgroundColor = .clear

        // The D-pad: a round pane of glass, a chevron each way and a lit dot that leans
        // towards the direction held.
        dpad.isUserInteractionEnabled = false
        dpad.addSubview(dpadGlass)
        for name in ["chevron.up", "chevron.right", "chevron.down", "chevron.left"] {
            let chevron = UIImageView(image: UIImage(systemName: name,
                                                     withConfiguration: UIImage.SymbolConfiguration(pointSize: 15, weight: .bold)))
            chevron.tintColor = UIColor(white: 1, alpha: 0.75)
            chevron.contentMode = .center
            dpad.addSubview(chevron)
            chevrons.append(chevron)
        }
        dpadThumb.backgroundColor = UIColor(white: 1, alpha: 0.9)
        dpadThumb.isUserInteractionEnabled = false
        dpadThumb.layer.shadowColor = UIColor.white.cgColor
        dpadThumb.layer.shadowOpacity = 0.7
        dpadThumb.layer.shadowRadius = 8
        dpadThumb.layer.shadowOffset = .zero
        dpad.addSubview(dpadThumb)
        addSubview(dpad)

        // X opens the assistant (the core asks the app for it), Y PokeDaisy's quick menu.
        let specs: [(String, UInt32)] = [
            ("A", PadKey.a), ("B", PadKey.b), ("X", PadKey.x), ("Y", PadKey.y), ("L", PadKey.l), ("R", PadKey.r),
            ("START", PadKey.start), ("SELECT", PadKey.select), ("ZL", PadKey.l2), ("ZR", PadKey.r2),
        ]
        for (title, key) in specs {
            let label = UILabel()
            label.text = title
            label.textAlignment = .center
            label.textColor = UIColor(white: 1.0, alpha: 0.92)
            label.font = .systemFont(ofSize: title.count > 1 ? 11 : 22, weight: title.count > 1 ? .semibold : .bold)
            label.backgroundColor = .clear
            label.layer.shadowColor = UIColor.black.cgColor
            label.layer.shadowOpacity = 0.35
            label.layer.shadowRadius = 2
            label.layer.shadowOffset = CGSize(width: 0, height: 1)
            label.isUserInteractionEnabled = false
            label.isAccessibilityElement = true
            label.accessibilityTraits = .button
            addSubview(label)
            addGlass(under: label)
            buttons.append(PadButton(key: key, view: label))
            if key == PadKey.l2 || key == PadKey.r2 { // ZL / ZR: a 3DS game's only
                label.isHidden = true
                glass(for: label)?.isHidden = true
            }
        }
        for (title, key) in Self.shortcuts {
            let label = UILabel()
            label.text = title
            label.textAlignment = .center
            label.textColor = UIColor(white: 1.0, alpha: 0.92)
            label.font = .systemFont(ofSize: 10, weight: .semibold)
            label.adjustsFontSizeToFitWidth = true
            label.minimumScaleFactor = 0.7
            label.backgroundColor = .clear
            label.isUserInteractionEnabled = false
            label.isAccessibilityElement = true
            label.accessibilityTraits = .button
            label.isHidden = true
            addSubview(label)
            addGlass(under: label)
            buttons.append(PadButton(key: key, view: label, isShortcut: true))
        }
    }

    private func shortcut(_ title: String) -> UILabel? {
        buttons.first { $0.isShortcut && $0.view.text == title }?.view
    }

    private func button(_ key: UInt32) -> UILabel? {
        buttons.first { $0.key == key }?.view
    }

    override func layoutSubviews() {
        super.layoutSubviews()
        let width = bounds.width
        let height = bounds.height
        guard width > 0, height > 0 else { return }
        // Laid out as the skin has it, then each group where the player put it (PadLayout).
        dpad.transform = .identity
        for item in buttons {
            item.view.transform = .identity
            glass(for: item.view)?.transform = .identity
        }
        defer {
            let layout = PadLayout.shared
            let landscape = width > height
            let skin = lightBackdrop ? "capsule" : "classic"
            let views: ([UInt32]) -> [UIView] = { keys in keys.compactMap { self.button($0) } }
            layout.show(skin: skin, landscape: landscape)
            layout.apply([dpad], .dpad, skin: skin, landscape: landscape, in: bounds)
            layout.apply(views([PadKey.a, PadKey.b, PadKey.x, PadKey.y]), .faces, skin: skin, landscape: landscape, in: bounds)
            layout.apply(views([PadKey.select, PadKey.start]), .menu, skin: skin, landscape: landscape, in: bounds)
            layout.apply(views(is3DS ? [PadKey.l, PadKey.r, PadKey.l2, PadKey.r2] : [PadKey.l, PadKey.r]), .shoulders,
                         skin: skin, landscape: landscape, in: bounds)
            layout.apply(Self.shortcuts.compactMap { shortcut($0.0) }, .shortcuts, skin: skin, landscape: landscape, in: bounds)
            for item in buttons {
                guard let pane = glass(for: item.view) else { continue }
                pane.transform = .identity
                pane.bounds = item.view.bounds
                pane.center = item.view.center
                pane.transform = item.view.transform
                pane.layer.cornerRadius = item.view.bounds.height / 2
            }
            layoutDpad()
        }
        if width > height {
            let side = (width - min(width, height * pictureAspect)) / 2
            if side >= 120 {
                layoutInBands(side: side)
                return
            }
        }

        // Held sideways the pad lies over the game; upright it has a zone of its own, its top
        // row shared with the toolbar (in the middle, between L and R).
        let landscape = width > height
        let shoulder = landscape ? CGSize(width: 84, height: 38) : CGSize(width: 70, height: 34)
        let top: CGFloat = landscape ? 12 : 10
        button(PadKey.l)?.frame = CGRect(x: 16, y: top, width: shoulder.width, height: shoulder.height)
        button(PadKey.r)?.frame = CGRect(x: width - 16 - shoulder.width, y: top, width: shoulder.width, height: shoulder.height)
        // A 3DS game: ZL / ZR, a smaller row under L / R
        let trigger = CGSize(width: shoulder.width - 12, height: shoulder.height - 6)
        let triggerY = top + shoulder.height + 6
        button(PadKey.l2)?.frame = CGRect(x: 22, y: triggerY, width: trigger.width, height: trigger.height)
        button(PadKey.r2)?.frame = CGRect(x: width - 22 - trigger.width, y: triggerY, width: trigger.width, height: trigger.height)

        let pill = CGSize(width: 76, height: 30)
        let bottom = height - pill.height - (landscape ? 18 : 10)

        // DS: the shortcut row sits just above START / SELECT, off the picture's middle.
        var lowest = bottom
        if isDS && showsShortcuts {
            let count = CGFloat(Self.shortcuts.count)
            let spacing: CGFloat = 6
            let rowHeight: CGFloat = 28
            let available = landscape ? min(width * 0.5, 380) : width - 32
            let left = (width - available) / 2
            let y = bottom - rowHeight - 8
            let pillWidth = max((available - spacing * (count - 1)) / count, 40)
            for (index, item) in Self.shortcuts.enumerated() {
                shortcut(item.0)?.frame = CGRect(x: left + CGFloat(index) * (pillWidth + spacing), y: y,
                                                 width: pillWidth, height: rowHeight)
            }
            lowest = y
        }
        button(PadKey.select)?.frame = CGRect(x: width / 2 - pill.width - 10, y: bottom, width: pill.width, height: pill.height)
        button(PadKey.start)?.frame = CGRect(x: width / 2 + 10, y: bottom, width: pill.width, height: pill.height)

        // The main cluster sits between the shoulder row (and ZL / ZR's) and the bottom rows.
        let clusterTop = top + shoulder.height + 10 + (is3DS ? trigger.height + 6 : 0)
        let clusterHeight = max((landscape ? bottom : lowest) - 10 - clusterTop, 80)
        let centerY = clusterTop + clusterHeight / 2

        let dpadSize = min(width * 0.42, clusterHeight, 170)
        dpad.frame = CGRect(x: 20, y: centerY - dpadSize / 2, width: dpadSize, height: dpadSize)

        // Four face buttons in a diamond: X top, A right, B bottom, Y left.
        let diameter = min(width * 0.15, clusterHeight * 0.32, 62)
        let gap = diameter * 0.95
        let clusterCenter = CGPoint(x: width - 18 - diameter / 2 - gap, y: centerY)
        let places: [(UInt32, CGPoint)] = [
            (PadKey.x, CGPoint(x: clusterCenter.x, y: clusterCenter.y - gap)),
            (PadKey.a, CGPoint(x: clusterCenter.x + gap, y: clusterCenter.y)),
            (PadKey.b, CGPoint(x: clusterCenter.x, y: clusterCenter.y + gap)),
            (PadKey.y, CGPoint(x: clusterCenter.x - gap, y: clusterCenter.y)),
        ]
        for (key, center) in places {
            button(key)?.frame = CGRect(x: center.x - diameter / 2, y: center.y - diameter / 2, width: diameter, height: diameter)
        }

    }

    /// Sideways beside a narrower picture: the left band holds L, the D-pad, SELECT (and on a
    /// DS COMPAGNON and MENU), the right one R, the face buttons, START (ÉCRANS, TACTILE).
    private func layoutInBands(side: CGFloat) {
        let width = bounds.width
        let height = bounds.height
        // Off the rounded corners and the camera, and a little over the picture's own edge.
        let inset = max(safeAreaInsets.left, safeAreaInsets.right)
        let overlap: CGFloat = 14
        let margin: CGFloat = 4
        let column = side - inset + overlap - 2 * margin
        let leftX = inset + margin
        let rightX = width - side - overlap + margin
        let shoulder = CGSize(width: min(column, 96), height: 36)
        let top: CGFloat = 10
        button(PadKey.l)?.frame = CGRect(x: leftX + (column - shoulder.width) / 2, y: top,
                                         width: shoulder.width, height: shoulder.height)
        button(PadKey.r)?.frame = CGRect(x: rightX + (column - shoulder.width) / 2, y: top,
                                         width: shoulder.width, height: shoulder.height)
        let trigger = CGSize(width: shoulder.width - 12, height: 30)
        let triggerY = top + shoulder.height + 6
        button(PadKey.l2)?.frame = CGRect(x: leftX + (column - trigger.width) / 2, y: triggerY,
                                          width: trigger.width, height: trigger.height)
        button(PadKey.r2)?.frame = CGRect(x: rightX + (column - trigger.width) / 2, y: triggerY,
                                          width: trigger.width, height: trigger.height)

        // The bottom of each band: SELECT / START, and the DS shortcuts above them.
        let pillHeight: CGFloat = 28
        let pillWidth = min(column, 100)
        let startY = height - pillHeight - 14
        button(PadKey.select)?.frame = CGRect(x: leftX + (column - pillWidth) / 2, y: startY,
                                              width: pillWidth, height: pillHeight)
        button(PadKey.start)?.frame = CGRect(x: rightX + (column - pillWidth) / 2, y: startY,
                                             width: pillWidth, height: pillHeight)
        var lowest = startY
        if isDS && showsShortcuts {
            let rowHeight: CGFloat = 26
            let leftItems = [Self.shortcuts[0].0, Self.shortcuts[1].0]
            let rightItems = [Self.shortcuts[2].0, Self.shortcuts[3].0]
            for (row, title) in leftItems.reversed().enumerated() {
                shortcut(title)?.frame = CGRect(x: leftX + (column - pillWidth) / 2,
                                                y: startY - CGFloat(row + 1) * (rowHeight + 6),
                                                width: pillWidth, height: rowHeight)
            }
            for (row, title) in rightItems.reversed().enumerated() {
                shortcut(title)?.frame = CGRect(x: rightX + (column - pillWidth) / 2,
                                                y: startY - CGFloat(row + 1) * (rowHeight + 6),
                                                width: pillWidth, height: rowHeight)
            }
            lowest = startY - 2 * (rowHeight + 6)
        }

        // The D-pad and the face buttons in the room left between the shoulders and the bottom rows.
        let clusterTop = top + shoulder.height + 8 + (is3DS ? trigger.height + 6 : 0)
        let clusterHeight = max(lowest - 8 - clusterTop, 80)
        let centerY = clusterTop + clusterHeight / 2

        let dpadSize = min(column, clusterHeight, 160)
        dpad.frame = CGRect(x: leftX + (column - dpadSize) / 2, y: centerY - dpadSize / 2, width: dpadSize, height: dpadSize)

        let diameter = min(column / 2.9, clusterHeight / 2.9, 58)
        let gap = diameter * 0.95
        let center = CGPoint(x: rightX + column / 2, y: centerY)
        let places: [(UInt32, CGPoint)] = [
            (PadKey.x, CGPoint(x: center.x, y: center.y - gap)),
            (PadKey.a, CGPoint(x: center.x + gap, y: center.y)),
            (PadKey.b, CGPoint(x: center.x, y: center.y + gap)),
            (PadKey.y, CGPoint(x: center.x - gap, y: center.y)),
        ]
        for (key, point) in places {
            button(key)?.frame = CGRect(x: point.x - diameter / 2, y: point.y - diameter / 2, width: diameter, height: diameter)
        }
    }

    /// The D-pad's glass, chevrons and dot, for its frame and the direction held.
    private func layoutDpad(animated: Bool = false) {
        let size = dpad.bounds.width
        guard size > 0 else { return }
        dpadGlass.frame = dpad.bounds
        dpadGlass.layer.cornerRadius = size / 2
        let reach = size * 0.36
        let places = [CGPoint(x: size / 2, y: size / 2 - reach), CGPoint(x: size / 2 + reach, y: size / 2),
                      CGPoint(x: size / 2, y: size / 2 + reach), CGPoint(x: size / 2 - reach, y: size / 2)]
        let held = [PadKey.up, PadKey.right, PadKey.down, PadKey.left]
        for (index, chevron) in chevrons.enumerated() {
            chevron.bounds = CGRect(x: 0, y: 0, width: 30, height: 30)
            chevron.center = places[index]
            chevron.tintColor = ink.withAlphaComponent(currentKeys & held[index] != 0 ? 1 : 0.6)
        }
        var lean = CGPoint.zero
        if currentKeys & PadKey.left != 0 { lean.x -= 1 }
        if currentKeys & PadKey.right != 0 { lean.x += 1 }
        if currentKeys & PadKey.up != 0 { lean.y -= 1 }
        if currentKeys & PadKey.down != 0 { lean.y += 1 }
        if is3DS { lean = CGPoint(x: stick.x * 1.6, y: stick.y * 1.6) } // the knob where the thumb is
        let pressed = lean != .zero
        let side: CGFloat = is3DS ? size * 0.42 : pressed ? 22 : 14
        let change = {
            self.dpadThumb.bounds = CGRect(x: 0, y: 0, width: side, height: side)
            self.dpadThumb.layer.cornerRadius = side / 2
            self.dpadThumb.center = CGPoint(x: size / 2 + lean.x * size * 0.2, y: size / 2 + lean.y * size * 0.2)
            self.dpadThumb.alpha = self.is3DS ? (pressed ? 0.95 : 0.7) : pressed ? 1 : 0.55
        }
        if animated {
            UIView.animate(withDuration: 0.3, delay: 0, usingSpringWithDamping: 0.6, initialSpringVelocity: 0.4,
                           options: [.allowUserInteraction, .beginFromCurrentState], animations: change)
        } else {
            change()
        }
    }

    /// Pressed: squeezed, its glass lit; let go: springs back past its size.
    private func setPressed(_ label: UILabel, _ down: Bool) {
        let pane = glass(for: label)
        let sheen = pane?.contentView.viewWithTag(7)
        let transform = down ? CGAffineTransform(scaleX: 0.88, y: 0.88) : .identity
        if down {
            UIView.animate(withDuration: 0.1, delay: 0, options: [.allowUserInteraction, .beginFromCurrentState]) {
                label.transform = transform
                pane?.transform = transform
                sheen?.alpha = 0.28
            }
        } else {
            UIView.animate(withDuration: 0.45, delay: 0, usingSpringWithDamping: 0.45, initialSpringVelocity: 0.8,
                           options: [.allowUserInteraction, .beginFromCurrentState]) {
                label.transform = transform
                pane?.transform = transform
                sheen?.alpha = 0
            }
        }
    }

    // MARK: - Touches

    /// Only the controls take touches: everywhere else they reach the game underneath
    /// (its touch screen, PokeDaisy's companion and HUD), which matters when the pad lies over it.
    override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
        if TouchShield.covers(point, in: self) {
            return false
        }
        if dpad.frame.insetBy(dx: -18, dy: -18).contains(point) {
            return true
        }
        return buttons.contains { !$0.view.isHidden && $0.view.frame.insetBy(dx: -12, dy: -12).contains(point) }
    }

    /// The group under a point, for the editor.
    private func group(at point: CGPoint) -> PadLayout.Group? {
        if dpad.frame.insetBy(dx: -18, dy: -18).contains(point) { return .dpad }
        for item in buttons where !item.view.isHidden && item.view.frame.insetBy(dx: -12, dy: -12).contains(point) {
            if item.isShortcut { return .shortcuts }
            switch item.key {
            case PadKey.l, PadKey.r: return .shoulders
            case PadKey.select, PadKey.start: return .menu
            default: return .faces
            }
        }
        return nil
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        if PadLayout.shared.editing {
            if editTouch == nil, let touch = touches.first, let g = group(at: touch.location(in: self)) {
                editTouch = touch
                PadLayout.shared.begin(g, at: touch.location(in: self))
            }
            return
        }
        activeTouches.formUnion(touches)
        updateKeys()
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        if PadLayout.shared.editing {
            if let touch = editTouch, touches.contains(touch) { PadLayout.shared.drag(to: touch.location(in: self)) }
            return
        }
        updateKeys()
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
        if let touch = editTouch, touches.contains(touch) {
            editTouch = nil
            PadLayout.shared.end()
        }
        activeTouches.subtract(touches)
        updateKeys()
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        touchesEnded(touches, with: event)
    }

    private func keys(at point: CGPoint) -> UInt32 {
        let dpadArea = dpad.frame.insetBy(dx: -18, dy: -18)
        if dpadArea.contains(point) {
            let dx = point.x - dpad.frame.midX
            let dy = point.y - dpad.frame.midY
            var keys: UInt32 = 0
            if abs(dx) < 10 && abs(dy) < 10 {
                return 0
            }
            // A direction counts when it is at least half as strong as the other
            // one, which leaves room for diagonals.
            if abs(dx) > abs(dy) * 0.5 {
                keys |= dx > 0 ? PadKey.right : PadKey.left
            }
            if abs(dy) > abs(dx) * 0.5 {
                keys |= dy > 0 ? PadKey.down : PadKey.up
            }
            return keys
        }
        for item in buttons where !item.view.isHidden && item.view.frame.insetBy(dx: -12, dy: -12).contains(point) {
            return item.key
        }
        return 0
    }

    private func updateKeys() {
        var keys: UInt32 = 0
        var newStick = CGPoint.zero
        for touch in activeTouches {
            let point = touch.location(in: self)
            if is3DS, dpad.frame.insetBy(dx: -18, dy: -18).contains(point) {
                // the circle pad: how far from the middle, up to its rim
                let reach = dpad.frame.width * 0.4
                var x = (point.x - dpad.frame.midX) / reach
                var y = (point.y - dpad.frame.midY) / reach
                let length = hypot(x, y)
                if length > 1 { x /= length; y /= length }
                newStick = CGPoint(x: x, y: y)
                continue
            }
            keys |= self.keys(at: point)
        }
        if is3DS, newStick != stick {
            if stick == .zero, newStick != .zero { feedback.impactOccurred() }
            stick = newStick
            onStick?(stick.x, stick.y)
            layoutDpad(animated: false)
        }
        guard keys != currentKeys else { return }
        if keys & ~currentKeys != 0 {
            feedback.impactOccurred()
        }
        let before = currentKeys
        currentKeys = keys
        for item in buttons {
            let down = item.isShortcut ? keys & item.key == item.key : keys & item.key != 0
            let was = item.isShortcut ? before & item.key == item.key : before & item.key != 0
            if down != was {
                setPressed(item.view, down)
            }
        }
        let directions = PadKey.up | PadKey.down | PadKey.left | PadKey.right
        if keys & directions != before & directions {
            layoutDpad(animated: true)
        }
        onKeys?(keys)
    }

    /// Releases everything, for when the view goes away mid-press.
    func releaseAll() {
        activeTouches.removeAll()
        updateKeys()
    }
}

struct PadRepresentable: UIViewRepresentable {
    var showsShoulders = true
    var isDS = false
    var is3DS = false
    var pictureAspect: CGFloat = 1.5
    var showsShortcuts = true
    var lightBackdrop = false
    let onKeys: (UInt32) -> Void
    var onStick: ((CGFloat, CGFloat) -> Void)?

    func makeUIView(context: Context) -> PadView {
        let view = PadView()
        view.onKeys = onKeys
        view.onStick = onStick
        view.is3DS = is3DS
        view.showsShoulders = showsShoulders
        view.showsShortcuts = showsShortcuts
        view.lightBackdrop = lightBackdrop
        view.isDS = isDS
        view.pictureAspect = pictureAspect
        return view
    }

    func updateUIView(_ uiView: PadView, context: Context) {
        uiView.onKeys = onKeys
        uiView.onStick = onStick
        uiView.is3DS = is3DS
        uiView.showsShoulders = showsShoulders
        uiView.showsShortcuts = showsShortcuts
        uiView.lightBackdrop = lightBackdrop
        uiView.isDS = isDS
        uiView.pictureAspect = pictureAspect
    }

    static func dismantleUIView(_ uiView: PadView, coordinator: ()) {
        uiView.releaseAll()
    }
}

/// The game picture: a layer the emulation thread hands frames to. Touches on it
/// reach the core (PokeDaisy's companion and HUD answer them).
final class ScreenUIView: UIView {
    override class var layerClass: AnyClass { CAMetalLayer.self }

    /// Metal's drawing (ScreenRenderer: the look, the weather, the lights); nil where Metal isn't there: plain frames.
    private let renderer = ScreenRenderer()
    private let colorSpace = CGColorSpaceCreateDeviceRGB()

    override func layoutSubviews() {
        super.layoutSubviews()
        if let metal = layer as? CAMetalLayer {
            let scale = window?.screen.scale ?? UIScreen.main.scale
            metal.contentsScale = scale
            metal.drawableSize = CGSize(width: bounds.width * scale, height: bounds.height * scale)
        }
    }

    /// A frame from the core (RGBX bytes) and what it shows (main thread).
    func show(_ pixels: Data, width: Int, height: Int, scene: SceneInfo) {
        if let renderer = renderer, let metal = layer as? CAMetalLayer {
            renderer.submit(pixels, width: width, height: height, scene: scene, into: metal, size: metal.drawableSize)
            return
        }
        guard let provider = CGDataProvider(data: pixels as CFData),
              let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
                                  space: colorSpace, bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue),
                                  provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent) else {
            return
        }
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        layer.contents = image
        CATransaction.commit()
    }

    /// Where the finger is, as a fraction of the picture (0...1), or nil when lifted.
    var onTouch: ((CGPoint?) -> Void)?
    /// Called when the view comes on screen: the frames go to the one shown. When the layout
    /// changes (upright to sideways) SwiftUI builds the new view before it drops the old one,
    /// and the old one kept the frames: a black game.
    var onShown: ((ScreenUIView) -> Void)?

    override func didMoveToWindow() {
        super.didMoveToWindow()
        if window != nil {
            onShown?(self)
        }
    }
    private var tracked: UITouch?

    /// Not under the SwiftUI controls laid over the picture ([TouchShield]).
    override func point(inside point: CGPoint, with event: UIEvent?) -> Bool {
        super.point(inside: point, with: event) && !TouchShield.covers(point, in: self)
    }

    private func report(_ touch: UITouch) {
        guard bounds.width > 0, bounds.height > 0 else { return }
        let point = touch.location(in: self)
        onTouch?(CGPoint(x: min(max(point.x / bounds.width, 0), 1), y: min(max(point.y / bounds.height, 0), 1)))
    }

    override func touchesBegan(_ touches: Set<UITouch>, with event: UIEvent?) {
        guard tracked == nil, let touch = touches.first else { return }
        tracked = touch
        report(touch)
    }

    override func touchesMoved(_ touches: Set<UITouch>, with event: UIEvent?) {
        if let touch = tracked, touches.contains(touch) {
            report(touch)
        }
    }

    override func touchesEnded(_ touches: Set<UITouch>, with event: UIEvent?) {
        if let touch = tracked, touches.contains(touch) {
            tracked = nil
            onTouch?(nil)
        }
    }

    override func touchesCancelled(_ touches: Set<UITouch>, with event: UIEvent?) {
        touchesEnded(touches, with: event)
    }

    override init(frame: CGRect) {
        super.init(frame: frame)
        setUp()
    }

    required init?(coder: NSCoder) {
        super.init(coder: coder)
        setUp()
    }

    private func setUp() {
        backgroundColor = .black
        if let metal = layer as? CAMetalLayer {
            renderer?.configure(metal)
        }
        layer.magnificationFilter = .nearest // keep pixels sharp when scaled up
        layer.minificationFilter = .linear
        layer.contentsGravity = .resizeAspect
        isUserInteractionEnabled = true
        isMultipleTouchEnabled = false
        isAccessibilityElement = true
        accessibilityLabel = "Écran du jeu"
    }
}

struct ScreenRepresentable: UIViewRepresentable {
    let session: EmulatorSession

    func makeUIView(context: Context) -> ScreenUIView {
        let view = ScreenUIView()
        session.screenView = view
        view.onShown = { [weak session] shown in
            session?.screenView = shown
        }
        view.onTouch = { [weak session] point in
            session?.setTouch(point)
        }
        return view
    }

    func updateUIView(_ uiView: ScreenUIView, context: Context) {
        if uiView.window != nil {
            session.screenView = uiView
        }
    }

    static func dismantleUIView(_ uiView: ScreenUIView, coordinator: ()) {
        uiView.onShown = nil
    }
}
