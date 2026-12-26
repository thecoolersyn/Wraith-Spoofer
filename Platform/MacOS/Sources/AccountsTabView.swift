import AppKit
import SwiftUI

struct AccountsTabView: View {
    @ObservedObject var model: AppModel
    @State private var showImportCookie = false
    @State private var showBrowserLogin = false

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            header
            if model.accounts.isEmpty {
                emptyState
            } else {
                ScrollView(showsIndicators: false) {
                    VStack(spacing: 10) {
                        ForEach(model.accounts) { account in
                            AccountRow(model: model, account: account) {
                                Task { await model.joinWithAccount(account) }
                            }
                        }
                    }
                    .padding(.vertical, 2)
                }
            }
            Spacer(minLength: 0)
        }
        .sheet(isPresented: $showImportCookie) {
            ImportCookieSheet(model: model)
        }
        .sheet(isPresented: $showBrowserLogin) {
            BrowserLoginSheet(model: model)
        }
    }

    private var header: some View {
        HStack(alignment: .center, spacing: 10) {
            VStack(alignment: .leading, spacing: 2) {
                Text("Accounts")
                    .font(.system(size: 24, weight: .bold, design: .rounded))
                Text(model.hasActiveSpoof
                     ? "Join opens Roblox home signed in as the saved account, with your spoofed identity."
                     : "Join opens Roblox home signed in as the saved account — no game link needed.")
                    .font(.system(size: 11.5))
                    .foregroundStyle(.secondary)
            }
            Spacer(minLength: 8)
            Button {
                showBrowserLogin = true
            } label: {
                Label("Browser Login", systemImage: "safari.fill")
                    .font(.system(size: 12, weight: .semibold))
                    .padding(.vertical, 3)
            }
            .buttonStyle(.bordered)
            .controlSize(.regular)

            Button {
                showImportCookie = true
            } label: {
                Label("Import Cookie", systemImage: "key.fill")
                    .font(.system(size: 12, weight: .semibold))
                    .padding(.vertical, 3)
            }
            .buttonStyle(.borderedProminent)
            .tint(.brand)
            .controlSize(.regular)
        }
    }

    private var emptyState: some View {
        VStack(spacing: 12) {
            ZStack {
                Circle().fill(Color.white.opacity(0.06)).frame(width: 76, height: 76)
                Image(systemName: "person.crop.circle.badge.plus")
                    .font(.system(size: 32, weight: .medium))
                    .foregroundStyle(Color.brand2)
            }
            Text("No saved accounts")
                .font(.system(size: 16, weight: .semibold, design: .rounded))
            Text("Import a .ROBLOSECURITY cookie or use Browser Login to sign in.\nJoin opens Roblox's home screen already signed in — with the spoofed identity when active.")
                .font(.system(size: 11.5))
                .foregroundStyle(.secondary)
                .multilineTextAlignment(.center)
                .fixedSize(horizontal: false, vertical: true)
            HStack(spacing: 8) {
                Button("Browser Login") { showBrowserLogin = true }
                    .buttonStyle(.bordered)
                Button("Import Cookie") { showImportCookie = true }
                    .buttonStyle(.borderedProminent)
                    .tint(.brand)
            }
            Text("Cookies stay on this Mac in Application Support (0600 permissions).")
                .font(.system(size: 10))
                .foregroundStyle(.secondary.opacity(0.8))
        }
        .frame(maxWidth: .infinity)
        .padding(.vertical, 30)
        .glassCard(padding: 18)
    }
}

private struct AccountRow: View {
    @ObservedObject var model: AppModel
    let account: RobloxAccount
    let onJoin: () -> Void

    @State private var confirmRemove = false

    var body: some View {
        HStack(spacing: 12) {
            AccountAvatar(model: model, account: account, size: 46)

            VStack(alignment: .leading, spacing: 2) {
                Text(account.displayName)
                    .font(.system(size: 14, weight: .semibold))
                    .lineLimit(1)
                Text("@\(account.username)")
                    .font(.system(size: 11.5, weight: .medium))
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
            }

            Spacer(minLength: 8)

            let isJoining = model.joiningAccountID == account.id
            Button(action: onJoin) {
                HStack(spacing: 6) {
                    if isJoining {
                        ProgressView().controlSize(.small)
                    } else {
                        Image(systemName: "play.fill").font(.system(size: 10, weight: .bold))
                    }
                    Text(isJoining ? "Opening…" : "Join").font(.system(size: 12.5, weight: .semibold))
                }
                .padding(.horizontal, 5)
                .padding(.vertical, 3)
            }
            .buttonStyle(.borderedProminent)
            .tint(.brand)
            .controlSize(.regular)
            .disabled(model.isJoiningAccount || model.isLaunching)
            .help(model.hasActiveSpoof
                  ? "Open Roblox home signed in as \(account.displayName) with the spoofed identity"
                  : "Open Roblox home signed in as \(account.displayName)")

            Button {
                confirmRemove = true
            } label: {
                Image(systemName: "trash")
                    .font(.system(size: 12, weight: .semibold))
                    .frame(width: 28, height: 28)
                    .contentShape(Rectangle())
            }
            .buttonStyle(.borderless)
            .foregroundStyle(.secondary)
            .disabled(model.isJoiningAccount)
            .help("Remove account")
        }
        .glassCard(padding: 12)
        .confirmationDialog("Remove \(account.displayName)?", isPresented: $confirmRemove, titleVisibility: .visible) {
            Button("Remove Account", role: .destructive) {
                model.removeAccount(account)
            }
            Button("Cancel", role: .cancel) {}
        } message: {
            Text("This removes the saved cookie from this Mac. It does not sign the account out anywhere.")
        }
    }
}

struct AccountAvatar: View {
    @ObservedObject var model: AppModel
    let account: RobloxAccount
    var size: CGFloat = 44

    var body: some View {
        Group {
            if let url = model.avatarURL(for: account), let image = NSImage(contentsOf: url) {
                Image(nsImage: image)
                    .resizable()
                    .interpolation(.high)
                    .scaledToFill()
            } else {
                ZStack {
                    LinearGradient(colors: [.brand, .brand2], startPoint: .topLeading, endPoint: .bottomTrailing)
                    Text(account.initials)
                        .font(.system(size: size * 0.34, weight: .bold, design: .rounded))
                        .foregroundStyle(.white)
                }
            }
        }
        .frame(width: size, height: size)
        .clipShape(Circle())
        .overlay(Circle().strokeBorder(Color.white.opacity(0.22), lineWidth: 1))
    }
}
