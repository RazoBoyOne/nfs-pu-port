// NFS Porsche Builder: the window around tools/builder/build_app.sh.
// Pick your game (folder or disc image), add the community patch 1.06 if the game lacks it, press Build.
// The app carries the port's source (Resources/source, no game files) and builds in
// ~/Library/Application Support/NFS Porsche Builder; the game goes to ~/Applications.
import SwiftUI
import AppKit
import CryptoKit
import UniformTypeIdentifiers

let patchedExeSHA = "c318af393d4c2b7071a820ca3d69e956bbd94769b6e5c2e3e49f498ecbc94906"
let patchPageURL = URL(string: "https://community.pcgamingwiki.com/files/file/2708-veroks-verokster-need-for-speed-v-porsche-unleashed-patch-v106/")!
let releasesAPI = URL(string: "https://api.github.com/repos/RazoBoyOne/nfs-pu-port/releases/latest")!

/// Parts of the build in order, weighted by how long each takes .
/// The scripts print "PHASE <name>" when one starts and "SUB <done> <total>" inside it.
/// Weights are seconds of a first build on 2 cores of an M5 Pro (about 2 minutes in all).
let phases: [(name: String, weight: Double)] = [
    ("check", 0.5), ("venv", 4), ("sdl3", 33), ("copy", 1), ("patch", 0.5), ("glide", 3), ("dll", 1),
    ("extract", 2), ("tables", 0.5), ("nfs5gen", 18), ("nfs5cc", 47), ("tso", 10), ("runtime", 2),
    ("app", 3), ("cleanup", 0.5)]
let phaseTotal = phases.reduce(0) { $0 + $1.weight }

func versionParts(_ v: String) -> [Int] {
    v.trimmingCharacters(in: CharacterSet(charactersIn: "vV ")).split(separator: ".").map { Int($0) ?? 0 }
}
func isNewer(_ a: String, than b: String) -> Bool {
    let x = versionParts(a), y = versionParts(b)
    for i in 0..<max(x.count, y.count) {
        let p = i < x.count ? x[i] : 0, q = i < y.count ? y[i] : 0
        if p != q { return p > q }
    }
    return false
}
let builderVersion = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "0"
/// Disc images the builder reads (.bin/.cue, .mdf/.mds and .img are raw CD images: converted during the build).
let imageExtensions = ["iso", "dmg", "cdr", "bin", "cue", "img", "mdf", "mds"]
/// The game's languages (nfs5.ini Language=): menus and texts; speech is English on every disc.
let gameLanguages: [(code: String, name: String)] = [
    ("english", "English"), ("german", "Deutsch"), ("french", "Français"),
    ("italian", "Italiano"), ("spanish", "Español"), ("swedish", "Svenska")]
/// The Mac's language when the game has it, else English.
func systemGameLanguage() -> String {
    let map = ["en": "english", "de": "german", "fr": "french", "it": "italian", "es": "spanish", "sv": "swedish"]
    for l in Locale.preferredLanguages { if let g = map[String(l.prefix(2))] { return g } }
    return "english"
}
let defaultOutput = FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Applications")
/// Where the builder works: the port's source, its build tools and intermediate files (never the player's saves,
/// which are in ~/Library/Application Support/NFS Porsche).
let workDir = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
    .appendingPathComponent("NFS Porsche Builder")
func shortPath(_ u: URL) -> String {
    let home = FileManager.default.homeDirectoryForCurrentUser.path
    return u.path.hasPrefix(home) ? "~" + u.path.dropFirst(home.count) : u.path
}

/// What each part of the build does, for the log in Details.
let phaseText: [String: String] = [
    "check": "Checking macOS, the chip and Apple's Command Line Tools",
    "venv": "Python packages that read the game code (capstone, pefile)",
    "sdl3": "Building SDL3: window, sound, gamepads (only the first time)",
    "copy": "Copying the game files",
    "patch": "Checking the community patch 1.06",
    "glide": "Translating the 3dfx Glide graphics driver",
    "dll": "Translating the patch's nfs5.dll",
    "extract": "Reading what the patch changes in the game",
    "tables": "Address tables for nfs5.exe 1.06",
    "nfs5gen": "Translating the game code (8851 functions) to C",
    "nfs5cc": "Compiling the game code",
    "tso": "Compiling the multithreaded parts (x86 memory order)",
    "runtime": "Building the runtime: Metal graphics, sound, input",
    "app": "Packing NFS Porsche.app",
    "cleanup": "Cleaning up"]

