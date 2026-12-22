import SwiftUI
import UIKit
import ImageIO
import Network
import Darwin

// MARK: - Installed app

struct PS4App: Identifiable {
    let titleId: String
    var title: String
    var icon: UIImage?
    var id: String { titleId }
}

// MARK: - PARAM.SFO reader (only text fields are needed: TITLE, CATEGORY…)

enum SFOReader {
    static func read(_ data: Data) -> [String: String] {
        let b = [UInt8](data)
        guard b.count > 20, b[0] == 0, b[1] == 0x50, b[2] == 0x53, b[3] == 0x46 else { return [:] }
        func u16(_ o: Int) -> Int {
            let lo = Int(b[o]), hi = Int(b[o + 1])
            return lo | (hi << 8)
        }
        func u32(_ o: Int) -> Int {
            let b0 = Int(b[o]), b1 = Int(b[o + 1]), b2 = Int(b[o + 2]), b3 = Int(b[o + 3])
            return b0 | (b1 << 8) | (b2 << 16) | (b3 << 24)
        }
        let keyTable = u32(8), dataTable = u32(12), count = min(u32(16), 512)
        var out: [String: String] = [:]
        for i in 0..<count {
            let e = 20 + i * 16
            guard e + 16 <= b.count else { break }
            let keyOff = keyTable + u16(e)
            let fmt = u16(e + 2)
            let len = u32(e + 4)
            let dataOff = dataTable + u32(e + 12)
            guard keyOff < b.count, fmt == 0x0004 || fmt == 0x0204, dataOff + len <= b.count else { continue }
            var kEnd = keyOff
            while kEnd < b.count && b[kEnd] != 0 { kEnd += 1 }
            var vEnd = dataOff
            while vEnd < dataOff + len && b[vEnd] != 0 { vEnd += 1 }
            out[String(decoding: b[keyOff..<kEnd], as: UTF8.self)] = String(decoding: b[dataOff..<vEnd], as: UTF8.self)
        }
        return out
    }
}

// MARK: - Local network helpers

/// Thread-safe collector for the subnet scan.
final class ScanResults {
    private let lock = NSLock()
    private var items: [(host: String, port: UInt16)] = []
    var isEmpty: Bool { lock.lock(); defer { lock.unlock() }; return items.isEmpty }
    var all: [(host: String, port: UInt16)] { lock.lock(); defer { lock.unlock() }; return items }
    func add(host: String, port: UInt16) { lock.lock(); items.append((host, port)); lock.unlock() }
}

/// Makes sure a continuation is resumed only once.
final class OnceFlag {
    private var fired = false
    func fire() -> Bool {
        if fired { return false }
        fired = true
        return true
    }
}

enum LocalNetwork {
    /// IPv4 address + netmask of the Wi-Fi / Ethernet / hotspot interface.
    static func ipv4() -> (ip: UInt32, mask: UInt32)? {
        var head: UnsafeMutablePointer<ifaddrs>?
        guard getifaddrs(&head) == 0, let first = head else { return nil }
        defer { freeifaddrs(head) }
        var fallback: (ip: UInt32, mask: UInt32)?
        var cursor: UnsafeMutablePointer<ifaddrs>? = first
        while let cur = cursor {
            defer { cursor = cur.pointee.ifa_next }
            let ifa = cur.pointee
            guard let sa = ifa.ifa_addr, sa.pointee.sa_family == sa_family_t(AF_INET),
                  let nm = ifa.ifa_netmask else { continue }
            let flags = Int32(ifa.ifa_flags)
            guard flags & IFF_UP != 0, flags & IFF_LOOPBACK == 0 else { continue }
            let name = String(cString: ifa.ifa_name)
            guard name.hasPrefix("en") || name.hasPrefix("bridge") else { continue }
            let ip = sa.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { UInt32(bigEndian: $0.pointee.sin_addr.s_addr) }
            let mask = nm.withMemoryRebound(to: sockaddr_in.self, capacity: 1) { UInt32(bigEndian: $0.pointee.sin_addr.s_addr) }
            if name == "en0" { return (ip, mask) }
            if fallback == nil { fallback = (ip, mask) }
        }
        return fallback
    }

    static func string(_ v: UInt32) -> String {
        "\((v >> 24) & 255).\((v >> 16) & 255).\((v >> 8) & 255).\(v & 255)"
    }

