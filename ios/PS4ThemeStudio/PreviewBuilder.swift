import UIKit
import SwiftUI
import WebKit

/// Builds a self-contained HTML page that approximates how the theme looks on a PS4
/// (home screen + functions screen, wallpapers, icons, focus/text colors, audio status).
enum PreviewBuilder {
    private static func esc(_ s: String) -> String {
        s.replacingOccurrences(of: "&", with: "&amp;").replacingOccurrences(of: "<", with: "&lt;")
            .replacingOccurrences(of: ">", with: "&gt;").replacingOccurrences(of: "\"", with: "&quot;")
    }

    private static func css(_ hex: String, fallback: String) -> String {
        let v = Color.parseHex(hex) ?? Color.parseHex(fallback) ?? 0xFFFFFFFF
        let alpha = String(format: "%.3f", Double((v >> 24) & 0xff) / 255)
        let r = (v >> 16) & 0xff, g = (v >> 8) & 0xff, b = v & 0xff
        return "rgba(\(r),\(g),\(b),\(alpha))"
    }

    private static func dataURI(_ project: ThemeProject, _ rel: String, w: Int, h: Int, fit: FitMode, jpeg: Bool) -> String? {
        guard project.exists(rel), let img = UIImage(contentsOfFile: project.file(rel).path) else { return nil }
        if jpeg {
            let size = CGSize(width: w, height: h)
            let f = UIGraphicsImageRendererFormat(); f.scale = 1; f.opaque = true
            let scaled = UIGraphicsImageRenderer(size: size, format: f).image { _ in
                let k = max(size.width / img.size.width, size.height / img.size.height)
                let dw = img.size.width * k, dh = img.size.height * k
                img.draw(in: CGRect(x: (size.width - dw) / 2, y: (size.height - dh) / 2, width: dw, height: dh))
            }
            guard let d = scaled.jpegData(compressionQuality: 0.8) else { return nil }
            return "data:image/jpeg;base64," + d.base64EncodedString()
        }
        guard let d = try? ImageRender.png(img, width: w, height: h, fit: fit) else { return nil }
        return "data:image/png;base64," + d.base64EncodedString()
    }

    /// Writes Theme Previews/<theme>/preview.html and returns (file, html).
    static func write(project: ThemeProject, settings: ThemeSettings) throws -> (URL, String) {
        guard project.homeWallpaper() != nil else {
            throw ThemeError.message("Configura primero el fondo del menú principal.")
        }
        let html = try self.html(project: project, settings: settings)
        let dir = Storage.previewDir.appendingPathComponent(project.name, isDirectory: true)
        try FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        let file = dir.appendingPathComponent("preview.html")
        try html.write(to: file, atomically: true, encoding: .utf8)
        return (file, html)
    }

