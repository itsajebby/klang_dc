// KLANG!'s drawing (phase BUI): every shape of the window drawn here in code, in Dreamcast's red-orange: the web mesh, the
// faint swirls, the lit orb with the two crossed katanas, the sockets on their dial, the bars, the panels, the buttons.
// No image, texture or logo from anywhere. Lettering: Orbitron and Exo 2 (SIL Open Font License 1.1, in Resources/fonts
// with their OFL.txt), the system's monospaced face for the log. Compiled with BuildDisc.swift (builder/package_macos.sh).
import AppKit

// ---------- the palette: red-orange (#E8481C) and its shades; no green

func rgb(_ r: CGFloat, _ g: CGFloat, _ b: CGFloat, _ a: CGFloat = 1) -> NSColor { NSColor(srgbRed: r, green: g, blue: b, alpha: a) }
let base = rgb(0.91, 0.28, 0.11)            // #E8481C
let hot = rgb(1.0, 0.50, 0.26)              // the glow
let bright = rgb(1.0, 0.78, 0.60)           // highlights
let deep = rgb(0.38, 0.07, 0.02)
let deeper = rgb(0.17, 0.03, 0.01)
let ink = rgb(0.055, 0.012, 0.004)
let cream = rgb(1.0, 0.91, 0.82)
let dim = rgb(1.0, 0.62, 0.46, 0.80)
let gold = rgb(1.0, 0.86, 0.42)             // a good answer
let amber = rgb(1.0, 0.80, 0.25)            // a problem
let dark = rgb(0.30, 0.06, 0.015)           // lettering on a lit bar
let W: CGFloat = 800, H: CGFloat = 600

func glow(_ color: NSColor, _ radius: CGFloat, _ draw: () -> Void) {
    NSGraphicsContext.saveGraphicsState()
    let shadow = NSShadow()
    shadow.shadowColor = color
    shadow.shadowBlurRadius = radius
    shadow.shadowOffset = .zero
    shadow.set()
    draw()
    NSGraphicsContext.restoreGraphicsState()
}

func clipped(_ path: NSBezierPath, _ draw: () -> Void) {
    NSGraphicsContext.saveGraphicsState()
    path.addClip()
    draw()
    NSGraphicsContext.restoreGraphicsState()
}

// ---------- lettering

/// the fonts beside the program: Resources/fonts in the app, or fonts/ beside (or one folder up from) the executable
let fontsRegistered: Bool = {
    let exe = URL(fileURLWithPath: CommandLine.arguments[0]).resolvingSymlinksInPath().deletingLastPathComponent()
    let places = [Bundle.main.resourceURL?.appendingPathComponent("fonts"), exe.appendingPathComponent("fonts"),
                  exe.deletingLastPathComponent().appendingPathComponent("fonts")].compactMap { $0 }
    var any = false
    for place in places {
        guard let walk = FileManager.default.enumerator(at: place, includingPropertiesForKeys: nil) else { continue }
        for case let url as URL in walk where ["ttf", "otf"].contains(url.pathExtension.lowercased()) {
            any = CTFontManagerRegisterFontsForURL(url as CFURL, .process, nil) || any
        }
        if any { break }
    }
    return any
}()

/// a family at a weight (by its wght axis), or nil when it is not there
func face(_ family: String, _ size: CGFloat, _ weight: CGFloat) -> NSFont? {
    _ = fontsRegistered
    let descriptor = NSFontDescriptor(fontAttributes: [.family: family, .variation: [NSNumber(value: 0x77676874): weight]])
    guard let font = NSFont(descriptor: descriptor, size: size), font.familyName == family else { return nil }
    return font
}
/// the labels, title and buttons (Orbitron), the small values (Exo 2), the log (the system's monospaced face)
func label(_ size: CGFloat, _ weight: CGFloat = 600) -> NSFont {
    face("Orbitron", size, weight) ?? NSFont.systemFont(ofSize: size, weight: .semibold)
}
func small(_ size: CGFloat, _ weight: CGFloat = 500) -> NSFont { face("Exo 2", size, weight) ?? NSFont.systemFont(ofSize: size) }
func mono(_ size: CGFloat) -> NSFont { NSFont.monospacedSystemFont(ofSize: size, weight: .regular) }

func measure(_ s: String, _ font: NSFont, kern: CGFloat = 0) -> CGFloat {
    NSAttributedString(string: s, attributes: [.font: font, .kern: kern]).size().width
}

/// draws S with its top-left (or top-centre, top-right) at P; returns its width
@discardableResult
func text(_ s: String, _ p: NSPoint, _ font: NSFont, color: NSColor = cream, kern: CGFloat = 0.5,
          align: NSTextAlignment = .left, shine: CGFloat = 0) -> CGFloat {
    let string = NSAttributedString(string: s, attributes: [.font: font, .foregroundColor: color, .kern: kern])
    let width = string.size().width
    let x = align == .right ? p.x - width : align == .center ? p.x - width / 2 : p.x
    if shine > 0 { glow(hot.withAlphaComponent(0.9), shine) { string.draw(at: NSPoint(x: x, y: p.y)) } }
    else { string.draw(at: NSPoint(x: x, y: p.y)) }
    return width
}

/// the y that puts a line's capitals centred on MID
func capTop(_ font: NSFont, _ mid: CGFloat) -> CGFloat { mid - font.ascender + font.capHeight / 2 }

/// S cut to WIDTH with an ellipsis in the middle (paths) or at the end
func fit(_ s: String, _ font: NSFont, _ width: CGFloat, middle: Bool = false) -> String {
    if measure(s, font) <= width { return s }
    var chars = Array(s)
    while chars.count > 2 {
        if middle { chars.remove(at: chars.count / 2) } else { chars.removeLast() }
        let t = middle ? String(chars[..<(chars.count / 2)]) + "…" + String(chars[(chars.count / 2)...]) : String(chars) + "…"
        if measure(t, font) <= width { return t }
    }
    return "…"
}

/// S broken into lines of at most WIDTH, at most MAX lines (the last cut with an ellipsis)
func wrap(_ s: String, _ font: NSFont, _ width: CGFloat, max: Int) -> [String] {
    var lines: [String] = []
    var line = ""
    for word in s.split(whereSeparator: { $0 == " " || $0 == "\n" }) {
        let candidate = line.isEmpty ? String(word) : line + " " + word
        if measure(candidate, font) <= width || line.isEmpty { line = candidate } else { lines.append(line); line = String(word) }
    }
    if !line.isEmpty { lines.append(line) }
    if lines.count > max {
        lines = Array(lines[..<max])
        lines[max - 1] = fit(lines[max - 1] + " …", font, width)
    }
    return lines.map { fit($0, font, width) }
}

// ---------- the background: a smooth web bent round the view, with faint glass swirls

/// where the web is bent about: the menu's orb, the same on every screen, so the web never moves between screens
let meshCentre = NSPoint(x: 228, y: 262)