    static func ownIP() -> String? { ipv4().map { string($0.ip) } }

    static func isIPv4(_ s: String) -> Bool {
        var a = in_addr()
        return inet_pton(AF_INET, s, &a) == 1
    }

    /// Blocking scan of the local /24 (or smaller) subnet. Returns every host that has one of `ports` open.
    static func scan(ports: [UInt16]) -> [(host: String, port: UInt16)] {
        guard let net = ipv4() else { return [] }
        var mask = net.mask
        if ~mask > 255 { mask = 0xFFFFFF00 }          // never scan more than 254 hosts
        let network = net.ip & mask
        let last = ~mask
        guard last > 1 else { return [] }

        let group = DispatchGroup()
        let gate = DispatchSemaphore(value: 64)
        let results = ScanResults()
        let queue = DispatchQueue.global(qos: .userInitiated)

        for i in 1..<last {
            let ip = network | i
            if ip == net.ip { continue }
            let host = string(ip)
            for port in ports {
                gate.wait()
                group.enter()
                queue.async {
                    if results.isEmpty, PS4Socket.isOpen(host: host, port: port, timeout: 0.8) {
                        results.add(host: host, port: port)
                    }
                    gate.signal()
                    group.leave()
                }
            }
        }
        group.wait()
        let found = results.all
        return found.sorted { l, r in
            let li = ports.firstIndex(of: l.port) ?? 0, ri = ports.firstIndex(of: r.port) ?? 0
            return li == ri ? l.host < r.host : li < ri
        }
    }
}

// MARK: - Tiny HTTP file server (the PS4 pulls the PKG from the phone)

final class PKGServer {
    private let file: URL
    private let queue = DispatchQueue(label: "ps4.pkgserver")
    private var listener: NWListener?
    private let lock = NSLock()
    private var served = 0
    let fileSize: Int

    var bytesServed: Int { lock.lock(); defer { lock.unlock() }; return served }
    private func addServed(_ n: Int) { lock.lock(); served += n; lock.unlock() }

    init(file: URL) throws {
        self.file = file
        let attrs = try FileManager.default.attributesOfItem(atPath: file.path)
        fileSize = (attrs[.size] as? NSNumber)?.intValue ?? 0
        if fileSize <= 0 { throw ThemeError.message("El PKG está vacío.") }
    }

    func start() async throws -> UInt16 {
        let l = try NWListener(using: .tcp)
        listener = l
        l.newConnectionHandler = { [weak self] conn in self?.accept(conn) }
        return try await withCheckedThrowingContinuation { (cont: CheckedContinuation<UInt16, Error>) in
            let once = OnceFlag()
            l.stateUpdateHandler = { state in
                switch state {
                case .ready:
                    if once.fire() {
                        let p = l.port?.rawValue ?? 0
                        if p == 0 { cont.resume(throwing: ThemeError.message("No se pudo abrir el servidor local.")) }
                        else { cont.resume(returning: p) }
                    }
                case .failed(let e):
                    if once.fire() { cont.resume(throwing: e) }
                default: break
                }
            }
            l.start(queue: queue)
        }
    }

    func stop() { listener?.cancel(); listener = nil }

    private func accept(_ c: NWConnection) {
        c.start(queue: queue)
        receive(c, buffer: Data())
    }

    private func receive(_ c: NWConnection, buffer: Data) {
        c.receive(minimumIncompleteLength: 1, maximumLength: 16 * 1024) { [weak self] data, _, isComplete, error in
            guard let self = self else { c.cancel(); return }
            var buf = buffer
            if let data = data { buf.append(data) }
            if let r = buf.range(of: Data("\r\n\r\n".utf8)) {
                let head = String(decoding: buf[buf.startIndex..<r.lowerBound], as: UTF8.self)
                let rest = Data(buf[r.upperBound...])
                self.respond(c, head: head) { keepAlive in
                    if keepAlive { self.receive(c, buffer: rest) } else { c.cancel() }
                }
            } else if error != nil || isComplete || buf.count > 64 * 1024 {
                c.cancel()
            } else {
                self.receive(c, buffer: buf)
            }
        }
    }

