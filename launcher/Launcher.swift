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
    @Published var status = "Choose your game disc image to begin."
    @Published var error: String?
    @Published var needsTools = false
    @Published var gameIcon: NSImage?

    let library = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("NFS2SEA", isDirectory: true)

    init() {
        if let path = UserDefaults.standard.string(forKey: "gameIconPath"), let image = NSImage(contentsOfFile: path) {
            gameIcon = image
            NSApp.applicationIconImage = image
        }
        if let path = UserDefaults.standard.string(forKey: "lastISO"), FileManager.default.fileExists(atPath: path) {
            iso = URL(fileURLWithPath: path)
            status = "Ready to launch."
        }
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
            status = "Ready to launch."
            UserDefaults.standard.set(selected.path, forKey: "lastISO")
        }
    }

    func launch(videoMode: Int, widescreen: Bool, disableIdleDemo: Bool, skipIntro: Bool) {
        runBackend(videoMode: videoMode, widescreen: widescreen,
                   disableIdleDemo: disableIdleDemo, skipIntro: skipIntro)
    }

    func resetTournamentProgress() {
        runBackend(resetTournament: true)
    }

    private func runBackend(videoMode: Int = 1, widescreen: Bool = false,
                            disableIdleDemo: Bool = false, skipIntro: Bool = false, resetTournament: Bool = false) {
        guard let iso, !busy, let resources = Bundle.main.resourceURL else { return }
        busy = true
        error = nil
        needsTools = false
        status = resetTournament ? "Resetting Tournament progress…" : "Preparing to launch…"
        let library = library
        Task.detached { [self] in
            let tools = Process()
            tools.executableURL = URL(fileURLWithPath: "/usr/bin/xcode-select")
            tools.arguments = ["-p"]
            tools.standardOutput = FileHandle.nullDevice
            tools.standardError = FileHandle.nullDevice
            do {
                if !resetTournament {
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
                                  "--image", iso.path, "--resources", resources.path,
                                  "--cache-root", library.path, "--video-mode",
                                  (LauncherVideoMode(rawValue: videoMode) ?? .original).backendValue]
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
                                self.gameIcon = image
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
                    NSApp.unhide(nil)
                    NSApp.activate(ignoringOtherApps: true)
                    if task.terminationStatus != 0 && self.error == nil {
                        self.error = resetTournament ? "Tournament progress could not be reset. Open the log for details." : "The game could not be prepared. Open the log for details."
                    }
                }
            } catch {
                await MainActor.run {
                    self.error = error.localizedDescription
                    self.busy = false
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

struct LauncherView: View {
    @AppStorage("widescreen") private var widescreen = false
    @AppStorage("videoMode") private var videoMode = LauncherVideoMode.initialSelection
    @AppStorage("disableIdleDemo") private var disableIdleDemo = false
    @AppStorage("skipIntro") private var skipIntro = false
    @StateObject private var model = LauncherModel()
    var body: some View {
        VStack(alignment: .leading, spacing: 22) {
            HStack(spacing: 14) {
                if let icon = model.gameIcon {
                    Image(nsImage: icon).resizable().interpolation(.none).scaledToFit().frame(width: 56, height: 56)
                } else if let url = Bundle.main.url(forResource: "Launcher", withExtension: "png"), let image = NSImage(contentsOf: url) {
                    Image(nsImage: image).resizable().scaledToFit().frame(width: 56, height: 56)
                }
                VStack(alignment: .leading, spacing: 5) {
                    Text("Need for Speed II SE").font(.title2.bold())
                    Text("3dfx · Apple Silicon").foregroundStyle(.secondary)
                }
            }
            VStack(alignment: .leading, spacing: 10) {
                Text("Your game disc").font(.headline)
                HStack {
                    Text(model.iso?.lastPathComponent ?? "No disc image selected")
                        .lineLimit(1).truncationMode(.middle).foregroundStyle(model.iso == nil ? .secondary : .primary)
                    Spacer()
                    Button("Choose disc image…") { model.chooseISO() }.disabled(model.busy)
                }
                Text("The first launch prepares a private copy of your game. Later launches use that copy.")
                    .font(.callout).foregroundStyle(.secondary)
            }
            Picker("Video modes", selection: $videoMode) {
                Text("Original").tag(1)
                Text("Enhance").tag(2)
                Text("Enhance 2x").tag(3)
                Text("Native").tag(4)
            }.disabled(model.busy)
            Toggle("Widescreen races", isOn: $widescreen).disabled(model.busy)
            Text("Menus keep their original 4:3 layout.").font(.caption).foregroundStyle(.secondary)
            Text("Option–Return toggles fullscreen during play.").font(.caption).foregroundStyle(.secondary)
            Text("Original, Enhance and Enhance 2x open in progressively larger windows. Native opens fullscreen at your display’s pixel resolution. All modes include 4× anti-aliasing; original artwork retains its original detail.")
                .font(.caption).foregroundStyle(.secondary)
            Toggle("Skip intro on launch", isOn: $skipIntro).disabled(model.busy)
            Toggle("Disable idle demo", isOn: $disableIdleDemo).disabled(model.busy)
            Button("Reset Tournament Progress…") { model.confirmTournamentReset = true }
                .disabled(model.iso == nil || model.busy)
            VStack(alignment: .leading, spacing: 8) {
                if model.busy { ProgressView().controlSize(.small) }
                Text(model.status).font(.callout)
                if let error = model.error {
                    Text(error).font(.callout).foregroundStyle(.red).textSelection(.enabled)
                }
            }.frame(minHeight: 65, alignment: .topLeading)
            HStack {
                if model.needsTools {
                    Button("Install Build Tools…") { model.installTools() }
                } else {
                    Text("Your disc image and game files stay on this Mac.").font(.caption).foregroundStyle(.secondary)
                }
                Spacer()
                if model.error != nil { Button("Open Log") { model.openLog() } }
                if model.gameRunning {
                    Button("Return to Game") { model.activateRunningGame() }
                        .buttonStyle(.borderedProminent).keyboardShortcut(.defaultAction)
                } else {
                    Button("Launch") {
                        model.launch(videoMode: videoMode, widescreen: widescreen, disableIdleDemo: disableIdleDemo, skipIntro: skipIntro)
                    }
                        .buttonStyle(.borderedProminent).keyboardShortcut(.defaultAction)
                        .disabled(model.iso == nil || model.busy)
                }
            }
        }
        .padding(28).frame(width: 540)
        .alert("Reset Tournament progress?", isPresented: $model.confirmTournamentReset) {
            Button("Cancel", role: .cancel) {}
            Button("Reset Tournament", role: .destructive) { model.resetTournamentProgress() }
        } message: {
            Text("Your next Tournament starts from the first track with standings cleared. Your car and opponent setup are kept. Single Race and Knockout progress are unchanged.")
        }
        .task { if model.iso == nil { model.chooseISO() } }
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
