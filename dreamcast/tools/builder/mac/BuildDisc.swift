// KLANG!, the builder's macOS window (phases BLD and BUI): the same screens and words as builder/gui_tk.py, drawn in
// AppKit (KlangArt.swift), over the same command (build_disc.py --check / --progress json, run by the Python inside the
// app). Built by builder/package_macos.sh:
//     swiftc -O -parse-as-library -target arm64-apple-macos11 BuildDisc.swift KlangArt.swift -o BuildDisc   (and x86_64)
// One fixed 800 x 600 view. Three wheels: the main menu (campaign and extras greyed, multiplayer, settings), multiplayer
// (image, format, folder, build) and settings (update, menu music, disc art); and panel screens: the format, the build,
// the update, the menu music and the disc art.
import AppKit
import AVFoundation
import UniformTypeIdentifiers

let formats = [("CDI", "GDEMU · CD-R · Flycast", "One file: a .cdi"), ("GDI", "GDEMU · ODEs · emulators", "A folder: disc.gdi")]

/// m:ss, or h:mm:ss
func clock(_ seconds: Double) -> String {
    let s = Int(seconds.rounded())
    return s >= 3600 ? String(format: "%d:%02d:%02d", s / 3600, s % 3600 / 60, s % 60) : String(format: "%d:%02d", s / 60, s % 60)
}

func tilde(_ path: String) -> String {
    let home = NSHomeDirectory()
    return path.hasPrefix(home) ? "~" + path.dropFirst(home.count) : path
}

func sizeWords(_ bytes: Double) -> String {
    bytes >= 1e9 ? String(format: "%.1f GB", bytes / 1e9) : String(format: "%.0f MB", bytes / 1e6)
}

enum Screen { case home, menu, settings, format, build, update, music, art, notice, updating
    /// the screens drawn as a wheel about the orb
    var wheel: Bool { self == .home || self == .menu || self == .settings }
}
enum Check: Equatable { case none, checking, ok(String), bad(String) }
enum Run: Equatable { case idle, running, done(String), failed(String) }
enum Target: Equatable { case bar(Int), row(Int), select, back, stop, maps, log, folder, message, level(Int), finish }

struct MapRow {
    var name: String
    var step = ""
    var seconds: Double?
}

final class Controller: NSObject, NSApplicationDelegate, NSWindowDelegate {
    var window: NSWindow!
    var view: KlangView!
    // (what the player chose)
    var image: String?
    var check = Check.none
    var gdi = false
    var out = (NSHomeDirectory() as NSString).appendingPathComponent("KLANG")
    // (the build)
    var run = Run.idle
    var rows: [MapRow] = []
    var reading: Double?            // the image's read, 0-1, before the maps start
    var writing = false
    var fraction = 0.0
    var secondsLeft: Double?
    var log: [String] = []
    var logFile: FileHandle?
    var process: Process?
    var checker: Process?
    var buffer = Data()
    // (where the player is)
    var screen = Screen.home
    var focus = 1
    /// each wheel's focus while another screen is shown
    var focusOf: [Screen: Int] = [.home: 1, .menu: 0, .settings: 0]
    /// the settings kept between runs: the menu music (the window's own, never on the disc) and the disc art (GD Menu's
    /// cover, baked into the disc as 0GDTEX.PVR)
    let defaults = UserDefaults.standard
    var menuMusic: String? { defaults.string(forKey: "menuMusic") }
    var musicOn: Bool { defaults.object(forKey: "musicOn") as? Bool ?? true }
    var musicVolume: Double { defaults.object(forKey: "musicVolume") as? Double ?? 0.7 }
    var discArt: String? { defaults.string(forKey: "discArt") }
    var artLetterbox: Bool { defaults.bool(forKey: "artLetterbox") }
    var updateNote: String?
    // (the update: the check at launch, the notification, the steps; an internal note)
    var updateRelease: UpdateRelease?
    var updateStatus: String?
    var updateLater = false                        // (LATER: quiet until the next launch)
    var updateSteps: [(Lamp, String)] = []
    var updateFailed: String?
    var updateFraction = 0.0
    var updateCancel = false
    var noticeFrom = Screen.home
    var afterUpdate = false
    /// this builder's release version (YYYY.MM.DD), or nil from a checkout: a checkout never checks
    var appVersion: String? {
        let v = ProcessInfo.processInfo.environment["KLANG_VERSION"] ?? Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String
        return Updater.parseVersion(v) != nil ? v : nil
    }
    // (the music: looped on every screen but the build's, where it pauses; silence until the player picks a file)
    var player: AVAudioPlayer?, playerPath: String?, musicError: String?

    func syncMusic() {
        let path = menuMusic
        if path != playerPath {
            player?.stop(); player = nil; musicError = nil; playerPath = path
            if let path = path {
                do {
                    let p = try AVAudioPlayer(contentsOf: URL(fileURLWithPath: path))
                    p.numberOfLoops = -1
                    p.prepareToPlay()
                    player = p
                } catch {
                    musicError = FileManager.default.fileExists(atPath: path) ? "This file can't be played here: try MP3, M4A or WAV."
                                                                               : "The file is not there any more."
                }
            }
        }
        guard let p = player else { return }
        p.volume = Float(musicVolume)
        let wanted = musicOn && screen != .build
        if wanted && !p.isPlaying { p.play() } else if !wanted && p.isPlaying { p.pause() }
    }

    /// the music's volume, a tenth a step (and on with it)
    func setVolume(_ v: Double) {
        defaults.set(max(0.1, min(1, (v * 10).rounded() / 10)), forKey: "musicVolume")
        defaults.set(true, forKey: "musicOn")
    }
    var showLog = false

