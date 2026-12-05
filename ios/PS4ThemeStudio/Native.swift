import Foundation

/// Result of a native call. The C++ engine answers "OK|details" or "ERROR|reason".
struct NativeResult {
    let ok: Bool
    let message: String

    init(raw: String) {
        if raw.hasPrefix("OK|") {
            ok = true
            message = String(raw.dropFirst(3))
        } else if raw.hasPrefix("ERROR|") {
            ok = false
            message = String(raw.dropFirst(6))
        } else {
            ok = false
            message = raw
        }
    }

    func throwIfFailed() throws {
        if !ok { throw ThemeError.native(message) }
    }
}

enum ThemeError: LocalizedError {
    case native(String)
    case message(String)

    var errorDescription: String? {
        switch self {
        case .native(let m), .message(let m): return m
        }
    }
}

/// Thin Swift layer over ps4ts_capi.h (the plain C replacement for the Android JNI classes).
enum Native {
    private static func take(_ p: UnsafeMutablePointer<CChar>?) -> NativeResult {
        guard let p = p else { return NativeResult(raw: "ERROR|El motor nativo no devolvió resultado.") }
        defer { ps4ts_free(p) }
        return NativeResult(raw: String(cString: p))
    }

    static var engineVersion: Int { Int(ps4ts_pkg_engine_version()) }

    static func generateParamSfo(root: String, title: String, titleId: String,
                                 contentId: String, provider: String) -> NativeResult {
        take(ps4ts_generate_param_sfo(root, title, titleId, contentId, provider))
    }

    static func generateGp4(root: String, output: String, contentId: String) -> NativeResult {
        take(ps4ts_generate_gp4(root, output, contentId))
    }

    static func buildInnerPfs(root: String, output: String) -> NativeResult {
        take(ps4ts_build_inner_pfs(root, output))
    }

    static func buildOuterPfs(root: String, output: String, contentId: String) -> NativeResult {
        take(ps4ts_build_outer_pfs(root, output, contentId))
    }

    static func buildPkg(root: String, outerPfs: String, output: String, contentId: String) -> NativeResult {
        take(ps4ts_build_pkg_candidate(root, outerPfs, output, contentId))
    }

    /// passcode nil = default (32 zeros, the fake-PKG scheme used by the builder).
    static func importPkg(pkg: String, dest: String, passcode: String? = nil) -> NativeResult {
        take(ps4ts_import_pkg(pkg, dest, passcode))
    }

    static func convertKvagToAt9(input: String, output: String, bitrate: Int, loop: Bool) -> NativeResult {
        take(ps4ts_convert_kvag_to_at9(input, output, Int32(bitrate), loop ? 1 : 0))
    }

    static func encodeKvag(pcm: String, output: String, inRate: Int, inChannels: Int,
                           outRate: Int, outChannels: Int) -> NativeResult {
        take(ps4ts_encode_kvag(pcm, output, Int32(inRate), Int32(inChannels),
                               Int32(outRate), Int32(outChannels)))
    }

    static func encodeVagp(pcm: String, output: String, inRate: Int, inChannels: Int,
                           name: String) -> NativeResult {
        take(ps4ts_encode_vagp(pcm, output, Int32(inRate), Int32(inChannels), name))
    }
}