    private func respond(_ c: NWConnection, head: String, done: @escaping (Bool) -> Void) {
        let lines = head.components(separatedBy: "\r\n")
        let parts = lines[0].split(separator: " ")
        guard parts.count >= 2 else { done(false); return }
        let method = String(parts[0])
        var headers: [String: String] = [:]
        for l in lines.dropFirst() {
            if let i = l.firstIndex(of: ":") {
                headers[l[l.startIndex..<i].lowercased()] = l[l.index(after: i)...].trimmingCharacters(in: .whitespaces)
            }
        }
        let keep = headers["connection"]?.lowercased() != "close"
        guard method == "GET" || method == "HEAD" else {
            c.send(content: Data("HTTP/1.1 405 Method Not Allowed\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".utf8),
                   completion: .contentProcessed { _ in done(false) })
            return
        }
        var start = 0, end = fileSize - 1, partial = false
        if let range = headers["range"], range.hasPrefix("bytes=") {
            let spec = range.dropFirst(6).split(separator: "-", maxSplits: 1, omittingEmptySubsequences: false)
            if spec.count == 2 {
                if spec[0].isEmpty, let n = Int(spec[1]) {
                    start = max(0, fileSize - n)
                } else if let s = Int(spec[0]) {
                    start = s
                    if let e = Int(spec[1]) { end = min(e, fileSize - 1) }
                }
                partial = true
            }
        }
        if start > end || start >= fileSize {
            c.send(content: Data("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */\(fileSize)\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".utf8),
                   completion: .contentProcessed { _ in done(false) })
            return
        }
        let length = end - start + 1
        var h = partial ? "HTTP/1.1 206 Partial Content\r\n" : "HTTP/1.1 200 OK\r\n"
        h += "Content-Type: application/octet-stream\r\nAccept-Ranges: bytes\r\nContent-Length: \(length)\r\n"
        if partial { h += "Content-Range: bytes \(start)-\(end)/\(fileSize)\r\n" }
        h += keep ? "Connection: keep-alive\r\n\r\n" : "Connection: close\r\n\r\n"
        let headData = Data(h.utf8)
        if method == "HEAD" {
            c.send(content: headData, completion: .contentProcessed { _ in done(keep) })
            return
        }
        c.send(content: headData, completion: .contentProcessed { [weak self] err in
            guard err == nil, let self = self else { done(false); return }
            self.stream(c, from: start, length: length) { ok in done(ok && keep) }
        })
    }

    private func stream(_ c: NWConnection, from start: Int, length: Int, completion: @escaping (Bool) -> Void) {
        guard let h = try? FileHandle(forReadingFrom: file) else { completion(false); return }
        try? h.seek(toOffset: UInt64(start))
        func next(_ remaining: Int) {
            if remaining <= 0 { try? h.close(); completion(true); return }
            let chunk = h.readData(ofLength: min(remaining, 256 * 1024))
            if chunk.isEmpty { try? h.close(); completion(false); return }
            addServed(chunk.count)
            c.send(content: chunk, completion: .contentProcessed { err in
                if err != nil { try? h.close(); completion(false) }
                else { next(remaining - chunk.count) }
            })
        }
        next(length)
    }
}

// MARK: - Connection manager

/// Connection to a jailbroken PS4 (GoldHEN FTP server). While connected the app can read the installed
/// apps and send theme PKGs. Everything here is optional: without a connection the app works as before.
final class PS4Connection: ObservableObject {
    enum State { case disconnected, connecting, connected }

    static let ftpPorts: [UInt16] = [2121, 1337]
    static let installerPort: UInt16 = 12800
    private static let metaBases = ["/user/appmeta", "/system_data/priv/appmeta"]
    private static let lastHostKey = "ps4_last_host"

    @Published private(set) var state: State = .disconnected
    @Published private(set) var host = ""
    @Published private(set) var apps: [PS4App] = []
    @Published private(set) var loadingApps = false
    @Published private(set) var appsInfo = ""          // diagnostics: what was found where
    @Published private(set) var installing = false
    @Published private(set) var installerAvailable = false
    @Published var shaping = false          // icons are being rewritten on the console
    @Published var shapeStatus = ""
    @Published var showInPreview = true     // show the console's apps in the live preview
    @Published var statusText = ""          // Spanish source string, translated by the views
    @Published var lastHost: String = UserDefaults.standard.string(forKey: PS4Connection.lastHostKey) ?? ""

    var ftpPort: UInt16 = 2121

    var isConnected: Bool { state == .connected }