    static func html(project: ThemeProject, settings: ThemeSettings) throws -> String {
        let tr = settings.tr
        let font = css(project.readTag("fontcolor", fallback: "#FFFFFFFF"), fallback: "#FFFFFFFF")
        let shadow = css(project.readTag("fontshadowcolor", fallback: "#00000000"), fallback: "#00000000")
        let focus = css(project.readTag("focuscolor", fallback: "#FF1E9BFF"), fallback: "#FF1E9BFF")
        let homeDim = css(project.readTag("homescreen-dimmer", fallback: "#00000000"), fallback: "#00000000")
        let funcDim = css(project.readTag("functionscreen-dimmer", fallback: "#00000000"), fallback: "#00000000")
        let titleDim = css(project.readTag("titlename-dimmer", fallback: "#00000000"), fallback: "#00000000")
        let sysIndex = max(0, min(7, Int(project.readTag("themecolor", fallback: "0")) ?? 0))

        let homeBG = dataURI(project, "texture/background/homescreen.png", w: 1280, h: 720, fit: .cover, jpeg: true)
        let funcBG = dataURI(project, "texture/background/functionscreen.png", w: 1280, h: 720, fit: .cover, jpeg: true)

        func tag(_ slot: ThemeSlot, size: Int, cls: String, idx: Int) -> String {
            let label = esc(tr(slot.title))
            if let uri = dataURI(project, slot.primaryPath, w: size, h: size, fit: .contain, jpeg: false) {
                return "<div class=\"\(cls)\" data-i=\"\(idx)\" title=\"\(label)\"><img src=\"\(uri)\" alt=\"\(label)\"></div>"
            }
            return "<div class=\"\(cls) ph\" data-i=\"\(idx)\" title=\"\(label)\"><span>\(esc(String(label.prefix(1))))</span></div>"
        }

        var functionRow = "", functionGrid = ""
        for (i, s) in ThemeSlot.functionIcons.enumerated() {
            functionRow += tag(s, size: 96, cls: "fi", idx: i)
            functionGrid += "<div class=\"cell\">" + tag(s, size: 128, cls: "gi", idx: i) +
                "<div class=\"lbl\">\(esc(tr(s.title)))</div></div>"
        }
        var tiles = ""
        var names: [String] = []
        for (i, s) in ThemeSlot.contentIcons.enumerated() {
            tiles += tag(s, size: 220, cls: "tile" + (i == 0 ? " focus" : ""), idx: i)
            names.append(tr(s.title))
        }
        let namesJSON = String(data: (try? JSONSerialization.data(withJSONObject: names)) ?? Data("[]".utf8), encoding: .utf8) ?? "[]"

        func status(_ rel: String) -> String { project.exists(rel) ? "✓ " + rel : "— " + rel }
        var audioRows = ""
        for s in [SoundSlot.home] + SoundSlot.navigation {
            let rel = "sound/" + s.outputName
            let cls = project.exists(rel) ? "ok" : "no"
            audioRows += "<li class=\"" + cls + "\">" + esc(tr(s.title)) + ": " + esc(status(rel)) + "</li>"
        }

        func swatch(_ label: String, _ tagName: String, _ def: String) -> String {
            let raw = project.readTag(tagName, fallback: def)
            return "<div class=\"sw\"><i style=\"background:\(css(raw, fallback: def))\"></i><b>\(esc(tr(label)))</b><code>\(esc(raw))</code></div>"
        }
        let swatches = swatch("Color del texto", "fontcolor", "#FFFFFFFF") + swatch("Sombra del texto", "fontshadowcolor", "#00000000")
            + swatch("Color de enfoque", "focuscolor", "#FF1E9BFF") + swatch("Oscurecimiento del inicio", "homescreen-dimmer", "#00000000")
            + swatch("Oscurecimiento de funciones", "functionscreen-dimmer", "#00000000") + swatch("Oscurecimiento del título", "titlename-dimmer", "#00000000")

        let bgHome = homeBG.map { "background-image:url(\($0))" } ?? "background:linear-gradient(135deg,#10162b,#05060c)"
        let bgFunc = funcBG.map { "background-image:url(\($0))" } ?? "background:linear-gradient(135deg,#1b1030,#05060c)"
        let firstName = names.first ?? ""

        return """
        <!doctype html>
        <html lang="\(settings.language)" dir="\(settings.isRTL ? "rtl" : "ltr")"><head>
        <meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
        <title>\(esc(project.name)) · \(esc(tr("Vista previa")))</title>
        <style>
        :root{--font:\(font);--shadow:\(shadow);--focus:\(focus);--hdim:\(homeDim);--fdim:\(funcDim);--tdim:\(titleDim)}
        \(css0)
        </style></head><body>
        <h1>\(esc(project.title.isEmpty ? project.name : project.title))</h1>
        <p class="sub">\(esc(tr("Vista previa aproximada: no emula el firmware de PS4.")))</p>
        <div class="tabs"><button class="on" data-tab="home">\(esc(tr("Pantalla principal")))</button><button data-tab="functions">\(esc(tr("Pantalla de funciones")))</button></div>
        <div class="stage">
          <section class="screen on" id="home"><div class="bg" style="\(bgHome)"></div><div class="hdim"></div>
            <div class="clock">12:34</div>
            <div class="frow">\(functionRow)</div>
            <div class="crow">\(tiles)</div>
            <div class="tbar"><span id="ttl">\(esc(firstName))</span></div>
            <div class="hint">\(esc(tr("Toca un icono para cambiar el enfoque")))</div>
          </section>
          <section class="screen" id="functions"><div class="bg" style="\(bgFunc)"></div><div class="fdim"></div>
            <div class="grid">\(functionGrid)</div>
          </section>
        </div>
        <div class="panel"><h2>\(esc(tr("IDENTIDAD DEL TEMA")))</h2>
          <div class="kv"><span>Title ID</span><code>\(esc(project.titleId))</code></div>
          <div class="kv"><span>Content ID</span><code>\(esc(project.contentId))</code></div>
          <div class="kv"><span>PROVIDER</span><code>\(esc(project.provider))</code></div>
          <div class="kv"><span>\(esc(tr("Color principal de PS4")))</span><code>\(sysIndex) · \(esc(tr(SystemColors.names[sysIndex])))</code></div></div>
        <div class="panel"><h2>\(esc(tr("COLORES DEL TEMA")))</h2><div class="sws">\(swatches)</div></div>
        <div class="panel"><h2>\(esc(tr("AUDIO DEL TEMA")))</h2><ul>\(audioRows)</ul></div>
        <script>
        var names=\(namesJSON);
        var tiles=[].slice.call(document.querySelectorAll('.tile'));
        var cur=0;
        function setFocus(i){cur=Math.max(0,Math.min(tiles.length-1,i));tiles.forEach(function(t,j){t.classList.toggle('focus',j===cur)});document.getElementById('ttl').textContent=names[cur]||'';}
        tiles.forEach(function(t,i){t.addEventListener('click',function(){setFocus(i)})});
        [].slice.call(document.querySelectorAll('[data-tab]')).forEach(function(b){b.addEventListener('click',function(){
          [].slice.call(document.querySelectorAll('[data-tab]')).forEach(function(x){x.classList.toggle('on',x===b)});
          document.getElementById('home').classList.toggle('on',b.dataset.tab==='home');
          document.getElementById('functions').classList.toggle('on',b.dataset.tab==='functions');});});
        document.addEventListener('keydown',function(e){if(e.key==='ArrowRight')setFocus(cur+1);if(e.key==='ArrowLeft')setFocus(cur-1);});
        </script></body></html>
        """
    }

