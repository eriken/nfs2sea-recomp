import SwiftUI
import AppKit
import UniformTypeIdentifiers

enum LauncherVideoMode: Int {
    case original = 1, enhance, enhance2x, native

    var backendValue: String {
        switch self {
        case .original: return "original"
        case .enhance: return "enhance"
        case .enhance2x: return "enhance-2x"
        case .native: return "native"
        }
    }

    static var initialSelection: Int {
        let defaults = UserDefaults.standard
        if let saved = defaults.object(forKey: "videoMode") as? Int,
           let mode = Self(rawValue: saved) { return mode.rawValue }
        if defaults.bool(forKey: "fullscreen") { return Self.native.rawValue }
        return Self(rawValue: defaults.integer(forKey: "renderScale"))?.rawValue ?? Self.original.rawValue
    }
}

@MainActor
final class LauncherModel: ObservableObject {
    @Published var iso: URL?
    @Published var busy = false
    @Published var confirmTournamentReset = false
    @Published var confirmGameFilesRemoval = false
    @Published var gameFilesInstalled = false
    @Published var needsBuild = false
    @Published var status = "Choose your game disc image to begin."
    @Published var error: String?
    @Published var needsTools = false

    let library = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("NFS2SEA", isDirectory: true)
    // Must match default_assets_root() in backend.py.
    let gameFiles = FileManager.default.homeDirectoryForCurrentUser
        .appendingPathComponent("Games/NFS2SEA", isDirectory: true)

    private static let readyStatus = "Ready to launch."
    private static let buildStatus = "Your game is built from the disc before it starts. This takes a few minutes."

    init() {
        if let path = UserDefaults.standard.string(forKey: "gameIconPath"), let image = NSImage(contentsOfFile: path) {
            NSApp.applicationIconImage = image
        }
        if let path = UserDefaults.standard.string(forKey: "lastISO"), FileManager.default.fileExists(atPath: path) {
            iso = URL(fileURLWithPath: path)
            status = Self.readyStatus
        }
        refreshGameFiles()
    }

    var gameRunning: Bool {
        busy && status == "Running Need for Speed II SE…"
    }

    func activateRunningGame() {
        guard gameRunning,
              let game = NSRunningApplication.runningApplications(withBundleIdentifier: "io.github.eriken.nfs2sea-game").first,
              !game.isTerminated else { return }
        // Keep the launcher window available in the app switcher while the
        // explicit button brings the running game forward.
        game.activate(options: [.activateAllWindows])
    }

    func chooseISO() {
        let picker = NSOpenPanel()
        picker.title = "Choose your Need for Speed II SE disc image"
        picker.prompt = "Choose image"
        picker.allowedContentTypes = ["iso", "cue", "bin"].compactMap { UTType(filenameExtension: $0) }
        picker.allowsMultipleSelection = false
        picker.canChooseDirectories = false
        if picker.runModal() == .OK, let selected = picker.url {
            iso = selected
            error = nil
            needsBuild = false
            status = Self.readyStatus
            UserDefaults.standard.set(selected.path, forKey: "lastISO")
            refreshLaunchState()
        }
    }

    func launch(videoMode: Int, widescreen: Bool, disableIdleDemo: Bool, skipIntro: Bool) {
        runBackend(videoMode: videoMode, widescreen: widescreen,
                   disableIdleDemo: disableIdleDemo, skipIntro: skipIntro)
    }

    func resetTournamentProgress() {
        runBackend(resetTournament: true)
    }

    func removeGameFiles() {
        runBackend(removeGameFiles: true)
    }

    func refreshGameFiles() {
        gameFilesInstalled = FileManager.default.fileExists(atPath: gameFiles.path)
        refreshLaunchState()
    }

