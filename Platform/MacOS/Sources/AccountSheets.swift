import AppKit
import SwiftUI
import UniformTypeIdentifiers
import WebKit

private struct SheetSurface: ViewModifier {
    func body(content: Content) -> some View {
        content
            .background(
                ZStack {
                    Color(red: 0.085, green: 0.085, blue: 0.125)
                    LinearGradient(
                        colors: [Color.brand.opacity(0.12), Color.clear],
                        startPoint: .topLeading,
                        endPoint: .center
                    )
                }
                .ignoresSafeArea()
            )
            .preferredColorScheme(.dark)
    }
}

extension View {
    func sheetSurface() -> some View {
        modifier(SheetSurface())
    }
}

// MARK: - Import cookie

struct ImportCookieSheet: View {
    @ObservedObject var model: AppModel
    @Environment(\.dismiss) private var dismiss

    @State private var cookieText = ""
    @State private var isWorking = false
    @State private var errorText: String?

    var body: some View {
        VStack(alignment: .leading, spacing: 13) {
            HStack(alignment: .top) {
                VStack(alignment: .leading, spacing: 3) {
                    Text("Import Cookie")
                        .font(.system(size: 18, weight: .bold, design: .rounded))
                    Text("Paste the account's .ROBLOSECURITY cookie to add it without logging in.")
                        .font(.system(size: 11.5))
                        .foregroundStyle(.secondary)
                }
                Spacer()
                Button {
                    dismiss()
                } label: {
                    Image(systemName: "xmark")
                        .font(.system(size: 10, weight: .bold))
                        .frame(width: 24, height: 24)
                        .background(Circle().fill(Color.white.opacity(0.08)))
                }
                .buttonStyle(.plain)
                .disabled(isWorking)
            }

            ZStack(alignment: .topLeading) {
                if cookieText.isEmpty {
                    Text("Paste cookie value or full Cookie header…")
                        .font(.system(size: 11.5, design: .monospaced))
                        .foregroundStyle(.secondary.opacity(0.65))
                        .padding(.top, 10)
                        .padding(.leading, 12)
                        .allowsHitTesting(false)
                }
                TextEditor(text: $cookieText)
                    .font(.system(size: 11.5, design: .monospaced))
                    .scrollContentBackground(.hidden)
                    .padding(6)
                    .frame(height: 104)
                    .background(Color.white.opacity(0.055))
            }
            .clipShape(RoundedRectangle(cornerRadius: 11, style: .continuous))
            .overlay(RoundedRectangle(cornerRadius: 11, style: .continuous).strokeBorder(Color.white.opacity(0.12), lineWidth: 1))

            if let errorText = errorText {
                HStack(alignment: .top, spacing: 6) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.system(size: 10.5))
                        .foregroundStyle(Color.dangerRed)
                    Text(errorText)
                        .font(.system(size: 11.5))
                        .foregroundStyle(Color.dangerRed.opacity(0.95))
                        .fixedSize(horizontal: false, vertical: true)
                }
            }

            Text("Raw value, `.ROBLOSECURITY=…` or a full `Cookie:` header all work. The cookie is stored locally in Application Support with 0600 permissions.")
                .font(.system(size: 10.5))
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)

            HStack(spacing: 10) {
                Spacer()
                Button("Cancel") { dismiss() }
                    .buttonStyle(.bordered)
                    .controlSize(.large)
                    .disabled(isWorking)
                Button {
                    importCookie()
                } label: {
                    HStack(spacing: 7) {
                        if isWorking { ProgressView().controlSize(.small) }
                        Text(isWorking ? "Checking…" : "Import Account")
                            .font(.system(size: 13, weight: .semibold))
                    }
                    .padding(.horizontal, 6)
                    .padding(.vertical, 3)
                }
                .buttonStyle(.borderedProminent)
                .tint(.brand)
                .controlSize(.large)
                .disabled(isWorking || cookieText.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty)
            }
        }
        .padding(20)
        .frame(width: 500)
        .sheetSurface()
    }

    private func importCookie() {
        guard !isWorking else { return }
        errorText = nil
        isWorking = true
        let raw = cookieText
        Task {
            do {
                let account = try await model.importAccount(cookieRaw: raw)
                model.showBanner("Added \(account.displayName) (@\(account.username)).", kind: .success)
                dismiss()
            } catch {
                errorText = (error as? LocalizedError)?.errorDescription ?? error.localizedDescription
                isWorking = false
            }
        }
    }
}

// MARK: - Launch account picker