    func applicationDidFinishLaunching(_ notification: Notification) {
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: W, height: H), styleMask: [.titled, .closable, .miniaturizable],
                          backing: .buffered, defer: false)
        window.title = "KLANG!"
        window.appearance = NSAppearance(named: .darkAqua)   // (the window is drawn dark in either appearance: its panels follow)
        window.backgroundColor = .black
        window.delegate = self
        view = KlangView(frame: NSRect(x: 0, y: 0, width: W, height: H))
        view.controller = self
        window.contentView = view
        window.acceptsMouseMovedEvents = true
        window.makeFirstResponder(view)
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
        if let path = pending { setImage(path) }
        let target = Bundle.main.bundleURL
        afterUpdate = CommandLine.arguments.contains("--after-update")
        if afterUpdate {
            Updater.afterUpdate(target: target)
            resumeAfterUpdate()
        } else if Bundle.main.bundlePath.hasSuffix(".app") {
            updateNote = Updater.pendingError(target: target)
        }
        if appVersion != nil, !afterUpdate, defaults.object(forKey: "updateCheck") as? Bool ?? true {
            DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) { [weak self] in self?.beginCheck() }
        }
    }

    // ---------- the update: the check (once a launch, off the main thread) and the flow

    func beginCheck(manual: Bool = false) {
        let repo = Updater.repo
        guard let version = appVersion, !repo.isEmpty else { return }
        DispatchQueue.global().async { [weak self] in
            let (release, status) = Updater.check(current: version, repo: repo, publicKey: Updater.publicKey)
            DispatchQueue.main.async {
                guard let self = self else { return }
                self.updateStatus = status
                self.updateRelease = release
                self.updateNote = nil
                if release != nil { self.maybeNotice() }
                self.redraw()
            }
        }
    }

    /// the notification, unless it was put off (LATER) or a build is on: it comes after the build
    func maybeNotice() {
        guard updateRelease != nil, !updateLater, !building, screen != .build, screen != .notice, screen != .updating else { return }
        noticeFrom = screen
        go(.notice)
    }

    /// the notification's well: the download's size, whether the maps are kept, the network rule
    var updateCost: [(Glyph, String, NSColor)] {
        guard let r = updateRelease else { return [] }
        let mine = ProcessInfo.processInfo.environment["KLANG_MAPS_KEY"] ?? payloadMapsKey
        let kept = !mine.isEmpty && mine == r.mapsKey
        let minutes = defaults.double(forKey: "lastBuildMinutes")
        let first = sizeWords(Double(r.size)) + ". " + (kept ? "Your maps are kept: a new disc in about a minute."
            : minutes > 0 ? "Every map is built again: about \(Int(minutes.rounded())) minutes." : "Every map is built again: it takes a while.")
        return [(.disc, first, gold), (.check, "Online and System Link need everyone on the same release.", cream)]
    }
    var payloadMapsKey: String {
        let url = (Bundle.main.resourceURL ?? URL(fileURLWithPath: ".")).appendingPathComponent("payload/recipe.json")
        guard let data = try? Data(contentsOf: url), let json = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return "" }
        return json["maps_key"] as? String ?? ""
    }

    func startUpdate() {
        guard let release = updateRelease else { return }
        let target = Bundle.main.bundleURL
        updateSteps = [(.working, "")] + [(.waiting, "")] + [(.waiting, "")] + [(.waiting, "")] + [(.waiting, "you press BUILD")]
        updateFailed = nil; updateFraction = 0; updateCancel = false
        go(.updating)
        guard Bundle.main.bundlePath.hasSuffix(".app") else {
            updateFailed = "This builder runs from a checkout, so it cannot replace itself. Download the release from its page."
            updateSteps[0] = (.failed, ""); redraw(); return
        }
        if target.path.contains("/AppTranslocation/") {
            updateFailed = "Move KLANG! to your Applications folder, then UPDATE: it cannot replace itself from here."
            updateSteps[0] = (.failed, ""); redraw(); return
        }
        DispatchQueue.global().async { [weak self] in
            func post(_ block: @escaping (Controller) -> Void) { DispatchQueue.main.async { if let c = self { block(c); c.redraw() } } }
            do {
                let folder = Updater.staging(for: target)
                do { try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true) } catch {
                    throw UpdateError("This folder cannot be written here: download the release from its page and move it where you like.")
                }
                let archive = folder.appendingPathComponent(release.assetName)
                try Updater.download(release, to: archive, progress: { done, total in
                    post { $0.updateFraction = Double(done) / Double(max(1, total)); $0.updateSteps[0] = (.working, "\(sizeWords(Double(done))) of \(sizeWords(Double(total)))") }
                }, cancelled: { self?.updateCancel ?? true })
                post { $0.updateSteps[0] = (.done, sizeWords(Double(release.size))); $0.updateSteps[1] = (.done, "matches"); $0.updateSteps[2] = (.working, "") }
                try Updater.beginInstall(archive: archive, target: target)
                post { $0.updateSteps[2] = (.done, ""); $0.updateSteps[3] = (.working, "") }
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.4) { NSApp.terminate(nil) }
            } catch {
                let message = (error as? UpdateError)?.description ?? error.localizedDescription
                post { c in
                    c.updateFailed = message == "stopped" ? "Stopped. Nothing was changed." : "The update stopped: " + message
                    if let k = c.updateSteps.firstIndex(where: { $0.0 == .working }) { c.updateSteps[k] = (.failed, "") }
                }
            }
        }
    }

    /// the relaunch after an update: the multiplayer menu on BUILD with the last build's choices, waiting for A
    func resumeAfterUpdate() {
        out = defaults.string(forKey: "lastOut") ?? out
        gdi = defaults.bool(forKey: "lastGdi")
        if let image = defaults.string(forKey: "lastImage"), FileManager.default.fileExists(atPath: image) {
            go(.menu); setImage(image)
        } else {
            go(.menu); setMenuFocus(0)
            updateNote = "Choose your disc image to build the new release."
        }
    }

    /// an image opened with the app (dropped on its icon, or "open -a KLANG! IMAGE")
    var pending: String?
    func application(_ sender: NSApplication, openFile filename: String) -> Bool {
        if view == nil { pending = filename } else if !building { go(.menu); setImage(filename) }
        return true
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }

    func windowShouldClose(_ sender: NSWindow) -> Bool {
        guard let running = process, running.isRunning else { return true }
        let alert = NSAlert()
        alert.messageText = "A disc is being built."
        alert.informativeText = "Stop it and quit? The maps made so far are kept: building again carries on."
        alert.addButton(withTitle: "Stop and quit")
        alert.addButton(withTitle: "Keep building")
        if alert.runModal() == .alertFirstButtonReturn {
            running.interrupt()
            running.waitUntilExit()
            return true
        }
        return false
    }

    func redraw() { view.needsDisplay = true; syncMusic() }
    var building: Bool { run == .running }
    var imageOK: Bool { if case .ok = check { return true } else { return false } }

    // ---------- the menu's four bars

    struct Bar { var name: String; var value: String?; var color: NSColor?; var enabled: Bool; var thumb: NSImage? = nil }
    /// the disc art (the cover 0GDTEX.PVR) is off in 0.1 (the user, 2026-12-21): no DISC ART item, no panel, no --cover, a cover left in the
    /// defaults is never read; the code stays behind this one switch for 0.2 (build_disc.py's DISC_ART is off too)
    static let discArtOn = false
    /// the multiplayer menu's BUILD (SHOW, RETRY, BUILDING) item, after IMAGE, FORMAT, SAVE TO and DISC ART
    let buildBar = Controller.discArtOn ? 4 : 3

    var bars: [Bar] {
        let imageValue: (String, NSColor?) = {
            switch check {
            case .none: return ("none", nil)
            case .checking: return ("checking…", nil)
            case .ok(let short): return (short + "  ✓", gold)
            case .bad: return ("not usable", amber)
            }
        }()
        let action: Bar = {
            switch run {
            case .running: return Bar(name: "BUILDING", value: "\(Int(fraction * 100))%", color: cream, enabled: true)
            case .done: return Bar(name: "SHOW", value: nil, color: nil, enabled: true)
            case .failed: return Bar(name: "RETRY", value: nil, color: nil, enabled: imageOK)
            case .idle: return Bar(name: "BUILD", value: nil, color: nil, enabled: imageOK)
            }
        }()
        var items = [Bar(name: "IMAGE", value: imageValue.0, color: imageValue.1, enabled: !building),
                     Bar(name: "FORMAT", value: gdi ? "GDI" : "CDI", color: cream, enabled: !building),
                     Bar(name: "SAVE TO", value: tilde(out), color: cream, enabled: !building)]
        if Controller.discArtOn {
            items.append(Bar(name: "DISC ART", value: discArt.map { ($0 as NSString).lastPathComponent } ?? "none", color: cream,
                             enabled: !building, thumb: coverThumb))
        }
        return items + [action]
    }

    /// the main menu's items: campaign and extras greyed (later discs), multiplayer, settings
    var homeItems: [Bar] {
        [Bar(name: "CAMPAIGN", value: "later", color: nil, enabled: false),
         Bar(name: "MULTIPLAYER", value: nil, color: nil, enabled: true),
         Bar(name: "EXTRAS", value: "later", color: nil, enabled: false),
         Bar(name: "SETTINGS", value: updateRelease != nil ? "update ready" : nil, color: updateRelease != nil ? gold : nil, enabled: true)]
    }

    /// this builder's release: the payload's commit (the app's version), or none from a checkout
    var release: String { appVersion ?? Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String ?? "from a checkout" }

    var settingsItems: [Bar] {
        [Bar(name: "UPDATE", value: updateRelease != nil ? "update ready" : release, color: updateRelease != nil ? gold : cream, enabled: true),
         Bar(name: "MENU MUSIC", value: menuMusic.map { musicOn ? ($0 as NSString).lastPathComponent : "off" } ?? "none", color: cream,
             enabled: true)]
    }

    /// the shown wheel's items
    var wheelItems: [Bar] {
        switch screen {
        case .home: return homeItems
        case .settings: return settingsItems
        default: return bars
        }
    }

    /// to SCREEN, its focus FOCUS or, for a wheel, where it was left
    func go(_ next: Screen, focus f: Int? = nil) {
        if screen.wheel { focusOf[screen] = focus }
        screen = next
        focus = f ?? focusOf[next] ?? 0
        if next.wheel { focusOf[next] = focus }
    }

    /// multiplayer's focus, set whether or not it is the shown screen
    func setMenuFocus(_ f: Int) {
        if screen == .menu { focus = f } else { focusOf[.menu] = f }
    }

    /// the main menu's answer: the build's state (its bar has no room for it)
    var homeAnswer: (String?, String, NSColor)? {
        switch run {
        case .running: return ("BUILDING", "\(Int(fraction * 100))%", cream)
        case .done(let disc): return ("READY", discLine(disc), cream)
        case .failed(let message): return (nil, message, amber)
        case .idle: return nil
        }
    }

    /// the menu's answer under the bars: a word and a line or three, or nothing
    var answer: (String?, String, NSColor)? {
        switch (check, run) {
        case (.bad(let message), _): return (nil, message, amber)
        case (_, .failed(let message)): return (nil, message, amber)
        case (_, .done(let disc)): return ("READY", discLine(disc), cream)
        default: return nil
        }
    }

    func discLine(_ disc: String) -> String {
        let url = URL(fileURLWithPath: disc)
        var bytes = 0.0
        if let walk = FileManager.default.enumerator(at: url.hasDirectoryPath ? url : url.deletingLastPathComponent(),
                                                     includingPropertiesForKeys: [.fileSizeKey]), url.pathExtension != "cdi" {
            for case let file as URL in walk { bytes += Double((try? file.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0) }
        } else {
            bytes = Double((try? url.resourceValues(forKeys: [.fileSizeKey]).fileSize) ?? 0)
        }
        let name = url.pathExtension == "cdi" ? url.lastPathComponent : url.deletingLastPathComponent().lastPathComponent
        return bytes > 0 ? "\(name) · \(sizeWords(bytes))" : name
    }

    /// the bar the player most likely wants next
    func nextFocus() -> Int { imageOK || building ? buildBar : 0 }

    /// the chosen cover as GD Menu shows it (cropped or letterboxed), small, for the multiplayer menu's DISC ART item
    var thumbKey: String?, thumbImage: NSImage?
    var coverThumb: NSImage? {
        guard let path = discArt else { return nil }
        let stamp = (try? FileManager.default.attributesOfItem(atPath: path)[.modificationDate] as? Date)?.timeIntervalSince1970 ?? 0
        let key = "\(path)|\(artLetterbox)|\(stamp)"
        if key == thumbKey { return thumbImage }
        thumbKey = key
        thumbImage = nil
        guard let image = NSImage(contentsOfFile: path), image.size.width > 0, image.size.height > 0 else { return nil }
        let w = image.size.width, h = image.size.height, side: CGFloat = 64
        let letterbox = artLetterbox
        thumbImage = NSImage(size: NSSize(width: side, height: side), flipped: false) { rect in
            NSColor.black.setFill(); rect.fill()
            if letterbox {
                let k = side / max(w, h)
                image.draw(in: NSRect(x: (side - w * k) / 2, y: (side - h * k) / 2, width: w * k, height: h * k))
            } else {
                let m = min(w, h)
                image.draw(in: rect, from: NSRect(x: (w - m) / 2, y: (h - m) / 2, width: m, height: m), operation: .copy, fraction: 1)
            }
            return true
        }
        return thumbImage
    }

    // ---------- the build's checklist: its steps, each with a lamp, a detail and what it does

    struct Step { var name: String; var lamp: Lamp; var detail: String; var about: String }

    /// the step the build is on (5: all done): read the maps, bake, convert, write; a build whose maps were all kept goes
    /// straight to writing
    var phase: Int {
        if case .done = run { return 5 }
        if writing { return 4 }
        if !rows.isEmpty { return 3 }
        if let r = reading, r >= 1 { return 2 }
        return 1
    }
    /// the row the side panel describes: the one the player highlights, or the build's own
    var buildHighlight: Int?
    var shownStep: Int { buildHighlight ?? min(phase, 4) }

    var steps: [Step] {
        let p = phase
        let failed: Bool = { if case .failed = run { return true } else { return false } }()
        let kept = p >= 4 && rows.isEmpty
        let idle = run == .idle
        func lamp(_ k: Int) -> Lamp { k < p ? .done : k > p || idle ? .waiting : failed ? .failed : .working }
        let short: String = { if case .ok(let s) = check { return s } else { return "" } }()
        let done = rows.filter { $0.step == "done" }.count
        let active = rows.filter { !$0.step.isEmpty && $0.step != "done" && $0.step != "failed" }.map { $0.name }
        let keptAbout = "Kept from your last build: nothing to do again."
        return [
            Step(name: "CHECK THE IMAGE", lamp: .done, detail: short,
                 about: "Your Xbox disc image, checked before the build: the right release, with every map in it."),
            Step(name: "READ THE MAPS", lamp: lamp(1), detail: kept ? "kept" : p == 1 ? "\(Int((reading ?? 0) * 100))%" : "",
                 about: kept ? keptAbout : "The maps are copied out of the image, each checked byte for byte against the release."),
            Step(name: "BAKE TEXTURES AND SKIES", lamp: lamp(2), detail: kept ? "kept" : "",
                 about: kept ? keptAbout : "The weapons' first-person textures and the skies are drawn from your disc's own maps."),
            Step(name: "CONVERT THE MAPS", lamp: lamp(3), detail: kept ? "kept" : rows.isEmpty ? "" : "\(done) of \(rows.count)",
                 about: kept ? keptAbout : "Each map is rebuilt for the Dreamcast, a few at a time." +
                    (p == 3 && !active.isEmpty ? " Now: \(active.joined(separator: ", "))." : "")),
            Step(name: "WRITE THE DISC", lamp: lamp(4), detail: p == 4 && !failed ? "writing" : "",
                 about: "The maps, the program and any disc art go into the disc image: " + (gdi ? "a GDI folder." : "one CDI file.")),
        ]
    }

    // ---------- doing what a target asks

    func activate(_ target: Target) {
        switch (screen, target) {
        case (let w, .bar(let k)) where w.wheel && k != focus:     // a click on another item moves the focus to it
            if wheelItems[k].enabled { focus = k }
        case (.home, .select): activate(.bar(focus)); return
        case (.home, .message): if case .failed = run { go(.build); showLog = true }
        case (.home, .bar(1)): go(.menu)
        case (.home, .bar(3)): go(.settings)
        case (.menu, .bar(0)): if !building { pickImage() }
        case (.menu, .bar(1)): if !building { go(.format, focus: gdi ? 1 : 0) }
        case (.menu, .bar(2)): if !building { pickOut() }
        case (.menu, .bar(3)) where Controller.discArtOn: if !building { go(.art, focus: 0) }
        case (.menu, .bar(buildBar)), (.menu, .select):
            if target == .select && focus != buildBar { activate(.bar(focus)); return }
            switch run {
            case .running: go(.build, focus: 0)
            case .done(let disc): NSWorkspace.shared.activateFileViewerSelecting([URL(fileURLWithPath: disc)])
            default: if imageOK { start() }
            }
        case (.menu, .message): if case .failed = run { go(.build); showLog = true }
        case (.menu, .back): go(.home, focus: 1)
        case (.settings, .select): activate(.bar(focus)); return
        case (.settings, .bar(0)): updateNote = nil; go(.update, focus: 1)
        case (.settings, .bar(1)): go(.music, focus: 0)
        case (.settings, .back): go(.home, focus: 3)
        case (.format, .row(let k)):
            if k < 2 { gdi = k == 1; focus = k } else { pickOut() }
        case (.format, .select):
            if focus < 2 { gdi = focus == 1 }
            if focus == 2 { pickOut() } else { go(.menu, focus: 1) }
        case (.format, .back): go(.menu, focus: 1)
        case (.notice, .select): startUpdate()
        case (.notice, .back): updateLater = true; go(noticeFrom == .notice || noticeFrom == .updating ? .home : noticeFrom)
        case (.updating, .select): if updateFailed != nil, let r = updateRelease, let u = URL(string: r.page) { NSWorkspace.shared.open(u) }
        case (.updating, .back):
            if updateFailed != nil { updateLater = true; go(noticeFrom == .notice || noticeFrom == .updating ? .home : noticeFrom) } else { updateCancel = true }
        case (.update, .row(let k)):
            focus = k
            if k == 1 {
                if updateRelease != nil { noticeFrom = .update; go(.notice) }
                else if appVersion != nil, !Updater.repo.isEmpty { updateNote = "Looking…"; beginCheck(manual: true) }
                else { updateNote = appVersion != nil ? "Not set up yet: nothing to check against." : "Updates are for the installed builder." }
            } else if k == 2 { defaults.set(!(defaults.object(forKey: "updateCheck") as? Bool ?? true), forKey: "updateCheck") }
        case (.update, .select): activate(.row(focus)); return
        case (.music, .row(let k)), (.art, .row(let k)):
            focus = k
            switch k {
            case 0: pickSetting()
            case 1: if screen == .music { defaults.set(!musicOn, forKey: "musicOn") } else { defaults.set(!artLetterbox, forKey: "artLetterbox") }
            default: defaults.removeObject(forKey: screen == .music ? "menuMusic" : "discArt")
            }
        case (.music, .level(let k)): focus = 1; setVolume(Double(k + 1) / 10)
        case (.music, .select), (.art, .select): activate(.row(focus)); return
        case (.update, .back): go(.settings, focus: 0)
        case (.music, .back): go(.settings, focus: 1)
        case (.art, .back): go(.menu, focus: 3)
        case (.build, .stop): focus = 1; stop()
        case (.build, .back): go(.menu, focus: buildBar)
        case (.build, .select): activate([Target.log, .stop, .finish][min(2, focus)]); return
        case (.build, .row(let k)): buildHighlight = k; showLog = false
        case (.build, .log): focus = 0; showLog.toggle()
        case (.build, .finish): if !building { go(.menu, focus: buildBar) }
        case (.build, .folder): if FileManager.default.fileExists(atPath: out) { NSWorkspace.shared.open(URL(fileURLWithPath: out)) }
        default: break
        }
        redraw()
    }

    /// Escape, B, Delete: one screen back (the main menu has none)
    func back() {
        if screen != .home { activate(.back) }
    }

    /// the arrow keys and the scroll wheel: a wheel's next enabled item (greyed ones skipped, the ends stop), or the next row
    func move(_ step: Int) {
        switch screen {
        case .home, .menu, .settings:
            let enabled = wheelItems.enumerated().filter { $0.element.enabled }.map { $0.offset }
            guard !enabled.isEmpty else { return }
            let here = enabled.firstIndex(of: focus) ?? 0
            focus = enabled[max(0, min(enabled.count - 1, here + step))]
        case .format: focus = (focus + step + 3) % 3
        case .update: focus = (focus + step + 3) % 3
        case .notice, .updating: return
        case .music, .art: focus = (focus + step + 3) % 3
        case .build: buildHighlight = max(0, min(4, shownStep + step)); showLog = false
        }
        redraw()
    }

    /// left and right: the music's volume, on its row; the disc art's keys
    func nudge(_ step: Int) {
        if screen == .art || screen == .build { focus = max(0, min(2, focus + step)); redraw(); return }
        guard screen == .music, focus == 1 else { return }
        setVolume(musicVolume + Double(step) / 10)
        redraw()
    }

    func hover(_ target: Target?) {
        switch (screen, target) {
        case (.format, .row(let k)?), (.update, .row(let k)?), (.music, .row(let k)?), (.art, .row(let k)?):
            if focus != k { focus = k; redraw() }
        case (.build, .row(let k)?):
            if buildHighlight != k { buildHighlight = k; redraw() }
        default: break
        }
    }

    // ---------- choosing

    /// the menu music's or the disc art's file, remembered (nothing in the build reads it yet)
    func pickSetting() {
        let music = screen == .music
        let panel = NSOpenPanel()
        panel.title = music ? "Music for the disc's menu" : "Art for the disc"
        panel.canChooseFiles = true
        panel.canChooseDirectories = false
        panel.allowedContentTypes = music ? [.audio] : [.png, .jpeg]
        panel.beginSheetModal(for: window) { [weak self] answer in
            if answer == .OK, let url = panel.url {
                UserDefaults.standard.set(url.path, forKey: music ? "menuMusic" : "discArt")
                self?.redraw()
            }
        }
    }

    @objc func pickImage() {
        let panel = NSOpenPanel()
        panel.title = "Your Xbox Halo disc image"
        panel.canChooseFiles = true
        panel.canChooseDirectories = true
        panel.beginSheetModal(for: window) { [weak self] answer in
            if answer == .OK, let url = panel.url { self?.setImage(url.path) }
        }
    }

    @objc func pickOut() {
        let panel = NSOpenPanel()
        panel.title = "Save the disc in"
        panel.canChooseFiles = false
        panel.canChooseDirectories = true
        panel.canCreateDirectories = true
        panel.directoryURL = URL(fileURLWithPath: FileManager.default.fileExists(atPath: out) ? out : NSHomeDirectory())
        panel.beginSheetModal(for: window) { [weak self] answer in
            if answer == .OK, let url = panel.url { self?.out = url.path; self?.redraw() }
        }
    }

    /// a new image: checked at once (build_disc.py --check: a second or two), the answer on the IMAGE bar
    func setImage(_ path: String) {
        guard !building else { return }
        image = path
        check = .checking
        if case .done = run { run = .idle }
        if case .failed = run { run = .idle }
        checker?.terminate()
        let task = command(["--check", "--progress", "json"])
        let pipe = Pipe()
        task.standardOutput = pipe
        task.standardError = pipe
        task.terminationHandler = { [weak self] finished in
            let data = pipe.fileHandleForReading.readDataToEndOfFile()
            DispatchQueue.main.async {
                guard let self = self, self.checker === finished else { return }
                self.checker = nil
                var answer = Check.bad("The image could not be checked.")
                for line in String(decoding: data, as: UTF8.self).split(separator: "\n") {
                    guard let event = Controller.event(String(line)) else { continue }
                    if event["event"] as? String == "checked" { answer = .ok(event["short"] as? String ?? "Halo") }
                    if event["event"] as? String == "error" { answer = .bad(event["message"] as? String ?? "?") }
                }
                self.check = answer
                self.setMenuFocus(self.nextFocus())
                self.redraw()
            }
        }
        do {
            try task.run()
            checker = task
        } catch {
            check = .bad("The builder could not start: \(error.localizedDescription)")
        }
        setMenuFocus(0)
        redraw()
    }

    /// the disc art as a PNG for build_disc.py (which reads PNG only): the file itself, or a JPEG redrawn as a PNG
    func coverPNG(_ path: String) -> String? {
        guard FileManager.default.isReadableFile(atPath: path) else { return nil }
        if (path as NSString).pathExtension.lowercased() == "png" { return path }
        guard let image = NSImage(contentsOfFile: path), let tiff = image.tiffRepresentation,
              let png = NSBitmapImageRep(data: tiff)?.representation(using: .png, properties: [:]) else { return nil }
        let temp = (NSTemporaryDirectory() as NSString).appendingPathComponent("klang-cover.png")
        return (try? png.write(to: URL(fileURLWithPath: temp))) != nil ? temp : nil
    }

    /// build_disc.py with the image and ARGS, by the app's own Python (or, from a checkout, KLANG_TOOLS's and python3)
    func command(_ args: [String]) -> Process {
        let task = Process()
        let resources = Bundle.main.resourceURL!
        let bundled = resources.appendingPathComponent("python/bin/python3")
        var script = resources.appendingPathComponent("tools/build_disc.py").path
        if FileManager.default.isExecutableFile(atPath: bundled.path) {
            task.executableURL = bundled
            task.arguments = ["-u", script, image ?? ""] + args
        } else {
            if let tools = ProcessInfo.processInfo.environment["KLANG_TOOLS"] { script = tools + "/build_disc.py" }
            task.executableURL = URL(fileURLWithPath: "/usr/bin/env")
            task.arguments = ["python3", "-u", script, image ?? ""] + args
        }
        var environment = ProcessInfo.processInfo.environment
        environment["PYTHONDONTWRITEBYTECODE"] = "1"
        task.environment = environment
        return task
    }

    static func event(_ line: String) -> [String: Any]? {
        guard line.hasPrefix("@@ "), let json = line.dropFirst(3).data(using: .utf8) else { return nil }
        return (try? JSONSerialization.jsonObject(with: json)) as? [String: Any]
    }

    // ---------- the build

    func start() {
        guard image != nil, !building else { return }
        try? FileManager.default.createDirectory(atPath: out, withIntermediateDirectories: true)
        var args = ["--out", out, gdi ? "--gdi" : "--cdi", "--progress", "json"]
        if Controller.discArtOn, let art = discArt {
            guard let png = coverPNG(art) else {
                run = .failed("The disc art \((art as NSString).lastPathComponent) can't be read: choose it again, or clear it.")
                redraw()
                return
            }
            args += ["--cover", png, "--cover-fit", artLetterbox ? "letterbox" : "crop"]
        }
        defaults.set(image, forKey: "lastImage"); defaults.set(out, forKey: "lastOut"); defaults.set(gdi, forKey: "lastGdi")
        let task = command(args)
        let pipe = Pipe()
        task.standardOutput = pipe
        task.standardError = pipe
        buffer = Data()
        pipe.fileHandleForReading.readabilityHandler = { [weak self] handle in
            let data = handle.availableData
            DispatchQueue.main.async { self?.consume(data) }
        }
        task.terminationHandler = { [weak self] finished in
            DispatchQueue.main.async {
                guard let self = self else { return }
                pipe.fileHandleForReading.readabilityHandler = nil
                self.consume(pipe.fileHandleForReading.readDataToEndOfFile())
                if self.run == .running {
                    self.run = finished.terminationStatus == 0 ? .idle : .failed("The builder stopped. The log says why.")
                }
                try? self.logFile?.close()
                self.logFile = nil
                self.process = nil
                if self.screen == .build, !self.building { self.focus = 2 }
                self.setMenuFocus(self.nextFocus())
                self.maybeNotice()
                self.redraw()
            }
        }
        rows = []
        log = []
        reading = 0
        writing = false
        fraction = 0
        secondsLeft = nil
        run = .running
        let logPath = (out as NSString).appendingPathComponent("halo-dc-build.log")
        FileManager.default.createFile(atPath: logPath, contents: nil)
        logFile = FileHandle(forWritingAtPath: logPath)
        do {
            try task.run()
            process = task
            go(.build, focus: 0)
            showLog = false
            buildHighlight = nil
        } catch {
            run = .failed("The builder could not start: \(error.localizedDescription)")
        }
        redraw()
    }

    func stop() {
        guard let running = process, running.isRunning else { return }
        running.interrupt()
        write("Stopping…")
    }

    func write(_ line: String) {
        log.append(line)
        if log.count > 2000 { log.removeFirst(log.count - 2000) }
        logFile?.write((line + "\n").data(using: .utf8)!)
    }

    func consume(_ data: Data) {
        buffer.append(data)
        while let newline = buffer.firstIndex(of: 0x0A) {
            let line = String(decoding: buffer[buffer.startIndex..<newline], as: UTF8.self)
            buffer.removeSubrange(buffer.startIndex...newline)
            handle(line)
        }
        redraw()
    }

    func handle(_ line: String) {
        guard let event = Controller.event(line), let kind = event["event"] as? String else {
            if !line.isEmpty { write(line) }
            return
        }
        switch kind {
        case "log":
            let map = event["map"] as? String
            write((map != nil ? "[\(map!)] " : "") + (event["text"] as? String ?? ""))
        case "read":
            let done = event["done"] as? Double ?? 0, total = event["total"] as? Double ?? 1
            reading = done / max(1, total)
        case "start":
            rows = (event["maps"] as? [[String: Any]] ?? []).map { MapRow(name: $0["name"] as? String ?? "?") }
            reading = nil
        case "step":
            let step = event["step"] as? String ?? ""
            let map = event["map"] as? String ?? ""
            if step == "disc" {
                writing = true
            } else if let k = rows.firstIndex(where: { $0.name == map }) {
                rows[k].step = step
                rows[k].seconds = event["seconds"] as? Double
            } else if !map.isEmpty && step == "copy" {
                reading = reading ?? 0
            }
        case "eta":
            fraction = event["fraction"] as? Double ?? fraction
            secondsLeft = event["seconds_left"] as? Double
        case "done":
            let disc = event["disc"] as? String ?? out
            write("Your disc is at \(disc) (\(Int((event["minutes"] as? Double ?? 0).rounded())) minutes).")
            fraction = 1
            defaults.set(event["minutes"] as? Double ?? 0, forKey: "lastBuildMinutes")
            run = .done(disc)
        case "error":
            let message = event["message"] as? String ?? "?"
            write(message)
            run = .failed(message)
        default:
            break
        }
    }
}