    /// Ask the backend whether Launch must import or build first, without changing game data.
    func refreshLaunchState() {
        guard let iso, !busy, let resources = Bundle.main.resourceURL else { return }
        let library = library
        Task.detached { [self] in
            let task = Process()
            let pipe = Pipe()
            task.executableURL = URL(fileURLWithPath: "/usr/bin/python3")
            task.arguments = [resources.appendingPathComponent("backend.py").path, "--check",
                              "--image", iso.path, "--resources", resources.path, "--cache-root", library.path]
            task.standardOutput = pipe
            task.standardError = FileHandle.nullDevice
            // Without Command Line Tools there is no Python; keep the plain Launch label.
            guard (try? task.run()) != nil else { return }
            let output = String(decoding: pipe.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
            task.waitUntilExit()
            guard task.terminationStatus == 0, output.contains("STATE: ") else { return }
            let build = output.contains("STATE: build")
            await MainActor.run {
                guard self.iso == iso, !self.busy else { return }
                self.needsBuild = build
                if self.error == nil, self.status == Self.readyStatus || self.status == Self.buildStatus {
                    self.status = build ? Self.buildStatus : Self.readyStatus
                }
            }
        }
    }

    private func runBackend(videoMode: Int = 1, widescreen: Bool = false,
                            disableIdleDemo: Bool = false, skipIntro: Bool = false, resetTournament: Bool = false,
                            removeGameFiles: Bool = false) {
        guard !busy, let resources = Bundle.main.resourceURL else { return }
        guard removeGameFiles || iso != nil else { return }
        let iso = iso
        busy = true
        error = nil
        needsTools = false
        status = removeGameFiles ? "Removing game files…"
            : resetTournament ? "Resetting Tournament progress…" : "Preparing to launch…"
        let library = library
        Task.detached { [self] in
            let tools = Process()
            tools.executableURL = URL(fileURLWithPath: "/usr/bin/xcode-select")
            tools.arguments = ["-p"]
            tools.standardOutput = FileHandle.nullDevice
            tools.standardError = FileHandle.nullDevice
            do {
                if !resetTournament && !removeGameFiles {
                    try tools.run()
                    tools.waitUntilExit()
                    if tools.terminationStatus != 0 {
                        await MainActor.run {
                            self.needsTools = true
                            self.error = "Apple’s Command Line Tools are needed to prepare your game. Install them, then press Launch again."
                            self.status = "One-time setup required."
                            self.busy = false
                        }
                        return
                    }
                }
                let task = Process()
                let pipe = Pipe()
                task.executableURL = URL(fileURLWithPath: "/usr/bin/python3")
                task.arguments = [resources.appendingPathComponent("backend.py").path,
                                  "--resources", resources.path, "--cache-root", library.path]
                if removeGameFiles {
                    task.arguments?.append("--remove-game-files")
                } else if let iso {
                    task.arguments? += ["--image", iso.path, "--video-mode",
                                        (LauncherVideoMode(rawValue: videoMode) ?? .original).backendValue]
                }
                if resetTournament { task.arguments?.append("--reset-tournament") }
                if widescreen { task.arguments?.append("--widescreen") }
                if disableIdleDemo { task.arguments?.append("--disable-idle-demo") }
                if skipIntro { task.arguments?.append("--skip-intro") }
                task.standardOutput = pipe
                task.standardError = pipe
                try task.run()
                var pending = ""
                while true {
                    let data = pipe.fileHandleForReading.availableData
                    if data.isEmpty { break }
                    pending += String(decoding: data, as: UTF8.self)
                    while let newline = pending.firstIndex(of: "\n") {
                        let line = String(pending[..<newline])
                        pending.removeSubrange(...newline)
                        await MainActor.run {
                            if line.hasPrefix("ICON: "), let image = NSImage(contentsOfFile: String(line.dropFirst(6))) {
                                NSApp.applicationIconImage = image
                                UserDefaults.standard.set(String(line.dropFirst(6)), forKey: "gameIconPath")
                            }
                            if line.hasPrefix("STATUS: ") {
                                self.status = String(line.dropFirst(8))
                            }
                            if line.hasPrefix("ERROR: ") { self.error = String(line.dropFirst(7)) }
                        }
                    }
                }
                task.waitUntilExit()
                await MainActor.run {
                    self.busy = false
                    self.refreshGameFiles()
                    NSApp.unhide(nil)
                    NSApp.activate(ignoringOtherApps: true)
                    if task.terminationStatus != 0 && self.error == nil {
                        self.error = removeGameFiles ? "The game files could not be removed. Open the log for details."
                            : resetTournament ? "Tournament progress could not be reset. Open the log for details."
                            : "The game could not be prepared. Open the log for details."
                    }
                }
            } catch {
                await MainActor.run {
                    self.error = error.localizedDescription
                    self.busy = false
                    self.refreshGameFiles()
                }
            }
        }
    }

    func installTools() {
        let task = Process()
        task.executableURL = URL(fileURLWithPath: "/usr/bin/xcode-select")
        task.arguments = ["--install"]
        try? task.run()
    }

    func openLog() {
        NSWorkspace.shared.open(library.appendingPathComponent("launcher.log"))
    }
}

private let launcherAccent = Color(red: 1.0, green: 0.47, blue: 0.26)
private let launcherMuted = Color(red: 0.65, green: 0.69, blue: 0.75)

private struct LaunchButtonStyle: ButtonStyle {
    @Environment(\.isEnabled) private var isEnabled