/// the web, masked to nothing in the screen's sphere at HOLE (radius HOLER): from clear at half its radius to whole at 1.7 times
/// it, and a little fainter toward the window's edges
func mesh(alpha: CGFloat, hole: NSPoint, holeR: CGFloat) {
    let c = meshCentre
    let cell: CGFloat = 34, reach: CGFloat = 900, S: CGFloat = 400
    func displace(_ x: CGFloat, _ y: CGFloat) -> NSPoint {
        NSPoint(x: x + 9 * sin(y * 0.0093 + x * 0.0041 + 1.3) + 4 * sin(y * 0.0187 - x * 0.0123 + 4.1),
                y: y + 9 * sin(x * 0.0087 - y * 0.0037 + 2.7) + 4 * sin(x * 0.0171 + y * 0.0119 + 0.6))
    }
    func warp(_ p: NSPoint) -> NSPoint {
        let r = hypot(p.x, p.y) / S
        let k = 1 / sqrt(1 + 0.26 * r * r)
        let t = 0.42 * exp(-(r / 1.15) * (r / 1.15))
        let x = p.x * k, y = p.y * k
        return NSPoint(x: c.x + x * cos(t) - y * sin(t), y: c.y + x * sin(t) + y * cos(t))
    }
    let path = NSBezierPath()
    let n = Int(reach / cell)
    for i in -n...n {
        for family in 0..<2 {
            var first = true
            var v = -reach
            while v <= reach {
                let u = CGFloat(i) * cell
                let p = warp(family == 0 ? displace(u, v) : displace(v, u))
                if first { path.move(to: p); first = false } else { path.line(to: p) }
                v += 5
            }
        }
    }
    path.lineWidth = 0.75
    path.lineJoinStyle = .round
    let g = NSGraphicsContext.current!.cgContext
    g.beginTransparencyLayer(auxiliaryInfo: nil)
    hot.withAlphaComponent(alpha).setStroke()
    path.stroke()
    g.setBlendMode(.destinationIn)
    NSGradient(colors: [NSColor(white: 1, alpha: 0), NSColor(white: 1, alpha: 0.35), NSColor(white: 1, alpha: 1)],
               atLocations: [0, 0.45, 1], colorSpace: .sRGB)!
        .draw(fromCenter: hole, radius: holeR * 0.5, toCenter: hole, radius: holeR * 1.7,
              options: [.drawsBeforeStartingLocation, .drawsAfterEndingLocation])
    NSGradient(colors: [NSColor(white: 1, alpha: 1), NSColor(white: 1, alpha: 0.6)])!
        .draw(fromCenter: NSPoint(x: W / 2, y: H / 2), radius: 260, toCenter: NSPoint(x: W / 2, y: H / 2), radius: 540,
              options: [.drawsBeforeStartingLocation, .drawsAfterEndingLocation])
    g.endTransparencyLayer()
}

/// a tapered glass ribbon spiralling round C: from angle T0 to T1 (degrees), radius R0 to R1, widest (WMAX) in the middle
func ribbon(_ c: NSPoint, _ t0: CGFloat, _ t1: CGFloat, _ r0: CGFloat, _ r1: CGFloat, _ wmax: CGFloat) -> NSBezierPath {
    var outer: [NSPoint] = [], inner: [NSPoint] = []
    let n = 90
    for i in 0...n {
        let u = CGFloat(i) / CGFloat(n)
        let a = (t0 + (t1 - t0) * u) * .pi / 180
        let rr = r0 + (r1 - r0) * u
        let w = wmax * pow(sin(.pi * u), 0.9) / 2
        outer.append(NSPoint(x: c.x + (rr + w) * cos(a), y: c.y + (rr + w) * sin(a)))
        inner.append(NSPoint(x: c.x + (rr - w) * cos(a), y: c.y + (rr - w) * sin(a)))
    }
    let p = NSBezierPath()
    p.move(to: outer[0])
    for q in outer.dropFirst() { p.line(to: q) }
    for q in inner.reversed() { p.line(to: q) }
    p.close()
    p.lineJoinStyle = .round
    return p
}

func swirls(_ c: NSPoint, scale k: CGFloat = 1) {
    let g = NSGraphicsContext.current!.cgContext
    g.setAlpha(0.5)
    g.beginTransparencyLayer(auxiliaryInfo: nil)
    let shapes = [ribbon(c, 135, 300, 150 * k, 236 * k, 52 * k),      // up the left and over the top
                  ribbon(c, 15, 165, 250 * k, 152 * k, 44 * k),       // under, from the right round to the left
                  ribbon(c, 165, 250, 262 * k, 300 * k, 20 * k),      // a thin far one on the left
                  ribbon(c, 300, 345, 236 * k, 280 * k, 16 * k)]      // its tail past the top right
    for (n, shape) in shapes.enumerated() {
        NSGradient(colors: [hot.withAlphaComponent(0.05), hot.withAlphaComponent(0.22), base.withAlphaComponent(0.04)])!
            .draw(in: shape, angle: n % 2 == 0 ? 120 : -60)
        shape.lineWidth = 0.9
        bright.withAlphaComponent(0.22).setStroke(); shape.stroke()
    }
    g.endTransparencyLayer()
    g.setAlpha(1)
}

/// the screen's back: ink, a deep haze round C, the web (clear in the sphere at C, radius R), the swirls round C (none at 0)
func background(_ c: NSPoint, r: CGFloat, swirlScale: CGFloat = 1) {
    ink.setFill()
    NSRect(x: 0, y: 0, width: W, height: H).fill()
    NSGradient(colors: [deep.withAlphaComponent(0.95), deeper.withAlphaComponent(0.8), ink.withAlphaComponent(0)],
               atLocations: [0, 0.45, 1], colorSpace: .sRGB)!
        .draw(fromCenter: c, radius: 0, toCenter: c, radius: 560, options: [.drawsAfterEndingLocation])
    mesh(alpha: 0.16, hole: c, holeR: r)
    if swirlScale > 0 { swirls(c, scale: swirlScale) }
}

func title() {
    let w = text("KLANG!", NSPoint(x: 30, y: 22), label(26, 700), color: cream, kern: 3, shine: 10)
    let bar = NSBezierPath()
    bar.move(to: NSPoint(x: 31, y: 58)); bar.line(to: NSPoint(x: 31 + w - 12, y: 58)); bar.line(to: NSPoint(x: 31 + w - 4, y: 52))
    bar.lineWidth = 1.4
    glow(hot, 5) { hot.setStroke(); bar.stroke() }
}

// ---------- the mark: two katanas crossed in an X, pressed into the orb

func katana(_ transform: AffineTransform, length L: CGFloat, width lw: CGFloat) {
    let handle = L * 0.24, guardAt = handle, bladeStart = guardAt + L * 0.025
    let curve = L * 0.035
    let blade = NSBezierPath()
    blade.move(to: NSPoint(x: bladeStart, y: -L * 0.018))
    blade.curve(to: NSPoint(x: L, y: curve * 1.6), controlPoint1: NSPoint(x: L * 0.55, y: -L * 0.02),
                controlPoint2: NSPoint(x: L * 0.85, y: curve * 0.4))
    blade.curve(to: NSPoint(x: bladeStart, y: L * 0.018), controlPoint1: NSPoint(x: L * 0.9, y: curve * 1.6 + L * 0.006),
                controlPoint2: NSPoint(x: L * 0.55, y: L * 0.035))
    blade.close()
    let edge = NSBezierPath()
    edge.move(to: NSPoint(x: bladeStart + L * 0.02, y: L * 0.004))
    edge.curve(to: NSPoint(x: L * 0.95, y: curve * 1.5), controlPoint1: NSPoint(x: L * 0.55, y: L * 0.004),
               controlPoint2: NSPoint(x: L * 0.82, y: curve * 0.9))
    let tsuba = NSBezierPath(ovalIn: NSRect(x: guardAt - L * 0.012, y: -L * 0.048, width: L * 0.024, height: L * 0.096))
    let grip = NSBezierPath(roundedRect: NSRect(x: L * 0.015, y: -L * 0.022, width: handle - L * 0.02, height: L * 0.044),
                            xRadius: L * 0.012, yRadius: L * 0.012)
    let wrapping = NSBezierPath()
    var x = L * 0.03
    while x < handle - L * 0.03 {
        wrapping.move(to: NSPoint(x: x, y: -L * 0.022)); wrapping.line(to: NSPoint(x: x + L * 0.022, y: L * 0.022))
        wrapping.move(to: NSPoint(x: x + L * 0.022, y: -L * 0.022)); wrapping.line(to: NSPoint(x: x, y: L * 0.022))
        x += L * 0.032
    }
    for path in [blade, edge, tsuba, grip, wrapping] { path.transform(using: transform) }
    // (a light lip below right, the cut faces dark)
    for (offset, color) in [(1.4, bright.withAlphaComponent(0.85)), (0.0, rgb(0.55, 0.14, 0.03, 0.80))] {
        NSGraphicsContext.saveGraphicsState()
        let t = NSAffineTransform(); t.translateX(by: CGFloat(offset), yBy: CGFloat(offset)); t.concat()
        color.setFill(); color.setStroke()
        for path in [blade, tsuba, grip] { path.fill(); path.lineWidth = lw * 0.6; path.stroke() }
        NSGraphicsContext.restoreGraphicsState()
    }
    rgb(0.95, 0.55, 0.25, 0.9).setStroke()
    edge.lineWidth = lw * 0.5; edge.stroke()
    rgb(0.35, 0.07, 0.02, 0.8).setStroke()
    wrapping.lineWidth = lw * 0.45; wrapping.stroke()
}