// ---------- the view: draws the screen it is on, and turns clicks, keys and drops into targets

final class KlangView: NSView {
    weak var controller: Controller!
    var targets: [(NSRect, Target)] = []
    var backs: [String: NSImage] = [:]
    override var isFlipped: Bool { true }
    override var acceptsFirstResponder: Bool { true }

    override init(frame: NSRect) {
        super.init(frame: frame)
        registerForDraggedTypes([.fileURL])
        addTrackingArea(NSTrackingArea(rect: bounds, options: [.mouseMoved, .activeAlways, .inVisibleRect], owner: self, userInfo: nil))
    }
    required init?(coder: NSCoder) { fatalError() }

    /// the still parts of a screen (the back, the web, the swirls, the orb), drawn once per screen and scale
    func still(_ name: String, _ paint: @escaping () -> Void) {
        let image = backs[name] ?? NSImage(size: NSSize(width: W, height: H), flipped: true) { _ in paint(); return true }
        backs[name] = image
        image.draw(in: bounds)
    }

    override func draw(_ dirtyRect: NSRect) {
        targets = []
        if !controller.screen.wheel { wheelShown = nil }
        switch controller.screen {
        case .home, .menu, .settings: drawWheel()
        case .format: drawFormat()
        case .build: drawBuild()
        case .update: drawUpdate()
        case .notice: drawNotice()
        case .updating: drawUpdating()
        case .music, .art: drawSetting()
        }
    }

