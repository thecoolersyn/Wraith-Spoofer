import AppKit
import SwiftUI

enum SidebarTab: String, CaseIterable {
    case spoof
    case accounts
}

struct ContentView: View {
    @ObservedObject var model: AppModel
    @State private var tab: SidebarTab
    @State private var showSettings = false

    init(model: AppModel, initialTab: SidebarTab = .spoof) {
        self.model = model
        _tab = State(initialValue: initialTab)
    }

    var body: some View {
        ZStack {
            VisualEffectView(material: .underWindowBackground, blending: .behindWindow)
                .ignoresSafeArea()

            LinearGradient(
                colors: [
                    Color(red: 0.07, green: 0.07, blue: 0.13).opacity(0.60),
                    Color(red: 0.035, green: 0.035, blue: 0.075).opacity(0.80)
                ],
                startPoint: .topLeading,
                endPoint: .bottomTrailing
            )
            .ignoresSafeArea()

            HStack(spacing: 0) {
                SidebarView(model: model, tab: $tab) {
                    showSettings = true
                }
                Rectangle()
                    .fill(Color.white.opacity(0.08))
                    .frame(width: 1)
                mainPane
            }

            if model.showSpoofWarning {
                SpoofWarningOverlay(model: model)
            }
            if model.showReSpoofConfirm {
                ReSpoofConfirmOverlay(model: model)
            }
            if let flow = model.flow {
                FlowOverlay(model: model, flow: flow)
            }
        }
        .frame(width: 880, height: 620)
        .background(WindowConfigurator())
        .preferredColorScheme(.dark)
        .task { await model.monitor() }
        .sheet(isPresented: $showSettings) {
            SettingsSheet(model: model, isPresented: $showSettings)
        }
        .sheet(isPresented: $model.showLaunchAccountPicker) {
            LaunchAccountSheet(model: model)
        }
    }

    private var mainPane: some View {
        ZStack(alignment: .top) {
            Group {
                switch tab {
                case .spoof:
                    SpoofTabView(model: model)
                case .accounts:
                    AccountsTabView(model: model)
                }
            }
            .padding(.horizontal, 24)
            .padding(.top, 22)
            .padding(.bottom, 18)
            .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)

            if let banner = model.banner {
                BannerView(banner: banner) {
                    model.dismissBanner()
                }
                .padding(.top, 10)
                .padding(.horizontal, 24)
                .transition(.move(edge: .top).combined(with: .opacity))
                .zIndex(20)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .animation(.easeOut(duration: 0.22), value: model.banner)
    }
}

private struct SidebarView: View {
    @ObservedObject var model: AppModel
    @Binding var tab: SidebarTab
    let onSettings: () -> Void

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            HStack(spacing: 10) {
                BrandIcon()
                VStack(alignment: .leading, spacing: 1) {
                    Text("WRAITH")
                        .font(.custom("Avenir Next", size: 15.5).weight(.heavy))
                        .tracking(2.2)
                        .foregroundStyle(Color.white)
                    Text("SPOOFER")
                        .font(.custom("Avenir Next", size: 8.5).weight(.semibold))
                        .tracking(2.8)
                        .foregroundStyle(Color.white.opacity(0.60))
                }
                .lineLimit(1)
            }
            .padding(.horizontal, 16)
            .padding(.top, 42)

            Text("WORKSPACE")
                .font(.system(size: 8.5, weight: .bold))
                .tracking(1.2)
                .foregroundStyle(.secondary.opacity(0.75))
                .padding(.leading, 18)
                .padding(.top, 24)
                .padding(.bottom, 7)

            VStack(spacing: 4) {
                SidebarTabButton(icon: "wand.and.stars", title: "Spoof", selected: tab == .spoof) {
                    tab = .spoof
                }
                SidebarTabButton(
                    icon: "person.2.fill",
                    title: "Accounts",
                    selected: tab == .accounts,
                    badge: model.accounts.isEmpty ? nil : "\(model.accounts.count)"
                ) {
                    tab = .accounts
                }
            }
            .padding(.horizontal, 10)

            Spacer(minLength: 10)