func katanas(at c: NSPoint, size: CGFloat) {
    for angle in [42.0, 138.0] {
        var t = AffineTransform(translationByX: c.x, byY: c.y)
        t.rotate(byDegrees: CGFloat(angle))
        t.translate(x: -size * 0.5, y: 0)
        katana(t, length: size, width: max(1.4, size / 100))
    }
}

// ---------- the orb: light inside, glass lobes hugging it, the katanas pressed in

func litOrb(at c: NSPoint, r: CGFloat) {
    NSGradient(colors: [ink.withAlphaComponent(0.0), ink.withAlphaComponent(0.65), ink.withAlphaComponent(0)],
               atLocations: [0.55, 0.72, 1], colorSpace: .sRGB)!
        .draw(fromCenter: c, radius: 0, toCenter: c, radius: r * 1.75, options: [])
    let disc = NSBezierPath(ovalIn: NSRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r))
    glow(hot.withAlphaComponent(0.9), r / 3) {
        NSGradient(colors: [rgb(1.0, 0.95, 0.74), rgb(1.0, 0.80, 0.44), rgb(1.0, 0.55, 0.20), rgb(0.80, 0.22, 0.06), rgb(0.33, 0.06, 0.015)],
                   atLocations: [0, 0.3, 0.62, 0.86, 1], colorSpace: .sRGB)!
            .draw(in: disc, relativeCenterPosition: NSPoint(x: 0.12, y: -0.12))
    }
    clipped(disc) {
        NSGradient(colors: [rgb(0.40, 0.08, 0.02, 0.45), rgb(0.40, 0.08, 0.02, 0)])!
            .draw(in: NSRect(x: c.x - r, y: c.y - r, width: 2 * r, height: r * 0.8), angle: 90)
        let shine = ribbon(c, 195, 268, r * 0.84, r * 0.86, r * 0.12)
        glow(cream, 6) { NSColor(white: 1, alpha: 0.42).setFill(); shine.fill() }
        let spark = NSBezierPath(ovalIn: NSRect(x: c.x - r * 0.50, y: c.y - r * 0.74, width: r * 0.07, height: r * 0.05))
        glow(cream, 4) { NSColor(white: 1, alpha: 0.8).setFill(); spark.fill() }
    }
    katanas(at: c, size: r * 1.45)
    for (t0, t1, r0, r1, w) in [(-85.0, 35.0, 1.02, 1.14, 0.36), (50.0, 150.0, 1.12, 1.02, 0.32), (160.0, 250.0, 1.03, 1.10, 0.26)] {
        glassLobe(c, orb: disc, t0: CGFloat(t0), t1: CGFloat(t1), r0: r * CGFloat(r0), r1: r * CGFloat(r1), w: r * CGFloat(w))
    }
    disc.lineWidth = 1.5
    glow(hot, 8) { bright.withAlphaComponent(0.7).setStroke(); disc.stroke() }
}

/// one of the three glass slivers round the orb (the user, 2026-12-21: their translucency and edges). The glass is a soft band, clear at its
/// edges and most of the glass's warm light in the middle (nested ribbons, each a little narrower and a little more opaque, so no flat grey
/// sheet); its edge is a thin bright line that fades out toward the two tips and is fainter where it crosses the orb's face, so no hard
/// line cuts the orb. gui_tk.py's Art.lobe draws the same.
func glassLobe(_ c: NSPoint, orb disc: NSBezierPath, t0: CGFloat, t1: CGFloat, r0: CGFloat, r1: CGFloat, w: CGFloat) {
    let layers = 10
    for k in 0..<layers {
        let f = 1 - CGFloat(k) / CGFloat(layers) * 0.92
        NSColor(srgbRed: 1, green: 0.68, blue: 0.40, alpha: k == 0 ? 0.06 : 0.036).setFill()
        ribbon(c, t0, t1, r0, r1, w * f).fill()
    }
    let lobe = ribbon(c, t0, t1, r0, r1, w)
    lobe.lineWidth = 1.1
    let a = t0 * .pi / 180, b = t1 * .pi / 180
    let tipA = NSPoint(x: c.x + r0 * cos(a), y: c.y + r0 * sin(a)), tipB = NSPoint(x: c.x + r1 * cos(b), y: c.y + r1 * sin(b))
    let fade = NSGradient(colors: [NSColor(white: 1, alpha: 0), NSColor(white: 1, alpha: 1), NSColor(white: 1, alpha: 1), NSColor(white: 1, alpha: 0)],
                          atLocations: [0, 0.22, 0.78, 1], colorSpace: .sRGB)!
    func edge(_ alpha: CGFloat) {
        guard let g = NSGraphicsContext.current?.cgContext else { return }
        g.beginTransparencyLayer(auxiliaryInfo: nil)
        glow(hot, 6) { bright.withAlphaComponent(alpha).setStroke(); lobe.stroke() }
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current?.compositingOperation = .destinationIn
        fade.draw(from: tipA, to: tipB, options: [])
        NSGraphicsContext.restoreGraphicsState()
        g.endTransparencyLayer()
    }
    NSGraphicsContext.saveGraphicsState()
    let outside = NSBezierPath(rect: NSRect(x: -2000, y: -2000, width: 4000, height: 4000))
    outside.append(disc)
    outside.windingRule = .evenOdd
    outside.addClip()
    edge(0.8)
    NSGraphicsContext.restoreGraphicsState()
    clipped(disc) { edge(0.3) }
}

/// a ring round the orb with FRACTION of it lit (the build's progress)
func progressRing(at c: NSPoint, radius: CGFloat, fraction: Double) {
    let track = NSBezierPath(ovalIn: NSRect(x: c.x - radius, y: c.y - radius, width: 2 * radius, height: 2 * radius))
    track.lineWidth = 7
    deeper.withAlphaComponent(0.9).setStroke(); track.stroke()
    track.lineWidth = 1
    hot.withAlphaComponent(0.5).setStroke(); track.stroke()
    guard fraction > 0 else { return }
    let arc = NSBezierPath()
    arc.appendArc(withCenter: c, radius: radius, startAngle: -90, endAngle: -90 + 360 * CGFloat(min(1, fraction)), clockwise: false)
    arc.lineWidth = 5
    arc.lineCapStyle = .round
    glow(hot, 12) { bright.setStroke(); arc.stroke() }
}

// ---------- the main menu's parts: the dial's band, a socket seen end-on, a bar

