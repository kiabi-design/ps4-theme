import UIKit
import ImageIO

enum ImageRender {
    /// Renders `image` into an exact width×height PNG (1 pixel = 1 point, transparent background).
    static func png(_ image: UIImage, width: Int, height: Int, fit: FitMode) throws -> Data {
        let size = CGSize(width: width, height: height)
        let format = UIGraphicsImageRendererFormat()
        format.scale = 1
        format.opaque = false
        let renderer = UIGraphicsImageRenderer(size: size, format: format)
        let src = image.size
        guard src.width > 0, src.height > 0 else { throw ThemeError.message("La imagen seleccionada está vacía.") }
        let scale = fit == .cover ? max(size.width / src.width, size.height / src.height)
                                  : min(size.width / src.width, size.height / src.height)
        let dw = src.width * scale, dh = src.height * scale
        let rect = CGRect(x: (size.width - dw) / 2, y: (size.height - dh) / 2, width: dw, height: dh)
        let data = renderer.pngData { ctx in
            ctx.cgContext.interpolationQuality = .high
            image.draw(in: rect)
        }
        return data
    }

    static func pixelSize(of url: URL) -> CGSize? {
        guard let src = CGImageSourceCreateWithURL(url as CFURL, nil),
              let props = CGImageSourceCopyPropertiesAtIndex(src, 0, nil) as? [CFString: Any],
              let w = props[kCGImagePropertyPixelWidth] as? Int,
              let h = props[kCGImagePropertyPixelHeight] as? Int else { return nil }
        return CGSize(width: w, height: h)
    }

    /// Fast down-scaled decode (keeps memory low for the live preview).
    static func thumbnail(_ url: URL, maxPixel: Int) -> UIImage? {
        guard let src = CGImageSourceCreateWithURL(url as CFURL, nil) else { return nil }
        let opts: [CFString: Any] = [
            kCGImageSourceCreateThumbnailFromImageAlways: true,
            kCGImageSourceCreateThumbnailWithTransform: true,
            kCGImageSourceThumbnailMaxPixelSize: maxPixel,
        ]
        guard let cg = CGImageSourceCreateThumbnailAtIndex(src, 0, opts as CFDictionary) else { return nil }
        return UIImage(cgImage: cg)
    }
}
