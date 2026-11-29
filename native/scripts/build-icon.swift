import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers

enum IconError: Error {
    case invalidSource
    case encodingFailed(Int)
    case iconutilFailed(Int32)
}

guard CommandLine.arguments.count == 2 else {
    FileHandle.standardError.write(Data("사용법: swift native/scripts/build-icon.swift <레포 경로>\n".utf8))
    exit(2)
}

let root = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
let assets = root.appendingPathComponent("native/assets", isDirectory: true)
let source = assets.appendingPathComponent("AppIcon.png")
guard let input = CGImageSourceCreateWithURL(source as CFURL, nil),
      let image = CGImageSourceCreateImageAtIndex(input, 0, nil),
      image.width == 1024, image.height == 1024 else {
    throw IconError.invalidSource
}

// macOS 아이콘은 1024 캔버스 안 824 크기로 그리는 것이 규격이다. 가득 채우면 Dock에서 다른 앱보다 크게 보인다.
let macContentScale = 824.0 / 1024.0

func render(_ size: Int, opaque: Bool = false, contentScale: Double = 1) throws -> Data {
    let alpha: CGImageAlphaInfo = opaque ? .noneSkipLast : .premultipliedLast
    let colorSpace = CGColorSpace(name: CGColorSpace.sRGB)!
    let rect = CGRect(x: 0, y: 0, width: size, height: size)
    guard let canvas = CGContext(data: nil, width: size, height: size,
        bitsPerComponent: 8, bytesPerRow: 0, space: colorSpace,
        bitmapInfo: alpha.rawValue) else {
        throw IconError.encodingFailed(size)
    }
    if opaque {
        canvas.setFillColor(CGColor(gray: 1, alpha: 1))
        canvas.fill(rect)
    }
    canvas.interpolationQuality = .high
    let margin = Double(size) * (1 - contentScale) / 2
    canvas.draw(image, in: rect.insetBy(dx: margin, dy: margin))
    let data = NSMutableData()
    guard let rendered = canvas.makeImage(),
          let destination = CGImageDestinationCreateWithData(data, UTType.png.identifier as CFString, 1, nil) else {
        throw IconError.encodingFailed(size)
    }
    CGImageDestinationAddImage(destination, rendered, nil)
    guard CGImageDestinationFinalize(destination) else {
        throw IconError.encodingFailed(size)
    }
    return data as Data
}

extension Data {
    mutating func appendLittleEndian<T: FixedWidthInteger>(_ value: T) {
        var bytes = value.littleEndian
        Swift.withUnsafeBytes(of: &bytes) { append(contentsOf: $0) }
    }
}

func windowsIcon() throws -> Data {
    let sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    let frames = try sizes.map { try render($0) }
    var icon = Data([0, 0, 1, 0])
    icon.appendLittleEndian(UInt16(sizes.count))
    var offset = 6 + sizes.count * 16
    for (size, frame) in zip(sizes, frames) {
        let side = UInt8(truncatingIfNeeded: size)
        icon.append(contentsOf: [side, side, 0, 0])
        icon.appendLittleEndian(UInt16(1))
        icon.appendLittleEndian(UInt16(32))
        icon.appendLittleEndian(UInt32(frame.count))
        icon.appendLittleEndian(UInt32(offset))
        offset += frame.count
    }
    for frame in frames { icon.append(frame) }
    return icon
}

func macIcon() throws -> Data {
    let disk = FileManager.default
    let work = disk.temporaryDirectory.appendingPathComponent("studio-icon-\(UUID())")
    let iconset = work.appendingPathComponent("AppIcon.iconset", isDirectory: true)
    try disk.createDirectory(at: iconset, withIntermediateDirectories: true)
    defer { try? disk.removeItem(at: work) }
    for size in [16, 32, 128, 256, 512] {
        try render(size, contentScale: macContentScale).write(to: iconset.appendingPathComponent("icon_\(size)x\(size).png"))
        try render(size * 2, contentScale: macContentScale).write(to: iconset.appendingPathComponent("icon_\(size)x\(size)@2x.png"))
    }
    let output = work.appendingPathComponent("AppIcon.icns")
    let converter = Process()
    converter.executableURL = URL(fileURLWithPath: "/usr/bin/iconutil")
    converter.arguments = ["-c", "icns", iconset.path, "-o", output.path]
    try converter.run()
    converter.waitUntilExit()
    guard converter.terminationStatus == 0 else {
        throw IconError.iconutilFailed(converter.terminationStatus)
    }
    return try Data(contentsOf: output)
}

let mac = try macIcon()
let phone = try render(1024, opaque: true)
let windows = try windowsIcon()
let windowsAssets = assets.appendingPathComponent("windows", isDirectory: true)
try FileManager.default.createDirectory(at: windowsAssets, withIntermediateDirectories: true)
try mac.write(to: assets.appendingPathComponent("AppIcon.icns"), options: .atomic)
try phone.write(to: root.appendingPathComponent("iphone/Assets.xcassets/AppIcon.appiconset/AppIcon.png"), options: .atomic)
try windows.write(to: windowsAssets.appendingPathComponent("AppIcon.ico"), options: .atomic)
