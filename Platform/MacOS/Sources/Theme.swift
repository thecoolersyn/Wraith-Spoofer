import AppKit
import Foundation
import SwiftUI

extension Color {
    static let brand = Color(red: 0.49, green: 0.43, blue: 1.0)
    static let brand2 = Color(red: 0.73, green: 0.46, blue: 1.0)
    static let successGreen = Color(red: 0.25, green: 0.86, blue: 0.56)
    static let warningAmber = Color(red: 1.0, green: 0.78, blue: 0.36)
    static let dangerRed = Color(red: 1.0, green: 0.41, blue: 0.44)
    static let actionRed = Color(red: 0.86, green: 0.21, blue: 0.24)
    static let actionRedDeep = Color(red: 0.63, green: 0.11, blue: 0.15)
}

// MARK: - Window frosting

struct VisualEffectView: NSViewRepresentable {
    var material: NSVisualEffectView.Material = .underWindowBackground
    var blending: NSVisualEffectView.BlendingMode = .behindWindow
    var state: NSVisualEffectView.State = .active

    func makeNSView(context: Context) -> NSVisualEffectView {
        let view = NSVisualEffectView()
        view.material = material
        view.blendingMode = blending
        view.state = state
        return view
    }

    func updateNSView(_ nsView: NSVisualEffectView, context: Context) {
        nsView.material = material
        nsView.blendingMode = blending
        nsView.state = state
    }
}

struct WindowConfigurator: NSViewRepresentable {
    func makeNSView(context: Context) -> NSView {
        let view = NSView()
        DispatchQueue.main.async { configure(view.window) }
        return view
    }

    func updateNSView(_ nsView: NSView, context: Context) {
        DispatchQueue.main.async { configure(nsView.window) }
    }

    private func configure(_ window: NSWindow?) {
        guard let window = window else { return }
        NSApp.appearance = NSAppearance(named: .darkAqua)
        window.appearance = NSAppearance(named: .darkAqua)
        window.isOpaque = false
        window.backgroundColor = .clear
        window.titleVisibility = .hidden
        window.titlebarAppearsTransparent = true
        window.styleMask.insert(.fullSizeContentView)
        window.isMovableByWindowBackground = true
        window.hasShadow = true
        window.standardWindowButton(.zoomButton)?.isHidden = true
    }
}

// MARK: - Glass surfaces

struct GlassCardModifier: ViewModifier {
    var padding: CGFloat = 14
    var radius: CGFloat = 16

    func body(content: Content) -> some View {
        content
            .padding(padding)
            .background(
                RoundedRectangle(cornerRadius: radius, style: .continuous)
                    .fill(.ultraThinMaterial)
                    .overlay(
                        RoundedRectangle(cornerRadius: radius, style: .continuous)
                            .fill(Color.white.opacity(0.035))
                    )
            )
            .overlay(
                RoundedRectangle(cornerRadius: radius, style: .continuous)
                    .strokeBorder(
                        LinearGradient(
                            colors: [Color.white.opacity(0.24), Color.white.opacity(0.06)],
                            startPoint: .topLeading,
                            endPoint: .bottomTrailing
                        ),
                        lineWidth: 1
                    )
            )
            .shadow(color: .black.opacity(0.22), radius: 14, x: 0, y: 6)
    }
}

extension View {
    func glassCard(padding: CGFloat = 14, radius: CGFloat = 16) -> some View {
        modifier(GlassCardModifier(padding: padding, radius: radius))
    }
}

struct FrostedPanel<Content: View>: View {
    var width: CGFloat = 440
    var padding: CGFloat = 24
    @ViewBuilder var content: () -> Content

    var body: some View {
        content()
            .padding(padding)
            .frame(width: width)
            .background(
                ZStack {
                    RoundedRectangle(cornerRadius: 24, style: .continuous).fill(.ultraThinMaterial)
                    RoundedRectangle(cornerRadius: 24, style: .continuous)
                        .fill(Color(red: 0.08, green: 0.08, blue: 0.13).opacity(0.74))
                }
            )
            .overlay(
                RoundedRectangle(cornerRadius: 24, style: .continuous)
                    .strokeBorder(
                        LinearGradient(
                            colors: [Color.white.opacity(0.30), Color.white.opacity(0.07)],
                            startPoint: .topLeading,
                            endPoint: .bottomTrailing
                        ),
                        lineWidth: 1
                    )
            )
            .shadow(color: .black.opacity(0.5), radius: 40, x: 0, y: 18)
    }
}

// MARK: - Small controls

struct PillBadge: View {
    let text: String
    var systemImage: String? = nil
    var color: Color = .secondary

    var body: some View {
        HStack(spacing: 5) {
            if let systemImage = systemImage {
                Image(systemName: systemImage).font(.system(size: 9, weight: .bold))
            }
            Text(text).font(.system(size: 10.5, weight: .semibold))
        }
        .foregroundStyle(color)
        .padding(.horizontal, 10)
        .padding(.vertical, 5)
        .background(Capsule().fill(color.opacity(0.14)))
        .overlay(Capsule().strokeBorder(color.opacity(0.28), lineWidth: 1))
    }
}