struct LogLine: Identifiable {
    enum Kind { case part, detail, error, result }
    let id = UUID(); let time: Date; var text: String; let kind: Kind
}
let clock: DateFormatter = { let f = DateFormatter(); f.dateFormat = "HH:mm:ss"; return f }()
func duration(_ t: TimeInterval) -> String {
    let s = Int(t.rounded()); return s < 60 ? "\(s) s" : "\(s / 60) min \(s % 60) s"
}

/// The build's output, cut after its last complete line (a read can end inside a character).
final class LineBuffer: @unchecked Sendable {
    private var bytes = Data(); private let lock = NSLock()
    func add(_ data: Data) -> String? {
        lock.lock(); defer { lock.unlock() }
        bytes.append(data)
        guard let nl = bytes.lastIndex(of: 10) else { return nil }
        let s = String(decoding: bytes[..<(nl + 1)], as: UTF8.self)
        bytes.removeSubrange(..<(nl + 1))
        return s
    }
}

struct Release: Decodable { let tag_name: String; let html_url: String; let body: String? }

enum GameState: Equatable { case none, folder(patched: Bool), image, invalid(String) }

@MainActor final class Model: ObservableObject {
    @Published var gameURL: URL?
    @Published var gameState: GameState = .none
    @Published var patchURL: URL?
    @Published var running = false
    @Published var progress = 0.0          // 0...1
    @Published var stepText = ""
    @Published var timeLeft: String?
    @Published var update: Release?
    @Published var installedVersion: String?
    private var phaseIndex = -1, phaseBase = 0.0, skipped = 0.0, started = Date(), pending = ""
    @Published var log = ""                // everything the build printed, with times (Copy log)
    @Published var lines: [LogLine] = []   // the readable log in Details
    @Published var error: String?
    @Published var resultApp: URL?
    private var process: Process?
    /// Where the game app goes, and whether the work folder is deleted after a successful build (kept between runs).
    @Published var outputDir: URL = UserDefaults.standard.url(forKey: "outputDir") ?? defaultOutput {
        didSet { UserDefaults.standard.set(outputDir, forKey: "outputDir"); readInstalled() }
    }
    @Published var cleanAfter: Bool = UserDefaults.standard.object(forKey: "cleanAfter") as? Bool ?? true {
        didSet { UserDefaults.standard.set(cleanAfter, forKey: "cleanAfter") }
    }
    @Published var language: String = UserDefaults.standard.string(forKey: "language") ?? systemGameLanguage() {
        didSet { UserDefaults.standard.set(language, forKey: "language") }
    }
    var installedGame: URL { outputDir.appendingPathComponent("NFS Porsche.app") }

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
        if imageExtensions.contains(ext) { gameState = .image; return }
        var dir: ObjCBool = false
        guard FileManager.default.fileExists(atPath: url.path, isDirectory: &dir), dir.boolValue else {
            gameState = .invalid("Choose the game folder, the CD or a disc image (.iso, .bin/.cue, .mdf/.mds, .img)."); return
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
        running = true; progress = 0; stepText = "Starting"; log = ""; lines = []; error = nil; resultApp = nil
        phaseIndex = -1; phaseBase = 0; skipped = 0; started = Date(); pending = ""; timeLeft = nil; cancelled = false
        let fm = FileManager.default
        let src = workDir.appendingPathComponent("source")
        let out = outputDir
        try? fm.createDirectory(at: out, withIntermediateDirectories: true)
        guard fm.isWritableFile(atPath: out.path) else {
            running = false
            error = "Can't write to \(shortPath(out)). Choose another folder to install to."
            return
        }
        let clean = cleanAfter
        guard let bundled = Bundle.main.resourceURL?.appendingPathComponent("source") else { return }
        var args = ["-c", """
            set -e
            mkdir -p "$1"
            # the port's source; build tools (tools/venv) and SDL3 (build/deps) stay from the last build
            rsync -a --delete --exclude /tools/venv --exclude /build "$2/" "$1/"
            cd "$1"
            shift 2
            exec tools/builder/build_app.sh "$@"
            """, "builder", src.path, bundled.path, "--game", game.path, "--out", out.path, "--language", language]
        if needsPatch, let p = patchURL { args += ["--patch", p.path] }
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/bin/bash")
        p.arguments = args
        let pipe = Pipe()
        p.standardOutput = pipe; p.standardError = pipe
        // bytes wait until their line is complete: a read can end inside a character (a path in Cyrillic, say),
        // and such a piece doesn't decode on its own
        let lineBuf = LineBuffer()
        pipe.fileHandleForReading.readabilityHandler = { h in
            guard let s = lineBuf.add(h.availableData) else { return }
            Task { @MainActor in self.consume(s) }
        }
        p.terminationHandler = { proc in
            Task { @MainActor in
                pipe.fileHandleForReading.readabilityHandler = nil
                self.running = false
                let took = duration(Date().timeIntervalSince(self.started))
                if proc.terminationStatus == 0 {
                    self.add("Done in \(took): \(out.appendingPathComponent("NFS Porsche.app").path)", .result)
                } else {
                    self.add("Stopped after \(took)", .error)
                }
                if proc.terminationStatus == 0 {
                    self.progress = 1; self.stepText = "Done"; self.timeLeft = nil
                    self.resultApp = out.appendingPathComponent("NFS Porsche.app")
                    self.readInstalled()
                    if clean { try? FileManager.default.removeItem(at: workDir) }
                } else if self.cancelled {
                    self.error = nil; self.stepText = "Cancelled"
                } else if self.error == nil {
                    // the last line the build printed (not a progress marker) says what went wrong
                    let last = self.lines.last { $0.kind == .detail }?.text
                    self.error = "The build stopped" + (last.map { ": \($0)" } ?? ".") + " The details below show more."
                }
                self.timeLeft = nil
            }
        }
        do { try p.run(); process = p } catch { self.error = error.localizedDescription; running = false }
    }