    func makeBody(configuration: Configuration) -> some View {
        configuration.label
            .foregroundStyle(isEnabled ? .black : launcherMuted)
            .frame(maxWidth: .infinity, minHeight: 40)
            .background(isEnabled ? launcherAccent.opacity(configuration.isPressed ? 0.8 : 1) : .white.opacity(0.08),
                        in: RoundedRectangle(cornerRadius: 10))
            .contentShape(RoundedRectangle(cornerRadius: 10))
    }
}

private struct CircuitBackdrop: View {
    var body: some View {
        Canvas { context, size in
            func point(_ x: CGFloat, _ y: CGFloat) -> CGPoint {
                CGPoint(x: size.width * x, y: size.height * y)
            }

            var grid = Path()
            for row in 0..<12 {
                let y = CGFloat(row) / 11
                grid.move(to: point(0, y))
                grid.addLine(to: point(1, y))
            }
            for column in 0..<12 {
                let x = CGFloat(column) / 11
                grid.move(to: point(x, 0))
                grid.addLine(to: point(x, 1))
            }
            context.stroke(grid, with: .color(.white.opacity(0.06)), lineWidth: 1)

            var track = Path()
            track.move(to: point(0.19, 0.68))
            track.addCurve(to: point(0.22, 0.40), control1: point(0.07, 0.63), control2: point(0.09, 0.44))
            track.addLine(to: point(0.46, 0.31))
            track.addQuadCurve(to: point(0.54, 0.21), control: point(0.53, 0.29))
            track.addQuadCurve(to: point(0.80, 0.20), control: point(0.62, 0.08))
            track.addCurve(to: point(0.87, 0.46), control1: point(0.96, 0.29), control2: point(0.94, 0.36))
            track.addQuadCurve(to: point(0.74, 0.56), control: point(0.84, 0.52))
            track.addQuadCurve(to: point(0.68, 0.74), control: point(0.67, 0.62))
            track.addCurve(to: point(0.42, 0.80), control1: point(0.70, 0.90), control2: point(0.52, 0.91))
            track.addLine(to: point(0.19, 0.68))
            track.closeSubpath()

            for width in [CGFloat(26), 16, 8] {
                context.stroke(track, with: .color(launcherAccent.opacity(0.08)),
                               style: StrokeStyle(lineWidth: width, lineCap: .round, lineJoin: .round))
            }
            context.stroke(track, with: .color(launcherAccent.opacity(0.72)),
                           style: StrokeStyle(lineWidth: 2, lineCap: .round, lineJoin: .round))
        }
        .accessibilityHidden(true)
    }
}

struct LauncherView: View {
    @AppStorage("widescreen") private var widescreen = false
    @AppStorage("videoMode") private var videoMode = LauncherVideoMode.initialSelection
    @AppStorage("disableIdleDemo") private var disableIdleDemo = false
    @AppStorage("skipIntro") private var skipIntro = false
    @StateObject private var model = LauncherModel()

