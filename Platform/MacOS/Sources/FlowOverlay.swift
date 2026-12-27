import SwiftUI

struct FlowOverlay: View {
    @ObservedObject var model: AppModel
    let flow: FlowState

    var body: some View {
        ZStack {
            Color.black.opacity(0.48).ignoresSafeArea()
            switch flow.phase {
            case .running:
                runningPanel
            case .success:
                if flow.kind == .spoof {
                    successPanel
                } else {
                    runningPanel
                }
            case .failed:
                failedPanel
            }
        }
        .transition(.opacity)
        .zIndex(50)
    }

    // MARK: - Running

    private var runningPanel: some View {
        FrostedPanel(width: 470, padding: 22) {
            VStack(spacing: 14) {
                ZStack {
                    Circle().stroke(Color.white.opacity(0.10), lineWidth: 9)
                    Circle()
                        .trim(from: 0, to: max(0.001, flow.progress))
                        .stroke(
                            AngularGradient(colors: [.brand, .brand2, .brand], center: .center),
                            style: StrokeStyle(lineWidth: 9, lineCap: .round)
                        )
                        .rotationEffect(.degrees(-90))
                        .animation(.easeInOut(duration: 0.3), value: flow.progress)
                    VStack(spacing: 1) {
                        Text("\(Int((flow.progress * 100).rounded()))%")
                            .font(.system(size: 24, weight: .bold, design: .rounded))
                        Text(flow.kind == .spoof ? "SPOOFING" : "REVERTING")
                            .font(.system(size: 8, weight: .bold))
                            .tracking(1.1)
                            .foregroundStyle(.secondary)
                    }
                }
                .frame(width: 118, height: 118)

                VStack(spacing: 3) {
                    Text(flow.title)
                        .font(.system(size: 18, weight: .bold, design: .rounded))
                    Text(flow.kind == .spoof ? "Applying a new machine identity to Roblox." : "Putting your real machine values back.")
                        .font(.system(size: 11.5))
                        .foregroundStyle(.secondary)
                }

                logsView
            }
        }
    }