    /// Stops the whole build: the script waits for the command it is running (a compiler, the code translator),
    /// so those are stopped first, deepest first; then the script ends and detaches a disc image it opened.
    func cancel() {
        guard let p = process, p.isRunning else { return }
        cancelled = true
        let ps = Process(); ps.executableURL = URL(fileURLWithPath: "/bin/ps"); ps.arguments = ["-axo", "pid=,ppid="]
        let out = Pipe(); ps.standardOutput = out
        guard (try? ps.run()) != nil else { p.terminate(); return }
        let text = String(decoding: out.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self); ps.waitUntilExit()
        var children: [Int32: [Int32]] = [:]
        for l in text.split(separator: "\n") {
            let n = l.split(separator: " ").compactMap { Int32($0) }
            if n.count == 2 { children[n[1], default: []].append(n[0]) }
        }
        func stop(_ pid: Int32) { for c in children[pid] ?? [] { stop(c) }; kill(pid, SIGTERM) }
        stop(p.processIdentifier)
    }
    private var cancelled = false

    /// Parts the build skips (tools kept from an earlier build) leave the total: the bar starts at 0 and moves
    /// evenly instead of jumping over them.
    private func setProgress(_ units: Double) {
        let work = phaseTotal - skipped, done = units - skipped, left = phaseTotal - units
        progress = max(progress, min(done / work, 0.99))
        let t = Date().timeIntervalSince(started)
        guard done > work * 0.25, t > 20 else { timeLeft = nil; return }
        let secs = t * left / done
        timeLeft = secs < 60 ? "less than a minute left" : "about \(Int((secs / 60).rounded())) min left"
    }

    func readInstalled() {
        let plist = installedGame.appendingPathComponent("Contents/Info.plist")
        installedVersion = (NSDictionary(contentsOf: plist)?["CFBundleShortVersionString"] as? String)
    }