func dialBand(_ c: NSPoint, R: CGFloat, from a0: CGFloat = -62, to a1: CGFloat = 62, ticks phase: CGFloat? = nil) {
    let band = NSBezierPath()
    band.appendArc(withCenter: c, radius: R + 30, startAngle: a0, endAngle: a1, clockwise: false)
    band.appendArc(withCenter: c, radius: R - 30, startAngle: a1, endAngle: a0, clockwise: true)
    band.close()
    rgb(0.10, 0.02, 0.006, 0.55).setFill(); band.fill()
    if let phase = phase {
        // notches on the band's outer edge, turning with it
        let notches = NSBezierPath()
        var t = a0 + (phase - a0).truncatingRemainder(dividingBy: 6) + (phase < a0 ? 6 : 0)
        while t < a1 {
            let r = t * .pi / 180
            notches.move(to: NSPoint(x: c.x + (R + 22) * cos(r), y: c.y + (R + 22) * sin(r)))
            notches.line(to: NSPoint(x: c.x + (R + 29) * cos(r), y: c.y + (R + 29) * sin(r)))
            t += 6
        }
        notches.lineWidth = 1
        hot.withAlphaComponent(0.22).setStroke(); notches.stroke()
    }
    for rr in [R + 30, R - 30] {
        let edge = NSBezierPath()
        edge.appendArc(withCenter: c, radius: rr, startAngle: a0, endAngle: a1, clockwise: false)
        edge.lineWidth = 1
        glow(hot, 4) { hot.withAlphaComponent(0.35).setStroke(); edge.stroke() }
    }
}

/// a glass tube's bright lip, its bore dark, a smaller ring inside set toward the orb
func tubeSocket(_ p: NSPoint, r: CGFloat, towards c: NSPoint, lit: Bool) {
    let lip = NSBezierPath(ovalIn: NSRect(x: p.x - r, y: p.y - r, width: 2 * r, height: 2 * r))
    glow(base, lit ? 18 : 10) {
        NSGradient(colors: lit ? [rgb(1, 0.9, 0.6), bright, hot] : [bright, hot, base], atLocations: [0, 0.5, 1], colorSpace: .sRGB)!
            .draw(in: lip, relativeCenterPosition: NSPoint(x: -0.4, y: 0.5))
    }
    let a = atan2(c.y - p.y, c.x - p.x)
    let br = r * 0.76
    let bc = NSPoint(x: p.x + r * 0.07 * cos(a), y: p.y + r * 0.07 * sin(a))
    let bore = NSBezierPath(ovalIn: NSRect(x: bc.x - br, y: bc.y - br, width: 2 * br, height: 2 * br))
    NSGradient(colors: lit ? [rgb(0.75, 0.30, 0.10), rgb(0.40, 0.09, 0.02), rgb(0.62, 0.20, 0.06)] : [ink, deeper, rgb(0.40, 0.09, 0.02)],
               atLocations: [0, 0.6, 1], colorSpace: .sRGB)!
        .draw(in: bore, relativeCenterPosition: NSPoint(x: 0.2, y: -0.2))
    let ir = r * 0.34
    let ic = NSPoint(x: p.x + r * 0.22 * cos(a), y: p.y + r * 0.22 * sin(a))
    let inner = NSBezierPath(ovalIn: NSRect(x: ic.x - ir, y: ic.y - ir, width: 2 * ir, height: 2 * ir))
    inner.lineWidth = 1.6
    glow(hot, 4) { (lit ? cream : hot).withAlphaComponent(0.8).setStroke(); inner.stroke() }
    lip.lineWidth = 1
    cream.withAlphaComponent(0.7).setStroke(); lip.stroke()
    NSGradient(colors: [NSColor(white: 1, alpha: 0.45), NSColor(white: 1, alpha: 0)])!
        .draw(in: NSBezierPath(ovalIn: NSRect(x: p.x - r * 0.65, y: p.y - r * 0.95, width: r * 1.1, height: r * 0.5)), angle: 90)
}

/// an option's bar (flat, rounded a little, a thin bright edge; lit when chosen, dark lettering) and its trace line;
/// returns the bar's rectangle
@discardableResult
func flatBar(_ name: String, _ value: String?, socket p: NSPoint, left x0: CGFloat, right x1: CGFloat, lit: Bool,
             enabled: Bool, valueColor: NSColor?, thumb: NSImage? = nil) -> NSRect {
    let h: CGFloat = 32
    let r = NSRect(x: x0, y: p.y - h / 2 + 6, width: x1 - x0, height: h)
    let trace = NSBezierPath()
    trace.move(to: NSPoint(x: p.x + 18, y: p.y - 22))
    trace.line(to: NSPoint(x: x0 - 10, y: r.minY - 9))
    trace.line(to: NSPoint(x: x0 + 92, y: r.minY - 9))
    trace.line(to: NSPoint(x: x0 + 100, y: r.minY - 3))
    trace.move(to: NSPoint(x: x0 - 10, y: r.minY - 9)); trace.line(to: NSPoint(x: x0 - 10, y: r.maxY - 8))
    trace.lineWidth = 1
    glow(hot, 3) { hot.withAlphaComponent(enabled ? 0.55 : 0.3).setStroke(); trace.stroke() }
    let bar = NSBezierPath(roundedRect: r, xRadius: 5, yRadius: 5)
    glow(base, lit ? 18 : 4) {
        NSGradient(colors: lit ? [rgb(1, 0.80, 0.50), rgb(1, 0.60, 0.28), rgb(0.93, 0.40, 0.14)]
                               : enabled ? [rgb(0.42, 0.10, 0.03, 0.92), rgb(0.27, 0.06, 0.02, 0.92), rgb(0.33, 0.08, 0.025, 0.92)]
                                         : [rgb(0.22, 0.05, 0.02, 0.85), rgb(0.14, 0.03, 0.01, 0.85), rgb(0.17, 0.035, 0.012, 0.85)],
                   atLocations: [0, 0.55, 1], colorSpace: .sRGB)!.draw(in: bar, angle: -90)
    }
    bar.lineWidth = 1.3
    (lit ? cream : hot.withAlphaComponent(enabled ? 0.75 : 0.35)).setStroke(); bar.stroke()
    let lettering = lit ? dark : enabled ? cream : dim.withAlphaComponent(0.5)
    let lf = label(17)
    let nameWidth = text(name, NSPoint(x: x0 + 14, y: capTop(lf, r.midY)), lf, color: lettering, kern: 1.6, shine: lit || !enabled ? 0 : 4)
    var right = x1 - 14
    if let thumb = thumb {     // (a picture at the bar's right end: the disc art's cover, small)
        let t = NSRect(x: x1 - 6 - 26, y: r.midY - 13, width: 26, height: 26)
        thumb.draw(in: t, from: .zero, operation: .sourceOver, fraction: 1, respectFlipped: true, hints: [.interpolation: NSNumber(value: NSImageInterpolation.high.rawValue)])
        let edge = NSBezierPath(rect: t.insetBy(dx: -0.5, dy: -0.5))
        edge.lineWidth = 1
        (lit ? dark : cream.withAlphaComponent(0.8)).setStroke(); edge.stroke()
        right = t.minX - 8
    }
    if let v = value {
        let vf = small(13)
        let shown = fit(v, vf, right - x0 - nameWidth - 30, middle: v.contains("/"))
        text(shown, NSPoint(x: right, y: capTop(vf, r.midY)), vf, color: lit ? dark : (valueColor ?? dim), kern: 0.6, align: .right)
    }
    return r
}