    private var logsView: some View {
        ScrollViewReader { proxy in
            ScrollView(showsIndicators: false) {
                VStack(alignment: .leading, spacing: 9) {
                    ForEach(flow.logs) { item in
                        FlowLogRow(item: item).id(item.id)
                    }
                }
                .padding(12)
                .frame(maxWidth: .infinity, alignment: .leading)
            }
            .frame(height: 212)
            .background(RoundedRectangle(cornerRadius: 14, style: .continuous).fill(Color.black.opacity(0.22)))
            .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(Color.white.opacity(0.08), lineWidth: 1))
            .onChange(of: flow.logs.count) { _, _ in
                if let last = flow.logs.last {
                    withAnimation(.easeOut(duration: 0.2)) {
                        proxy.scrollTo(last.id, anchor: .bottom)
                    }
                }
            }
        }
    }

    // MARK: - Success

    private var successPanel: some View {
        FrostedPanel(width: 420, padding: 26) {
            VStack(spacing: 14) {
                ZStack {
                    Circle().fill(Color.successGreen.opacity(0.13)).frame(width: 106, height: 106)
                    Circle().fill(Color.successGreen.opacity(0.20)).frame(width: 88, height: 88)
                    Circle()
                        .fill(
                            LinearGradient(
                                colors: [Color(red: 0.32, green: 0.92, blue: 0.62), Color(red: 0.13, green: 0.71, blue: 0.46)],
                                startPoint: .topLeading,
                                endPoint: .bottomTrailing
                            )
                        )
                        .frame(width: 68, height: 68)
                        .shadow(color: Color.successGreen.opacity(0.55), radius: 16, x: 0, y: 0)
                    Image(systemName: "checkmark")
                        .font(.system(size: 30, weight: .heavy))
                        .foregroundStyle(.white)
                }

                VStack(spacing: 4) {
                    Text("Spoof successful")
                        .font(.system(size: 22, weight: .bold, design: .rounded))
                    Text("Launch Roblox now?")
                        .font(.system(size: 13))
                        .foregroundStyle(.secondary)
                }

                if let active = model.activeSpoof {
                    VStack(spacing: 6) {
                        summaryLine("MAC Address", active.identity.macAddress)
                        summaryLine("Machine GUID", active.identity.hardwareUUID)
                        summaryLine("Serial Number", active.identity.serial)
                        if model.advancedHardwareEnabled {
                            summaryLine("CPU", HardwareCatalog.brandString(company: active.identity.hardware.cpu.company, model: active.identity.hardware.cpu.model))
                            summaryLine("GPU", HardwareCatalog.brandString(company: active.identity.hardware.gpu.company, model: active.identity.hardware.gpu.model))
                        }
                    }
                    .padding(11)
                    .frame(maxWidth: .infinity)
                    .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color.white.opacity(0.055)))
                    .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(Color.white.opacity(0.08), lineWidth: 1))
                }

                HStack(spacing: 10) {
                    Button {
                        model.requestSpoofedLaunch()
                    } label: {
                        HStack(spacing: 7) {
                            if model.isLaunching {
                                ProgressView().controlSize(.small)
                            } else {
                                Image(systemName: "play.fill").font(.system(size: 11, weight: .bold))
                            }
                            Text(model.isLaunching ? "Launching…" : "Launch Roblox")
                                .font(.system(size: 13, weight: .semibold))
                        }
                        .frame(maxWidth: .infinity)
                        .padding(.vertical, 4)
                    }
                    .buttonStyle(.borderedProminent)
                    .tint(.brand)
                    .controlSize(.large)
                    .disabled(model.isLaunching)

                    Button {
                        model.dismissFlow()
                    } label: {
                        Text("Finish")
                            .font(.system(size: 13, weight: .semibold))
                            .frame(width: 82)
                            .padding(.vertical, 4)
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.large)
                }
            }
        }
    }

    private func summaryLine(_ label: String, _ value: String) -> some View {
        HStack(spacing: 8) {
            Text(label)
                .font(.system(size: 10.5))
                .foregroundStyle(.secondary)
            Spacer(minLength: 4)
            Text(value)
                .font(.system(size: 10.5, weight: .medium, design: .monospaced))
                .lineLimit(1)
                .minimumScaleFactor(0.72)
                .foregroundStyle(.primary.opacity(0.92))
        }
    }

    // MARK: - Failed

    private var failedPanel: some View {
        FrostedPanel(width: 420, padding: 24) {
            VStack(spacing: 14) {
                ZStack {
                    Circle().fill(Color.dangerRed.opacity(0.15)).frame(width: 88, height: 88)
                    Image(systemName: "xmark")
                        .font(.system(size: 28, weight: .heavy))
                        .foregroundStyle(Color.dangerRed)
                }
                VStack(spacing: 5) {
                    Text(flow.kind == .spoof ? "Spoof failed" : "Revert failed")
                        .font(.system(size: 19, weight: .bold, design: .rounded))
                    Text(flow.errorMessage ?? "Something went wrong.")
                        .font(.system(size: 11.5))
                        .foregroundStyle(.secondary)
                        .multilineTextAlignment(.center)
                        .fixedSize(horizontal: false, vertical: true)
                }
                Button("Close") {
                    model.dismissFlow()
                }
                .buttonStyle(.borderedProminent)
                .tint(.brand)
                .controlSize(.large)
                .keyboardShortcut(.defaultAction)
            }
        }
    }
}

private struct FlowLogRow: View {
    let item: FlowLogItem