    private var selectedModeDescription: String {
        switch LauncherVideoMode(rawValue: videoMode) ?? .original {
        case .original: return "Original rendering resolution in a compact window."
        case .enhance: return "Sharper rendering in a larger window."
        case .enhance2x: return "Sharper rendering in the largest windowed mode."
        case .native: return "Fullscreen at your display’s native resolution."
        }
    }

    var body: some View {
        HStack(alignment: .top, spacing: 0) {
            playPanel
                .frame(width: 464)
                .frame(maxHeight: .infinity)
            Rectangle()
                .fill(.white.opacity(0.08))
                .frame(width: 1)
                .accessibilityHidden(true)
            settings
                .frame(width: 482)
        }
        .fixedSize(horizontal: true, vertical: true)
        .background(Color(red: 0.071, green: 0.082, blue: 0.106))
        .foregroundStyle(.white)
        .tint(launcherAccent)
        .preferredColorScheme(.dark)
        .alert("Reset Tournament progress?", isPresented: $model.confirmTournamentReset) {
            Button("Cancel", role: .cancel) {}
            Button("Reset Tournament", role: .destructive) { model.resetTournamentProgress() }
        } message: {
            Text("Your next Tournament starts from the first track with standings cleared. Your car and opponent setup are kept. Single Race and Knockout progress are unchanged.")
        }
        .alert("Remove game files?", isPresented: $model.confirmGameFilesRemoval) {
            Button("Cancel", role: .cancel) {}
            Button("Remove Game Files", role: .destructive) { model.removeGameFiles() }
        } message: {
            Text("This permanently deletes the game files imported from your disc in ~/Games/NFS2SEA. Your saves, settings and screenshots are kept. The files are imported again from your disc image the next time you launch.")
        }
    }

    private var playPanel: some View {
        VStack(alignment: .leading, spacing: 16) {
            Text("Need for Speed II SE")
                .font(.system(size: 42, weight: .black, design: .default))
                .tracking(-1.8)
                .lineLimit(1)
                .minimumScaleFactor(0.9)
                .accessibilityAddTraits(.isHeader)

            CircuitBackdrop()
                .frame(height: 178)
                .padding(.horizontal, -25)

            Spacer(minLength: 0)

            VStack(alignment: .leading, spacing: 9) {
                HStack(spacing: 9) {
                    Image(systemName: "opticaldisc")
                        .foregroundStyle(launcherAccent)
                        .accessibilityHidden(true)
                    Text(model.iso?.lastPathComponent ?? "No disc image selected")
                        .font(.callout)
                        .lineLimit(1)
                        .truncationMode(.middle)
                        .help(model.iso?.lastPathComponent ?? "Choose an ISO or CUE/BIN image to play.")
                    Spacer(minLength: 0)
                }
                if model.iso != nil {
                    Button("Change Disc…") { model.chooseISO() }
                        .controlSize(.small)
                        .disabled(model.busy)
                }
            }
            .padding(12)
            .background(.black.opacity(0.26), in: RoundedRectangle(cornerRadius: 10))

            primaryAction
                .buttonStyle(LaunchButtonStyle())
                .keyboardShortcut(.defaultAction)
        }
        .padding(25)
        .background(
            LinearGradient(colors: [Color(red: 0.21, green: 0.10, blue: 0.08),
                                    Color(red: 0.09, green: 0.09, blue: 0.13),
                                    Color(red: 0.065, green: 0.073, blue: 0.097)],
                           startPoint: .topLeading, endPoint: .bottomTrailing)
        )
    }