/// a face button with its letter and its word beside it; returns the whole helper's rectangle
@discardableResult
func faceButton(_ letter: String, _ word: String, at c: NSPoint, r: CGFloat = 16, enabled: Bool = true) -> NSRect {
    let o = NSBezierPath(ovalIn: NSRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r))
    glow(base, enabled ? 14 : 4) {
        NSGradient(colors: enabled ? [rgb(1, 0.62, 0.32), base, rgb(0.55, 0.12, 0.03)] : [rgb(0.45, 0.14, 0.05), deep, deeper],
                   atLocations: [0, 0.6, 1], colorSpace: .sRGB)!
            .draw(in: o, relativeCenterPosition: NSPoint(x: -0.2, y: 0.3))
    }
    o.lineWidth = 1.6
    glow(hot, 5) { (enabled ? bright : hot.withAlphaComponent(0.4)).setStroke(); o.stroke() }
    let lf = label(17, 700)
    text(letter, NSPoint(x: c.x, y: capTop(lf, c.y)), lf, color: enabled ? cream : dim.withAlphaComponent(0.6), kern: 0, align: .center)
    let wf = label(15, 500)
    let w = text(word, NSPoint(x: c.x + r + 11, y: capTop(wf, c.y)), wf, color: enabled ? cream : dim.withAlphaComponent(0.6),
                 kern: 1.2, shine: enabled ? 3 : 0)
    return NSRect(x: c.x - r - 4, y: c.y - r - 4, width: 2 * r + 15 + w + 8, height: 2 * r + 8)
}

/// the helpers at the bottom right, A then B, right-aligned so a wide word still fits; returns their rectangles
func helpers(a: String, b: String, bEnabled: Bool) -> (NSRect, NSRect) {
    let wf = label(15, 500)
    let bx = min(566 + 16 + 11 + measure(a, wf, kern: 1.2) + 34, W - 28 - measure(b, wf, kern: 1.2) - 11 - 13)
    let ax = min(566, bx - 34 - measure(a, wf, kern: 1.2) - 11 - 16)
    let arc = NSBezierPath()
    arc.move(to: NSPoint(x: ax + 14, y: 500))
    arc.curve(to: NSPoint(x: W + 10, y: 470), controlPoint1: NSPoint(x: ax + 84, y: 470), controlPoint2: NSPoint(x: 740, y: 455))
    arc.lineWidth = 1
    hot.withAlphaComponent(0.25).setStroke(); arc.stroke()
    return (faceButton("A", a, at: NSPoint(x: ax, y: 514)), faceButton("B", b, at: NSPoint(x: bx, y: 514), r: 13, enabled: bEnabled))
}

// ---------- panels: angled corners, a bevel, an inner glow, rivets

func chamfer(_ r: NSRect, _ a: CGFloat, _ b: CGFloat) -> NSBezierPath {
    let p = NSBezierPath()
    p.move(to: NSPoint(x: r.minX + a, y: r.minY)); p.line(to: NSPoint(x: r.maxX - b, y: r.minY))
    p.line(to: NSPoint(x: r.maxX, y: r.minY + b)); p.line(to: NSPoint(x: r.maxX, y: r.maxY - a))
    p.line(to: NSPoint(x: r.maxX - a, y: r.maxY)); p.line(to: NSPoint(x: r.minX + b, y: r.maxY))
    p.line(to: NSPoint(x: r.minX, y: r.maxY - b)); p.line(to: NSPoint(x: r.minX, y: r.minY + a))
    p.close()
    return p
}

func rivet(_ p: NSPoint, _ size: CGFloat = 3.2) {
    let o = NSBezierPath(ovalIn: NSRect(x: p.x - size, y: p.y - size, width: 2 * size, height: 2 * size))
    NSGradient(colors: [bright, base, deeper])!.draw(in: o, relativeCenterPosition: NSPoint(x: -0.35, y: 0.4))
    deeper.setStroke(); o.lineWidth = 0.8; o.stroke()
}

func plate(_ r: NSRect, cut: CGFloat = 18, lit: Bool = false, rivets: Bool = true) {
    let shell = chamfer(r, cut, 7)
    glow(base.withAlphaComponent(lit ? 0.9 : 0.6), lit ? 22 : 14) { deeper.withAlphaComponent(0.92).setFill(); shell.fill() }
    NSGradient(colors: [lit ? rgb(0.88, 0.30, 0.10) : rgb(0.48, 0.12, 0.04), lit ? rgb(0.50, 0.12, 0.03) : rgb(0.22, 0.05, 0.015)])!
        .draw(in: shell, angle: 90)
    shell.lineWidth = 1.6
    glow(hot, 8) { (lit ? bright : hot).withAlphaComponent(0.95).setStroke(); shell.stroke() }
    let face = chamfer(r.insetBy(dx: 7, dy: 7), max(4, cut - 5), 4)
    NSGradient(colors: [lit ? rgb(0.24, 0.05, 0.015, 0.94) : rgb(0.10, 0.02, 0.005, 0.94),
                        lit ? rgb(0.46, 0.12, 0.04, 0.94) : rgb(0.18, 0.04, 0.01, 0.94)])!.draw(in: face, angle: 90)
    clipped(face) {
        let inner = chamfer(r.insetBy(dx: 7, dy: 7), max(4, cut - 5), 4)
        inner.lineWidth = 6
        glow(hot, 10) { hot.withAlphaComponent(lit ? 0.35 : 0.2).setStroke(); inner.stroke() }
        NSGradient(colors: [NSColor(white: 1, alpha: 0.10), NSColor(white: 1, alpha: 0)])!
            .draw(in: NSRect(x: r.minX, y: r.minY + 7, width: r.width, height: min(26, r.height * 0.3)), angle: 90)
    }
    face.lineWidth = 1
    hot.withAlphaComponent(0.55).setStroke(); face.stroke()
    let top = NSBezierPath()
    top.move(to: NSPoint(x: r.minX + cut + 2, y: r.minY + 2.5)); top.line(to: NSPoint(x: r.maxX - 9, y: r.minY + 2.5))
    top.lineWidth = 1; bright.withAlphaComponent(0.45).setStroke(); top.stroke()
    if rivets && r.height > 40 {
        rivet(NSPoint(x: r.minX + 4, y: r.midY))
        rivet(NSPoint(x: r.maxX - 4, y: r.midY))
    }
}

/// a heavy frame: a bevelled band T thick round a sunken face, slots cut in the band, rivets at its sides
func heavyFrame(_ r: NSRect, cut: CGFloat = 22, thick t: CGFloat = 16) {
    let shell = chamfer(r, cut, 9)
    glow(base.withAlphaComponent(0.8), 18) { deeper.setFill(); shell.fill() }
    NSGradient(colors: [rgb(0.92, 0.38, 0.13), rgb(0.66, 0.18, 0.05), rgb(0.42, 0.10, 0.03)], atLocations: [0, 0.5, 1],
               colorSpace: .sRGB)!.draw(in: shell, angle: -90)
    shell.lineWidth = 1.8
    glow(hot, 10) { bright.setStroke(); shell.stroke() }
    // (the band's ridge: a light line just inside the edge, a dark one just outside the face)
    let ridge = chamfer(r.insetBy(dx: 4, dy: 4), cut - 2, 7)
    ridge.lineWidth = 1.2
    rgb(1, 0.78, 0.55, 0.55).setStroke(); ridge.stroke()
    let faceRect = r.insetBy(dx: t, dy: t)
    let lip = chamfer(faceRect.insetBy(dx: -3, dy: -3), max(4, cut - t * 0.55) + 2, 6)
    lip.lineWidth = 2.5
    rgb(0.25, 0.05, 0.015).setStroke(); lip.stroke()
    let face = chamfer(faceRect, max(4, cut - t * 0.55), 5)
    NSGradient(colors: [rgb(0.07, 0.014, 0.004, 0.96), rgb(0.17, 0.04, 0.01, 0.96)])!.draw(in: face, angle: 90)
    clipped(face) {
        let inner = chamfer(faceRect, max(4, cut - t * 0.55), 5)
        inner.lineWidth = 10
        glow(hot, 12) { hot.withAlphaComponent(0.22).setStroke(); inner.stroke() }
    }
    face.lineWidth = 1.3
    glow(hot, 5) { hot.withAlphaComponent(0.85).setStroke(); face.stroke() }
    for slot in [NSRect(x: r.maxX - 74, y: r.minY + t / 2 - 2.5, width: 34, height: 5),
                 NSRect(x: r.minX + 30, y: r.maxY - t / 2 - 2.5, width: 34, height: 5)] {
        ink.setFill(); NSBezierPath(roundedRect: slot, xRadius: 2.5, yRadius: 2.5).fill()
    }
    rivet(NSPoint(x: r.minX + t / 2, y: r.midY), 3.6)
    rivet(NSPoint(x: r.maxX - t / 2, y: r.midY), 3.6)
}