    // (a wheel: the orb, the sockets on a dial, the bars, the answer, the helpers. Like the Xbox dashboard's (the user, 2026-12-21): the items are a
    // fixed strip along an arc about the orb that slides so the focused item rests at 0 degrees, just right of the orb: no wrap, nothing above
    // the first item or below the last; items more than `reach` places from the focus are gone, the farther ones fading as the strip slides)
    let menuCentre = NSPoint(x: 228, y: 262), dialRadius: CGFloat = 182
    /// the angle between neighbours, in degrees, and how many places from the focus an item shows
    let spacing: CGFloat = 22, reach: CGFloat = 3
    /// the item that sits at the arc's middle (0 degrees): the focused one, always
    var wheelTarget: CGFloat {
        CGFloat(max(0, min(controller.focus, controller.wheelItems.count - 1)))
    }
    /// the dial's turn, in items: eases toward its target as a critically damped spring (velocity kept, so a second press mid-turn
    /// retargets smoothly; within 2% of a one-item step in about 200 ms)
    var wheel: CGFloat = 0, spin: CGFloat = 0
    let stiffness: CGFloat = 29
    var timer: Timer?, lastTick: TimeInterval = 0, wheelShown: Screen?, scrolled: CGFloat = 0

    /// advance the turn by dt seconds toward the focus; true while it still moves
    @discardableResult
    func turn(_ dt: CGFloat) -> Bool {
        let target = wheelTarget, w = stiffness
        let e0 = wheel - target, v0 = spin, decay = exp(-w * dt)
        wheel = target + (e0 + (v0 + w * e0) * dt) * decay
        spin = (v0 - w * (v0 + w * e0) * dt) * decay
        if abs(wheel - target) < 0.002 && abs(spin) < 0.02 { wheel = target; spin = 0; return false }
        return true
    }

