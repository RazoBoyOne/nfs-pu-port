// NFS Porsche Builder: the window around tools/builder/build_app.sh.
// Pick your game (folder or disc image), add the community patch 1.06 if the game lacks it, press Build.
// The app carries the port's source (Resources/source, no game files) and builds in
// ~/Library/Application Support/NFS Porsche Builder; the game goes to ~/Applications.
import SwiftUI
import AppKit
import CryptoKit
import UniformTypeIdentifiers

let patchedExeSHA = "c318af393d4c2b7071a820ca3d69e956bbd94769b6e5c2e3e49f498ecbc94906"
let wikiURL = URL(string: "https://www.pcgamingwiki.com/wiki/Need_for_Speed:_Porsche_Unleashed")!
let totalSteps = 7.0

enum GameState: Equatable { case none, folder(patched: Bool), image, invalid(String) }

@MainActor final class Model: ObservableObject {
    @Published var gameURL: URL?
    @Published var gameState: GameState = .none
    @Published var patchURL: URL?
    @Published var running = false
    @Published var step = 0.0
    @Published var stepText = ""
    @Published var log = ""
    @Published var error: String?
    @Published var resultApp: URL?
    private var process: Process?

    var needsPatch: Bool { if case .folder(let p) = gameState { return !p }; return gameState == .image }
    var canBuild: Bool {
        guard !running else { return false }
        switch gameState {
        case .folder(let p): return p || patchURL != nil
        case .image: return true
        default: return false
        }
    }

    func setGame(_ url: URL) {
        gameURL = url; resultApp = nil; error = nil
        let ext = url.pathExtension.lowercased()
        if ["iso", "dmg", "cdr"].contains(ext) { gameState = .image; return }
        var dir: ObjCBool = false
        guard FileManager.default.fileExists(atPath: url.path, isDirectory: &dir), dir.boolValue else {
            gameState = .invalid("Choose the game folder or a disc image (.iso, .dmg)."); return
        }
        guard let root = findGameRoot(url) else {
            gameState = .invalid("No Porsche Unleashed files here (the GameData and FEData folders)."); return
        }
        let exe = root.appendingPathComponent("nfs5.exe")
        gameState = .folder(patched: sha256(exe) == patchedExeSHA)
    }