struct LaunchAccountSheet: View {
    @ObservedObject var model: AppModel
    @Environment(\.dismiss) private var dismiss

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            HStack(alignment: .top, spacing: 10) {
                VStack(alignment: .leading, spacing: 3) {
                    Text("Launch Roblox as")
                        .font(.system(size: 18, weight: .bold, design: .rounded))
                    Text(model.hasActiveSpoof
                         ? "Pick an account to sign in with, or launch without one. Your spoof stays active."
                         : "Pick an account to sign in with, or launch without one.")
                        .font(.system(size: 11.5))
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
                Spacer(minLength: 8)
                Button {
                    dismiss()
                } label: {
                    Image(systemName: "xmark")
                        .font(.system(size: 10, weight: .bold))
                        .frame(width: 24, height: 24)
                        .background(Circle().fill(Color.white.opacity(0.08)))
                }
                .buttonStyle(.plain)
            }

            if model.accounts.isEmpty {
                VStack(spacing: 8) {
                    ZStack {
                        Circle().fill(Color.white.opacity(0.06)).frame(width: 54, height: 54)
                        Image(systemName: "person.crop.circle.badge.plus")
                            .font(.system(size: 22, weight: .medium))
                            .foregroundStyle(Color.brand2)
                    }
                    Text("No saved accounts")
                        .font(.system(size: 13, weight: .semibold))
                    Text("Add one from the Accounts tab, or launch Roblox without an account.")
                        .font(.system(size: 11))
                        .foregroundStyle(.secondary)
                        .multilineTextAlignment(.center)
                }
                .frame(maxWidth: .infinity)
                .padding(.vertical, 14)
            } else {
                ScrollView(showsIndicators: false) {
                    VStack(spacing: 8) {
                        ForEach(model.accounts) { account in
                            Button {
                                dismiss()
                                Task { await model.joinWithAccount(account) }
                            } label: {
                                HStack(spacing: 10) {
                                    AccountAvatar(model: model, account: account, size: 38)
                                    VStack(alignment: .leading, spacing: 1) {
                                        Text(account.displayName)
                                            .font(.system(size: 13, weight: .semibold))
                                            .foregroundStyle(.primary)
                                            .lineLimit(1)
                                        Text("@\(account.username)")
                                            .font(.system(size: 11, weight: .medium))
                                            .foregroundStyle(.secondary)
                                            .lineLimit(1)
                                    }
                                    Spacer(minLength: 8)
                                    Image(systemName: "play.fill")
                                        .font(.system(size: 10, weight: .bold))
                                        .foregroundStyle(Color.brand2)
                                }
                                .padding(10)
                                .contentShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
                                .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color.white.opacity(0.05)))
                                .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(Color.white.opacity(0.08), lineWidth: 1))
                            }
                            .buttonStyle(.plain)
                            .disabled(model.isLaunching || model.isJoiningAccount)
                        }
                    }
                    .padding(.vertical, 1)
                }
                .frame(maxHeight: 300)
            }

            Divider().overlay(Color.white.opacity(0.08))

            HStack(spacing: 10) {
                Button {
                    dismiss()
                    Task { await model.launchSpoofedRoblox() }
                } label: {
                    HStack(spacing: 6) {
                        Image(systemName: "play.fill").font(.system(size: 10, weight: .bold))
                        Text("Launch without an account").font(.system(size: 12.5, weight: .semibold))
                    }
                    .padding(.vertical, 3)
                }
                .buttonStyle(.bordered)
                .controlSize(.large)
                .disabled(model.isLaunching || model.isJoiningAccount)
                Spacer()
                Button("Cancel") { dismiss() }
                    .buttonStyle(.plain)
                    .foregroundStyle(.secondary)
                    .keyboardShortcut(.cancelAction)
            }
        }
        .padding(20)
        .frame(width: 430)
        .sheetSurface()
    }
}

// MARK: - Browser login

struct BrowserLoginSheet: View {
    @ObservedObject var model: AppModel
    @Environment(\.dismiss) private var dismiss

    @State private var isImporting = false
    @State private var errorText: String?
    @State private var cookieHandled = false

    var body: some View {
        VStack(spacing: 0) {
            HStack(alignment: .center, spacing: 10) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("Browser Login")
                        .font(.system(size: 17, weight: .bold, design: .rounded))
                    Text(errorText ?? (isImporting ? "Account found — adding it…" : "Sign in to Roblox below. The account is added automatically."))
                        .font(.system(size: 11.5))
                        .foregroundStyle(errorText != nil ? Color.dangerRed : Color.secondary)
                        .lineLimit(2)
                        .fixedSize(horizontal: false, vertical: true)
                }
                Spacer()
                if isImporting {
                    ProgressView().controlSize(.small)
                }
                Button("Cancel") { dismiss() }
                    .buttonStyle(.bordered)
                    .controlSize(.regular)
            }
            .padding(.horizontal, 16)
            .padding(.vertical, 11)

            Divider().overlay(Color.white.opacity(0.08))

            WebLoginView { cookie in
                guard !cookieHandled, !isImporting else { return }
                cookieHandled = true
                isImporting = true
                errorText = nil
                Task {
                    do {
                        let account = try await model.importAccount(cookieRaw: cookie)
                        model.showBanner("Added \(account.displayName) (@\(account.username)).", kind: .success)
                        dismiss()
                    } catch {
                        errorText = (error as? LocalizedError)?.errorDescription ?? error.localizedDescription
                        isImporting = false
                    }
                }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
            .background(Color(red: 0.04, green: 0.04, blue: 0.06))
        }
        .frame(width: 550, height: 630)
        .sheetSurface()
    }
}

