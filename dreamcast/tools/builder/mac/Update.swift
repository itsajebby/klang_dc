// KLANG!'s update check and install, the macOS app's half (phase UPD, an internal note; the Tk window's is
// klang_update.py, the same rules): one unauthenticated GET of the public repository's latest release, its signed
// manifest checked against the public key built into the app (Ed25519, CryptoKit) before anything is shown, the archive
// checked against the manifest's SHA-256, the new app installing itself over the old (`--finish-update`), the old copy kept
// until the new one runs. Nothing about the player is sent.
import Foundation
import CryptoKit

struct UpdateRelease {
    var version: String, tag: String, notes: [String], page: String
    var assetName: String, size: Int, sha256: String, mapsKey: String, url: URL
}

struct UpdateError: Error, CustomStringConvertible {
    var description: String
    init(_ d: String) { description = d }
}

enum Updater {
    static let manifestName = "klang-release.json", signatureName = "klang-release.json.sig"
    static let localHosts = ["127.0.0.1", "localhost"]

    /// 1.1 or v1.1 as [1, 1]; nil for anything else (MAJOR.MINOR only; 0.1 is the first beta release)
    static func parseVersion(_ text: String?) -> [Int]? {
        guard let t = text?.trimmingCharacters(in: .whitespaces),
              let m = try? NSRegularExpression(pattern: "^v?(\\d{1,3})\\.(\\d{1,2})$").firstMatch(in: t, range: NSRange(t.startIndex..., in: t))
        else { return nil }
        return (1...2).map { k in
            let r = m.range(at: k)
            return r.location == NSNotFound ? 0 : Int(t[Range(r, in: t)!]) ?? 0
        }
    }
    static func isNewer(_ a: [Int], than b: [Int]) -> Bool { a.lexicographicallyPrecedes(b) ? false : a != b }

    /// where update.json and release_key.txt are: the app's tools/builder, or a checkout's (KLANG_TOOLS)
    static var configFolder: URL {
        if let tools = ProcessInfo.processInfo.environment["KLANG_TOOLS"] { return URL(fileURLWithPath: tools).appendingPathComponent("builder") }
        return (Bundle.main.resourceURL ?? URL(fileURLWithPath: ".")).appendingPathComponent("tools/builder")
    }
    static var repo: String {
        guard let data = try? Data(contentsOf: configFolder.appendingPathComponent("update.json")),
              let json = try? JSONSerialization.jsonObject(with: data) as? [String: Any] else { return "" }
        return json["repo"] as? String ?? ""
    }
    static var publicKey: Data {
        guard let text = try? String(contentsOf: configFolder.appendingPathComponent("release_key.txt"), encoding: .utf8),
              let word = text.split(whereSeparator: { $0.isWhitespace }).first else { return Data() }
        return Data(hex: String(word))
    }

    static func allowed(_ url: URL) -> Bool { url.scheme == "https" || (url.scheme == "http" && localHosts.contains(url.host ?? "")) }

    static func latestURL(_ repo: String) throws -> URL {
        if let o = ProcessInfo.processInfo.environment["KLANG_RELEASES_URL"], let u = URL(string: o), localHosts.contains(u.host ?? "") { return u }
        guard repo.range(of: "^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$", options: .regularExpression) != nil else { throw UpdateError("not set up") }
        return URL(string: "https://api.github.com/repos/\(repo)/releases/latest")!
    }

