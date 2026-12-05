import SwiftUI
import UIKit

/// Result of cropping: the exact region of `image` visible inside the frame.
enum CropMath {
    /// Renders the part of `image` visible in a `frame`-sized window after zoom/pan into outW×outH pixels.
    static func render(image: UIImage, frame: CGSize, scale: CGFloat, offset: CGSize, outW: Int, outH: Int) -> UIImage {
        let base = max(frame.width / image.size.width, frame.height / image.size.height)
        let k = base * scale
        let dispW = image.size.width * k, dispH = image.size.height * k
        let ox = (dispW - frame.width) / 2 - offset.width
        let oy = (dispH - frame.height) / 2 - offset.height
        let rect = CGRect(x: ox / k, y: oy / k, width: frame.width / k, height: frame.height / k)
        let f = UIGraphicsImageRendererFormat(); f.scale = 1; f.opaque = false
        let out = CGSize(width: outW, height: outH)
        return UIGraphicsImageRenderer(size: out, format: f).image { _ in
            let sx = out.width / rect.width, sy = out.height / rect.height
            image.draw(in: CGRect(x: -rect.minX * sx, y: -rect.minY * sy,
                                  width: image.size.width * sx, height: image.size.height * sy))
        }
    }

    /// Keeps the picture covering the whole frame.
    static func clamp(_ offset: CGSize, image: UIImage, frame: CGSize, scale: CGFloat) -> CGSize {
        let base = max(frame.width / image.size.width, frame.height / image.size.height)
        let dw = image.size.width * base * scale, dh = image.size.height * base * scale
        let mx = max(0, (dw - frame.width) / 2), my = max(0, (dh - frame.height) / 2)
        return CGSize(width: min(mx, max(-mx, offset.width)), height: min(my, max(-my, offset.height)))
    }

    /// Down-scales huge photos before editing so gestures stay smooth.
    static func prepared(_ image: UIImage, maxSide: CGFloat = 3200) -> UIImage {
        let longest = max(image.size.width, image.size.height)
        guard longest > maxSide else { return image }
        let k = maxSide / longest
        let size = CGSize(width: image.size.width * k, height: image.size.height * k)
        let f = UIGraphicsImageRendererFormat(); f.scale = 1; f.opaque = true
        return UIGraphicsImageRenderer(size: size, format: f).image { _ in image.draw(in: CGRect(origin: .zero, size: size)) }
    }
}

/// Pinch / drag / slider cropper with a fixed-aspect window (wallpapers 16:9, icons 1:1).
struct CropEditor: View {
    @EnvironmentObject var settings: ThemeSettings
    let image: UIImage
    let aspect: CGFloat
    let outW: Int
    let outH: Int
    var allowFit = false
    let onDone: (UIImage) -> Void
    var onFit: (() -> Void)?
    let onCancel: () -> Void

    @State private var scale: CGFloat = 1
    @State private var lastScale: CGFloat = 1
    @State private var offset: CGSize = .zero
    @State private var lastOffset: CGSize = .zero

    var body: some View {
        VStack(spacing: 14) {
            GeometryReader { geo in
                let frame = frameSize(in: geo.size)
                let base = max(frame.width / image.size.width, frame.height / image.size.height)
                ZStack {
                    Color.black
                    Image(uiImage: image).resizable()
                        .frame(width: image.size.width * base * scale, height: image.size.height * base * scale)
                        .offset(offset)
                        .frame(width: frame.width, height: frame.height).clipped()
                    grid.frame(width: frame.width, height: frame.height).allowsHitTesting(false)
                }
                .frame(width: frame.width, height: frame.height)
                .onAppear { measured = geo.size }
                .onChange(of: geo.size) { measured = $0 }
                .clipShape(RoundedRectangle(cornerRadius: 6))
                .overlay(RoundedRectangle(cornerRadius: 6).stroke(settings.accent, lineWidth: 2))
                .position(x: geo.size.width / 2, y: geo.size.height / 2)
                .contentShape(Rectangle())
                .gesture(
                    DragGesture()
                        .onChanged { v in
                            offset = CropMath.clamp(CGSize(width: lastOffset.width + v.translation.width,
                                                           height: lastOffset.height + v.translation.height),
                                                    image: image, frame: frame, scale: scale)
                        }
                        .onEnded { _ in lastOffset = offset }
                )
                .simultaneousGesture(
                    MagnificationGesture()
                        .onChanged { v in
                            scale = min(8, max(1, lastScale * v))
                            offset = CropMath.clamp(offset, image: image, frame: frame, scale: scale)
                        }
                        .onEnded { _ in lastScale = scale; lastOffset = offset }
                )
            }
            .frame(maxHeight: .infinity)

            HStack(spacing: 10) {
                Image(systemName: "minus.magnifyingglass").foregroundStyle(settings.muted)
                Slider(value: Binding(get: { Double(scale) }, set: { v in
                    scale = CGFloat(v); lastScale = scale
                    offset = CropMath.clamp(offset, image: image, frame: currentFrame, scale: scale); lastOffset = offset
                }), in: 1...8)
                Image(systemName: "plus.magnifyingglass").foregroundStyle(settings.muted)
            }
            .padding(.horizontal, 20)

            Text(settings.tr("Arrastra para mover y pellizca para acercar."))
                .font(.system(size: 11)).foregroundStyle(settings.muted)

            HStack(spacing: 10) {
                ActionButton(title: "Cancelar") { onCancel() }
                ActionButton(title: "Restablecer") { scale = 1; lastScale = 1; offset = .zero; lastOffset = .zero }
            }
            .padding(.horizontal, 16)
            if allowFit, let onFit {
                ActionButton(title: "Ajustar sin recortar") { onFit() }.padding(.horizontal, 16)
            }
            ActionButton(title: "Usar recorte", primary: true) {
                onDone(CropMath.render(image: image, frame: currentFrame, scale: scale, offset: offset, outW: outW, outH: outH))
            }
            .padding(.horizontal, 16).padding(.bottom, 8)
        }
        .padding(.top, 12)
        .background(StudioBackground())
    }

    // The window size is computed from the last measured container; keep it in a reference for the buttons.
    @State private var measured = CGSize(width: 320, height: 180)
    private var currentFrame: CGSize { frameSize(in: measured) }

    private func frameSize(in avail: CGSize) -> CGSize {
        let w = max(40, avail.width - 32), h = max(40, avail.height)
        var fw = w, fh = w / aspect
        if fh > h { fh = h; fw = h * aspect }
        return CGSize(width: fw, height: fh)
    }

    private var grid: some View {
        GeometryReader { g in
            Path { p in
                for i in 1...2 {
                    let x = g.size.width * CGFloat(i) / 3, y = g.size.height * CGFloat(i) / 3
                    p.move(to: CGPoint(x: x, y: 0)); p.addLine(to: CGPoint(x: x, y: g.size.height))
                    p.move(to: CGPoint(x: 0, y: y)); p.addLine(to: CGPoint(x: g.size.width, y: y))
                }
            }
            .stroke(Color.white.opacity(0.35), lineWidth: 0.5)
        }
    }
}