struct CheckboxToggle: View {
    let isOn: Bool
    let title: String
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 9) {
                ZStack {
                    RoundedRectangle(cornerRadius: 5.5, style: .continuous)
                        .fill(isOn ? AnyShapeStyle(LinearGradient(colors: [.brand, .brand2], startPoint: .topLeading, endPoint: .bottomTrailing)) : AnyShapeStyle(Color.white.opacity(0.06)))
                    RoundedRectangle(cornerRadius: 5.5, style: .continuous)
                        .strokeBorder(isOn ? Color.clear : Color.white.opacity(0.30), lineWidth: 1.2)
                    Image(systemName: "checkmark")
                        .font(.system(size: 9, weight: .heavy))
                        .foregroundStyle(.white)
                        .opacity(isOn ? 1 : 0)
                        .scaleEffect(isOn ? 1 : 0.6)
                }
                .frame(width: 17, height: 17)
                .animation(.easeOut(duration: 0.14), value: isOn)

                Text(title)
                    .font(.system(size: 11.5, weight: .medium))
                    .foregroundStyle(.primary.opacity(0.92))
                    .multilineTextAlignment(.leading)
                Spacer(minLength: 0)
            }
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(title)
        .accessibilityValue(isOn ? "Checked" : "Unchecked")
    }
}

/// Press-and-hold button: fills a small ring for `duration` seconds, then fires.
struct HoldButton: View {
    let title: String
    var subtitle: String? = nil
    var systemImage: String = "hand.tap.fill"
    var enabled: Bool = true
    var duration: Double = 3.0
    let action: () -> Void

    @State private var progress: CGFloat = 0
    @State private var isHolding = false
    @State private var holdTask: Task<Void, Never>?

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 14, style: .continuous)
        HStack(spacing: 11) {
            ZStack {
                Circle().stroke(Color.white.opacity(0.26), lineWidth: 3)
                Circle()
                    .trim(from: 0, to: max(0.001, progress))
                    .stroke(Color.white, style: StrokeStyle(lineWidth: 3, lineCap: .round))
                    .rotationEffect(.degrees(-90))
                Image(systemName: systemImage)
                    .font(.system(size: 10.5, weight: .bold))
                    .foregroundStyle(.white)
            }
            .frame(width: 24, height: 24)

            VStack(alignment: .leading, spacing: 1) {
                Text(title)
                    .font(.system(size: 14, weight: .semibold))
                    .foregroundStyle(.white)
                Text(subtitleText)
                    .font(.system(size: 10.5, weight: .medium))
                    .foregroundStyle(.white.opacity(0.72))
                    .lineLimit(1)
            }
            Spacer(minLength: 0)
        }
        .padding(.horizontal, 14)
        .frame(maxWidth: .infinity, minHeight: 54, maxHeight: 54)
        .background(
            ZStack {
                shape.fill(
                    LinearGradient(
                        colors: enabled
                            ? [Color.actionRed, Color.actionRedDeep]
                            : [Color(red: 0.46, green: 0.17, blue: 0.19), Color(red: 0.35, green: 0.12, blue: 0.14)],
                        startPoint: .topLeading,
                        endPoint: .bottomTrailing
                    )
                )
                if isHolding {
                    GeometryReader { proxy in
                        shape.fill(Color.white.opacity(0.13))
                            .frame(width: proxy.size.width * progress, alignment: .leading)
                    }
                    .clipShape(shape)
                }
            }
        )
        .overlay(shape.strokeBorder(Color.white.opacity(enabled ? 0.25 : 0.12), lineWidth: 1))
        .shadow(color: enabled ? Color.actionRed.opacity(isHolding ? 0.18 : 0.38) : .clear, radius: 12, x: 0, y: 5)
        .opacity(enabled ? 1 : 0.88)
        .contentShape(shape)
        .gesture(
            DragGesture(minimumDistance: 0)
                .onChanged { _ in beginHold() }
                .onEnded { _ in cancelHold() },
            including: enabled ? .all : .none
        )
        .onDisappear {
            holdTask?.cancel()
            holdTask = nil
        }
        .accessibilityElement(children: .combine)
        .accessibilityAddTraits(.isButton)
        .accessibilityLabel(title)
        .accessibilityValue(subtitleText)
    }

    private var subtitleText: String {
        if isHolding {
            let remaining = max(0, duration * Double(1 - progress))
            return "Keep holding… \(String(format: "%.1f", remaining))s"
        }
        return subtitle ?? "Press and hold for \(Int(duration)) seconds"
    }

    private func beginHold() {
        guard enabled, holdTask == nil, !isHolding else { return }
        isHolding = true
        progress = 0
        let start = Date()
        holdTask = Task { @MainActor in
            while !Task.isCancelled {
                let elapsed = Date().timeIntervalSince(start)
                let value = min(1.0, elapsed / duration)
                progress = CGFloat(value)
                if value >= 1.0 { break }
                try? await Task.sleep(nanoseconds: 25_000_000)
            }
            if !Task.isCancelled { finishHold() }
        }
    }

    private func cancelHold() {
        guard isHolding else { return }
        holdTask?.cancel()
        holdTask = nil
        isHolding = false
        withAnimation(.easeOut(duration: 0.18)) { progress = 0 }
    }

    private func finishHold() {
        guard isHolding else { return }
        holdTask = nil
        isHolding = false
        progress = 1
        NSHapticFeedbackManager.defaultPerformer.perform(.generic, performanceTime: .now)
        action()
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) {
            if !isHolding {
                withAnimation(.easeOut(duration: 0.2)) { progress = 0 }
            }
        }
    }
}