struct WebLoginView: NSViewRepresentable {
    let onCookie: (String) -> Void

    func makeCoordinator() -> Coordinator {
        Coordinator(onCookie: onCookie)
    }

    func makeNSView(context: Context) -> WKWebView {
        let configuration = WKWebViewConfiguration()
        configuration.websiteDataStore = .nonPersistent()
        let webView = WKWebView(frame: .zero, configuration: configuration)
        webView.navigationDelegate = context.coordinator
        webView.load(URLRequest(url: URL(string: "https://www.roblox.com/login")!))
        context.coordinator.startPolling(webView: webView)
        return webView
    }

    func updateNSView(_ nsView: WKWebView, context: Context) {}

    static func dismantleNSView(_ nsView: WKWebView, coordinator: Coordinator) {
        coordinator.stopPolling()
    }

    final class Coordinator: NSObject, WKNavigationDelegate {
        let onCookie: (String) -> Void
        private var timer: Timer?
        private var lastReported: String?

        init(onCookie: @escaping (String) -> Void) {
            self.onCookie = onCookie
        }

        func startPolling(webView: WKWebView) {
            stopPolling()
            let store = webView.configuration.websiteDataStore.httpCookieStore
            let timer = Timer(timeInterval: 0.8, repeats: true) { [weak self] _ in
                store.getAllCookies { cookies in
                    guard let self = self else { return }
                    guard let cookie = cookies.first(where: {
                        $0.name == ".ROBLOSECURITY" &&
                        $0.domain.contains("roblox.com") &&
                        $0.value.count >= 20
                    }) else { return }
                    DispatchQueue.main.async {
                        guard self.lastReported != cookie.value else { return }
                        self.lastReported = cookie.value
                        self.onCookie(cookie.value)
                    }
                }
            }
            RunLoop.main.add(timer, forMode: .common)
            self.timer = timer
        }

        func stopPolling() {
            timer?.invalidate()
            timer = nil
        }
    }
}

// MARK: - Settings

struct SettingsSheet: View {
    @ObservedObject var model: AppModel
    @Binding var isPresented: Bool

    var body: some View {
        VStack(alignment: .leading, spacing: 15) {
            HStack {
                Text("Settings")
                    .font(.system(size: 17, weight: .bold, design: .rounded))
                Spacer()
                Button("Done") { isPresented = false }
                    .keyboardShortcut(.defaultAction)
            }

            VStack(alignment: .leading, spacing: 7) {
                Text("Extra dylib (optional)")
                    .font(.system(size: 12, weight: .semibold))
                Text("Loaded alongside WraithSpoofer.dylib in the same Roblox process. Leave empty for a plain spoofed launch.")
                    .font(.system(size: 11))
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                HStack(spacing: 8) {
                    TextField("Path to another .dylib", text: Binding(
                        get: { model.extraDylibPath },
                        set: { model.setExtraDylibPath($0) }
                    ))
                    .textFieldStyle(.roundedBorder)
                    .font(.system(size: 11.5, design: .monospaced))
                    Button("Choose…") { chooseDylib() }
                }
                if !model.extraDylibExists {
                    Text("That file doesn't exist right now, so it will be skipped on launch.")
                        .font(.system(size: 11))
                        .foregroundStyle(Color.warningAmber)
                }
                if model.hasDetectedExtraDylib {
                    let detected = AppModel.detectedExtraDylibPath() ?? ""
                    HStack(spacing: 8) {
                        Text("Opiumware native dylib detected in Roblox.")
                            .font(.system(size: 11))
                            .foregroundStyle(.secondary)
                        Spacer()
                        if model.extraDylibPath == detected {
                            Button("Clear") { model.setExtraDylibPath("") }
                                .controlSize(.small)
                        } else {
                            Button("Use It") { model.setExtraDylibPath(detected) }
                                .controlSize(.small)
                        }
                    }
                }
            }

            Divider().overlay(Color.white.opacity(0.08))

            VStack(alignment: .leading, spacing: 8) {
                Text("Files")
                    .font(.system(size: 12, weight: .semibold))
                Text("State, account cookies, avatars, logs and Roblox backups live in ~/Library/Application Support/Wraith Spoofer.")
                    .font(.system(size: 11))
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                HStack(spacing: 8) {
                    Button("Show Data Folder") { model.revealDataFolder() }
                    Button("Show Backups") { model.revealBackupsFolder() }
                    Spacer()
                }
            }

            Spacer(minLength: 0)
        }
        .padding(20)
        .frame(width: 520, height: 340)
        .sheetSurface()
    }

    private func chooseDylib() {
        let panel = NSOpenPanel()
        panel.title = "Choose a dylib to load alongside WraithSpoofer"
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        panel.canChooseFiles = true
        panel.allowedContentTypes = [UTType(filenameExtension: "dylib") ?? .data]
        if panel.runModal() == .OK, let url = panel.url {
            model.setExtraDylibPath(url.path)
        }
    }
}
