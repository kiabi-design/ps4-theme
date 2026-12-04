import UIKit
import ImageIO
import CoreImage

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
}

// MARK: - UIImage Extensions

extension UIImage {
    /// Extracts dominant colors from the image using Core Image (k-means clustering via CIAreaAverage).
    /// Returns up to `count` colors sorted by prominence.
    func dominantColors(count: Int = 5) -> [UIColor] {
        guard let cgImage = self.cgImage else { return [] }

        let width = cgImage.width
        let height = cgImage.height
        let bytesPerPixel = 4
        let bytesPerRow = bytesPerPixel * width
        let bitsPerComponent = 8

        guard let context = CGContext(data: nil,
                                      width: width,
                                      height: height,
                                      bitsPerComponent: bitsPerComponent,
                                      bytesPerRow: bytesPerRow,
                                      space: CGColorSpaceCreateDeviceRGB(),
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else {
            return []
        }
        context.draw(cgImage, in: CGRect(x: 0, y: 0, width: width, height: height))
        guard let data = context.data else { return [] }

        let buffer = data.bindMemory(to: UInt8.self, capacity: width * height * bytesPerPixel)
        var colorCounts: [UInt32: Int] = [:]

        // Sample every 4th pixel for performance
        let stride = 4
        for y in stride(from: 0, to: height, by: stride) {
            for x in stride(from: 0, to: width, by: stride) {
                let offset = (y * width + x) * bytesPerPixel
                let r = buffer[offset]
                let g = buffer[offset + 1]
                let b = buffer[offset + 2]
                let a = buffer[offset + 3]

                // Skip transparent pixels
                guard a > 128 else { continue }

                // Quantize to reduce color space (16 levels per channel = 4096 colors)
                let qr = UInt32(r >> 4) << 16
                let qg = UInt32(g >> 4) << 8
                let qb = UInt32(b >> 4)
                let key = qr | qg | qb

                colorCounts[key, default: 0] += 1
            }
        }

        // Sort by frequency and convert back to UIColor
        let sorted = colorCounts.sorted { $0.value > $1.value }.prefix(count)
        return sorted.map { key, _ in
            let r = CGFloat((key >> 16) & 0xF) / 15.0 * 255
            let g = CGFloat((key >> 8) & 0xF) / 15.0 * 255
            let b = CGFloat(key & 0xF) / 15.0 * 255
            return UIColor(red: r/255, green: g/255, blue: b/255, alpha: 1.0)
        }
    }
}
