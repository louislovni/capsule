import SwiftUI
import UIKit

/// The home screen's background, as on the PC: a dark gradient drifting slowly, a light from the top right, a shade
/// from the bottom left, and a grain over it all. Auto takes the first game's colour, darkened; the others are fixed.
enum Backdrop: String, CaseIterable, Identifiable {
    case auto, minuit, braise, foret, amethyste, ardoise

    var id: String { rawValue }

    var name: String {
        switch self {
        case .auto: return "Auto"
        case .minuit: return "Minuit"
        case .braise: return "Braise"
        case .foret: return "Forêt"
        case .amethyste: return "Améthyste"
        case .ardoise: return "Ardoise"
        }
    }

    /// Four stops of the gradient (the PC's same colours).
    func stops(tint: Tint?) -> [Color] {
        func hex(_ v: UInt32) -> Color {
            Color(red: Double((v >> 16) & 0xFF) / 255, green: Double((v >> 8) & 0xFF) / 255, blue: Double(v & 0xFF) / 255)
        }
        switch self {
        case .auto:
            let t = tint ?? Tint(r: 0.45, g: 0.5, b: 0.85)
            let c = { (k: Double) in Color(red: t.r * k, green: t.g * k, blue: t.b * k) }
            return [c(0.12), c(0.36), Color(red: 0.17, green: 0.11, blue: 0.28), c(0.14)]
        case .minuit: return [hex(0x0b0f24), hex(0x1c2552), hex(0x2c1c4f), hex(0x0d1430)]
        case .braise: return [hex(0x1a0a09), hex(0x4d1a12), hex(0x33102a), hex(0x1d0d08)]
        case .foret: return [hex(0x06130e), hex(0x0f3d2d), hex(0x11313d), hex(0x07160f)]
        case .amethyste: return [hex(0x130a1e), hex(0x3b1758), hex(0x1c1543), hex(0x150a21)]
        case .ardoise: return [hex(0x0d0f12), hex(0x262c35), hex(0x1a1f27), hex(0x0f1114)]
        }
    }
}

struct BackdropView: View {
    let backdrop: Backdrop
    let tint: Tint?
    @State private var drift = false

    var body: some View {
        ZStack {
            LinearGradient(colors: backdrop.stops(tint: tint),
                           startPoint: drift ? UnitPoint(x: -0.2, y: -0.1) : .topLeading,
                           endPoint: drift ? UnitPoint(x: 1, y: 1.2) : UnitPoint(x: 1.3, y: 0.9))
            RadialGradient(colors: [.white.opacity(0.09), .clear], center: UnitPoint(x: 0.85, y: 0.05), startRadius: 0, endRadius: 420)
            RadialGradient(colors: [.black.opacity(0.45), .clear], center: UnitPoint(x: 0, y: 1), startRadius: 0, endRadius: 520)
            Grain()
        }
        .ignoresSafeArea()
        .animation(.easeInOut(duration: 0.6), value: backdrop)
        .onAppear {
            withAnimation(.easeInOut(duration: 18).repeatForever(autoreverses: true)) { drift = true }
        }
        .accessibilityHidden(true)
    }
}

/// A grey noise tile, made once, laid over the colours in screen mode.
struct Grain: View {
    var opacity: Double = 0.13

    private static let tile: UIImage = {
        let side = 128
        var bytes = [UInt8](repeating: 0, count: side * side)
        var seed: UInt32 = 0x9E3779B9
        for i in 0..<bytes.count {
            seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5
            bytes[i] = UInt8(truncatingIfNeeded: seed)
        }
        let provider = CGDataProvider(data: Data(bytes) as CFData)!
        let image = CGImage(width: side, height: side, bitsPerComponent: 8, bitsPerPixel: 8, bytesPerRow: side,
                            space: CGColorSpaceCreateDeviceGray(), bitmapInfo: CGBitmapInfo(rawValue: 0),
                            provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent)!
        return UIImage(cgImage: image, scale: 2, orientation: .up)
    }()

    var body: some View {
        Image(uiImage: Self.tile)
            .resizable(resizingMode: .tile)
            .blendMode(.screen)
            .opacity(opacity)
            .allowsHitTesting(false)
    }
}

/// The theme's swatches, in a row.
struct BackdropPicker: View {
    @Binding var selection: Backdrop
    let tint: Tint?

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text("Thème").smallCaps(.capsuleCream, opacity: 0.6)
                Spacer()
                Text(selection.name)
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(Color.capsuleCream)
            }
            HStack(spacing: 10) {
                ForEach(Backdrop.allCases) { b in
                    Button {
                        UIImpactFeedbackGenerator(style: .light).impactOccurred()
                        selection = b
                    } label: {
                        Circle()
                            .fill(LinearGradient(colors: b.stops(tint: tint), startPoint: .topLeading, endPoint: .bottomTrailing))
                            .overlay(Circle().stroke(.white.opacity(0.14), lineWidth: 1))
                            .overlay(Circle().stroke(Color.capsuleCream, lineWidth: selection == b ? 2.5 : 0).padding(-4))
                            .overlay {
                                if b == .auto {
                                    Text("A").font(.system(size: 13, weight: .bold)).foregroundStyle(Color.capsuleCream.opacity(0.85))
                                }
                            }
                            .frame(width: 40, height: 40)
                            .frame(maxWidth: .infinity, minHeight: 48)
                    }
                    .buttonStyle(SquishStyle())
                    .accessibilityLabel(b.name)
                    .accessibilityAddTraits(selection == b ? .isSelected : [])
                }
            }
        }
        .padding(16)
        .background(Color.black.opacity(0.26), in: RoundedRectangle(cornerRadius: 26, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 26, style: .continuous).stroke(.white.opacity(0.08), lineWidth: 1))
    }
}