    func findGameRoot(_ url: URL, depth: Int = 0) -> URL? {
        let fm = FileManager.default
        if fm.fileExists(atPath: url.appendingPathComponent("GameData").path),
           fm.fileExists(atPath: url.appendingPathComponent("FEData").path) { return url }
        guard depth < 3, let items = try? fm.contentsOfDirectory(at: url, includingPropertiesForKeys: [.isDirectoryKey]) else { return nil }
        for i in items where (try? i.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true {
            if let r = findGameRoot(i, depth: depth + 1) { return r }
        }
        return nil
    }

    func sha256(_ url: URL) -> String? {
        guard let d = try? Data(contentsOf: url) else { return nil }
        return SHA256.hash(data: d).map { String(format: "%02x", $0) }.joined()
    }

    func build() {
        guard let game = gameURL else { return }
        running = true; step = 0; stepText = "Starting"; log = ""; error = nil; resultApp = nil
        let fm = FileManager.default
        let support = fm.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("NFS Porsche Builder")
        let src = support.appendingPathComponent("source")
        let out = fm.homeDirectoryForCurrentUser.appendingPathComponent("Applications")
        guard let bundled = Bundle.main.resourceURL?.appendingPathComponent("source") else { return }
        var args = ["-c", """
            set -e
            mkdir -p "$1"
            # the port's source; build tools (tools/venv) and SDL3 (build/deps) stay from the last build
            rsync -a --delete --exclude /tools/venv --exclude /build "$2/" "$1/"
            cd "$1"
            shift 2
            exec tools/builder/build_app.sh "$@"
            """, "builder", src.path, bundled.path, "--game", game.path, "--out", out.path]
        if needsPatch, let p = patchURL { args += ["--patch", p.path] }
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/bin/bash")
        p.arguments = args
        let pipe = Pipe()
        p.standardOutput = pipe; p.standardError = pipe
        pipe.fileHandleForReading.readabilityHandler = { h in
            let data = h.availableData
            guard !data.isEmpty, let s = String(data: data, encoding: .utf8) else { return }
            Task { @MainActor in self.consume(s) }
        }
        p.terminationHandler = { proc in
            Task { @MainActor in
                pipe.fileHandleForReading.readabilityHandler = nil
                self.running = false
                if proc.terminationStatus == 0 {
                    self.step = totalSteps; self.stepText = "Done"
                    self.resultApp = out.appendingPathComponent("NFS Porsche.app")
                } else if self.error == nil {
                    self.error = "The build stopped. The details below show where."
                }
            }
        }
        do { try p.run(); process = p } catch { self.error = error.localizedDescription; running = false }
    }

    func cancel() { process?.terminate() }

    private func consume(_ s: String) {
        log += s
        for line in s.split(separator: "\n") {
            if line.hasPrefix("STEP ") {
                let parts = line.dropFirst(5).split(separator: " ", maxSplits: 1)
                if let n = Double(parts[0].split(separator: "/")[0]) { step = n - 1 }
                stepText = parts.count > 1 ? String(parts[1]) : ""
            } else if line.hasPrefix("ERROR ") {
                var msg = String(line.dropFirst(6))
                for tag in ["NEED_CLT ", "NEED_PATCH "] where msg.hasPrefix(tag) { msg.removeFirst(tag.count) }
                error = msg.prefix(1).uppercased() + msg.dropFirst()
            }
        }
    }
}

struct Card<Content: View>: View {
    let number: Int; let title: String; let done: Bool
    @ViewBuilder var content: Content
    var body: some View {
        HStack(alignment: .top, spacing: 14) {
            ZStack {
                Circle().fill(done ? Color.green : Color.secondary.opacity(0.25)).frame(width: 28, height: 28)
                if done { Image(systemName: "checkmark").font(.system(size: 13, weight: .bold)).foregroundColor(.white) }
                else { Text("\(number)").font(.system(size: 14, weight: .semibold)) }
            }
            VStack(alignment: .leading, spacing: 8) {
                Text(title).font(.headline)
                content
            }
            Spacer(minLength: 0)
        }
        .padding(16)
        .background(RoundedRectangle(cornerRadius: 12).fill(Color(nsColor: .controlBackgroundColor)))
        .overlay(RoundedRectangle(cornerRadius: 12).stroke(Color.secondary.opacity(0.15)))
    }
}

struct ContentView: View {
    @StateObject var m = Model()
    @State var showLog = false
    @State var showSources = false
    @State var dropping = false

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            header
            Card(number: 1, title: "Your copy of the game", done: { if case .folder = m.gameState { return true }; return m.gameState == .image }()) {
                gameCard
            }
            Card(number: 2, title: "Community patch 1.06", done: { if case .folder(true) = m.gameState { return true }; return m.patchURL != nil }()) {
                patchCard
            }
            Card(number: 3, title: "Build", done: m.resultApp != nil) { buildCard }
            Spacer(minLength: 0)
            HStack {
                Button("Where to get the game and the patch") { showSources = true }.buttonStyle(.link)
                Spacer()
                Text("No game files come with this tool.").font(.caption).foregroundColor(.secondary)
            }
        }
        .padding(22)
        .frame(width: 600)
        .background(Color(nsColor: .windowBackgroundColor))
        .sheet(isPresented: $showSources) { SourcesView() }
    }

    var header: some View {
        HStack(spacing: 14) {
            Image(nsImage: NSApp.applicationIconImage).resizable().frame(width: 56, height: 56)
            VStack(alignment: .leading, spacing: 2) {
                Text("Porsche Unleashed for Mac").font(.system(size: 22, weight: .bold))
                Text("Builds a native Apple silicon app from your own copy of the game.")
                    .foregroundColor(.secondary)
            }
        }
        .padding(.bottom, 4)
    }

    var gameCard: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack {
                Image(systemName: m.gameURL == nil ? "tray.and.arrow.down" : (m.gameState == .image ? "opticaldisc" : "folder"))
                    .foregroundColor(.secondary)
                Text(m.gameURL?.lastPathComponent ?? "Drop the game folder or disc image here")
                    .lineLimit(1).truncationMode(.middle)
                    .foregroundColor(m.gameURL == nil ? .secondary : .primary)
                Spacer()
                Button("Choose…") { pick(game: true) }.disabled(m.running)
            }
            .padding(10)
            .background(RoundedRectangle(cornerRadius: 8).strokeBorder(style: StrokeStyle(lineWidth: 1.5, dash: [5]))
                .foregroundColor(dropping ? .accentColor : .secondary.opacity(0.4)))
            .onDrop(of: [UTType.fileURL], isTargeted: $dropping) { providers in
                _ = providers.first?.loadObject(ofClass: URL.self) { url, _ in
                    if let url { Task { @MainActor in m.setGame(url) } }
                }
                return true
            }
            switch m.gameState {
            case .none: Text("The installed game folder (from a PC, CrossOver, Parallels…) or a disc image; any language.")
                    .font(.caption).foregroundColor(.secondary)
            case .folder: Label("Game files found", systemImage: "checkmark.circle").font(.caption).foregroundColor(.green)
            case .image: Label("Disc image: it is opened during the build", systemImage: "info.circle").font(.caption).foregroundColor(.secondary)
            case .invalid(let why): Label(why, systemImage: "exclamationmark.triangle").font(.caption).foregroundColor(.orange)
            }
        }
    }

    var patchCard: some View {
        VStack(alignment: .leading, spacing: 8) {
            if case .folder(true) = m.gameState {
                Label("Already installed in this copy", systemImage: "checkmark.circle").font(.caption).foregroundColor(.green)
            } else {
                HStack {
                    Text(m.patchURL?.lastPathComponent ?? (m.gameState == .image ? "Choose it if the disc doesn't have it" : "nfs5_pu_patch_1.06.zip"))
                        .lineLimit(1).truncationMode(.middle)
                        .foregroundColor(m.patchURL == nil ? .secondary : .primary)
                    Spacer()
                    Button("Choose…") { pick(game: false) }.disabled(m.running)
                }
                Text("The port is built from the patched game code. The patch is installed into a copy; your game stays as it is.")
                    .font(.caption).foregroundColor(.secondary).fixedSize(horizontal: false, vertical: true)
            }
        }
    }

    var buildCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            if m.running || m.step > 0 || m.error != nil {
                ProgressView(value: m.step, total: totalSteps)
                Text(m.running ? "\(m.stepText)…" : m.stepText).font(.callout).foregroundColor(.secondary)
            }
            if let e = m.error {
                Label(e, systemImage: "xmark.octagon").foregroundColor(.red).fixedSize(horizontal: false, vertical: true)
            }
            HStack {
                if let app = m.resultApp {
                    Button { NSWorkspace.shared.open(app) } label: { Label("Play", systemImage: "play.fill") }
                        .buttonStyle(.borderedProminent).keyboardShortcut(.defaultAction).controlSize(.large)
                    Button("Show in Finder") { NSWorkspace.shared.activateFileViewerSelecting([app]) }
                } else if m.running {
                    Button("Cancel") { m.cancel() }
                } else {
                    Button { m.build() } label: { Text(m.error == nil ? "Build the game" : "Try again").frame(minWidth: 120) }
                        .buttonStyle(.borderedProminent)
                        .keyboardShortcut(.defaultAction).controlSize(.large).disabled(!m.canBuild)
                    Text("Takes 5–15 minutes. The app goes to Applications in your home folder.")
                        .font(.caption).foregroundColor(.secondary).fixedSize(horizontal: false, vertical: true)
                }
            }
            if !m.log.isEmpty {
                DisclosureGroup("Details", isExpanded: $showLog) {
                    ScrollView {
                        Text(m.log).font(.system(size: 11, design: .monospaced))
                            .frame(maxWidth: .infinity, alignment: .leading).textSelection(.enabled)
                    }.frame(height: 140)
                }.font(.callout)
            }
        }
    }

    func pick(game: Bool) {
        let p = NSOpenPanel()
        p.canChooseDirectories = game
        p.canChooseFiles = true
        p.allowsMultipleSelection = false
        p.allowedContentTypes = game ? [.folder, .diskImage, UTType(filenameExtension: "iso")!, UTType(filenameExtension: "cdr")!]
                                     : [.zip, .folder]
        if !game { p.canChooseDirectories = true }
        p.message = game ? "Choose the Porsche Unleashed folder or a disc image" : "Choose the community patch 1.06 (zip or folder)"
        guard p.runModal() == .OK, let url = p.url else { return }
        if game { m.setGame(url) } else { m.patchURL = url }
    }
}