    private static var cacheDir: URL {
        FileManager.default.urls(for: .cachesDirectory, in: .userDomainMask)[0].appendingPathComponent("ps4-apps", isDirectory: true)
    }

    // MARK: Connect

    /// Manual IP ("192.168.1.50" or "192.168.1.50:2121").
    func connect(to input: String) async {
        let trimmed = input.trimmingCharacters(in: .whitespaces)
        let pieces = trimmed.split(separator: ":", maxSplits: 1).map(String.init)
        let ip = pieces.first ?? ""
        let explicitPort = pieces.count > 1 ? UInt16(pieces[1]) : nil
        guard LocalNetwork.isIPv4(ip) else {
            await MainActor.run { self.statusText = "La dirección IP no es válida." }
            return
        }
        await MainActor.run { self.state = .connecting; self.statusText = "Conectando…" }
        let ports = explicitPort.map { [$0] } ?? PS4Connection.ftpPorts
        do {
            let r = try await Task.detached(priority: .userInitiated) { try PS4Connection.handshake(host: ip, ports: ports) }.value
            await finishConnect(host: ip, port: r.port, installer: r.installer)
        } catch {
            await failConnect(error.localizedDescription)
        }
    }

    /// Network search; connects automatically to the first PS4 found.
    func searchAndConnect() async {
        await MainActor.run { self.state = .connecting; self.statusText = "Buscando la PS4 en la red…" }

        // 1) The console used last time answers instantly.
        let previous = lastHost
        if LocalNetwork.isIPv4(previous),
           let r = try? await Task.detached(priority: .userInitiated, operation: {
               try PS4Connection.handshake(host: previous, ports: PS4Connection.ftpPorts)
           }).value {
            await finishConnect(host: previous, port: r.port, installer: r.installer)
            return
        }

        // 2) Scan the subnet.
        let found = await Task.detached(priority: .userInitiated) { LocalNetwork.scan(ports: PS4Connection.ftpPorts) }.value
        var lastError = ""
        for candidate in found {
            do {
                let r = try await Task.detached(priority: .userInitiated, operation: {
                    try PS4Connection.handshake(host: candidate.host, ports: [candidate.port])
                }).value
                await finishConnect(host: candidate.host, port: r.port, installer: r.installer)
                return
            } catch {
                lastError = error.localizedDescription
            }
        }
        await failConnect(found.isEmpty
            ? "No se encontró ninguna PS4 en la red. Comprueba que el servidor FTP esté activo y que la app tenga permiso de «Red local» en los ajustes del iPhone."
            : "Se encontró un servidor FTP, pero no es una PS4. [" + lastError + "]")
    }

    func disconnect() async {
        await MainActor.run {
            self.state = .disconnected
            self.apps = []
            self.installerAvailable = false
            self.loadingApps = false
            self.statusText = ""
        }
    }

    private func finishConnect(host: String, port: UInt16, installer: Bool) async {
        await MainActor.run {
            self.host = host
            self.ftpPort = port
            self.installerAvailable = installer
            self.state = .connected
            self.statusText = ""
            self.lastHost = host
            UserDefaults.standard.set(host, forKey: PS4Connection.lastHostKey)
        }
        await loadApps(force: false)
    }

    private func failConnect(_ message: String) async {
        await MainActor.run {
            self.state = .disconnected
            self.apps = []
            self.statusText = message
        }
    }

    /// Tries the FTP ports, logs in and checks that this really is a PS4 file system.
    private static func handshake(host: String, ports: [UInt16]) throws -> (port: UInt16, installer: Bool) {
        var sawFTP = false
        var detail = ""
        for port in ports where PS4Socket.isOpen(host: host, port: port, timeout: 1.5) {
            let ftp = FTPClient(host: host, port: port)
            defer { ftp.quit() }
            do {
                try ftp.connect()
                sawFTP = true
                // Accept the console if the root listing has typical PS4 folders, or if /user or /data can be entered
                // (the LIST format of some FTP servers is not the classic one).
                let root = (try? ftp.list("/").map { $0.name }) ?? []
                let known = root.contains("user") || root.contains("system_data") || root.contains("data")
                if known || ftp.directoryExists("/user") || ftp.directoryExists("/data") {
                    let installer = PS4Socket.isOpen(host: host, port: installerPort, timeout: 1.0)
                    return (port, installer)
                }
                detail = "\(host):\(port) /: " + root.prefix(6).joined(separator: ", ")
            } catch {
                detail = "\(host):\(port) " + error.localizedDescription
            }
        }
        throw ThemeError.message(sawFTP
            ? "Hay un servidor FTP, pero no parece una PS4. [" + detail + "]"
            : "No se pudo conectar con la PS4. Comprueba la IP y activa el servidor FTP de GoldHEN (puerto 2121).")
    }