    func tick() {
        let now = ProcessInfo.processInfo.systemUptime
        let moving = turn(CGFloat(min(now - lastTick, 0.05)))
        lastTick = now
        needsDisplay = true
        if !moving || !controller.screen.wheel { timer?.invalidate(); timer = nil }
    }

    func drawWheel() {
        let c = menuCentre, R = dialRadius, screen = controller.screen
        if wheelShown != screen { wheel = wheelTarget; spin = 0; wheelShown = screen }     // a new screen: no turn
        if timer == nil && (wheel != wheelTarget || spin != 0) {
            lastTick = ProcessInfo.processInfo.systemUptime
            let t = Timer(timeInterval: 1.0 / 60, repeats: true) { [weak self] _ in self?.tick() }
            RunLoop.main.add(t, forMode: .common)
            timer = t
        }
        // the band turns, so it is drawn each frame between the cached back and the cached orb (whose halo lies over it)
        still("menu") { background(c, r: 120) }
        let angle = { (k: Int) -> CGFloat in (CGFloat(k) - self.wheel) * self.spacing }
        let bars = controller.wheelItems
        let first = max(0, wheel - reach), last = min(CGFloat(bars.count - 1), wheel + reach)     // (the band spans the items that show)
        dialBand(c, R: R, from: (first - wheel) * spacing - 26, to: (last - wheel) * spacing + 26, ticks: angle(0))
        still("menu-orb") { litOrb(at: c, r: 120) }
        title()
        if let crumb = [Screen.menu: "MULTIPLAYER", .settings: "SETTINGS"][screen] {
            text(crumb, NSPoint(x: 33, y: 68), label(12, 500), color: dim, kern: 2.5)
        }
        guard let g = NSGraphicsContext.current?.cgContext else { return }
        // far items first, so the nearer one lies on top where they cross
        for k in (0..<bars.count).sorted(by: { abs(CGFloat($0) - wheel) > abs(CGFloat($1) - wheel) }) {
            let bar = bars[k]
            // (outside the four rows: gone, fading as the dial turns it out; the focus is the one lit item, and every other item is
            // drawn alike, whatever its distance from it: one size and one dimness, no gradient (the user, 2026-12-21))
            let out = max(0, abs(CGFloat(k) - wheel) - reach)
            let d: CGFloat = k == controller.focus ? 0 : 1
            let a = angle(k) * .pi / 180
            let p = NSPoint(x: c.x + R * cos(a), y: c.y + R * sin(a))
            let lit = controller.focus == k && bar.enabled
            let scale = 1 - 0.04 * d, alpha = max(0, 1 - out) * (1 - 0.15 * d)
            if alpha < 0.02 { continue }
            let shift: CGFloat = lit ? 16 : 0
            g.saveGState()
            g.setAlpha(alpha)
            g.beginTransparencyLayer(auxiliaryInfo: nil)
            let t = NSAffineTransform()
            t.translateX(by: p.x, yBy: p.y); t.scale(by: scale); t.translateX(by: -p.x, yBy: -p.y)
            t.concat()
            tubeSocket(p, r: 25, towards: c, lit: lit)
            let r = flatBar(bar.name, bar.value, socket: p, left: p.x + 48 + shift, right: min(684, p.x + 309) + shift, lit: lit,
                            enabled: bar.enabled, valueColor: bar.color, thumb: bar.thumb)
            g.endTransparencyLayer()
            g.restoreGState()
            let hit = NSRect(x: p.x - 26, y: r.minY - 6, width: r.maxX - p.x + 26, height: r.height + 12)
            targets.append((NSRect(x: p.x + (hit.minX - p.x) * scale, y: p.y + (hit.minY - p.y) * scale,
                                   width: hit.width * scale, height: hit.height * scale), .bar(k)))
        }
        // the focused item's target last, so it wins where targets overlap
        if let i = targets.firstIndex(where: { $0.1 == .bar(controller.focus) }) { targets.append(targets.remove(at: i)) }
        if let (word, line, color) = screen == .menu ? controller.answer : screen == .home ? controller.homeAnswer : nil {
            let r = word != nil ? NSRect(x: 380, y: 414, width: 304, height: 54) : NSRect(x: 380, y: 404, width: 304, height: 80)
            plate(r, cut: 12, lit: word != nil, rivets: false)
            var x = r.minX + 22
            if let word = word {
                let wf = label(14, 600)
                x += text(word, NSPoint(x: x, y: capTop(wf, r.midY)), wf, color: cream, kern: 2, shine: 6) + 12
                let vf = small(13.5)
                text(fit(line, vf, r.maxX - 20 - x), NSPoint(x: x, y: capTop(vf, r.midY)), vf, color: color)
            } else {
                let vf = small(12.5)
                let lines = wrap(line, vf, r.width - 40, max: 3)
                let top = r.midY - CGFloat(lines.count) * 8.5
                for (k, l) in lines.enumerated() { text(l, NSPoint(x: x, y: top + CGFloat(k) * 17), vf, color: color, kern: 0.2) }
                targets.append((r, .message))
            }
        }
        let (a, b) = helpers(a: "SELECT", b: "BACK", bEnabled: screen != .home)
        targets.append((a, .select))
        if screen != .home { targets.append((b, .back)) }
    }

    // (a panel screen: a small orb, the header, a panel a row, the read-out, BACK and SELECT: the format and the settings)
    struct Row { var name: String; var value: String; var on: Bool; var glyph: Glyph; var level: Double? = nil }

    func drawPanels(_ name: String, header: String, note: (String, String)?, rows: [Row], info: (String, [String])?) {
        let c = NSPoint(x: 150, y: 215)
        still(name) { background(c, r: 72, swirlScale: 0.6); litOrb(at: c, r: 72) }
        title()
        let hr = NSRect(x: 300, y: 70, width: 460, height: 66)
        plate(hr, cut: 14)
        let hf = label(20, 600)
        text(header, NSPoint(x: hr.minX + 36, y: capTop(hf, hr.midY)), hf, kern: 3, shine: 8)
        if let (word, value) = note {
            let sf = small(13)
            let w = text(value, NSPoint(x: hr.maxX - 36, y: capTop(sf, hr.midY)), sf, color: cream, align: .right)
            text(word, NSPoint(x: hr.maxX - 44 - w, y: capTop(sf, hr.midY)), sf, color: dim, align: .right)
        }
        for (k, row) in rows.enumerated() {
            let r = NSRect(x: 340, y: 160 + CGFloat(k) * 92, width: 420, height: 78)
            let on = row.on
            let tab = chamfer(NSRect(x: r.minX + 30, y: r.minY - 2, width: 200, height: 24), 0, 10)
            (on ? bright.withAlphaComponent(0.9) : base.withAlphaComponent(0.55)).setFill(); tab.fill()
            plate(r, cut: 16, lit: on)
            if controller.focus == k && !on {
                let ring = chamfer(r.insetBy(dx: -3, dy: -3), 19, 9)
                ring.lineWidth = 1.2
                glow(hot, 8) { bright.withAlphaComponent(0.7).setStroke(); ring.stroke() }
            }
            let nf = label(on ? 21 : 18, 600)
            text(row.name, NSPoint(x: r.minX + 56, y: r.minY + 14), nf, color: on ? cream : dim, kern: 3, shine: on ? 8 : 0)
            let vf = small(13.5)
            text(fit(row.value, vf, r.width - 80, middle: row.value.contains("/")), NSPoint(x: r.minX + 56, y: r.minY + 46), vf,
                 color: on ? cream : dim)
            let oc = NSPoint(x: r.minX - 4, y: r.midY)
            let o = NSBezierPath(ovalIn: NSRect(x: oc.x - 30, y: oc.y - 30, width: 60, height: 60))
            glow(base, on ? 18 : 6) {
                NSGradient(colors: on ? [cream, bright, hot] : [rgb(0.5, 0.18, 0.08), deep, deeper])!
                    .draw(in: o, relativeCenterPosition: NSPoint(x: -0.2, y: 0.3))
            }
            o.lineWidth = on ? 3 : 1.5
            (on ? hot : hot.withAlphaComponent(0.6)).setStroke(); o.stroke()
            let gl = glyph(row.glyph, at: oc, size: 26)
            gl.lineWidth = 2.4
            (on ? deep : dim).setStroke(); gl.stroke()
            targets.append((NSRect(x: oc.x - 30, y: r.minY - 4, width: r.maxX - oc.x + 30, height: r.height + 8), .row(k)))
            if let level = row.level {     // (ten steps of volume, at the row's right; each a target)
                for i in 0..<10 {
                    let cell = NSRect(x: r.maxX - 196 + CGFloat(i) * 17, y: r.minY + 16 - CGFloat(i) * 1.2, width: 12, height: 22 + CGFloat(i) * 1.2)
                    let lit = Double(i) < (level * 10).rounded()
                    let path = chamfer(cell, 0, 4)
                    (lit ? (on ? bright : hot.withAlphaComponent(0.6)) : deeper.withAlphaComponent(0.9)).setFill(); path.fill()
                    path.lineWidth = 1
                    hot.withAlphaComponent(lit ? 0.9 : 0.4).setStroke(); path.stroke()
                    targets.append((cell.insetBy(dx: -2, dy: -4), .level(i)))
                }
            }
        }
        if let info = info {
            let ir = NSRect(x: 40, y: 330, width: 240, height: 92)
            plate(ir, cut: 14)
            let inf = label(18, 600)
            text(info.0, NSPoint(x: ir.minX + 28, y: ir.minY + 16), inf, kern: 3, shine: 6)
            let rf = small(13)
            for (k, line) in info.1.prefix(2).enumerated() {
                text(fit(line, rf, ir.width - 56), NSPoint(x: ir.minX + 28, y: ir.minY + 52 + CGFloat(k) * 18), rf, color: cream)
            }
        }
        targets.append((orb(at: NSPoint(x: 120, y: 525), "B", "BACK", left: true), .back))
        targets.append((orb(at: NSPoint(x: 680, y: 525), "A", "SELECT", left: false, curl: true), .select))
    }

