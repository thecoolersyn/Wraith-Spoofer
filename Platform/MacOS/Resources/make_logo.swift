// Generates the Wraith Spoofer brand assets:
//   WraithMark.png     – edge-to-edge rounded tile used in the app sidebar
//   WraithIcon.png     – macOS app icon (transparent margin, subtle shadow)
//   wraith-logo.png    – full lockup: emblem + WRAITH + SPOOFER
//   wraith-logo.svg    – scalable vector version of the lockup
//
// Usage: swift make_logo.swift <Resources directory>

import AppKit
import CoreGraphics
import CoreText
import Foundation

let outDir = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : "."

// MARK: - Geometry helpers (coordinates are local, y down, 0…100)

func unit(_ a: CGPoint, _ b: CGPoint) -> CGPoint {
    let dx = b.x - a.x, dy = b.y - a.y
    let length = hypot(dx, dy)
    return CGPoint(x: dx / length, y: dy / length)
}

func offsetPoint(_ p: CGPoint, _ d: CGPoint, _ s: CGFloat) -> CGPoint {
    CGPoint(x: p.x + d.x * s, y: p.y + d.y * s)
}

func normal(_ u: CGPoint) -> CGPoint {
    CGPoint(x: -u.y, y: u.x)
}

func intersect(_ p: CGPoint, _ d: CGPoint, _ q: CGPoint, _ e: CGPoint) -> CGPoint {
    let den = d.x * e.y - d.y * e.x
    if abs(den) < 1e-6 { return p }
    let t = ((q.x - p.x) * e.y - (q.y - p.y) * e.x) / den
    return CGPoint(x: p.x + d.x * t, y: p.y + d.y * t)
}

/// Outline of a thick, miter-joined polyline (butt caps at both ends).
func strokePolygon(_ points: [CGPoint], width: CGFloat) -> [CGPoint] {
    let hw = width / 2
    let dirs = zip(points, points.dropFirst()).map { unit($0.0, $0.1) }
    let norms = dirs.map(normal)
    let n = points.count
    var left: [CGPoint] = []
    var right: [CGPoint] = []
    for i in 0..<n {
        if i == 0 {
            left.append(offsetPoint(points[0], norms[0], hw))
            right.append(offsetPoint(points[0], norms[0], -hw))
        } else if i == n - 1 {
            left.append(offsetPoint(points[i], norms[i - 1], hw))
            right.append(offsetPoint(points[i], norms[i - 1], -hw))
        } else {
            let l1 = offsetPoint(points[i], norms[i - 1], hw)
            let l2 = offsetPoint(points[i], norms[i], hw)
            left.append(intersect(l1, dirs[i - 1], l2, dirs[i]))
            let r1 = offsetPoint(points[i], norms[i - 1], -hw)
            let r2 = offsetPoint(points[i], norms[i], -hw)
            right.append(intersect(r1, dirs[i - 1], r2, dirs[i]))
        }
    }
    return left + right.reversed()
}

/// Clips a polygon against horizontal bounds minY…maxY.
func clipPolygonY(_ polygon: [CGPoint], minY: CGFloat, maxY: CGFloat) -> [CGPoint] {
    var output = polygon
    for (bound, keepAbove) in [(minY, true), (maxY, false)] {
        guard !output.isEmpty else { break }
        let input = output
        output = []
        var previous = input.last!
        var previousInside = keepAbove ? previous.y >= bound : previous.y <= bound
        for current in input {
            let currentInside = keepAbove ? current.y >= bound : current.y <= bound
            if currentInside != previousInside, current.y != previous.y {
                let t = (bound - previous.y) / (current.y - previous.y)
                let point = CGPoint(x: previous.x + (current.x - previous.x) * t, y: bound)
                output.append(point)
            }
            if currentInside { output.append(current) }
            previous = current
            previousInside = currentInside
        }
    }
    return output
}

func polygonBounds(_ polygon: [CGPoint]) -> CGRect {
    let xs = polygon.map(\.x), ys = polygon.map(\.y)
    return CGRect(x: xs.min()!, y: ys.min()!, width: xs.max()! - xs.min()!, height: ys.max()! - ys.min()!)
}

/// The Wraith "W" monogram: sharp, symmetrical, mitered chevrons with
/// controlled horizontal cuts so the silhouette stays balanced and iconic.
func wraithWPolygon() -> [CGPoint] {
    let centerline = [
        CGPoint(x: 15, y: 14),
        CGPoint(x: 31, y: 86),
        CGPoint(x: 50, y: 24),
        CGPoint(x: 69, y: 86),
        CGPoint(x: 85, y: 14)
    ]
    let raw = strokePolygon(centerline, width: 16.0)
    return clipPolygonY(raw, minY: 8, maxY: 92)
}