            statusCard
                .padding(.horizontal, 11)

            Button(action: onSettings) {
                HStack(spacing: 7) {
                    Image(systemName: "gearshape.fill").font(.system(size: 11, weight: .semibold))
                    Text("Settings").font(.system(size: 11.5, weight: .medium))
                }
                .foregroundStyle(.secondary)
                .padding(.horizontal, 10)
                .padding(.vertical, 8)
                .frame(maxWidth: .infinity, alignment: .leading)
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            .padding(.horizontal, 7)
            .padding(.top, 4)
            .padding(.bottom, 10)
        }
        .frame(width: 196)
        .background(Color.black.opacity(0.14))
    }

    private var statusCard: some View {
        let active = model.hasActiveSpoof
        return HStack(spacing: 8) {
            Circle()
                .fill(active ? Color.successGreen : Color.white.opacity(0.30))
                .frame(width: 7, height: 7)
            VStack(alignment: .leading, spacing: 1) {
                Text(active ? "Spoof active" : "Not spoofed")
                    .font(.system(size: 11.5, weight: .semibold))
                Text(active ? (model.isSpoofedRobloxRunning ? "Roblox is using it" : "Ends on hard restart") : "Ready when you are")
                    .font(.system(size: 9.5, weight: .medium))
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
            }
            Spacer(minLength: 0)
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 9)
        .background(RoundedRectangle(cornerRadius: 11, style: .continuous).fill(Color.white.opacity(0.055)))
        .overlay(RoundedRectangle(cornerRadius: 11, style: .continuous).strokeBorder(Color.white.opacity(0.08), lineWidth: 1))
    }
}

private struct BrandIcon: View {
    var body: some View {
        Group {
            if let url = Bundle.main.url(forResource: "WraithMark", withExtension: "png"),
               let image = NSImage(contentsOf: url) {
                Image(nsImage: image)
                    .resizable()
                    .interpolation(.high)
                    .aspectRatio(contentMode: .fit)
                    .frame(width: 40, height: 40)
            } else {
                ZStack {
                    RoundedRectangle(cornerRadius: 9, style: .continuous)
                        .fill(Color.black)
                        .overlay(
                            RoundedRectangle(cornerRadius: 9, style: .continuous)
                                .strokeBorder(Color(white: 0.28), lineWidth: 1)
                        )
                    Text("W")
                        .font(.custom("Avenir Next", size: 20).weight(.heavy))
                        .foregroundStyle(.white)
                }
                .frame(width: 38, height: 38)
            }
        }
        .frame(width: 40, height: 40)
        .shadow(color: Color.black.opacity(0.50), radius: 6, x: 0, y: 3)
        .accessibilityHidden(true)
    }
}

private struct SidebarTabButton: View {
    let icon: String
    let title: String
    let selected: Bool
    var badge: String? = nil
    let action: () -> Void

    var body: some View {
        Button(action: action) {
            HStack(spacing: 9) {
                Image(systemName: icon)
                    .font(.system(size: 12.5, weight: .semibold))
                    .foregroundStyle(selected ? Color.brand2 : Color.secondary)
                    .frame(width: 18)
                Text(title)
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(selected ? Color.primary : Color.secondary)
                Spacer()
                if let badge = badge {
                    Text(badge)
                        .font(.system(size: 9.5, weight: .bold))
                        .foregroundStyle(selected ? Color.primary : Color.secondary)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 2)
                        .background(Capsule().fill(Color.white.opacity(0.10)))
                }
            }
            .padding(.horizontal, 10)
            .padding(.vertical, 9)
            .background(
                RoundedRectangle(cornerRadius: 10, style: .continuous)
                    .fill(selected ? Color.white.opacity(0.12) : Color.clear)
            )
            .overlay(
                RoundedRectangle(cornerRadius: 10, style: .continuous)
                    .strokeBorder(selected ? Color.white.opacity(0.12) : Color.clear, lineWidth: 1)
            )
            .contentShape(RoundedRectangle(cornerRadius: 10, style: .continuous))
        }
        .buttonStyle(.plain)
    }
}