// ---------- glyphs, orbs on cords, keys

enum Glyph { case back, stop, check, disc, folder, note, picture }

func glyph(_ g: Glyph, at c: NSPoint, size s: CGFloat) -> NSBezierPath {
    let p = NSBezierPath()
    switch g {
    case .back:
        p.move(to: NSPoint(x: c.x + s * 0.25, y: c.y - s * 0.5)); p.line(to: NSPoint(x: c.x - s * 0.3, y: c.y))
        p.line(to: NSPoint(x: c.x + s * 0.25, y: c.y + s * 0.5))
    case .stop:
        p.appendRect(NSRect(x: c.x - s * 0.38, y: c.y - s * 0.38, width: s * 0.76, height: s * 0.76))
    case .check:
        p.move(to: NSPoint(x: c.x - s * 0.45, y: c.y)); p.line(to: NSPoint(x: c.x - s * 0.1, y: c.y + s * 0.35))
        p.line(to: NSPoint(x: c.x + s * 0.5, y: c.y - s * 0.4))
    case .disc:
        p.appendOval(in: NSRect(x: c.x - s * 0.5, y: c.y - s * 0.5, width: s, height: s))
        p.appendOval(in: NSRect(x: c.x - s * 0.12, y: c.y - s * 0.12, width: s * 0.24, height: s * 0.24))
    case .folder:
        p.move(to: NSPoint(x: c.x - s * 0.55, y: c.y + s * 0.4)); p.line(to: NSPoint(x: c.x - s * 0.55, y: c.y - s * 0.4))
        p.line(to: NSPoint(x: c.x - s * 0.15, y: c.y - s * 0.4)); p.line(to: NSPoint(x: c.x, y: c.y - s * 0.22))
        p.line(to: NSPoint(x: c.x + s * 0.55, y: c.y - s * 0.22)); p.line(to: NSPoint(x: c.x + s * 0.55, y: c.y + s * 0.4)); p.close()
    case .note:     // (two beamed notes)
        p.appendOval(in: NSRect(x: c.x - s * 0.5, y: c.y + s * 0.18, width: s * 0.3, height: s * 0.24))
        p.appendOval(in: NSRect(x: c.x + s * 0.12, y: c.y + s * 0.06, width: s * 0.3, height: s * 0.24))
        p.move(to: NSPoint(x: c.x - s * 0.2, y: c.y + s * 0.3)); p.line(to: NSPoint(x: c.x - s * 0.2, y: c.y - s * 0.42))
        p.line(to: NSPoint(x: c.x + s * 0.42, y: c.y - s * 0.54)); p.line(to: NSPoint(x: c.x + s * 0.42, y: c.y + s * 0.18))
    case .picture:  // (a frame with a peak and a sun)
        p.appendRect(NSRect(x: c.x - s * 0.55, y: c.y - s * 0.42, width: s * 1.1, height: s * 0.84))
        p.move(to: NSPoint(x: c.x - s * 0.45, y: c.y + s * 0.3)); p.line(to: NSPoint(x: c.x - s * 0.1, y: c.y - s * 0.1))
        p.line(to: NSPoint(x: c.x + s * 0.1, y: c.y + s * 0.1)); p.line(to: NSPoint(x: c.x + s * 0.25, y: c.y - s * 0.02))
        p.line(to: NSPoint(x: c.x + s * 0.45, y: c.y + s * 0.3))
        p.appendOval(in: NSRect(x: c.x + s * 0.14, y: c.y - s * 0.3, width: s * 0.16, height: s * 0.16))
    }
    p.lineWidth = max(2, s * 0.13)
    p.lineCapStyle = .round
    p.lineJoinStyle = .round
    return p
}

func cord(_ path: NSBezierPath) {
    for (offset, alpha) in [(0.0, 0.75), (2.6, 0.35)] {
        let copy = path.copy() as! NSBezierPath
        copy.transform(using: AffineTransform(translationByX: 0, byY: CGFloat(offset)))
        copy.lineWidth = 1.1
        glow(hot, 5) { bright.withAlphaComponent(CGFloat(alpha)).setStroke(); copy.stroke() }
    }
}

/// a round button on a cord off the screen's edge, its pad button's LETTER on it and its word under it; returns its rectangle
/// (with the word)
@discardableResult
func orb(at c: NSPoint, r: CGFloat = 24, _ letter: String, _ word: String, left: Bool, enabled: Bool = true, curl: Bool = false) -> NSRect {
    let path = NSBezierPath()
    let start = NSPoint(x: c.x + (left ? -r : r), y: c.y)
    path.move(to: start)
    let plug = NSRect(x: left ? start.x - 12 : start.x + 2, y: c.y - 3, width: 10, height: 6)
    if left {
        path.curve(to: NSPoint(x: -10, y: c.y + 70), controlPoint1: NSPoint(x: start.x - 60, y: c.y), controlPoint2: NSPoint(x: 40, y: c.y + 60))
    } else if curl {
        let loop = NSPoint(x: start.x + 34, y: c.y - 26)
        path.curve(to: NSPoint(x: loop.x + 12, y: loop.y), controlPoint1: NSPoint(x: start.x + 22, y: c.y),
                   controlPoint2: NSPoint(x: loop.x + 14, y: loop.y + 14))
        path.appendArc(withCenter: loop, radius: 12, startAngle: 0, endAngle: -300, clockwise: true)
        path.curve(to: NSPoint(x: W + 10, y: c.y + 40), controlPoint1: NSPoint(x: loop.x + 30, y: loop.y + 30),
                   controlPoint2: NSPoint(x: W - 30, y: c.y + 30))
    } else {
        path.curve(to: NSPoint(x: W + 10, y: c.y + 70), controlPoint1: NSPoint(x: start.x + 60, y: c.y), controlPoint2: NSPoint(x: W - 40, y: c.y + 60))
    }
    cord(path)
    hot.setFill(); NSBezierPath(roundedRect: plug, xRadius: 2, yRadius: 2).fill()
    let o = NSBezierPath(ovalIn: NSRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r))
    glow(base, enabled ? 20 : 8) {
        NSGradient(colors: enabled ? [bright, hot, base, deep] : [rgb(0.55, 0.25, 0.15), deep, deeper, deeper],
                   atLocations: [0, 0.3, 0.75, 1], colorSpace: .sRGB)!
            .draw(in: o, relativeCenterPosition: NSPoint(x: -0.25, y: 0.35))
    }
    o.lineWidth = 1.5
    (enabled ? bright : hot.withAlphaComponent(0.5)).setStroke(); o.stroke()
    NSGradient(colors: [NSColor(white: 1, alpha: enabled ? 0.55 : 0.18), NSColor(white: 1, alpha: 0)])!
        .draw(in: NSBezierPath(ovalIn: NSRect(x: c.x - r * 0.55, y: c.y - r * 0.85, width: r * 1.1, height: r * 0.7)), angle: 90)
    let lf = label(r * 0.95, 700)
    text(letter, NSPoint(x: c.x, y: capTop(lf, c.y)), lf, color: enabled ? deeper : deeper.withAlphaComponent(0.6), kern: 0, align: .center)
    let wf = label(12.5, 500)
    text(word, NSPoint(x: c.x, y: c.y + r + 8), wf, color: enabled ? cream : dim, kern: 1.6, align: .center, shine: enabled ? 6 : 0)
    return NSRect(x: c.x - r - 10, y: c.y - r - 6, width: 2 * r + 20, height: 2 * r + 30)
}