    /// Asks GitHub for the latest release (a public address; nothing about this Mac or its user is sent).
    func checkForUpdate(manual: Bool = false) async {
        if !manual && UserDefaults.standard.bool(forKey: "noUpdateCheck") { return }
        var req = URLRequest(url: releasesAPI, timeoutInterval: 15)
        req.setValue("application/vnd.github+json", forHTTPHeaderField: "Accept")
        req.setValue("NFS-Porsche-Builder", forHTTPHeaderField: "User-Agent")
        do {
            let (data, _) = try await URLSession.shared.data(for: req)
            let r = try JSONDecoder().decode(Release.self, from: data)
            if isNewer(r.tag_name, than: builderVersion) { update = r }
            else if manual { alert("You have the latest version (\(builderVersion)).") }
        } catch {
            if manual { alert("Couldn't check for updates: \(error.localizedDescription)") }
        }
    }

    private func alert(_ text: String) {
        let a = NSAlert(); a.messageText = "NFS Porsche Builder"; a.informativeText = text; a.runModal()
    }

    private func add(_ text: String, _ kind: LogLine.Kind) {
        lines.append(LogLine(time: Date(), text: text, kind: kind))
    }

    private func consume(_ s: String) {
        pending += s
        var got = pending.components(separatedBy: "\n")
        pending = got.removeLast()          // an unfinished line waits for the rest
        for line in got {
            log += "[\(clock.string(from: Date()))] \(line)\n"
            if line.hasPrefix("STEP ") {
                let parts = line.dropFirst(5).split(separator: " ", maxSplits: 1)
                stepText = parts.count > 1 ? String(parts[1]) : ""
            } else if line.hasPrefix("PHASE ") {
                let name = String(line.dropFirst(6))
                guard let i = phases.firstIndex(where: { $0.name == name }), i > phaseIndex else { continue }
                // phases left out (SDL3 already built, say) count as done but not as work for the time estimate
                for k in max(phaseIndex + 1, 0)..<i where k != phaseIndex { skipped += phases[k].weight }
                phaseIndex = i
                add(phaseText[name] ?? name, .part)
                phaseBase = phases[..<i].reduce(0) { $0 + $1.weight }
                setProgress(phaseBase)
            } else if line.hasPrefix("SUB "), phaseIndex >= 0 {
                let n = line.dropFirst(4).split(separator: " ").compactMap { Double($0) }
                if n.count == 2, n[1] > 0 {
                    setProgress(phaseBase + phases[phaseIndex].weight * min(n[0] / n[1], 1))
                    // the part's line shows how far it is: "— 40 / 76 files" or "— 63%"
                    if let k = lines.lastIndex(where: { $0.kind == .part }) {
                        let base = phaseText[phases[phaseIndex].name] ?? ""
                        lines[k].text = base + (n[1] == 100 && phases[phaseIndex].name == "sdl3"
                                                ? " — \(Int(n[0]))%" : " — \(Int(n[0])) / \(Int(n[1])) files")
                    }
                }
            } else if line.hasPrefix("ERROR ") {
                var msg = String(line.dropFirst(6))
                for tag in ["NEED_CLT ", "NEED_PATCH "] where msg.hasPrefix(tag) { msg.removeFirst(tag.count) }
                error = msg.prefix(1).uppercased() + msg.dropFirst()
                add(error ?? msg, .error)
            } else if !line.trimmingCharacters(in: .whitespaces).isEmpty {
                // the scripts' own output, shown small under the parts
                add(line.hasPrefix("== ") ? String(line.dropFirst(3)) : line, .detail)
            }
        }
    }
}