// MARK: - Text outlines

struct TextOutline {
    let path: CGPath
    let bounds: CGRect
}

func makeTextOutline(_ text: String, fontName: String, size: CGFloat, tracking: CGFloat) -> TextOutline {
    let font = CTFontCreateWithName(fontName as CFString, size, nil)
    let attributes: [NSAttributedString.Key: Any] = [
        .font: NSFont(name: fontName, size: size) ?? NSFont.systemFont(ofSize: size),
        .kern: tracking
    ]
    let line = CTLineCreateWithAttributedString(NSAttributedString(string: text, attributes: attributes))
    let runs = CTLineGetGlyphRuns(line) as! [CTRun]
    let combined = CGMutablePath()
    for run in runs {
        let count = CTRunGetGlyphCount(run)
        guard count > 0 else { continue }
        var glyphs = [CGGlyph](repeating: 0, count: count)
        var positions = [CGPoint](repeating: .zero, count: count)
        CTRunGetGlyphs(run, CFRange(location: 0, length: count), &glyphs)
        CTRunGetPositions(run, CFRange(location: 0, length: count), &positions)
        for i in 0..<count {
            guard let glyphPath = CTFontCreatePathForGlyph(font, glyphs[i], nil) else { continue }
            let transform = CGAffineTransform(translationX: positions[i].x, y: positions[i].y)
            combined.addPath(glyphPath, transform: transform)
        }
    }
    return TextOutline(path: combined, bounds: combined.boundingBoxOfPath)
}

// MARK: - Drawing

let tileBlack = CGColor(red: 0.0, green: 0.0, blue: 0.0, alpha: 1)
let pureWhite = CGColor(red: 1, green: 1, blue: 1, alpha: 1)
let metallicGrey = CGColor(red: 0.25, green: 0.26, blue: 0.29, alpha: 1)   // rim
let softGrey = CGColor(red: 0.62, green: 0.64, blue: 0.67, alpha: 1)       // subtitle

func drawPolygon(_ polygon: [CGPoint], in ctx: CGContext, center: CGPoint, maxWidth: CGFloat, maxHeight: CGFloat) {
    let bounds = polygonBounds(polygon)
    let scale = min(maxWidth / bounds.width, maxHeight / bounds.height)
    ctx.beginPath()
    for (index, point) in polygon.enumerated() {
        let x = center.x + (point.x - bounds.midX) * scale
        let y = center.y - (point.y - bounds.midY) * scale // local y-down → CG y-up
        if index == 0 { ctx.move(to: CGPoint(x: x, y: y)) } else { ctx.addLine(to: CGPoint(x: x, y: y)) }
    }
    ctx.closePath()
    ctx.fillPath()
}

func drawTile(in ctx: CGContext, tileRect: CGRect, radius: CGFloat, rimInset: CGFloat, rimWidth: CGFloat, rimColor: CGColor, wFraction: CGFloat, shadow: Bool) {
    let tilePath = CGPath(roundedRect: tileRect, cornerWidth: radius, cornerHeight: radius, transform: nil)

    if shadow {
        ctx.saveGState()
        ctx.setShadow(offset: CGSize(width: 0, height: -16), blur: 34, color: CGColor(red: 0, green: 0, blue: 0, alpha: 0.42))
        ctx.setFillColor(tileBlack)
        ctx.addPath(tilePath)
        ctx.fillPath()
        ctx.restoreGState()
    } else {
        ctx.setFillColor(tileBlack)
        ctx.addPath(tilePath)
        ctx.fillPath()
    }

    // Clamp the W inside the tile's rounded shape.
    ctx.saveGState()
    ctx.addPath(tilePath)
    ctx.clip()

    let insetRect = tileRect.insetBy(dx: rimInset, dy: rimInset)
    let rimPath = CGPath(roundedRect: insetRect, cornerWidth: max(4, radius - rimInset), cornerHeight: max(4, radius - rimInset), transform: nil)
    ctx.addPath(rimPath)
    ctx.setStrokeColor(rimColor)
    ctx.setLineWidth(rimWidth)
    ctx.strokePath()

    ctx.setFillColor(pureWhite)
    drawPolygon(
        wraithWPolygon(),
        in: ctx,
        center: CGPoint(x: tileRect.midX, y: tileRect.midY),
        maxWidth: tileRect.width * wFraction,
        maxHeight: tileRect.height * wFraction
    )
    ctx.restoreGState()
}