struct SourcesView: View {
    @Environment(\.dismiss) var dismiss
    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Where to get the game").font(.title2.bold())
            Text("Need for Speed: Porsche Unleashed (2000) is, as far as we know, not sold digitally today. Use your own original disc, or a second-hand original copy. Install it on a Windows PC, or in CrossOver or Parallels on this Mac, then choose the installed folder here. A disc image (.iso) of your disc works as well.")
                .fixedSize(horizontal: false, vertical: true)
            Text("The community patch 1.06").font(.title3.bold())
            Text("Verok's unofficial patch 1.06 fixes the game for modern systems; the port is built from it. PCGamingWiki lists it with its download.")
                .fixedSize(horizontal: false, vertical: true)
            Link("Open PCGamingWiki", destination: wikiURL)
            HStack { Spacer(); Button("Close") { dismiss() }.keyboardShortcut(.cancelAction) }
        }
        .padding(24).frame(width: 480)
    }
}

/// BUILDER_SNAPSHOT=<dir>: draws the window in a few states to PNG files, offscreen, and quits
/// (to check the design without a window on screen).
@MainActor func snapshots(_ dir: String) {
    NSApplication.shared.setActivationPolicy(.prohibited)
    func shot(_ name: String, _ setup: (Model) -> Void) {
        let m = Model(); setup(m)
        let v = NSHostingView(rootView: ContentView(m: m))
        v.frame = NSRect(origin: .zero, size: v.fittingSize)
        let w = NSWindow(contentRect: v.frame, styleMask: [.titled], backing: .buffered, defer: false)
        w.contentView = v; v.layoutSubtreeIfNeeded()
        RunLoop.main.run(until: Date().addingTimeInterval(0.3))
        guard let rep = v.bitmapImageRepForCachingDisplay(in: v.bounds) else { return }
        v.cacheDisplay(in: v.bounds, to: rep)
        try? rep.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "\(dir)/\(name).png"))
    }
    let game = URL(fileURLWithPath: "/Games/Need For Speed - Porsche Unleashed")
    shot("1-empty") { _ in }
    shot("2-needs-patch") { $0.gameURL = game; $0.gameState = .folder(patched: false) }
    shot("3-building") { $0.gameURL = game; $0.gameState = .folder(patched: true); $0.running = true
        $0.step = 4; $0.stepText = "Translating the game code for Apple silicon"; $0.log = "== nfs5.exe\nfunctions: 8851\n" }
    shot("4-done") { $0.gameURL = game; $0.gameState = .folder(patched: true); $0.step = 7; $0.stepText = "Done"
        $0.resultApp = URL(fileURLWithPath: "/Applications/NFS Porsche.app") }
    shot("5-error") { $0.gameURL = game; $0.gameState = .folder(patched: false); $0.step = 3; $0.stepText = "Checking the community patch 1.06"
        $0.patchURL = URL(fileURLWithPath: "/Downloads/patch.zip"); $0.error = "This is not the community patch 1.06 (its nfs5.exe, nfs5.dll or Glide driver differ)" }
    exit(0)
}

@main struct BuilderApp: App {
    init() { if let d = ProcessInfo.processInfo.environment["BUILDER_SNAPSHOT"] { MainActor.assumeIsolated { snapshots(d) } } }
    var body: some Scene {
        WindowGroup("NFS Porsche Builder") { ContentView() }
            .windowResizability(.contentSize)
    }
}