/// The readable log: a time and a line per part of the build, the scripts' output small under it; it follows
/// the newest line unless you scroll up.
struct LogView: View {
    @ObservedObject var m: Model
    var body: some View {
        VStack(alignment: .trailing, spacing: 6) {
            ScrollViewReader { proxy in
                ScrollView {
                    VStack(alignment: .leading, spacing: 3) {
                        ForEach(m.lines) { l in
                            HStack(alignment: .firstTextBaseline, spacing: 8) {
                                Text(clock.string(from: l.time))
                                    .font(.system(size: 11, design: .monospaced)).foregroundColor(.secondary)
                                Text(l.text)
                                    .font(l.kind == .detail ? .system(size: 11, design: .monospaced) : .system(size: 12, weight: .medium))
                                    .foregroundColor(l.kind == .detail ? .secondary : l.kind == .error ? .red : l.kind == .result ? .green : .primary)
                                    .padding(.leading, l.kind == .detail ? 12 : 0)
                                    .fixedSize(horizontal: false, vertical: true)
                            }
                        }
                        Color.clear.frame(height: 1).id("end")
                    }
                    .frame(maxWidth: .infinity, alignment: .leading).textSelection(.enabled)
                    .padding(8)
                }
                .frame(height: 180)
                .background(RoundedRectangle(cornerRadius: 8).fill(Color.black.opacity(0.18)))
                .onChange(of: m.lines.count) { _ in proxy.scrollTo("end", anchor: .bottom) }
                .onChange(of: m.lines.last?.text) { _ in proxy.scrollTo("end", anchor: .bottom) }
                .onAppear { proxy.scrollTo("end", anchor: .bottom) }
            }
            Button("Copy log") {
                NSPasteboard.general.clearContents(); NSPasteboard.general.setString(m.log, forType: .string)
            }.font(.caption)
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

struct Banner<Buttons: View>: View {
    let icon: String; let color: Color; let text: String
    @ViewBuilder var buttons: Buttons
    var body: some View {
        HStack(spacing: 10) {
            Image(systemName: icon).foregroundColor(color).font(.title3)
            Text(text).fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 8)
            buttons
        }
        .padding(12)
        .background(RoundedRectangle(cornerRadius: 10).fill(color.opacity(0.12)))
    }
}

struct ContentView: View {
    @ObservedObject var m: Model
    @State var showLog = false
    @State var showSources = false
    @State var dropping = false

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            header
            if let u = m.update {
                Banner(icon: "arrow.down.circle.fill", color: .accentColor,
                       text: "Version \(u.tag_name.trimmingCharacters(in: CharacterSet(charactersIn: "vV"))) is out (you have \(builderVersion)).") {
                    Button("Later") { m.update = nil }
                    Button("Download") { if let url = URL(string: u.html_url) { NSWorkspace.shared.open(url) } }
                        .buttonStyle(.borderedProminent)
                }
            }
            if let iv = m.installedVersion, isNewer(builderVersion, than: iv), m.resultApp == nil {
                Banner(icon: "info.circle.fill", color: .orange,
                       text: "The game in Applications is version \(iv). Build it again to update it to \(builderVersion); your saves stay.") { EmptyView() }
            }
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
        .onAppear {
            guard ProcessInfo.processInfo.environment["BUILDER_SNAPSHOT"] == nil else { return }
            m.readInstalled()
            Task { await m.checkForUpdate() }
        }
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
                Text(m.gameURL?.lastPathComponent ?? "Drop the game folder, CD or disc image here")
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
            case .none: Text("The original CD or its image (.iso, .bin/.cue, .mdf/.mds), or the installed game folder; any language.")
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
                Link("Get the patch 1.06", destination: patchPageURL).font(.caption)
                Text("The port is built from the patched game code. The patch is installed into a copy; your game stays as it is.")
                    .font(.caption).foregroundColor(.secondary).fixedSize(horizontal: false, vertical: true)
            }
        }
    }

    var buildCard: some View {
        VStack(alignment: .leading, spacing: 10) {
            if m.running || m.progress > 0 || m.error != nil {
                HStack(spacing: 10) {
                    ProgressView(value: m.progress)
                    Text("\(Int(m.progress * 100))%").font(.system(.callout, design: .rounded).monospacedDigit())
                        .frame(width: 40, alignment: .trailing)
                }
                HStack {
                    Text(m.running ? "\(m.stepText)…" : m.stepText)
                    Spacer()
                    if m.running, let t = m.timeLeft { Text(t) }
                }.font(.callout).foregroundColor(.secondary)
            }
            if let e = m.error {
                Label(e, systemImage: "xmark.octagon").foregroundColor(.red).fixedSize(horizontal: false, vertical: true)
            }
            if !m.running && m.resultApp == nil { options }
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
                    Text("Takes a few minutes.")
                        .font(.caption).foregroundColor(.secondary)
                }
            }
            if !m.lines.isEmpty {
                // the whole row opens the details (a DisclosureGroup answers only to its arrow)
                Button { withAnimation(.easeOut(duration: 0.15)) { showLog.toggle() } } label: {
                    HStack(spacing: 6) {
                        Image(systemName: "chevron.right").font(.system(size: 10, weight: .semibold))
                            .rotationEffect(.degrees(showLog ? 90 : 0))
                        Text("Details")
                        Spacer()
                    }
                    .contentShape(Rectangle())
                }
                .buttonStyle(.plain).font(.callout).foregroundColor(.secondary)
                if showLog { LogView(m: m) }
            }
        }
    }

    var options: some View {
        VStack(alignment: .leading, spacing: 8) {
            HStack(spacing: 6) {
                Text("Language").foregroundColor(.secondary)
                Picker("", selection: $m.language) {
                    ForEach(gameLanguages, id: \.code) { Text($0.name).tag($0.code) }
                }
                .labelsHidden().fixedSize()
                Text("Menus and texts; speech is in English.").font(.caption).foregroundColor(.secondary)
                Spacer()
            }
            HStack(spacing: 6) {
                Text("Install to").foregroundColor(.secondary)
                Image(systemName: "folder").foregroundColor(.secondary)
                Text(shortPath(m.outputDir)).lineLimit(1).truncationMode(.middle)
                Spacer()
                if m.outputDir != defaultOutput { Button("Default") { m.outputDir = defaultOutput } }
                Button("Change…") { pickOutput() }
            }
            Toggle("Delete the build files when done", isOn: $m.cleanAfter)
            Text("They take a few hundred MB. Kept, they make the next build (an update) faster; the game doesn't need them.")
                .font(.caption).foregroundColor(.secondary).fixedSize(horizontal: false, vertical: true)
                .padding(.leading, 20)
            Divider().padding(.vertical, 2)
        }
        .font(.callout)
    }

    func pickOutput() {
        let p = NSOpenPanel()
        p.canChooseDirectories = true; p.canChooseFiles = false; p.canCreateDirectories = true
        p.directoryURL = m.outputDir
        p.prompt = "Install Here"
        p.message = "Choose where to put NFS Porsche.app"
        if p.runModal() == .OK, let url = p.url { m.outputDir = url }
    }

    func pick(game: Bool) {
        let p = NSOpenPanel()
        p.canChooseDirectories = game
        p.canChooseFiles = true
        p.allowsMultipleSelection = false
        p.allowedContentTypes = game ? [.folder, .diskImage] + imageExtensions.compactMap { UTType(filenameExtension: $0) }
                                     : [.zip, .folder]
        if !game { p.canChooseDirectories = true }
        p.message = game ? "Choose the Porsche Unleashed folder, the CD or a disc image" : "Choose the community patch 1.06 (zip or folder)"
        guard p.runModal() == .OK, let url = p.url else { return }
        if game { m.setGame(url) } else { m.patchURL = url }
    }
}