func makeBitmap(width: Int, height: Int) -> (NSBitmapImageRep, CGContext) {
    let rep = NSBitmapImageRep(
        bitmapDataPlanes: nil,
        pixelsWide: width,
        pixelsHigh: height,
        bitsPerSample: 8,
        samplesPerPixel: 4,
        hasAlpha: true,
        isPlanar: false,
        colorSpaceName: .deviceRGB,
        bytesPerRow: 0,
        bitsPerPixel: 0
    )!
    rep.size = NSSize(width: width, height: height)
    let context = NSGraphicsContext(bitmapImageRep: rep)!
    NSGraphicsContext.current = context
    let ctx = context.cgContext
    ctx.clear(CGRect(x: 0, y: 0, width: width, height: height))
    return (rep, ctx)
}

func writePNG(_ rep: NSBitmapImageRep, to path: String) throws {
    guard let png = rep.representation(using: .png, properties: [:]) else {
        throw NSError(domain: "logo", code: 1, userInfo: [NSLocalizedDescriptionKey: "Could not encode PNG"])
    }
    try png.write(to: URL(fileURLWithPath: path))
}

func savePNG(width: Int, height: Int, to path: String, draw: (CGContext) -> Void) throws {
    NSGraphicsContext.saveGraphicsState()
    let (rep, ctx) = makeBitmap(width: width, height: height)
    draw(ctx)
    NSGraphicsContext.restoreGraphicsState()
    try writePNG(rep, to: path)
    print("Wrote \(path)")
}

// MARK: - Mark (1024, edge-to-edge rounded tile)

let markSize = 1024
try savePNG(width: markSize, height: markSize, to: outDir + "/WraithMark.png") { ctx in
    drawTile(
        in: ctx,
        tileRect: CGRect(x: 0, y: 0, width: markSize, height: markSize),
        radius: 228,
        rimInset: 8,
        rimWidth: 11,
        rimColor: metallicGrey,
        wFraction: 0.64,
        shadow: false
    )
}

// MARK: - App icon (1024, transparent margin + soft shadow)

let iconSize = 1024
let iconInset: CGFloat = 64
try savePNG(width: iconSize, height: iconSize, to: outDir + "/WraithIcon.png") { ctx in
    let rect = CGRect(x: iconInset, y: iconInset, width: CGFloat(iconSize) - iconInset * 2, height: CGFloat(iconSize) - iconInset * 2)
    drawTile(
        in: ctx,
        tileRect: rect,
        radius: 200,
        rimInset: 8,
        rimWidth: 10,
        rimColor: metallicGrey,
        wFraction: 0.64,
        shadow: true
    )
}

// MARK: - Full lockup (emblem + WRAITH + SPOOFER)

let canvasW = 1400
let canvasH = 1400
let W = wraithWPolygon()
let wBounds = polygonBounds(W)

let wordmark = makeTextOutline("WRAITH", fontName: "AvenirNext-Heavy", size: 170, tracking: 30)
let subtitle = makeTextOutline("SPOOFER", fontName: "AvenirNext-Medium", size: 35, tracking: 24)

let emblemWidth: CGFloat = 560
let emblemScale = emblemWidth / wBounds.width
let emblemHeight = wBounds.height * emblemScale
let gapEmblemToWord: CGFloat = 150
let gapWordToSubtitle: CGFloat = 58
let totalHeight = emblemHeight + gapEmblemToWord + wordmark.bounds.height + gapWordToSubtitle + subtitle.bounds.height
let topMargin = (CGFloat(canvasH) - totalHeight) / 2

let emblemCenterCG = CGPoint(x: CGFloat(canvasW) / 2, y: CGFloat(canvasH) - topMargin - emblemHeight / 2)
let wordCenterCG = CGPoint(
    x: CGFloat(canvasW) / 2,
    y: CGFloat(canvasH) - topMargin - emblemHeight - gapEmblemToWord - wordmark.bounds.height / 2
)
let subtitleCenterCG = CGPoint(
    x: CGFloat(canvasW) / 2,
    y: CGFloat(canvasH) - topMargin - emblemHeight - gapEmblemToWord - wordmark.bounds.height - gapWordToSubtitle - subtitle.bounds.height / 2
)

func centerTransform(for outline: TextOutline, at center: CGPoint) -> CGAffineTransform {
    CGAffineTransform(translationX: center.x - outline.bounds.midX, y: center.y - outline.bounds.midY)
}