    private var primaryAction: some View {
        let title = model.gameRunning ? "Return to Game" : model.iso == nil ? "Choose Disc Image…"
            : model.needsBuild ? "Build & Launch" : "Launch"
        let icon = model.iso == nil ? "opticaldisc" : "play.fill"
        return Button {
            if model.gameRunning {
                model.activateRunningGame()
            } else if model.iso == nil {
                model.chooseISO()
            } else {
                model.launch(videoMode: videoMode, widescreen: widescreen,
                             disableIdleDemo: disableIdleDemo, skipIntro: skipIntro)
            }
        } label: {
            Label(title, systemImage: icon)
                .font(.system(size: 15, weight: .bold))
        }
        .disabled(model.busy && !model.gameRunning)
    }

    private var settings: some View {
        VStack(alignment: .leading, spacing: 22) {
            VStack(alignment: .leading, spacing: 12) {
                Text("Display")
                    .font(.title2.bold())
                    .accessibilityAddTraits(.isHeader)
                Picker("Video mode", selection: $videoMode) {
                    Text("Original").tag(1)
                    Text("Enhance").tag(2)
                    Text("Enhance 2x").tag(3)
                    Text("Native").tag(4)
                }
                .pickerStyle(.segmented)
                .labelsHidden()
                VStack(alignment: .leading, spacing: 4) {
                    Text(selectedModeDescription)
                        .font(.callout)
                        .foregroundStyle(launcherMuted)
                    Text("Option–Return toggles fullscreen during play.")
                        .font(.caption)
                        .foregroundStyle(launcherMuted)
                }
                VStack(alignment: .leading, spacing: 4) {
                    Toggle("Widescreen races", isOn: $widescreen)
                    Text("Wider view while racing. Menus keep their original 4:3 layout.")
                        .font(.caption)
                        .foregroundStyle(launcherMuted)
                }
            }
            .disabled(model.busy)

            Divider()

            VStack(alignment: .leading, spacing: 12) {
                Text("Startup")
                    .font(.title2.bold())
                    .accessibilityAddTraits(.isHeader)
                Toggle("Skip intro on launch", isOn: $skipIntro)
                Toggle("Disable idle demo", isOn: $disableIdleDemo)
            }
            .disabled(model.busy)

            Divider()

            HStack(spacing: 10) {
                Button("Reset Tournament Progress…") { model.confirmTournamentReset = true }
                    .disabled(model.iso == nil || model.busy)
                Button("Remove Game Files…") { model.confirmGameFilesRemoval = true }
                    .disabled(!model.gameFilesInstalled || model.busy)
                    .help("Delete the game files imported from your disc. Saves are kept.")
            }

            statusPanel
        }
        .padding(26)
    }

    private var statusPanel: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(spacing: 10) {
                if model.busy && !model.gameRunning {
                    ProgressView().controlSize(.small)
                } else {
                    Image(systemName: model.error != nil ? "exclamationmark.circle" :
                            model.gameRunning ? "play.circle" : model.iso == nil ? "info.circle" : "checkmark.circle")
                        .foregroundStyle(launcherAccent)
                        .accessibilityHidden(true)
                }
                Text(model.status)
                    .font(.callout.weight(.medium))
                    .fixedSize(horizontal: false, vertical: true)
            }
            if let error = model.error {
                Text(error)
                    .font(.callout)
                    .foregroundStyle(Color(red: 1, green: 0.62, blue: 0.53))
                    .fixedSize(horizontal: false, vertical: true)
                    .textSelection(.enabled)
                HStack {
                    if model.needsTools {
                        Button("Install Build Tools…") { model.installTools() }
                    }
                    Button("Open Log") { model.openLog() }
                }
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .padding(12)
        .background(.white.opacity(0.055), in: RoundedRectangle(cornerRadius: 10))
    }
}

@main
struct NFS2SEALauncher: App {
    private var windowTitle: String {
        guard let url = Bundle.main.url(forResource: "release", withExtension: "json"),
              let data = try? Data(contentsOf: url),
              let release = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              let version = release["version"] as? String else { return "Need for Speed II SE" }
        return "Need for Speed II SE · \(version)"
    }

    var body: some Scene {
        Window(windowTitle, id: "launcher") { LauncherView() }
            .windowResizability(.contentSize)
    }
}