/// a small angled key in a row
func key(_ r: NSRect, _ word: String, _ g: Glyph? = nil, on: Bool = false, enabled: Bool = true) {
    let p = chamfer(r, 6, 3)
    glow(base, on ? 14 : 4) {
        NSGradient(colors: on ? [bright, hot, base] : enabled ? [rgb(0.45, 0.11, 0.04), rgb(0.20, 0.05, 0.01)]
                                                              : [rgb(0.25, 0.06, 0.02), rgb(0.12, 0.03, 0.01)])!.draw(in: p, angle: -90)
    }
    p.lineWidth = 1.3
    (on ? cream : hot.withAlphaComponent(enabled ? 0.8 : 0.35)).setStroke(); p.stroke()
    let color = on ? deeper : enabled ? cream : dim.withAlphaComponent(0.5)
    if let g = g {
        let gl = glyph(g, at: NSPoint(x: r.minX + 18, y: r.midY), size: 13)
        color.setStroke(); gl.lineWidth = 1.8; gl.stroke()
    }
    let kf = label(11.5, 600)
    text(word, NSPoint(x: g == nil ? r.midX : r.midX + 9, y: capTop(kf, r.midY)), kf, color: color, kern: 1.4, align: .center)
}

// ---------- the disc art's screen: the glass ring with its brackets, the page dots

/// the four arms of plates out from the ring, in an X
func brackets(_ c: NSPoint, R: CGFloat) {
    for a in [202.0, 338.0, 22.0, 158.0] as [CGFloat] {
        NSGraphicsContext.saveGraphicsState()
        let t = NSAffineTransform()
        t.translateX(by: c.x, yBy: c.y); t.rotate(byDegrees: a)
        t.concat()
        let rail = NSBezierPath()
        for y in [-9.0, 9.0] as [CGFloat] { rail.move(to: NSPoint(x: R + 6, y: y)); rail.line(to: NSPoint(x: R + 150, y: y)) }
        rail.lineWidth = 1
        hot.withAlphaComponent(0.35).setStroke(); rail.stroke()
        for (d, len) in [(R + 52, 76.0), (R + 134, 80.0)] as [(CGFloat, CGFloat)] {
            let r = NSRect(x: d - len / 2, y: -26, width: len, height: 52)
            let p = chamfer(r, 6, 3)
            glow(base.withAlphaComponent(0.5), 8) { rgb(0.20, 0.04, 0.012, 0.72).setFill(); p.fill() }
            NSGradient(colors: [hot.withAlphaComponent(0.16), hot.withAlphaComponent(0.03)])!.draw(in: p, angle: 90)
            p.lineWidth = 1.3
            hot.withAlphaComponent(0.8).setStroke(); p.stroke()
            let inner = chamfer(r.insetBy(dx: 6, dy: 6), 4, 2)
            inner.lineWidth = 0.8
            hot.withAlphaComponent(0.35).setStroke(); inner.stroke()
        }
        NSGraphicsContext.restoreGraphicsState()
    }
}

/// the ring's still parts: the dark well, the glass, the bright rim, the notches at its upper left and left
func glassRing(_ c: NSPoint, r R: CGFloat) {
    NSGradient(colors: [ink.withAlphaComponent(0.85), ink.withAlphaComponent(0)], atLocations: [0.7, 1], colorSpace: .sRGB)!
        .draw(fromCenter: c, radius: 0, toCenter: c, radius: R * 1.35, options: [])
    let glass = NSBezierPath(ovalIn: NSRect(x: c.x - R + 8, y: c.y - R + 8, width: 2 * R - 16, height: 2 * R - 16))
    glow(hot, 18) {
        NSGradient(colors: [rgb(0.36, 0.08, 0.02), rgb(0.55, 0.14, 0.04), rgb(0.88, 0.34, 0.13)], atLocations: [0, 0.62, 1],
                   colorSpace: .sRGB)!.draw(in: glass, relativeCenterPosition: NSPoint(x: 0.05, y: -0.05))
    }
    let rim = NSBezierPath(ovalIn: NSRect(x: c.x - R, y: c.y - R, width: 2 * R, height: 2 * R))
    rim.lineWidth = 9
    deeper.setStroke(); rim.stroke()
    rim.lineWidth = 3.2
    glow(hot, 14) { bright.setStroke(); rim.stroke() }
    glass.lineWidth = 1.4
    glow(hot, 6) { hot.withAlphaComponent(0.9).setStroke(); glass.stroke() }
    for (a0, a1) in [(196.0, 204.0), (207.0, 215.0), (218.0, 226.0), (229.0, 237.0), (240.0, 246.0), (158.0, 166.0), (169.0, 177.0)]
        as [(CGFloat, CGFloat)] {
        let arc = NSBezierPath()
        arc.appendArc(withCenter: c, radius: R + 16, startAngle: a0, endAngle: a1)
        arc.lineWidth = 5
        glow(hot, 6) { hot.withAlphaComponent(0.75).setStroke(); arc.stroke() }
    }
}

/// the glass's shine, over what the ring holds
func glassShine(_ c: NSPoint, r R: CGFloat) {
    let glass = NSBezierPath(ovalIn: NSRect(x: c.x - R + 8, y: c.y - R + 8, width: 2 * R - 16, height: 2 * R - 16))
    clipped(glass) {
        let shine = NSBezierPath(ovalIn: NSRect(x: c.x - R * 0.62, y: c.y - R * 0.92, width: R * 0.95, height: R * 0.5))
        NSGradient(colors: [NSColor(white: 1, alpha: 0.20), NSColor(white: 1, alpha: 0.02)])!.draw(in: shine, angle: -70)
    }
}

/// a tab of COUNT dots, the LIT one bright
func pageDots(_ r: NSRect, count: Int, lit: Int) {
    let tab = chamfer(r, 6, 6)
    glow(base.withAlphaComponent(0.6), 8) { deeper.withAlphaComponent(0.95).setFill(); tab.fill() }
    tab.lineWidth = 1.2
    hot.withAlphaComponent(0.85).setStroke(); tab.stroke()
    let step: CGFloat = 14
    for k in 0..<count {
        let p = NSPoint(x: r.midX + (CGFloat(k) - CGFloat(count - 1) / 2) * step, y: r.midY)
        let s: CGFloat = k == lit ? 3.4 : 2.6
        let dot = NSBezierPath(ovalIn: NSRect(x: p.x - s, y: p.y - s, width: 2 * s, height: 2 * s))
        if k == lit { glow(hot, 6) { cream.setFill(); dot.fill() } } else { hot.withAlphaComponent(0.6).setFill(); dot.fill() }
    }
}

// ---------- the build's screen: the disc being burned, the checklist's lamps

