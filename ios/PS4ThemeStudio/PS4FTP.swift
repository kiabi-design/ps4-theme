import Foundation
import Darwin

/// Low-level TCP helpers (IPv4 only, blocking with timeouts). Always call from a background thread.
enum PS4Socket {
    /// Opens a TCP connection with a connect timeout. Returns the file descriptor or throws.
    static func open(host: String, port: UInt16, timeout: TimeInterval) throws -> Int32 {
        var addr = sockaddr_in()
        addr.sin_len = UInt8(MemoryLayout<sockaddr_in>.size)
        addr.sin_family = sa_family_t(AF_INET)
        addr.sin_port = port.bigEndian
        guard inet_pton(AF_INET, host, &addr.sin_addr) == 1 else {
            throw ThemeError.message("La dirección IP no es válida.")
        }
        let fd = socket(AF_INET, SOCK_STREAM, 0)
        guard fd >= 0 else { throw ThemeError.message("No se pudo abrir la conexión de red.") }

        var one: Int32 = 1
        setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, socklen_t(MemoryLayout<Int32>.size))

        // Non-blocking connect so that closed/filtered hosts do not stall the scan.
        let flags = fcntl(fd, F_GETFL, 0)
        _ = fcntl(fd, F_SETFL, flags | O_NONBLOCK)
        let rc = withUnsafePointer(to: &addr) {
            $0.withMemoryRebound(to: sockaddr.self, capacity: 1) {
                connect(fd, $0, socklen_t(MemoryLayout<sockaddr_in>.size))
            }
        }
        if rc != 0 && errno != EINPROGRESS {
            close(fd)
            throw ThemeError.message("No se pudo conectar.")
        }
        if rc != 0 {
            var pfd = pollfd(fd: fd, events: Int16(POLLOUT), revents: 0)
            let ready = poll(&pfd, 1, Int32(timeout * 1000))
            if ready <= 0 {
                close(fd)
                throw ThemeError.message("Tiempo de espera agotado.")
            }
            var err: Int32 = 0
            var len = socklen_t(MemoryLayout<Int32>.size)
            getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len)
            if err != 0 {
                close(fd)
                throw ThemeError.message("No se pudo conectar.")
            }
        }
        _ = fcntl(fd, F_SETFL, flags)   // back to blocking
        return fd
    }

    static func setTimeouts(_ fd: Int32, seconds: Int) {
        var tv = timeval(tv_sec: seconds, tv_usec: 0)
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, socklen_t(MemoryLayout<timeval>.size))
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, socklen_t(MemoryLayout<timeval>.size))
    }

    /// Quick "is something listening here" probe.
    static func isOpen(host: String, port: UInt16, timeout: TimeInterval) -> Bool {
        guard let fd = try? open(host: host, port: port, timeout: timeout) else { return false }
        close(fd)
        return true
    }

    static func sendAll(_ fd: Int32, _ bytes: UnsafeRawPointer, _ count: Int) throws {
        var sent = 0
        while sent < count {
            let n = send(fd, bytes + sent, count - sent, 0)
            if n <= 0 { throw ThemeError.message("Se perdió la conexión con la PS4.") }
            sent += n
        }
    }
}

struct FTPEntry {
    let name: String
    let isDirectory: Bool
    let size: Int
}

/// Tiny FTP client: enough to browse folders, download files and upload a PKG to GoldHEN's FTP server.
final class FTPClient {
    let host: String
    let port: UInt16
    private var fd: Int32 = -1
    private var pending = [UInt8]()
    /// Short transcript of the commands (for diagnostics shown in the app).
    private(set) var trace: [String] = []

    init(host: String, port: UInt16) { self.host = host; self.port = port }
    deinit { close() }

    func close() {
        if fd >= 0 { Darwin.close(fd); fd = -1 }
        pending.removeAll()
    }

    // MARK: Session
    func connect() throws {
        fd = try PS4Socket.open(host: host, port: port, timeout: 3)
        PS4Socket.setTimeouts(fd, seconds: 8)
        let hello = try readReply()
        guard hello.code == 220 else { throw ThemeError.message("El servidor FTP no respondió como se esperaba.") }
        var r = try command("USER anonymous")
        if r.code == 331 { r = try command("PASS anonymous@") }
        guard r.code == 230 else { throw ThemeError.message("El servidor FTP rechazó el acceso.") }
        _ = try? command("TYPE I")
    }

    func quit() {
        if fd >= 0 { _ = try? command("QUIT") }
        close()
    }

    // MARK: Control channel
    private func readLine() throws -> String {
        while true {
            if let i = pending.firstIndex(of: 10) {
                var line = Array(pending[..<i])
                pending.removeSubrange(...i)
                if line.last == 13 { line.removeLast() }
                return String(decoding: line, as: UTF8.self)
            }
            var chunk = [UInt8](repeating: 0, count: 2048)
            let n = recv(fd, &chunk, chunk.count, 0)
            if n <= 0 { throw ThemeError.message("Se perdió la conexión con la PS4.") }
            pending.append(contentsOf: chunk[0..<n])
        }
    }

    /// Reads a (possibly multi-line) reply.
    private func readReply() throws -> (code: Int, text: String) {
        let first = try readLine()
        guard first.count >= 3, let code = Int(first.prefix(3)) else {
            throw ThemeError.message("Respuesta FTP no válida.")
        }
        var text = first
        if first.count > 3, first[first.index(first.startIndex, offsetBy: 3)] == "-" {
            let terminator = "\(code) "
            while true {
                let line = try readLine()
                text += "\n" + line
                if line.hasPrefix(terminator) { break }
            }
        }
        return (code, text)
    }