    func drawFormat() {
        let ctl = controller!
        let shown: String = { if case .ok(let short) = ctl.check { return short } else { return "none" } }()
        let chosen = formats[ctl.gdi ? 1 : 0]
        drawPanels("format", header: "FORMAT", note: ("Image:", shown),
                   rows: [Row(name: formats[0].0, value: formats[0].1, on: !ctl.gdi, glyph: .disc),
                          Row(name: formats[1].0, value: formats[1].1, on: ctl.gdi, glyph: .disc),
                          Row(name: "SAVE TO", value: tilde(ctl.out), on: ctl.focus == 2, glyph: .folder)],
                   info: (chosen.0, [chosen.2]))
    }

    func drawUpdate() {
        let ctl = controller!
        var rows = [Row(name: "THIS RELEASE", value: ctl.release, on: false, glyph: .disc)]
        if let r = ctl.updateRelease {
            rows.append(Row(name: "NEW RELEASE", value: "\(r.version), \(sizeWords(Double(r.size))): SELECT to update", on: ctl.focus == 1, glyph: .disc))
        } else {
            let words: String
            if ctl.appVersion == nil { words = "Updates are for the installed builder" }
            else if Updater.repo.isEmpty { words = "Not set up yet" }
            else { words = ["up to date": "You have the newest release", "no connection": "No connection", "newer": "A new release is out"][ctl.updateStatus ?? ""]
                ?? (ctl.updateStatus.map { $0.prefix(1).uppercased() + $0.dropFirst() } ?? "Look for a newer release") }
            rows.append(Row(name: "CHECK NOW", value: ctl.updateNote ?? words, on: false, glyph: .check))
        }
        let on = ctl.defaults.object(forKey: "updateCheck") as? Bool ?? true
        rows.append(Row(name: "CHECK ON LAUNCH", value: on ? "on: one look at the release page" : "off: only CHECK NOW looks", on: false, glyph: .check))
        let info: (String, [String])
        if let r = ctl.updateRelease { info = (r.version, Array(r.notes.prefix(1)) + (r.notes.count > 1 ? ["And \(r.notes.count - 1) more."] : [])) }
        else if ctl.appVersion != nil { info = (Updater.repo.isEmpty ? "NOT SET UP" : "UPDATES", ["A new release is offered here", "when one is published."]) }
        else { info = ("UPDATES", ["Updates are for the", "installed builder."]) }
        drawPanels("update", header: "UPDATE", note: nil, rows: rows, info: info)
    }

    /// the menu's back, still: the web, the swirls and the orb, under the notification
    func drawBack() {
        let c = menuCentre
        still("menu") { background(c, r: 120) }
        still("menu-orb") { litOrb(at: c, r: 120) }
        title()
    }

    /// the new release: the version, the signed notes, what the update costs, B LATER and A UPDATE
    func drawNotice() {
        guard let r = controller.updateRelease else { return }
        drawBack()
        heavyFrame(NSRect(x: 168, y: 96, width: 464, height: 372), cut: 24, thick: 16)
        let hr = NSRect(x: 196, y: 72, width: 270, height: 44)
        plate(hr, cut: 12, lit: true, rivets: false)
        let hf = label(17, 600)
        text("NEW RELEASE", NSPoint(x: hr.minX + 26, y: capTop(hf, hr.midY)), hf, color: cream, kern: 3, shine: 8)
        let x0: CGFloat = 196, x1: CGFloat = 604
        let w = text(r.version, NSPoint(x: x0, y: 140), label(30, 700), color: cream, kern: 2, shine: 10)
        text("you have \(controller.release)", NSPoint(x: x0 + w + 16, y: 156), small(13.5), color: dim)
        let rule = NSBezierPath(); rule.move(to: NSPoint(x: x0, y: 196)); rule.line(to: NSPoint(x: x1, y: 196))
        rule.lineWidth = 1; hot.withAlphaComponent(0.5).setStroke(); rule.stroke()
        text("WHAT'S NEW", NSPoint(x: x0, y: 208), label(11.5, 600), color: dim, kern: 2.5)
        let nf = small(14)
        var y: CGFloat = 232
        for note in r.notes {
            for (k, line) in wrap(note, nf, x1 - x0 - 22, max: 2).enumerated() {
                if k == 0 { hot.setFill(); NSBezierPath(ovalIn: NSRect(x: x0 + 2, y: y + 7, width: 6, height: 6)).fill() }
                text(line, NSPoint(x: x0 + 18, y: y), nf, color: cream, kern: 0.2); y += 21
            }
            y += 5
        }
        let well = chamfer(NSRect(x: x0 - 6, y: 362, width: x1 - x0 + 12, height: 74), 8, 4)
        rgb(0.04, 0.008, 0.002, 0.8).setFill(); well.fill(); well.lineWidth = 1; hot.withAlphaComponent(0.45).setStroke(); well.stroke()
        let lf = small(13)
        for (k, (g, line, color)) in controller.updateCost.enumerated() {
            let p = NSPoint(x: x0 + 16, y: 384 + CGFloat(k) * 28)
            let gp = glyph(g, at: p, size: 13); gp.lineWidth = 1.6; hot.setStroke(); gp.stroke()
            text(fit(line, lf, x1 - x0 - 30), NSPoint(x: p.x + 20, y: capTop(lf, p.y)), lf, color: color, kern: 0.2)
        }
        targets.append((orb(at: NSPoint(x: 120, y: 525), "B", "LATER", left: true), .back))
        targets.append((orb(at: NSPoint(x: 680, y: 525), "A", "UPDATE", left: false, curl: true), .select))
    }

    /// the update's five steps as lamps (the build's checklist style), the download's bar, or why it stopped
    func drawUpdating() {
        let ctl = controller!
        drawBack()
        let failed = ctl.updateFailed
        heavyFrame(NSRect(x: 168, y: 96, width: 464, height: 372), cut: 24, thick: 16)
        let hr = NSRect(x: 196, y: 72, width: 270, height: 44)
        plate(hr, cut: 12, lit: failed == nil, rivets: false)
        let hf = label(17, 600)
        text(failed != nil ? "NOT INSTALLED" : "UPDATING", NSPoint(x: hr.minX + 26, y: capTop(hf, hr.midY)), hf, color: failed != nil ? amber : cream, kern: 3, shine: 8)
        let names = ["DOWNLOAD", "CHECK SIGNATURE", "INSTALL", "RESTART", "BUILD THE NEW DISC"]
        let nf = label(13.5, 600), df = small(13.5)
        let pulse = CGFloat((now() * 1.4).truncatingRemainder(dividingBy: 1))
        for k in 0..<5 {
            let (state, detail) = k < ctl.updateSteps.count ? ctl.updateSteps[k] : (Lamp.waiting, "")
            let r = NSRect(x: 190, y: 136 + CGFloat(k) * 44, width: 420, height: 38)
            if state == .working || state == .failed {
                let box = chamfer(r, 8, 4); hot.withAlphaComponent(0.14).setFill(); box.fill(); box.lineWidth = 1.2
                glow(hot, 6) { bright.withAlphaComponent(0.75).setStroke(); box.stroke() }
            }
            lamp(NSPoint(x: r.minX + 22, y: r.midY), state, pulse: pulse)
            let color: NSColor = state == .failed ? amber : state == .waiting ? dim.withAlphaComponent(0.6) : cream
            text(names[k], NSPoint(x: r.minX + 46, y: capTop(nf, r.midY)), nf, color: color, kern: 1.6, shine: state == .working ? 6 : 0)
            if !detail.isEmpty {
                text(detail, NSPoint(x: r.maxX - 14, y: capTop(df, r.midY)), df,
                     color: state == .working ? hot : state == .done ? gold : state == .failed ? amber : dim, align: .right)
            }
        }
        let y: CGFloat = 136 + 5 * 44 + 14
        if let failed = failed {
            for (k, l) in wrap(failed, small(13), 408, max: 3).enumerated() { text(l, NSPoint(x: 196, y: y + CGFloat(k) * 18), small(13), color: amber, kern: 0.2) }
        } else {
            let bar = chamfer(NSRect(x: 196, y: y, width: 408, height: 14), 5, 2); deeper.setFill(); bar.fill(); bar.lineWidth = 1; hot.withAlphaComponent(0.5).setStroke(); bar.stroke()
            if ctl.updateFraction > 0.01 {
                glow(hot, 8) { NSGradient(colors: [bright, hot, base])!.draw(in: chamfer(NSRect(x: 196, y: y, width: 408 * CGFloat(min(1, ctl.updateFraction)), height: 14), 5, 2), angle: 90) }
            }
            text("The disc you built stays until the new one is made.", NSPoint(x: 196, y: y + 26), small(13), color: dim, kern: 0.2)
        }
        targets.append((orb(at: NSPoint(x: 120, y: 525), "B", failed != nil ? "CLOSE" : "CANCEL", left: true), .back))
        if failed != nil { targets.append((orb(at: NSPoint(x: 680, y: 525), "A", "RELEASE PAGE", left: false, curl: true), .select)) }
    }

    /// the menu music: the file, the volume (on / off, ten steps), CLEAR; it plays in this window only
    func drawSetting() {
        let ctl = controller!
        if ctl.screen == .art { drawArt(); return }
        let path = ctl.menuMusic
        drawPanels("music", header: "KLANG! MENU MUSIC", note: nil,
                   rows: [Row(name: "CHOOSE", value: ctl.musicError ?? path.map { tilde($0) } ?? "No music: silence", on: path != nil,
                              glyph: .note),
                          Row(name: "VOLUME", value: ctl.musicOn ? "On  ·  ← → to set" : "Off  ·  A turns it on", on: ctl.musicOn,
                              glyph: .note, level: ctl.musicVolume),
                          Row(name: "CLEAR", value: path != nil ? "Back to silence" : "Nothing to clear", on: false, glyph: .stop)],
                   info: nil)
    }