    // MARK: Installed apps

    func loadApps(force: Bool) async {
        guard state == .connected else { return }
        let host = self.host, port = self.ftpPort
        await MainActor.run { self.loadingApps = true; if force { self.apps = [] } }
        if force { try? FileManager.default.removeItem(at: PS4Connection.cacheDir) }
        do {
            let result = try await Task.detached(priority: .userInitiated) {
                try PS4Connection.fetchApps(host: host, port: port) { partial in
                    DispatchQueue.main.async { self.apps = partial }
                }
            }.value
            await MainActor.run { self.apps = result.apps; self.appsInfo = result.info; self.loadingApps = false }
        } catch {
            await MainActor.run {
                self.loadingApps = false
                self.appsInfo = "ERROR: " + error.localizedDescription
            }
        }
    }

    private static func fetchApps(host: String, port: UInt16, progress: @escaping ([PS4App]) -> Void) throws -> (apps: [PS4App], info: String) {
        // Some FTP servers accept one client at a time and need a moment after the previous session: retry.
        var ftp = FTPClient(host: host, port: port)
        var attempt = 0
        while true {
            do { try ftp.connect(); break }
            catch {
                attempt += 1
                if attempt >= 4 { throw error }
                ftp.close()
                Thread.sleep(forTimeInterval: 1.0)
                ftp = FTPClient(host: host, port: port)
            }
        }
        defer { ftp.quit() }

        // Every installed app has a folder in /user/app and a metadata folder in appmeta; use all of them.
        var ids = Set<String>()
        var listed = false
        var notes: [String] = []
        // /user/app holds what is really installed; appmeta is only a fallback (it can keep leftovers).
        let groups = [["/user/app", "/mnt/ext0/user/app"], ["/user/appmeta", "/system_data/priv/appmeta"]]
        for group in groups where ids.isEmpty {
            for dir in group {
                do {
                    let items = try ftp.list(dir)
                    listed = true
                    // NPXS… are system apps (browser etc.): the theme's own tiles already represent them.
                    let matching = items.filter {
                        $0.name.range(of: "^[A-Z0-9]{9}$", options: .regularExpression) != nil && !$0.name.hasPrefix("NPXS")
                    }
                    for e in matching { ids.insert(e.name) }
                    notes.append("\(dir): \(items.count)/\(matching.count)")
                } catch {
                    notes.append("\(dir): \(error.localizedDescription)")
                }
            }
        }
        if !listed {
            throw ThemeError.message("No se pudo leer la lista de aplicaciones de la PS4. [" + ftp.trace.suffix(6).joined(separator: " // ") + "]")
        }

        let cache = cacheDir
        try? FileManager.default.createDirectory(at: cache, withIntermediateDirectories: true)

        var apps: [PS4App] = []
        var preferred = 0
        for (n, id) in ids.sorted().enumerated() {
            let iconFile = cache.appendingPathComponent("\(id).png")
            let titleFile = cache.appendingPathComponent("\(id).txt")
            var title = try? String(contentsOf: titleFile, encoding: .utf8)
            var iconData = try? Data(contentsOf: iconFile)

            if title == nil || iconData == nil {
                for k in 0..<metaBases.count {
                    let index = (preferred + k) % metaBases.count
                    let base = metaBases[index]
                    var hit = false
                    if title == nil, let d = try? ftp.retrieve("\(base)/\(id)/param.sfo", limit: 1 << 20) {
                        let t = SFOReader.read(d)["TITLE"] ?? ""
                        if !t.isEmpty { title = t; try? t.write(to: titleFile, atomically: true, encoding: .utf8); hit = true }
                    }
                    if iconData == nil, let d = try? ftp.retrieve("\(base)/\(id)/icon0.png", limit: 4 << 20) {
                        iconData = d; try? d.write(to: iconFile, options: .atomic); hit = true
                    }
                    if hit { preferred = index }
                    if title != nil && iconData != nil { break }
                }
            }
            let image = iconData.flatMap { downscale($0, maxPixel: 256) }
            apps.append(PS4App(titleId: id, title: title ?? id, icon: image))
            if n % 4 == 3 { progress(apps) }
        }
        let withIcon = apps.filter { $0.icon != nil }.count
        notes.append("ids \(apps.count), icons \(withIcon)")
        if apps.isEmpty || withIcon == 0 { notes.append(contentsOf: ftp.trace.suffix(14)) }
        let sorted = apps.sorted { $0.title.localizedCaseInsensitiveCompare($1.title) == .orderedAscending }
        return (sorted, notes.joined(separator: "\n"))
    }