/// a compact disc seen at a slant, drawn in lines: C its centre, R its radius across, ANGLE its turn (radians), RATE its
/// speed (radians a second: the glints widen as it spins), BURN 0-1 (orange from the rim inward, as a disc looks while it is
/// written), FAILED (dimmed, its burn front amber), LIGHT 0-1 (the finished disc's glow)
func burnDisc(_ c: NSPoint, R: CGFloat, angle: CGFloat, rate: CGFloat, burn: CGFloat, failed: Bool, light: CGFloat) {
    let k: CGFloat = 0.6, t: CGFloat = 5
    let inner = R * 0.34, outer = R * 0.975
    func oval(_ r: CGFloat, dy: CGFloat = 0) -> NSBezierPath {
        NSBezierPath(ovalIn: NSRect(x: c.x - r, y: c.y + dy - r * k, width: 2 * r, height: 2 * r * k))
    }
    func at(_ r: CGFloat, _ a: CGFloat) -> NSPoint { NSPoint(x: c.x + r * cos(a), y: c.y + r * sin(a) * k) }
    let lit = failed ? 0 : burn * 0.5 + light * 0.5
    // (the light under it)
    NSGradient(colors: [hot.withAlphaComponent(0.10 + 0.35 * lit), hot.withAlphaComponent(0)])!
        .draw(in: NSBezierPath(ovalIn: NSRect(x: c.x - R * 1.45, y: c.y - R * 1.45 * k + t, width: R * 2.9, height: R * 2.9 * k)),
              relativeCenterPosition: .zero)
    // (the edge: the lower rim, the sides, then the face over them)
    let burnt = burn > 0.001
    let edgeColor = failed ? rgb(0.30, 0.07, 0.02, 0.9) : burnt ? base.withAlphaComponent(0.55 + 0.4 * burn) : rgb(0.45, 0.20, 0.12, 0.35)
    let lower = oval(R, dy: t)
    edgeColor.setFill(); lower.fill()
    NSRect(x: c.x - R, y: c.y, width: 2 * R, height: t).fill()
    lower.lineWidth = 1.2
    glow(hot, 6) { (failed ? amber.withAlphaComponent(0.5) : bright.withAlphaComponent(0.55 + 0.3 * lit)).setStroke(); lower.stroke() }
    let face = oval(R)
    ink.withAlphaComponent(0.55).setFill(); face.fill()     // (clear plastic: the back shows through, faintly)
    NSGradient(colors: [cream.withAlphaComponent(0.14), hot.withAlphaComponent(0.06), cream.withAlphaComponent(0.11)])!.draw(in: face, angle: -20)
    // (the burn: rim inward)
    if burnt {
        let front = outer - (outer - inner) * min(1, burn)
        let ring = oval(outer)
        if burn < 0.999 { ring.append(oval(front)); ring.windingRule = .evenOdd }
        clipped(face) {
            if failed {
                NSGradient(colors: [rgb(0.42, 0.10, 0.03, 0.85), rgb(0.26, 0.06, 0.02, 0.85)])!.draw(in: ring, angle: -90)
            } else {
                glow(hot, 10 + 14 * light) {
                    NSGradient(colors: [rgb(1.0, 0.62, 0.30, 0.92), base.withAlphaComponent(0.9), rgb(0.75, 0.20, 0.05, 0.92)])!
                        .draw(in: ring, angle: -90)
                }
            }
        }
        if burn < 0.999 {
            let edge = oval(front)
            edge.lineWidth = 2
            glow(failed ? amber : hot, 8) { (failed ? amber : cream).setStroke(); edge.stroke() }
        }
    }
    // (the tracks, the turning glints and spokes: what shows it spin)
    for f in [0.46, 0.58, 0.70, 0.82, 0.92] as [CGFloat] {
        let track = oval(R * f)
        track.lineWidth = 0.7
        cream.withAlphaComponent(0.18).setStroke(); track.stroke()
    }
    let spread = min(0.9, 0.16 + abs(rate) * 0.045)
    for base0 in [angle, angle + .pi] {
        let glint = NSBezierPath()
        let n = 16
        for i in 0...n { let a = base0 - spread / 2 + spread * CGFloat(i) / CGFloat(n); i == 0 ? glint.move(to: at(inner, a)) : glint.line(to: at(inner, a)) }
        for i in (0...n).reversed() { glint.line(to: at(outer, base0 - spread / 2 + spread * CGFloat(i) / CGFloat(n))) }
        glint.close()
        clipped(face) { NSColor(white: 1, alpha: failed ? 0.05 : 0.13 * (0.16 / spread).squareRoot() + 0.05).setFill(); glint.fill() }
    }
    for i in 0..<3 {
        let a = angle + .pi / 2 + CGFloat(i) * 2 * .pi / 3
        let spoke = NSBezierPath(); spoke.move(to: at(inner * 1.05, a)); spoke.line(to: at(outer * 0.97, a))
        spoke.lineWidth = 1
        cream.withAlphaComponent(failed ? 0.15 : 0.35).setStroke(); spoke.stroke()
    }
    // (the rim and the hub)
    face.lineWidth = 2
    glow(hot, 8 + 10 * lit) { (failed ? hot.withAlphaComponent(0.6) : bright.withAlphaComponent(0.8 + 0.2 * lit)).setStroke(); face.stroke() }
    let clamp = oval(R * 0.22)
    deeper.withAlphaComponent(0.9).setFill(); clamp.fill()
    for (f, w, a) in [(inner, 1.2, 0.7), (R * 0.22, 1.4, 0.85)] as [(CGFloat, CGFloat, CGFloat)] {
        let ring = oval(f)
        ring.lineWidth = w
        glow(hot, 4) { bright.withAlphaComponent(a).setStroke(); ring.stroke() }
    }
    let hole = oval(R * 0.09)
    ink.setFill(); hole.fill()
    hole.lineWidth = 1.2
    hot.withAlphaComponent(0.8).setStroke(); hole.stroke()
    // (a stud on the clamp, turning with it)
    let s = at(R * 0.155, angle + .pi / 4)
    cream.withAlphaComponent(failed ? 0.3 : 0.75).setFill(); NSBezierPath(ovalIn: NSRect(x: s.x - 2.2, y: s.y - 1.6, width: 4.4, height: 3.2)).fill()
}

enum Lamp { case waiting, working, done, failed }

/// a step's lamp: dark (waiting), pulsing (working: PULSE 0-1), lit with a tick (done), amber with a cross (failed)
func lamp(_ p: NSPoint, _ state: Lamp, pulse: CGFloat) {
    let r: CGFloat = 9
    let o = NSBezierPath(ovalIn: NSRect(x: p.x - r, y: p.y - r, width: 2 * r, height: 2 * r))
    switch state {
    case .waiting:
        deeper.setFill(); o.fill()
        o.lineWidth = 1.2; hot.withAlphaComponent(0.45).setStroke(); o.stroke()
    case .working:
        let halo = NSBezierPath(ovalIn: NSRect(x: p.x - r - 5 * pulse, y: p.y - r - 5 * pulse, width: 2 * (r + 5 * pulse), height: 2 * (r + 5 * pulse)))
        halo.lineWidth = 1.5
        hot.withAlphaComponent(0.8 * (1 - pulse)).setStroke(); halo.stroke()
        glow(hot, 6 + 10 * (1 - pulse)) {
            NSGradient(colors: [cream, hot.blended(withFraction: pulse * 0.5, of: deep)!, base])!.draw(in: o, relativeCenterPosition: NSPoint(x: -0.3, y: 0.3))
        }
        o.lineWidth = 1.2; bright.setStroke(); o.stroke()
    case .done:
        glow(hot, 8) { NSGradient(colors: [bright, hot, base])!.draw(in: o, relativeCenterPosition: NSPoint(x: -0.3, y: 0.3)) }
        o.lineWidth = 1.2; cream.setStroke(); o.stroke()
        let tick = glyph(.check, at: p, size: 10)
        tick.lineWidth = 2.2; deeper.setStroke(); tick.stroke()
    case .failed:
        rgb(0.40, 0.09, 0.02).setFill(); o.fill()
        o.lineWidth = 1.5
        glow(amber, 6) { amber.setStroke(); o.stroke() }
        let x = NSBezierPath()
        x.move(to: NSPoint(x: p.x - 4, y: p.y - 4)); x.line(to: NSPoint(x: p.x + 4, y: p.y + 4))
        x.move(to: NSPoint(x: p.x + 4, y: p.y - 4)); x.line(to: NSPoint(x: p.x - 4, y: p.y + 4))
        x.lineWidth = 2; x.lineCapStyle = .round
        amber.setStroke(); x.stroke()
    }
}
