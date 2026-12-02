import Foundation

/// Translation catalog shared with the Android app (Spanish is the source language).
/// `strings.json` is the Android catalog; `Extra` holds strings that exist only in the iOS port.
final class Catalog {
    static let shared = Catalog()

    struct Language: Identifiable {
        let code: String
        let name: String
        var id: String { code }
    }

    static let supported: [Language] = [
        Language(code: "es", name: "Español"), Language(code: "en", name: "English"),
        Language(code: "pt", name: "Português (Brasil)"), Language(code: "fr", name: "Français"),
        Language(code: "de", name: "Deutsch"), Language(code: "it", name: "Italiano"),
        Language(code: "ru", name: "Русский"), Language(code: "ja", name: "日本語"),
        Language(code: "ko", name: "한국어"), Language(code: "zh", name: "简体中文"),
        Language(code: "ar", name: "العربية"), Language(code: "id", name: "Bahasa Indonesia"),
        Language(code: "hi", name: "हिन्दी"),
    ]

    private var languages: [String: [String: String]] = [:]
    private var fragments: [String: [String: String]] = [:]
    private var phraseKeyCache: [String: [String]] = [:]
    private var fragmentKeyCache: [String: [String]] = [:]
    private let lock = NSLock()

    private init() {
        if let url = Bundle.main.url(forResource: "strings", withExtension: "json"),
           let data = try? Data(contentsOf: url),
           let root = try? JSONSerialization.jsonObject(with: data) as? [String: Any] {
            languages = (root["languages"] as? [String: [String: String]]) ?? [:]
            fragments = (root["fragments"] as? [String: [String: String]]) ?? [:]
        }
        // iOS-only strings are merged on top of the Android catalog.
        for (lang, table) in Extra.tables {
            languages[lang, default: [:]].merge(table) { _, new in new }
        }
    }

    /// Same algorithm as MainActivity.tr(): exact match, then embedded phrases, then fragments.
    func tr(_ text: String, lang: String) -> String {
        if lang == "es" || text.isEmpty { return text }
        guard let dictionary = languages[lang] else { return text }
        if let exact = dictionary[text], !exact.isEmpty { return exact }
        // iOS-only strings without a translation in this language fall back to English.
        if lang != "en", let en = Extra.tables["en"]?[text] { return en }

        lock.lock(); defer { lock.unlock() }
        var translated = text
        let phrases: [String]
        if let cached = phraseKeyCache[lang] { phrases = cached } else {
            phrases = dictionary.keys
                .filter { $0.count >= 8 && $0.contains(where: { $0.isWhitespace }) }
                .sorted { $0.count > $1.count }
            phraseKeyCache[lang] = phrases
        }
        for key in phrases where translated.contains(key) {
            if let r = dictionary[key], !r.isEmpty { translated = translated.replacingOccurrences(of: key, with: r) }
        }
        guard let frag = fragments[lang] else { return translated }
        let fkeys: [String]
        if let cached = fragmentKeyCache[lang] { fkeys = cached } else {
            fkeys = frag.keys.sorted { $0.count > $1.count }
            fragmentKeyCache[lang] = fkeys
        }
        for key in fkeys where translated.contains(key) {
            if let r = frag[key], !r.isEmpty { translated = translated.replacingOccurrences(of: key, with: r) }
        }
        return translated
    }

    static func defaultLanguage() -> String {
        for pref in Locale.preferredLanguages {
            let code = String(pref.prefix(2))
            if supported.contains(where: { $0.code == code }) { return code }
        }
        return "en"
    }
}