    private static func downscale(_ data: Data, maxPixel: Int) -> UIImage? {
        guard let src = CGImageSourceCreateWithData(data as CFData, nil) else { return nil }
        let opts: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceThumbnailMaxPixelSize: maxPixel,
        ]
        guard let cg = CGImageSourceCreateThumbnailAtIndex(src, 0, opts as CFDictionary) else { return nil }
        return UIImage(cgImage: cg)
    }

    // MARK: Theme install

    /// Sends a theme PKG to the console. Returns a (Spanish) message for the user.
    func install(pkg: URL) async throws -> String {
        guard state == .connected else { throw ThemeError.message("No hay conexión con la PS4.") }
        let host = self.host, port = self.ftpPort
        await MainActor.run { self.installing = true; UIApplication.shared.isIdleTimerDisabled = true }
        defer {
            Task { @MainActor in
                self.installing = false
                UIApplication.shared.isIdleTimerDisabled = false
            }
        }

        let hasInstaller = await Task.detached(priority: .userInitiated) {
            PS4Socket.isOpen(host: host, port: PS4Connection.installerPort, timeout: 1.5)
        }.value
        await MainActor.run { self.installerAvailable = hasInstaller }

        if hasInstaller { return try await pushThroughInstaller(host: host, pkg: pkg) }

        try await Task.detached(priority: .userInitiated) {
            let ftp = FTPClient(host: host, port: port)
            try ftp.connect()
            defer { ftp.quit() }
            ftp.makeDirectory("/data/pkg")
            try ftp.store("/data/pkg/\(pkg.lastPathComponent)", from: pkg)
        }.value
        return "El instalador remoto no responde en la PS4 (puerto 12800), así que el PKG se copió a /data/pkg/. Instálalo desde Ajustes → Debug Settings → Game → Package Installer."
    }

    private func pushThroughInstaller(host: String, pkg: URL) async throws -> String {
        guard let myIP = LocalNetwork.ownIP() else {
            throw ThemeError.message("No se pudo obtener la dirección IP del iPhone. Conéctate a la misma red Wi-Fi que la PS4.")
        }
        let server = try PKGServer(file: pkg)
        let port = try await server.start()
        defer { server.stop() }

        let encoded = pkg.lastPathComponent.addingPercentEncoding(withAllowedCharacters: .urlPathAllowed) ?? pkg.lastPathComponent
        let payload: [String: Any] = ["type": "direct", "packages": ["http://\(myIP):\(port)/\(encoded)"]]
        guard let endpoint = URL(string: "http://\(host):\(PS4Connection.installerPort)/api/install") else {
            throw ThemeError.message("La dirección IP no es válida.")
        }
        var request = URLRequest(url: endpoint, timeoutInterval: 15)
        request.httpMethod = "POST"
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        request.httpBody = try JSONSerialization.data(withJSONObject: payload)
        let (data, _) = try await URLSession.shared.data(for: request)
        let body = String(decoding: data, as: UTF8.self)
        guard body.contains("success") else {
            throw ThemeError.message("El instalador de la PS4 respondió con un error: " + body)
        }

        // The PS4 now downloads the file from the phone; the app has to stay open until it is done.
        let deadline = Date().addingTimeInterval(180)
        while server.bytesServed < server.fileSize && Date() < deadline {
            try await Task.sleep(nanoseconds: 500_000_000)
        }
        guard server.bytesServed >= server.fileSize else {
            throw ThemeError.message("La PS4 no descargó el PKG a tiempo. Mantén la app abierta e inténtalo de nuevo.")
        }
        try await Task.sleep(nanoseconds: 2_000_000_000)
        return "El PKG se envió a la PS4. Si todo salió bien, la instalación empieza sola; luego actívalo en Ajustes → Temas."
    }
}