    var body: some View {
        HStack(alignment: .top, spacing: 9) {
            Group {
                switch item.state {
                case .running:
                    ProgressView()
                        .controlSize(.small)
                        .scaleEffect(0.62)
                case .done:
                    Image(systemName: "checkmark.circle.fill")
                        .font(.system(size: 13, weight: .semibold))
                        .foregroundStyle(Color.successGreen)
                case .failed:
                    Image(systemName: "xmark.octagon.fill")
                        .font(.system(size: 13, weight: .semibold))
                        .foregroundStyle(Color.dangerRed)
                }
            }
            .frame(width: 16, height: 16)

            VStack(alignment: .leading, spacing: 2) {
                Text(item.text)
                    .font(.system(size: 12, weight: .medium))
                    .foregroundStyle(.primary.opacity(item.state == .running ? 0.72 : 0.94))
                if let detail = item.detail, !detail.isEmpty {
                    Text(detail)
                        .font(.system(size: 10.5, weight: .regular, design: .monospaced))
                        .foregroundStyle(item.state == .failed ? Color.dangerRed.opacity(0.95) : Color.secondary)
                        .lineLimit(3)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            Spacer(minLength: 0)
        }
    }
}

struct SpoofWarningOverlay: View {
    @ObservedObject var model: AppModel
    @State private var acknowledged = false

    var body: some View {
        ZStack {
            Color.black.opacity(0.46).ignoresSafeArea()
            FrostedPanel(width: 410, padding: 22) {
                VStack(spacing: 12) {
                    ZStack {
                        Circle().fill(Color.warningAmber.opacity(0.16)).frame(width: 58, height: 58)
                        Image(systemName: "exclamationmark.triangle.fill")
                            .font(.system(size: 22, weight: .bold))
                            .foregroundStyle(Color.warningAmber)
                    }
                    VStack(spacing: 5) {
                        Text("Before you spoof")
                            .font(.system(size: 19, weight: .bold, design: .rounded))
                        Text("Roblox will see the new values. A hard restart reverts every change until you spoof again.")
                            .font(.system(size: 11.5))
                            .foregroundStyle(.secondary)
                            .multilineTextAlignment(.center)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                    CheckboxToggle(
                        isOn: acknowledged,
                        title: "I know that a hard restart will revert every changes"
                    ) {
                        acknowledged.toggle()
                    }
                    .padding(.horizontal, 11)
                    .padding(.vertical, 9)
                    .background(
                        RoundedRectangle(cornerRadius: 12, style: .continuous)
                            .fill(Color.warningAmber.opacity(0.085))
                    )
                    .overlay(
                        RoundedRectangle(cornerRadius: 12, style: .continuous)
                            .strokeBorder(Color.warningAmber.opacity(0.32), lineWidth: 1)
                    )
                    HoldButton(
                        title: "Spoof Now",
                        subtitle: acknowledged ? "Press and hold for 3 seconds" : "Check the box above first",
                        systemImage: "wand.and.stars",
                        enabled: acknowledged,
                        duration: 3
                    ) {
                        model.showSpoofWarning = false
                        Task { await model.startSpoofFlow() }
                    }
                    Button("Cancel") {
                        model.showSpoofWarning = false
                    }
                    .buttonStyle(.plain)
                    .font(.system(size: 12, weight: .medium))
                    .foregroundStyle(.secondary)
                    .padding(.top, 2)
                }
            }
        }
        .transition(.opacity)
        .zIndex(40)
    }
}

struct ReSpoofConfirmOverlay: View {
    @ObservedObject var model: AppModel

    var body: some View {
        ZStack {
            Color.black.opacity(0.46).ignoresSafeArea()
            FrostedPanel(width: 390, padding: 22) {
                VStack(spacing: 12) {
                    ZStack {
                        Circle().fill(Color.brand.opacity(0.16)).frame(width: 58, height: 58)
                        Image(systemName: "arrow.triangle.2.circlepath")
                            .font(.system(size: 22, weight: .bold))
                            .foregroundStyle(Color.brand2)
                    }
                    VStack(spacing: 5) {
                        Text("You already spoofed")
                            .font(.system(size: 19, weight: .bold, design: .rounded))
                        Text("Do you want to spoof again? This replaces your current spoof with a brand-new identity.")
                            .font(.system(size: 11.5))
                            .foregroundStyle(.secondary)
                            .multilineTextAlignment(.center)
                            .fixedSize(horizontal: false, vertical: true)
                    }
                    HoldButton(
                        title: "Yes, Spoof",
                        subtitle: "Press and hold for 3 seconds",
                        systemImage: "checkmark",
                        enabled: true,
                        duration: 3
                    ) {
                        model.showReSpoofConfirm = false
                        Task { await model.startSpoofFlow() }
                    }
                    Button("Cancel") {
                        model.showReSpoofConfirm = false
                    }
                    .buttonStyle(.plain)
                    .font(.system(size: 12, weight: .medium))
                    .foregroundStyle(.secondary)
                    .padding(.top, 2)
                }
            }
        }
        .transition(.opacity)
        .zIndex(40)
    }
}