    @discardableResult
    private func command(_ cmd: String) throws -> (code: Int, text: String) {
        let bytes = Array((cmd + "\r\n").utf8)
        try bytes.withUnsafeBytes { try PS4Socket.sendAll(fd, $0.baseAddress!, bytes.count) }
        let reply = try readReply()
        trace.append("> " + (cmd.hasPrefix("PASS") ? "PASS ***" : cmd) + "  < " + String(reply.text.prefix(70)).replacingOccurrences(of: "\n", with: " | "))
        return reply
    }

    // MARK: Data channel
    private func openPassive() throws -> Int32 {
        let r = try command("PASV")
        guard r.code == 227,
              let lp = r.text.firstIndex(of: "("), let rp = r.text.firstIndex(of: ")"), lp < rp else {
            throw ThemeError.message("La PS4 no aceptó el modo pasivo FTP.")
        }
        let nums = r.text[r.text.index(after: lp)..<rp].split(separator: ",").compactMap { Int($0.trimmingCharacters(in: .whitespaces)) }
        guard nums.count == 6 else { throw ThemeError.message("Respuesta FTP no válida.") }
        let dataPort = UInt16((nums[4] << 8) | nums[5])
        // Use the address we already reached the console on (servers often report a wrong one).
        let dfd = try PS4Socket.open(host: host, port: dataPort, timeout: 4)
        PS4Socket.setTimeouts(dfd, seconds: 15)
        return dfd
    }

    private func readAll(_ dfd: Int32, limit: Int) throws -> Data {
        var data = Data()
        var chunk = [UInt8](repeating: 0, count: 64 * 1024)
        while true {
            let n = recv(dfd, &chunk, chunk.count, 0)
            if n == 0 { break }
            if n < 0 { throw ThemeError.message("Se agotó el tiempo de espera de la PS4.") }
            data.append(chunk, count: n)
            if data.count > limit { throw ThemeError.message("El archivo de la PS4 es demasiado grande.") }
        }
        return data
    }

    // MARK: Operations
    /// Lists a folder. Tries `LIST path`, then `CWD` + `LIST`, then `NLST path`, because small FTP servers differ.
    func list(_ path: String) throws -> [FTPEntry] {
        if let r = try? listing("LIST \(path)"), !r.isEmpty { return r }
        if directoryExists(path), let r = try? listing("LIST"), !r.isEmpty { return r }
        if let r = try? listing("NLST \(path)"), !r.isEmpty { return r }
        return try listing("LIST \(path)")
    }

    private func listing(_ cmd: String) throws -> [FTPEntry] {
        let dfd = try openPassive()
        defer { Darwin.close(dfd) }
        let start = try command(cmd)
        guard start.code == 125 || start.code == 150 else { throw ThemeError.message("No se encontró la carpeta en la PS4.") }
        let raw = try readAll(dfd, limit: 4 * 1024 * 1024)   // the server closes the data channel at EOF
        _ = try readReply()   // 226
        let text = String(decoding: raw, as: UTF8.self)
        var out: [FTPEntry] = []
        // In Swift "\r\n" is ONE Character, so comparing with "\n" or "\r" never matches it: use isNewline.
        for line in text.split(whereSeparator: { $0.isNewline }) {
            let parts = line.split(separator: " ", maxSplits: 8, omittingEmptySubsequences: true)
            if parts.count == 9 {
                let name = String(parts[8])
                if name == "." || name == ".." { continue }
                out.append(FTPEntry(name: name, isDirectory: line.first == "d", size: Int(parts[4]) ?? 0))
            } else if parts.count >= 6 {          // unusual `ls` flavours: the name is the last column
                let name = String(parts[parts.count - 1])
                if name == "." || name == ".." { continue }
                out.append(FTPEntry(name: name, isDirectory: line.first == "d", size: 0))
            } else if parts.count == 1 {          // servers that answer with bare names (NLST), maybe full paths
                let name = (String(parts[0]) as NSString).lastPathComponent
                if name == "." || name == ".." || name.isEmpty { continue }
                out.append(FTPEntry(name: name, isDirectory: false, size: 0))
            }
        }
        return out
    }

    func retrieve(_ path: String, limit: Int = 8 * 1024 * 1024) throws -> Data {
        let dfd = try openPassive()
        defer { Darwin.close(dfd) }
        let start = try command("RETR \(path)")
        guard start.code == 125 || start.code == 150 else { throw ThemeError.message("No se encontró el archivo en la PS4.") }
        let data = try readAll(dfd, limit: limit)
        _ = try readReply()   // 226
        return data
    }

    /// True when `CWD path` succeeds (works even if LIST output has an unexpected format).
    func directoryExists(_ path: String) -> Bool {
        guard let r = try? command("CWD \(path)") else { return false }
        return r.code == 250
    }

    func makeDirectory(_ path: String) {
        _ = try? command("MKD \(path)")   // fails harmlessly when it already exists
    }

    func store(_ path: String, from file: URL) throws {
        let dfd = try openPassive()
        var dataOpen = true
        defer { if dataOpen { Darwin.close(dfd) } }
        let start = try command("STOR \(path)")
        guard start.code == 125 || start.code == 150 else { throw ThemeError.message("La PS4 no permitió escribir el archivo.") }
        let handle = try FileHandle(forReadingFrom: file)
        defer { try? handle.close() }
        while true {
            let chunk = handle.readData(ofLength: 256 * 1024)
            if chunk.isEmpty { break }
            try chunk.withUnsafeBytes { try PS4Socket.sendAll(dfd, $0.baseAddress!, chunk.count) }
        }
        Darwin.close(dfd)
        dataOpen = false
        let done = try readReply()
        guard done.code == 226 || done.code == 250 else { throw ThemeError.message("La PS4 no confirmó la recepción del archivo.") }
    }
}