struct SourcesView: View {
    @Environment(\.dismiss) var dismiss
    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text("Where to get the game").font(.title2.bold())
            Text("Need for Speed: Porsche Unleashed (2000) is, as far as we know, not sold digitally today. Use your own original CD, or a second-hand original copy. No Windows is needed: choose the CD (in a USB drive) or an image of it (.iso, .bin/.cue, .mdf/.mds). An installed copy from a PC works as well.")
                .fixedSize(horizontal: false, vertical: true)
            Text("The community patch 1.06").font(.title3.bold())
            Text("Verok's unofficial patch 1.06 fixes the game for modern systems; the port is built from it. It is downloaded from PCGamingWiki's file section.")
                .fixedSize(horizontal: false, vertical: true)
            Link("Download the patch 1.06 (PCGamingWiki)", destination: patchPageURL)
            HStack { Spacer(); Button("Close") { dismiss() }.keyboardShortcut(.cancelAction) }
        }
        .padding(24).frame(width: 480)
    }
}

func sampleLog() -> [LogLine] {
    let t = Date()
    return [LogLine(time: t, text: phaseText["check"]!, kind: .part),
            LogLine(time: t.addingTimeInterval(1), text: phaseText["copy"]!, kind: .part),
            LogLine(time: t.addingTimeInterval(1), text: "game files: /Volumes/NFS_PU", kind: .detail),
            LogLine(time: t.addingTimeInterval(4), text: phaseText["nfs5gen"]!, kind: .part),
            LogLine(time: t.addingTimeInterval(20), text: "functions: 8851  instructions: 539408  jump tables: 173 (1491 cases)", kind: .detail),
            LogLine(time: t.addingTimeInterval(22), text: phaseText["nfs5cc"]! + " — 40 / 76 files", kind: .part)]
}