    private static let css0 = """
    *{box-sizing:border-box}body{margin:0;padding:18px 14px 40px;background:#05060c;color:#e8ecf8;font-family:-apple-system,system-ui,"Segoe UI",sans-serif;display:flex;flex-direction:column;align-items:center;gap:12px}
    h1{margin:6px 0 0;font-size:22px}.sub{margin:0;color:#8f9abb;font-size:12px;text-align:center}
    .tabs{display:flex;gap:8px}.tabs button{background:#151a30;color:#c9d3ee;border:1px solid #303a5d;border-radius:12px;padding:9px 14px;font-weight:700;font-size:13px}.tabs button.on{background:#58d6ff;color:#06101a;border-color:#58d6ff}
    .stage{position:relative;width:min(100%,1100px);aspect-ratio:16/9;overflow:hidden;border-radius:14px;background:#000;container-type:inline-size;box-shadow:0 10px 40px #0009}
    .screen{position:absolute;inset:0;display:none}.screen.on{display:block}
    .bg{position:absolute;inset:0;background-size:cover;background-position:center}
    .hdim{position:absolute;left:0;right:0;top:0;height:46%;background:var(--hdim)}.fdim{position:absolute;inset:0;background:var(--fdim)}
    .clock{position:absolute;right:3cqw;top:2.2cqw;font-size:1.9cqw;font-weight:600;color:var(--font);text-shadow:0 .1cqw .4cqw var(--shadow)}
    .frow{position:absolute;left:4cqw;top:2.2cqw;display:flex;gap:1.6cqw}
    .fi{width:3.8cqw;height:3.8cqw}.fi img{width:100%;height:100%;object-fit:contain}
    .ph{display:flex;align-items:center;justify-content:center;border-radius:20%;background:linear-gradient(135deg,#ffffff33,#ffffff11);border:1px dashed #ffffff66;color:var(--font);font-weight:700}
    .crow{position:absolute;left:4cqw;top:17cqw;display:flex;align-items:flex-end;gap:1.1cqw}
    .tile{width:8.6cqw;height:8.6cqw;border-radius:1.3cqw;overflow:hidden;transition:all .15s;opacity:.92;cursor:pointer}.tile img{width:100%;height:100%;object-fit:cover}
    .tile.ph{font-size:3cqw}.tile.focus{width:11.8cqw;height:11.8cqw;opacity:1;outline:.35cqw solid var(--focus);box-shadow:0 0 2.4cqw var(--focus)}
    .tbar{position:absolute;left:0;right:0;top:31cqw;padding:1cqw 4cqw;background:var(--tdim)}
    .tbar span{font-size:2.6cqw;font-weight:700;color:var(--font);text-shadow:0 .15cqw .5cqw var(--shadow)}
    .hint{position:absolute;left:4cqw;bottom:1.6cqw;font-size:1.3cqw;color:var(--font);opacity:.7}
    .grid{position:absolute;inset:6cqw 8cqw;display:grid;grid-template-columns:repeat(5,1fr);gap:3cqw 2cqw;align-content:center}
    .cell{display:flex;flex-direction:column;align-items:center;gap:.8cqw}.gi{width:7.5cqw;height:7.5cqw}.gi img{width:100%;height:100%;object-fit:contain}
    .lbl{font-size:1.5cqw;color:var(--font);text-shadow:0 .1cqw .4cqw var(--shadow);text-align:center}
    .panel{width:min(100%,1100px);background:#151a30;border:1px solid #303a5d;border-radius:14px;padding:14px 16px}
    .panel h2{margin:0 0 10px;font-size:11px;letter-spacing:.14em;color:#58d6ff}
    .kv{display:flex;justify-content:space-between;gap:10px;padding:5px 0;border-bottom:1px solid #ffffff10;font-size:13px}.kv span{color:#9aa8c7}.kv code{color:#e8ecf8;word-break:break-all;text-align:right}
    .sws{display:grid;grid-template-columns:repeat(auto-fill,minmax(210px,1fr));gap:10px}.sw{display:grid;grid-template-columns:34px 1fr;grid-template-rows:auto auto;gap:0 10px;align-items:center;font-size:12px}
    .sw i{grid-row:1/3;width:34px;height:34px;border-radius:8px;border:1px solid #ffffff40;background-image:linear-gradient(45deg,#fff2 25%,transparent 25%,transparent 75%,#fff2 75%);background-size:10px 10px;display:block}
    .sw code{color:#9aa8c7}ul{margin:0;padding-left:18px;font-size:13px;line-height:1.7}li.ok{color:#65e6a2}li.no{color:#8f9abb}
    """
}

// MARK: - In-app viewer

struct HTMLView: UIViewRepresentable {
    let html: String
    func makeUIView(context: Context) -> WKWebView {
        let v = WKWebView(frame: .zero)
        v.isOpaque = false
        v.backgroundColor = .black
        v.scrollView.backgroundColor = .black
        return v
    }
    func updateUIView(_ v: WKWebView, context: Context) { v.loadHTMLString(html, baseURL: nil) }
}

struct PreviewSheet: View {
    @EnvironmentObject var settings: ThemeSettings
    @Environment(\.dismiss) private var dismiss
    let html: String
    let file: URL
    var body: some View {
        NavigationStack {
            HTMLView(html: html)
                .ignoresSafeArea(edges: .bottom)
                .navigationTitle(settings.tr("Vista previa"))
                .navigationBarTitleDisplayMode(.inline)
                .toolbar {
                    ToolbarItem(placement: .navigationBarLeading) { Button(settings.tr("Cerrar")) { dismiss() } }
                    ToolbarItem(placement: .navigationBarTrailing) {
                        ShareLink(item: file) { Image(systemName: "square.and.arrow.up") }
                    }
                }
        }
    }
}