    /// the disc art, in the done screen's layout: the cover GD Menu will show inside the glass ring (crop or letterbox), the
    /// panel (the file, the fit, what it is), the page dots (the settings' three), CHOOSE / FIT / CLEAR keys, BACK and SELECT
    func drawArt() {
        let ctl = controller!
        let path = ctl.discArt
        let c = NSPoint(x: 400, y: 196), R: CGFloat = 140
        still("art") { background(c, r: R, swirlScale: 0); brackets(c, R: R); glassRing(c, r: R) }
        title()
        // (the cover's square in the ring: 256 x 256 on the disc, shown at 150)
        let sq = NSRect(x: c.x - 75, y: c.y - 75, width: 150, height: 150)
        let image = path.flatMap { NSImage(contentsOfFile: $0) }.flatMap { $0.size.width > 0 && $0.size.height > 0 ? $0 : nil }
        if let image = image {
            glow(NSColor.black, 10) { NSColor.black.setFill(); sq.fill() }
            let w = image.size.width, h = image.size.height
            if ctl.artLetterbox {
                let k = sq.width / max(w, h)
                image.draw(in: NSRect(x: sq.midX - w * k / 2, y: sq.midY - h * k / 2, width: w * k, height: h * k),
                           from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: true, hints: [.interpolation: NSNumber(value: NSImageInterpolation.high.rawValue)])
            } else {
                let side = min(w, h)
                image.draw(in: sq, from: NSRect(x: (w - side) / 2, y: (h - side) / 2, width: side, height: side),
                           operation: .sourceOver, fraction: 1, respectFlipped: true, hints: [.interpolation: NSNumber(value: NSImageInterpolation.high.rawValue)])
            }
            let edge = NSBezierPath(rect: sq.insetBy(dx: -1, dy: -1))
            edge.lineWidth = 1.5
            glow(hot, 6) { bright.withAlphaComponent(0.85).setStroke(); edge.stroke() }
        } else {
            // (no art: an empty frame, dashed, with a picture in it and its words)
            rgb(0.12, 0.025, 0.008, 0.85).setFill(); sq.fill()
            let edge = NSBezierPath(rect: sq.insetBy(dx: 0.5, dy: 0.5))
            edge.lineWidth = 1.5
            edge.setLineDash([9, 6], count: 2, phase: 0)
            glow(hot, 5) { hot.withAlphaComponent(0.85).setStroke(); edge.stroke() }
            for (x, y, dx, dy) in [(sq.minX, sq.minY, 1, 1), (sq.maxX, sq.minY, -1, 1), (sq.minX, sq.maxY, 1, -1), (sq.maxX, sq.maxY, -1, -1)]
                as [(CGFloat, CGFloat, CGFloat, CGFloat)] {
                let corner = NSBezierPath()
                corner.move(to: NSPoint(x: x, y: y + 16 * dy)); corner.line(to: NSPoint(x: x, y: y)); corner.line(to: NSPoint(x: x + 16 * dx, y: y))
                corner.lineWidth = 2.5
                glow(hot, 6) { bright.setStroke(); corner.stroke() }
            }
            let gl = glyph(.picture, at: NSPoint(x: sq.midX, y: sq.midY - 14), size: 46)
            gl.lineWidth = 3
            glow(hot, 6) { dim.setStroke(); gl.stroke() }
            let nf = label(12, 600)
            text(path == nil ? "NO ART" : "CAN'T READ IT", NSPoint(x: sq.midX, y: sq.midY + 26), nf, color: cream, kern: 2.5, align: .center)
        }
        glassShine(c, r: R)
        // (the panel: the file, the fit, what it becomes)
        let pr = NSRect(x: 220, y: 368, width: 360, height: 140)
        plate(pr, cut: 16)
        text("MULTIPLAYER", NSPoint(x: pr.minX + 34, y: pr.minY + 12), label(9.5, 600), color: dim, kern: 2.2)
        for slot in [NSRect(x: pr.maxX - 48, y: pr.minY + 13, width: 26, height: 4), NSRect(x: pr.minX + 18, y: pr.maxY - 17, width: 26, height: 4)] {
            ink.setFill(); NSBezierPath(roundedRect: slot, xRadius: 2, yRadius: 2).fill()
        }
        let hf = label(21, 600)
        text("DISC ART", NSPoint(x: pr.midX, y: capTop(hf, pr.minY + 42)), hf, kern: 3, align: .center, shine: 8)
        let lf = small(13.5), vf = small(13.5, 600)
        let lines: [(String, String)] = [
            ("File:", path.map { ($0 as NSString).lastPathComponent } ?? "none: the disc as before"),
            ("Fit:", ctl.artLetterbox ? "Letterbox: all of it, on black" : "Crop: the centre square"),
            ("Shows as:", "GD Menu cover, 256 × 256")]
        for (k, (name, value)) in lines.enumerated() {
            let y = capTop(lf, pr.minY + 72 + CGFloat(k) * 21)
            text(name, NSPoint(x: pr.minX + 116, y: y), lf, color: dim, align: .right)
            text(fit(value, vf, pr.maxX - 28 - (pr.minX + 126), middle: k == 0), NSPoint(x: pr.minX + 126, y: y), vf, color: cream)
        }
        pageDots(NSRect(x: pr.midX - 48, y: pr.maxY - 4, width: 96, height: 20), count: 5, lit: 3)     // (multiplayer's five, DISC ART's lit)
        // (the keys, under the panel; the focused one lit)
        let keys: [(String, Glyph)] = [("CHOOSE", .picture), ("FIT", .picture), ("CLEAR", .stop)]
        for (k, (word, g)) in keys.enumerated() {
            let r = NSRect(x: 213 + CGFloat(k) * 128, y: 540, width: 118, height: 32)
            key(r, word, k == 1 ? nil : g, on: ctl.focus == k, enabled: k != 2 || path != nil)
            targets.append((r.insetBy(dx: -4, dy: -4), .row(k)))
        }
        targets.append((orb(at: NSPoint(x: 120, y: 525), "B", "BACK", left: true), .back))
        targets.append((orb(at: NSPoint(x: 680, y: 525), "A", "SELECT", left: false, curl: true), .select))
    }

    // (the build: a framed checklist (a lamp a step) wired by a cable to the disc being burned, the step's side panel, the
    // tabs on the panel's edge, BACK and SELECT)
    let discCentre = NSPoint(x: 620, y: 172), discRadius: CGFloat = 116
    /// the disc's turn and speed (radians, radians a second), the burn shown (eased toward the build's fraction), the glow
    var discAngle: CGFloat = 0.6, discRate: CGFloat = 0.5, discBurn: CGFloat = 0, discLight: CGFloat = 0
    var buildTimer: Timer?, buildTick: TimeInterval = 0
    /// the clock the lamps pulse by (a harness sets it)
    var now: () -> TimeInterval = { ProcessInfo.processInfo.systemUptime }

    /// the disc's speed it eases toward, and how fast (seconds): slow before, fast while building, a slow stop when done,
    /// a quick stop when it fails
    var discTarget: (CGFloat, CGFloat) {
        switch controller.run {
        case .running: return (7, 0.7)
        case .done: return (0, 1.1)
        case .failed: return (0, 0.25)
        case .idle: return (0.5, 0.8)
        }
    }

    /// advance the disc by DT seconds; true while anything on the build's screen still moves
    @discardableResult
    func spinDisc(_ dt: CGFloat) -> Bool {
        let (target, tau) = discTarget
        discRate = target + (discRate - target) * exp(-dt / tau)
        if target == 0 && discRate < 0.02 { discRate = 0 }
        discAngle = (discAngle + discRate * dt).truncatingRemainder(dividingBy: 2 * .pi)
        discBurn += (CGFloat(controller.fraction) - discBurn) * (1 - exp(-dt / 0.35))
        let done: CGFloat = { if case .done = controller.run { return 1 } else { return 0 } }()
        discLight += (done - discLight) * (1 - exp(-dt / 0.6))
        return discMoving
    }

    /// whether the disc still turns, burns or brightens, or a lamp pulses
    var discMoving: Bool {
        let done: CGFloat = { if case .done = controller.run { return 1 } else { return 0 } }()
        return discRate > 0 || discTarget.0 > 0 || controller.building || abs(discBurn - CGFloat(controller.fraction)) > 0.002
            || abs(discLight - done) > 0.01
    }

    func buildFrame() {
        let t = now()
        let moving = spinDisc(CGFloat(min(t - buildTick, 0.05)))
        buildTick = t
        needsDisplay = true
        if !moving || controller.screen != .build { buildTimer?.invalidate(); buildTimer = nil }
    }