/// BUILDER_SNAPSHOT=<dir>: draws the window in a few states to PNG files, offscreen, and quits
/// (to check the design without a window on screen).
@MainActor func snapshots(_ dir: String) {
    NSApplication.shared.setActivationPolicy(.prohibited)
    func shot(_ name: String, _ setup: (Model) -> Void) {
        let m = Model(); setup(m)
        let v = NSHostingView(rootView: ContentView(m: m, showLog: name.hasPrefix("3")))
        v.frame = NSRect(origin: .zero, size: v.fittingSize)
        let w = NSWindow(contentRect: v.frame, styleMask: [.titled], backing: .buffered, defer: false)
        w.contentView = v; v.layoutSubtreeIfNeeded()
        RunLoop.main.run(until: Date().addingTimeInterval(0.3))
        guard let rep = v.bitmapImageRepForCachingDisplay(in: v.bounds) else { return }
        v.cacheDisplay(in: v.bounds, to: rep)
        try? rep.representation(using: .png, properties: [:])?.write(to: URL(fileURLWithPath: "\(dir)/\(name).png"))
    }
    let game = URL(fileURLWithPath: "/Games/Need For Speed - Porsche Unleashed")
    shot("1-empty") { $0.update = Release(tag_name: "v1.0.6", html_url: "", body: nil); $0.installedVersion = "1.0.4" }
    shot("2-needs-patch") { $0.gameURL = game; $0.gameState = .folder(patched: false) }
    shot("3-building") { $0.gameURL = game; $0.gameState = .folder(patched: true); $0.running = true
        $0.progress = 0.47; $0.timeLeft = "about 6 min left"; $0.stepText = "Translating the game code for Apple silicon"; $0.lines = sampleLog() }
    shot("4-done") { $0.gameURL = game; $0.gameState = .folder(patched: true); $0.progress = 1; $0.stepText = "Done"
        $0.resultApp = URL(fileURLWithPath: "/Applications/NFS Porsche.app") }
    shot("5-error") { $0.gameURL = game; $0.gameState = .folder(patched: false); $0.progress = 0.12; $0.stepText = "Checking the community patch 1.06"
        $0.patchURL = URL(fileURLWithPath: "/Downloads/patch.zip"); $0.error = "This is not the community patch 1.06 (its nfs5.exe, nfs5.dll or Glide driver differ)" }
    exit(0)
}

@main struct BuilderApp: App {
    @StateObject var model = Model()
    @AppStorage("noUpdateCheck") var noUpdateCheck = false
    init() { if let d = ProcessInfo.processInfo.environment["BUILDER_SNAPSHOT"] { MainActor.assumeIsolated { snapshots(d) } } }
    var body: some Scene {
        WindowGroup("NFS Porsche Builder") { ContentView(m: model) }
            .windowResizability(.contentSize)
            .commands {
                CommandGroup(after: .appInfo) {
                    Button("Check for Updates…") { Task { await model.checkForUpdate(manual: true) } }
                    Toggle("Check for Updates Automatically", isOn: Binding(get: { !noUpdateCheck }, set: { noUpdateCheck = !$0 }))
                }
            }
    }
}