/// Accent action button used when the spoof is already active.
struct AccentActionButton: View {
    let title: String
    let subtitle: String
    let systemImage: String
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 11) {
                ZStack {
                    Circle().fill(Color.white.opacity(0.18)).frame(width: 24, height: 24)
                    Image(systemName: systemImage).font(.system(size: 10.5, weight: .bold)).foregroundStyle(.white)
                }
                VStack(alignment: .leading, spacing: 1) {
                    Text(title).font(.system(size: 14, weight: .semibold)).foregroundStyle(.white)
                    Text(subtitle).font(.system(size: 10.5, weight: .medium)).foregroundStyle(.white.opacity(0.72)).lineLimit(1)
                }
                Spacer(minLength: 0)
                Image(systemName: "hand.tap.fill")
                    .font(.system(size: 10, weight: .semibold))
                    .foregroundStyle(.white.opacity(0.55))
            }
            .padding(.horizontal, 14)
            .frame(maxWidth: .infinity, minHeight: 54, maxHeight: 54)
            .background(
                RoundedRectangle(cornerRadius: 14, style: .continuous)
                    .fill(LinearGradient(colors: [.actionRed, .actionRedDeep], startPoint: .topLeading, endPoint: .bottomTrailing))
            )
            .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(Color.white.opacity(0.25), lineWidth: 1))
            .shadow(color: Color.actionRed.opacity(0.38), radius: 12, x: 0, y: 5)
            .contentShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
        }
        .buttonStyle(.plain)
    }
}

struct RevertButton: View {
    let enabled: Bool
    let action: () -> Void

    var body: some View {
        let shape = RoundedRectangle(cornerRadius: 14, style: .continuous)
        Button(action: action) {
            VStack(spacing: 3) {
                Image(systemName: "trash.fill").font(.system(size: 12.5, weight: .semibold))
                Text("Revert").font(.system(size: 11, weight: .semibold))
            }
            .foregroundStyle(Color.white.opacity(enabled ? 0.96 : 0.65))
            .frame(width: 82, height: 54)
            .background(
                shape.fill(
                    LinearGradient(
                        colors: enabled
                            ? [Color.actionRed, Color.actionRedDeep]
                            : [Color(red: 0.40, green: 0.15, blue: 0.17), Color(red: 0.30, green: 0.11, blue: 0.13)],
                        startPoint: .topLeading,
                        endPoint: .bottomTrailing
                    )
                )
            )
            .overlay(shape.strokeBorder(Color.white.opacity(enabled ? 0.25 : 0.11), lineWidth: 1))
            .shadow(color: enabled ? Color.actionRed.opacity(0.32) : .clear, radius: 10, x: 0, y: 4)
            .opacity(enabled ? 1 : 0.85)
            .contentShape(shape)
        }
        .buttonStyle(.plain)
        .disabled(!enabled)
        .help("Revert everything and restore your real machine values")
    }
}

struct BannerView: View {
    let banner: Banner
    let onDismiss: () -> Void

    private var color: Color {
        switch banner.kind {
        case .info: return .brand2
        case .success: return .successGreen
        case .error: return .dangerRed
        }
    }

    private var icon: String {
        switch banner.kind {
        case .info: return "info.circle.fill"
        case .success: return "checkmark.circle.fill"
        case .error: return "exclamationmark.triangle.fill"
        }
    }

    var body: some View {
        HStack(alignment: .top, spacing: 9) {
            Image(systemName: icon)
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(color)
                .padding(.top, 1)
            Text(banner.text)
                .font(.system(size: 11.5, weight: .medium))
                .foregroundStyle(.primary.opacity(0.94))
                .multilineTextAlignment(.leading)
                .fixedSize(horizontal: false, vertical: true)
            Button(action: onDismiss) {
                Image(systemName: "xmark")
                    .font(.system(size: 9, weight: .bold))
                    .foregroundStyle(.secondary)
                    .frame(width: 18, height: 18)
            }
            .buttonStyle(.plain)
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 9)
        .frame(maxWidth: 500, alignment: .leading)
        .background(
            RoundedRectangle(cornerRadius: 13, style: .continuous)
                .fill(.ultraThinMaterial)
                .overlay(RoundedRectangle(cornerRadius: 13, style: .continuous).fill(color.opacity(0.10)))
        )
        .overlay(RoundedRectangle(cornerRadius: 13, style: .continuous).strokeBorder(color.opacity(0.35), lineWidth: 1))
        .shadow(color: .black.opacity(0.35), radius: 16, x: 0, y: 8)
    }
}