    func drawBuild() {
        let ctl = controller!
        let c = discCentre, R = discRadius
        if buildTimer == nil && discMoving {
            buildTick = now()
            let t = Timer(timeInterval: 1.0 / 60, repeats: true) { [weak self] _ in self?.buildFrame() }
            RunLoop.main.add(t, forMode: .common)
            buildTimer = t
        }
        still("build") { background(c, r: R, swirlScale: 0.85) }
        title()
        text("MULTIPLAYER", NSPoint(x: 33, y: 68), label(12, 500), color: dim, kern: 2.5)
        let failed: String? = { if case .failed(let m) = ctl.run { return m } else { return nil } }()
        let finished: Bool = { if case .done = ctl.run { return true } else { return false } }()
        // (the cable from the panel up and over to the disc, under both)
        let cable = NSBezierPath()
        cable.move(to: NSPoint(x: 432, y: 112))
        cable.curve(to: NSPoint(x: c.x - R + 2, y: c.y - 6), controlPoint1: NSPoint(x: 446, y: 24), controlPoint2: NSPoint(x: 500, y: 70))
        cable.lineCapStyle = .round
        cable.lineWidth = 6
        glow(hot, 8) { deeper.setStroke(); cable.stroke() }
        cable.lineWidth = 4
        base.withAlphaComponent(0.9).setStroke(); cable.stroke()
        cable.lineWidth = 1.3
        bright.withAlphaComponent(0.8).setStroke(); cable.stroke()
        hot.setFill()
        NSBezierPath(roundedRect: NSRect(x: 426, y: 103, width: 12, height: 10), xRadius: 2, yRadius: 2).fill()
        burnDisc(c, R: R, angle: discAngle, rate: discRate, burn: discBurn, failed: failed != nil, light: discLight)
        // (the framed checklist: a heavy frame, the rows, the tabs in a well along its bottom)
        let f = NSRect(x: 46, y: 112, width: 428, height: 336)
        heavyFrame(f, cut: 24, thick: 16)
        let hr = NSRect(x: 74, y: 88, width: 250, height: 44)
        plate(hr, cut: 12, lit: finished, rivets: false)
        let hf = label(17, 600)
        text(failed != nil ? "STOPPED" : finished ? "DONE" : "BUILDING", NSPoint(x: hr.minX + 26, y: capTop(hf, hr.midY)), hf,
             color: failed != nil ? amber : cream, kern: 3, shine: 8)
        let inner = NSRect(x: f.minX + 24, y: f.minY + 34, width: f.width - 48, height: 236)
        if ctl.showLog {
            let lf = mono(11)
            let fits = Int((inner.height - 8) / 18)
            var shown: [(String, Bool)] = []
            for (k, line) in ctl.log.enumerated().reversed() {
                let newest = k >= ctl.log.count - 2
                shown.insert(contentsOf: wrap(line, lf, inner.width - 16, max: 4).map { ($0, newest) }, at: 0)
                if shown.count >= fits { break }
            }
            for (k, (line, newest)) in shown.suffix(fits).enumerated() {
                text(line, NSPoint(x: inner.minX + 8, y: inner.minY + 6 + CGFloat(k) * 18), lf, color: newest ? cream : dim, kern: 0)
            }
        } else {
            let pulse = CGFloat((now() * 1.4).truncatingRemainder(dividingBy: 1))
            let nf = label(13.5, 600), df = small(13.5)
            for (k, step) in ctl.steps.enumerated() {
                let r = NSRect(x: inner.minX, y: inner.minY + 4 + CGFloat(k) * 46, width: inner.width, height: 40)
                if k == ctl.shownStep {
                    let box = chamfer(r, 8, 4)
                    hot.withAlphaComponent(0.14).setFill(); box.fill()
                    box.lineWidth = 1.2
                    glow(hot, 6) { bright.withAlphaComponent(0.75).setStroke(); box.stroke() }
                }
                lamp(NSPoint(x: r.minX + 22, y: r.midY), step.lamp, pulse: pulse)
                let color: NSColor = step.lamp == .failed ? amber : step.lamp == .waiting ? dim.withAlphaComponent(0.6) : cream
                text(step.name, NSPoint(x: r.minX + 46, y: capTop(nf, r.midY)), nf, color: color, kern: 1.6, shine: step.lamp == .working ? 6 : 0)
                if !step.detail.isEmpty {
                    text(fit(step.detail, df, 110), NSPoint(x: r.maxX - 14, y: capTop(df, r.midY)), df,
                         color: step.lamp == .working ? hot : step.lamp == .done ? gold : dim, align: .right)
                }
                targets.append((r, .row(k)))
            }
        }
        // (the tabs in their well inside the frame's bottom: LOG, CANCEL, DONE; DONE lit when the build has ended)
        let well = chamfer(NSRect(x: f.minX + 24, y: f.maxY - 64, width: f.width - 48, height: 40), 8, 4)
        rgb(0.04, 0.008, 0.002, 0.8).setFill(); well.fill()
        well.lineWidth = 1
        hot.withAlphaComponent(0.45).setStroke(); well.stroke()
        let tabs: [(String, Target, Bool, Bool)] = [("LOG", .log, ctl.showLog, true), ("CANCEL", .stop, false, ctl.building),
                                                     ("DONE", .finish, finished, !ctl.building)]
        for (k, (word, target, on, enabled)) in tabs.enumerated() {
            let r = NSRect(x: f.minX + 37 + CGFloat(k) * 122, y: f.maxY - 59, width: 110, height: 30)
            key(r, word, nil, on: on, enabled: enabled)
            if ctl.focus == k {
                let ring = chamfer(r.insetBy(dx: -4, dy: -4), 9, 5)
                ring.lineWidth = 1.4
                glow(hot, 8) { cream.withAlphaComponent(0.9).setStroke(); ring.stroke() }
            }
            targets.append((r.insetBy(dx: -3, dy: -3), target))
        }
        // (the side panel: the shown step, what it does, the progress and the time left; or the error, or the disc)
        let sp = NSRect(x: 500, y: 316, width: 262, height: 172)
        plate(sp, cut: 14)
        let tf = label(13, 600), bf = small(12.5)
        let x0 = sp.minX + 24, width = sp.width - 48
        if let message = failed {
            text("STOPPED", NSPoint(x: x0, y: sp.minY + 20), tf, color: amber, kern: 2, shine: 4)
            for (k, line) in wrap(message, bf, width, max: 6).enumerated() {
                text(line, NSPoint(x: x0, y: sp.minY + 46 + CGFloat(k) * 17), bf, color: cream, kern: 0.2)
            }
            targets.append((sp, .log))
        } else if case .done(let disc) = ctl.run, ctl.buildHighlight == nil {
            text("READY", NSPoint(x: x0, y: sp.minY + 20), tf, color: cream, kern: 2, shine: 6)
            text(fit(ctl.discLine(disc), bf, width), NSPoint(x: x0, y: sp.minY + 46), bf, color: gold)
            for (k, line) in wrap("DONE goes back to the menu, where SHOW opens the disc's folder.", bf, width, max: 3).enumerated() {
                text(line, NSPoint(x: x0, y: sp.minY + 70 + CGFloat(k) * 17), bf, color: cream, kern: 0.2)
            }
            text("100%", NSPoint(x: x0, y: sp.maxY - 46), label(22, 600), kern: 2, shine: 8)
        } else {
            let step = ctl.steps[ctl.shownStep]
            text(step.name, NSPoint(x: x0, y: sp.minY + 20), tf, color: cream, kern: 2, shine: 4)
            for (k, line) in wrap(step.about, bf, width, max: 4).enumerated() {
                text(line, NSPoint(x: x0, y: sp.minY + 46 + CGFloat(k) * 17), bf, color: cream.withAlphaComponent(0.9), kern: 0.2)
            }
            let pf = label(22, 600)
            text("\(Int(ctl.fraction * 100))%", NSPoint(x: x0, y: sp.maxY - 46), pf, kern: 2, shine: 8)
            let left: String = {
                switch ctl.run {
                case .running: return ctl.secondsLeft.map { clock($0) + " left" } ?? "–:–– left"
                default: return ""
                }
            }()
            let lf = label(14, 500)
            text(left, NSPoint(x: sp.maxX - 24, y: sp.maxY - 41), lf, color: cream, kern: 1.5, align: .right)
        }
        targets.append((orb(at: NSPoint(x: 120, y: 540), "B", "BACK", left: true), .back))
        targets.append((orb(at: NSPoint(x: 680, y: 540), "A", "SELECT", left: false, curl: true), .select))
    }

    // ---------- input

    func target(at event: NSEvent) -> Target? {
        let p = convert(event.locationInWindow, from: nil)
        return targets.last { $0.0.contains(p) }?.1
    }

    override func mouseDown(with event: NSEvent) {
        if let t = target(at: event) { controller.activate(t) }
    }

    override func mouseMoved(with event: NSEvent) {
        let t = target(at: event)
        controller.hover(t)
        if t != nil { NSCursor.pointingHand.set() } else { NSCursor.arrow.set() }
    }

    /// the scroll wheel or a trackpad: one item a notch, or every 40 points of a smooth scroll
    override func scrollWheel(with event: NSEvent) {
        guard controller.screen.wheel else { return }
        if !event.hasPreciseScrollingDeltas {
            if event.scrollingDeltaY != 0 { controller.move(event.scrollingDeltaY > 0 ? -1 : 1) }
            return
        }
        if event.phase == .began { scrolled = 0 }
        scrolled += event.scrollingDeltaY
        while abs(scrolled) >= 40 {
            controller.move(scrolled > 0 ? -1 : 1)
            scrolled -= scrolled > 0 ? 40 : -40
        }
    }

    override func keyDown(with event: NSEvent) {
        switch event.keyCode {
        case 126: controller.move(-1)                                   // up
        case 125: controller.move(1)                                    // down
        case 123: controller.nudge(-1)                                  // left
        case 124: controller.nudge(1)                                   // right
        case 36, 76, 49: controller.activate(.select)                   // return, enter, space
        case 53, 51: controller.back()                                  // escape, delete
        default:
            switch event.charactersIgnoringModifiers?.lowercased() {
            case "a": controller.activate(.select)
            case "b": controller.back()
            default: super.keyDown(with: event)
            }
        }
    }

    // (an image dropped on the window)
    override func draggingEntered(_ sender: NSDraggingInfo) -> NSDragOperation {
        controller.building ? [] : .copy
    }

    override func performDragOperation(_ sender: NSDraggingInfo) -> Bool {
        guard let url = (sender.draggingPasteboard.readObjects(forClasses: [NSURL.self]) as? [URL])?.first, !controller.building else {
            return false
        }
        controller.go(.menu)
        controller.setImage(url.path)
        return true
    }
}

#if !KLANG_HARNESS
@main
enum KlangMain {
    static func main() {
        if CommandLine.arguments.contains("--finish-update") { exit(Updater.finish(CommandLine.arguments)) }     // (the new app installing itself)
        let app = NSApplication.shared
        let controller = Controller()
        app.delegate = controller
        app.setActivationPolicy(.regular)
        let menu = NSMenu()
        let item = NSMenuItem()
        menu.addItem(item)
        let appMenu = NSMenu()
        appMenu.addItem(withTitle: "Quit KLANG!", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        item.submenu = appMenu
        app.mainMenu = menu
        withExtendedLifetime(controller) { app.run() }
    }
}
#endif