    /// a synchronous GET (call it off the main thread): a User-Agent and an Accept header, nothing else
    static func get(_ url: URL, accept: String = "application/vnd.github+json", timeout: TimeInterval = 5, limit: Int = 2_000_000) throws -> Data {
        guard allowed(url) else { throw UpdateError("an address that is not https") }
        var request = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalCacheData, timeoutInterval: timeout)
        request.setValue("KLANG", forHTTPHeaderField: "User-Agent")
        request.setValue(accept, forHTTPHeaderField: "Accept")
        request.httpShouldHandleCookies = false
        let config = URLSessionConfiguration.ephemeral
        config.httpCookieStorage = nil
        let semaphore = DispatchSemaphore(value: 0)
        var result: (Data?, URLResponse?, Error?) = (nil, nil, nil)
        URLSession(configuration: config).dataTask(with: request) { result = ($0, $1, $2); semaphore.signal() }.resume()
        semaphore.wait()
        if let http = result.1 as? HTTPURLResponse, http.statusCode != 200 {
            throw UpdateError([403, 429].contains(http.statusCode) ? "rate limited" : http.statusCode == 404 ? "no release found" : "the server answered \(http.statusCode)")
        }
        guard let data = result.0, result.2 == nil else { throw UpdateError("no connection") }
        guard data.count <= limit else { throw UpdateError("an answer that is too large") }
        return data
    }

    /// (the release, a status): 'newer', 'up to date', 'not for this system', 'not set up', or a short failure phrase
    static func check(current: String, repo: String, publicKey: Data, system: String = "macos") -> (UpdateRelease?, String) {
        guard let mine = parseVersion(current) else { return (nil, "from a checkout") }
        do {
            guard let listing = try JSONSerialization.jsonObject(with: get(latestURL(repo))) as? [String: Any],
                  let tagName = listing["tag_name"] as? String, let tag = parseVersion(tagName) else { return (nil, "no release found") }
            if !isNewer(tag, than: mine) { return (nil, "up to date") }
            var assets: [String: URL] = [:]
            for a in listing["assets"] as? [[String: Any]] ?? [] {
                if let n = a["name"] as? String, let u = (a["browser_download_url"] as? String).flatMap(URL.init(string:)) { assets[n] = u }
            }
            guard let manifestURL = assets[manifestName], let signatureURL = assets[signatureName] else { return (nil, "no signed release found") }
            let manifestBytes = try get(manifestURL, accept: "application/octet-stream")
            let signature = try get(signatureURL, accept: "application/octet-stream")
            guard let key = try? Curve25519.Signing.PublicKey(rawRepresentation: publicKey), key.isValidSignature(signature, for: manifestBytes) else {
                return (nil, "the release is not signed by this builder's key")
            }
            guard let manifest = try JSONSerialization.jsonObject(with: manifestBytes) as? [String: Any], manifest["format"] as? Int == 1,
                  let version = manifest["version"] as? String, parseVersion(version) == tag else { return (nil, "the signed version does not match the release") }
            guard let entry = (manifest["assets"] as? [String: Any])?[system] as? [String: Any], let name = entry["name"] as? String,
                  let url = assets[name], let size = entry["size"] as? Int, let sha = entry["sha256"] as? String else { return (nil, "not for this system") }
            return (UpdateRelease(version: version, tag: tagName, notes: Array((manifest["notes"] as? [String] ?? []).prefix(6)),
                                  page: listing["html_url"] as? String ?? "", assetName: name, size: size, sha256: sha,
                                  mapsKey: entry["maps_key"] as? String ?? "", url: url), "newer")
        } catch let problem as UpdateError {
            return (nil, problem.description)
        } catch {
            return (nil, "an answer that could not be read")
        }
    }

    /// the archive into DEST, resuming a part file (HTTP Range); its size and SHA-256 must match the signed manifest
    static func download(_ release: UpdateRelease, to dest: URL, progress: @escaping (Int, Int) -> Void, cancelled: @escaping () -> Bool) throws {
        guard allowed(release.url) else { throw UpdateError("an address that is not https") }
        let fm = FileManager.default
        try fm.createDirectory(at: dest.deletingLastPathComponent(), withIntermediateDirectories: true)
        let part = dest.appendingPathExtension("part")
        var have = (try? fm.attributesOfItem(atPath: part.path)[.size] as? Int) ?? 0
        if have > release.size { try? fm.removeItem(at: part); have = 0 }
        if have < release.size {
            var request = URLRequest(url: release.url, timeoutInterval: 20)
            request.setValue("KLANG", forHTTPHeaderField: "User-Agent")
            request.setValue("application/octet-stream", forHTTPHeaderField: "Accept")
            if have > 0 { request.setValue("bytes=\(have)-", forHTTPHeaderField: "Range") }
            let semaphore = DispatchSemaphore(value: 0)
            var out: (Data?, URLResponse?, Error?) = (nil, nil, nil)
            // (in 1 MB steps, so progress and a cancel are seen)
            let config = URLSessionConfiguration.ephemeral
            URLSession(configuration: config).dataTask(with: request) { out = ($0, $1, $2); semaphore.signal() }.resume()
            while semaphore.wait(timeout: .now() + 0.2) == .timedOut { if cancelled() { throw UpdateError("stopped") } }
            guard let data = out.0, out.2 == nil, let http = out.1 as? HTTPURLResponse, [200, 206].contains(http.statusCode) else {
                throw UpdateError("the download stopped (run it again to carry on)")
            }
            if have > 0 && http.statusCode != 206 { have = 0 }
            if have == 0 { fm.createFile(atPath: part.path, contents: data) } else if let h = try? FileHandle(forWritingTo: part) {
                h.seekToEndOfFile(); h.write(data); try? h.close()
            }
            progress(have + data.count, release.size)
        }
        let data = try Data(contentsOf: part)
        guard data.count == release.size else { throw UpdateError("the download is the wrong size") }
        guard SHA256.hash(data: data).map({ String(format: "%02x", $0) }).joined() == release.sha256.lowercased() else {
            try? fm.removeItem(at: part)
            throw UpdateError("the download does not match the signed release")
        }
        try? fm.removeItem(at: dest)
        try fm.moveItem(at: part, to: dest)
    }

    static func staging(for target: URL) -> URL { target.deletingLastPathComponent().appendingPathComponent(".KLANG-update") }

    /// unpack ARCHIVE (a zip of the app) beside TARGET and start the new app's installer; the caller then quits
    static func beginInstall(archive: URL, target: URL) throws {
        let fm = FileManager.default
        let into = staging(for: target).appendingPathComponent("new")
        try? fm.removeItem(at: into)
        try fm.createDirectory(at: into, withIntermediateDirectories: true)
        let unzip = Process()
        unzip.executableURL = URL(fileURLWithPath: "/usr/bin/ditto")
        unzip.arguments = ["-x", "-k", archive.path, into.path]
        try unzip.run(); unzip.waitUntilExit()
        guard unzip.terminationStatus == 0, let app = try fm.contentsOfDirectory(at: into, includingPropertiesForKeys: nil).first(where: { $0.pathExtension == "app" }),
              fm.isExecutableFile(atPath: app.appendingPathComponent("Contents/MacOS/BuildDisc").path) else { throw UpdateError("the new app could not be unpacked") }
        let installer = Process()
        installer.executableURL = app.appendingPathComponent("Contents/MacOS/BuildDisc")
        installer.arguments = ["--finish-update", target.path, "--staged", app.path, "--wait-pid", String(getpid())]
        try installer.run()
    }

    /// the new app's `--finish-update TARGET --staged APP --wait-pid PID`: wait for the old one, put the new one in its place,
    /// start it with `--after-update`; on a failure the old one is put back and started with the reason in a file
    static func finish(_ args: [String]) -> Int32 {
        func value(_ flag: String) -> String? { args.firstIndex(of: flag).flatMap { $0 + 1 < args.count ? args[$0 + 1] : nil } }
        guard let t = value("--finish-update"), let s = value("--staged") else { return 2 }
        let target = URL(fileURLWithPath: t), staged = URL(fileURLWithPath: s), old = URL(fileURLWithPath: t + ".old")
        let fm = FileManager.default
        if let pid = value("--wait-pid").flatMap({ pid_t($0) }) {
            let end = Date().addingTimeInterval(30)
            while kill(pid, 0) == 0 && Date() < end { Thread.sleep(forTimeInterval: 0.1) }
        }
        try? fm.removeItem(at: old)
        do {
            try fm.moveItem(at: target, to: old)
            do { try fm.moveItem(at: staged, to: target) } catch { try? fm.removeItem(at: target); try fm.moveItem(at: old, to: target); throw error }
            let open = Process()
            open.executableURL = URL(fileURLWithPath: "/usr/bin/open")
            open.arguments = ["-n", target.path, "--args", "--after-update"]
            try open.run()
            return 0
        } catch {
            try? "The new app could not be put in place: \(error.localizedDescription)".write(to: staging(for: target).appendingPathComponent("error.txt"), atomically: true, encoding: .utf8)
            let open = Process()
            open.executableURL = URL(fileURLWithPath: "/usr/bin/open")
            open.arguments = ["-n", target.path]
            try? open.run()
            return 1
        }
    }

    /// the relaunched app tidies: the old copy and the staging folder go
    static func afterUpdate(target: URL) {
        try? FileManager.default.removeItem(at: URL(fileURLWithPath: target.path + ".old"))
        try? FileManager.default.removeItem(at: staging(for: target))
    }

    /// why an installer put the old app back, once
    static func pendingError(target: URL) -> String? {
        let note = staging(for: target).appendingPathComponent("error.txt")
        defer { try? FileManager.default.removeItem(at: note) }
        return try? String(contentsOf: note, encoding: .utf8)
    }
}

extension Data {
    init(hex: String) {
        var bytes = [UInt8](), i = hex.startIndex
        while i < hex.endIndex, let j = hex.index(i, offsetBy: 2, limitedBy: hex.endIndex), let b = UInt8(hex[i..<j], radix: 16) { bytes.append(b); i = j }
        self = Data(bytes)
    }
}