let wordTransform = centerTransform(for: wordmark, at: wordCenterCG)
let subtitleTransform = centerTransform(for: subtitle, at: subtitleCenterCG)

print(String(format: "Wordmark width: %.1f, subtitle width: %.1f, emblem: %.1fx%.1f, block height: %.1f", wordmark.bounds.width, subtitle.bounds.width, emblemWidth, emblemHeight, totalHeight))

try savePNG(width: canvasW, height: canvasH, to: outDir + "/wraith-logo.png") { ctx in
    ctx.setFillColor(tileBlack)
    ctx.fill(CGRect(x: 0, y: 0, width: canvasW, height: canvasH))

    ctx.setFillColor(pureWhite)
    drawPolygon(W, in: ctx, center: emblemCenterCG, maxWidth: emblemWidth, maxHeight: emblemHeight)

    ctx.saveGState()
    ctx.concatenate(wordTransform)
    ctx.setFillColor(pureWhite)
    ctx.addPath(wordmark.path)
    ctx.fillPath()
    ctx.restoreGState()

    ctx.saveGState()
    ctx.concatenate(subtitleTransform)
    ctx.setFillColor(softGrey)
    ctx.addPath(subtitle.path)
    ctx.fillPath()
    ctx.restoreGState()
}

// MARK: - SVG (all outlines, no font dependency)

func svgTransform(cgTranslation: CGAffineTransform, canvasHeight: CGFloat) -> CGAffineTransform {
    // x' = x + tx, y' = canvasHeight - (y + ty)
    CGAffineTransform(a: 1, b: 0, c: 0, d: -1, tx: cgTranslation.tx, ty: canvasHeight - cgTranslation.ty)
}

func svgPathData(_ path: CGPath, transform: CGAffineTransform) -> String {
    var parts: [String] = []
    func format(_ point: CGPoint) -> String {
        let p = point.applying(transform)
        return String(format: "%.2f %.2f", p.x, p.y)
    }
    path.applyWithBlock { elementPointer in
        let element = elementPointer.pointee
        switch element.type {
        case .moveToPoint:
            parts.append("M " + format(element.points[0]))
        case .addLineToPoint:
            parts.append("L " + format(element.points[0]))
        case .addQuadCurveToPoint:
            parts.append("Q " + format(element.points[0]) + " " + format(element.points[1]))
        case .addCurveToPoint:
            parts.append("C " + format(element.points[0]) + " " + format(element.points[1]) + " " + format(element.points[2]))
        case .closeSubpath:
            parts.append("Z")
        @unknown default:
            break
        }
    }
    return parts.joined(separator: " ")
}

func svgPolygon(_ polygon: [CGPoint], center: CGPoint, maxWidth: CGFloat, maxHeight: CGFloat, canvasHeight: CGFloat) -> String {
    let bounds = polygonBounds(polygon)
    let scale = min(maxWidth / bounds.width, maxHeight / bounds.height)
    var parts: [String] = []
    for (index, point) in polygon.enumerated() {
        let x = center.x + (point.x - bounds.midX) * scale
        let yCG = center.y - (point.y - bounds.midY) * scale
        let ySVG = canvasHeight - yCG
        parts.append(String(format: "%@ %.2f %.2f", index == 0 ? "M" : "L", x, ySVG))
    }
    return parts.joined(separator: " ") + " Z"
}

let wPathSVG = svgPolygon(W, center: emblemCenterCG, maxWidth: emblemWidth, maxHeight: emblemHeight, canvasHeight: CGFloat(canvasH))
let wordPathSVG = svgPathData(wordmark.path, transform: svgTransform(cgTranslation: wordTransform, canvasHeight: CGFloat(canvasH)))
let subtitlePathSVG = svgPathData(subtitle.path, transform: svgTransform(cgTranslation: subtitleTransform, canvasHeight: CGFloat(canvasH)))

let svg = """
<?xml version="1.0" encoding="UTF-8"?>
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 \(canvasW) \(canvasH)" width="\(canvasW)" height="\(canvasH)" role="img" aria-label="WRAITH SPOOFER">
  <title>WRAITH SPOOFER</title>
  <rect width="\(canvasW)" height="\(canvasH)" fill="#000000"/>
  <path fill="#FFFFFF" d="\(wPathSVG)"/>
  <path fill="#FFFFFF" d="\(wordPathSVG)"/>
  <path fill="#9EA3AB" d="\(subtitlePathSVG)"/>
</svg>
"""
try svg.write(toFile: outDir + "/wraith-logo.svg", atomically: true, encoding: .utf8)
print("Wrote \(outDir)/wraith-logo.svg")
