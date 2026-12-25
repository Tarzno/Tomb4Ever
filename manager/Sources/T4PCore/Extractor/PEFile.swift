import Foundation

/// The two things the generator asks of a Windows program file, which the Python asked of the `pefile` library:
/// the "FileVersion" text of its version resource (Tomb_NextGeneration.dll) and whether it is a .NET program (a launcher).
struct PEFile {
    private let bytes: [UInt8]
    private let optionalHeader: Int
    private let directories: Int            // offset of the data directory table
    private let directoryCount: Int
    private var sections: [(virtualAddress: Int, virtualSize: Int, rawOffset: Int, rawSize: Int)] = []

    /// nil when the file is no PE image (pefile's PEFormatError).
    init?(_ bytes: [UInt8]) {
        self.bytes = bytes
        guard bytes.count >= 0x40, bytes[0] == 0x4D, bytes[1] == 0x5A else { return nil }
        let pe = PEFile.u32(bytes, 0x3C)
        guard pe + 24 <= bytes.count, bytes[pe] == 0x50, bytes[pe + 1] == 0x45, bytes[pe + 2] == 0, bytes[pe + 3] == 0 else { return nil }
        let sectionCount = PEFile.u16(bytes, pe + 6)
        let optionalSize = PEFile.u16(bytes, pe + 20)
        optionalHeader = pe + 24
        guard optionalHeader + 2 <= bytes.count else { return nil }
        let magic = PEFile.u16(bytes, optionalHeader)
        let plus = magic == 0x20B
        guard magic == 0x10B || plus else { return nil }
        let countAt = optionalHeader + (plus ? 108 : 92)
        directories = countAt + 4
        directoryCount = countAt + 4 <= bytes.count ? min(PEFile.u32(bytes, countAt), 16) : 0
        var at = optionalHeader + optionalSize
        for _ in 0..<sectionCount {
            guard at + 40 <= bytes.count else { break }
            sections.append((PEFile.u32(bytes, at + 12), PEFile.u32(bytes, at + 8), PEFile.u32(bytes, at + 20), PEFile.u32(bytes, at + 16)))
            at += 40
        }
    }

    init?(contentsOf url: URL) {
        guard let data = try? Data(contentsOf: url) else { return nil }
        self.init([UInt8](data))
    }

    private static func u16(_ b: [UInt8], _ at: Int) -> Int { at + 2 <= b.count ? Int(b[at]) | Int(b[at + 1]) << 8 : 0 }
    private static func u32(_ b: [UInt8], _ at: Int) -> Int {
        at + 4 <= b.count ? Int(b[at]) | Int(b[at + 1]) << 8 | Int(b[at + 2]) << 16 | Int(b[at + 3]) << 24 : 0
    }
    private func u16(_ at: Int) -> Int { PEFile.u16(bytes, at) }
    private func u32(_ at: Int) -> Int { PEFile.u32(bytes, at) }

    private func directory(_ index: Int) -> (address: Int, size: Int)? {
        guard index < directoryCount, directories + index * 8 + 8 <= bytes.count else { return nil }
        return (u32(directories + index * 8), u32(directories + index * 8 + 4))
    }

    private func offset(ofRVA rva: Int) -> Int? {
        for s in sections where rva >= s.virtualAddress && rva < s.virtualAddress + max(s.virtualSize, s.rawSize) {
            return s.rawOffset + (rva - s.virtualAddress)
        }
        return rva < bytes.count ? rva : nil            // in the headers
    }

    /// A .NET program has a CLR header: data directory 14 (IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR) with an address.
    var isDotNet: Bool { (directory(14)?.address ?? 0) != 0 }

    /// The value of "FileVersion" in the first string table of the file's first version resource - "1, 3, 0, 7".
    var fileVersion: String? {
        guard let resources = directory(2), resources.address != 0, let root = offset(ofRVA: resources.address) else { return nil }
        // type 16 (RT_VERSION) -> its first name -> its first language -> the data entry
        func entries(_ table: Int) -> [(id: Int, target: Int)] {
            guard table + 16 <= bytes.count else { return [] }
            let count = u16(table + 12) + u16(table + 14)
            return (0..<count).compactMap { i in
                let at = table + 16 + i * 8
                return at + 8 <= bytes.count ? (u32(at), u32(at + 4)) : nil
            }
        }
        guard let type = entries(root).first(where: { $0.id == 16 }), type.target & 0x8000_0000 != 0,
              let name = entries(root + (type.target & 0x7FFF_FFFF)).first, name.target & 0x8000_0000 != 0,
              let language = entries(root + (name.target & 0x7FFF_FFFF)).first, language.target & 0x8000_0000 == 0 else { return nil }
        let entry = root + language.target
        guard entry + 16 <= bytes.count, let start = offset(ofRVA: u32(entry)), start < bytes.count else { return nil }
        let end = min(bytes.count, start + u32(entry + 4))
        return versionString("FileVersion", in: start..<end)
    }

    /// VS_VERSIONINFO is a tree of blocks: length, value length, type (all 16 bits), a UTF-16 key, padding to 4 bytes,
    /// the value, padding, then child blocks. "StringFileInfo" holds string tables, a table holds the strings.
    private func versionString(_ wanted: String, in range: Range<Int>) -> String? {
        func align(_ at: Int) -> Int { range.lowerBound + ((at - range.lowerBound + 3) & ~3) }
        func key(_ at: Int, limit: Int) -> (text: String, end: Int) {
            var units: [UInt16] = []
            var p = at
            while p + 2 <= limit {
                let unit = UInt16(u16(p))
                p += 2
                if unit == 0 { break }
                units.append(unit)
            }
            return (String(decoding: units, as: UTF16.self), p)
        }
        func block(_ at: Int, limit: Int) -> (length: Int, valueLength: Int, key: String, body: Int, end: Int)? {
            guard at + 6 <= limit else { return nil }
            let length = u16(at)
            guard length >= 6 else { return nil }
            let k = key(at + 6, limit: min(limit, at + length))
            return (length, u16(at + 2), k.text, align(k.end), min(limit, at + length))
        }
        guard let top = block(range.lowerBound, limit: range.upperBound) else { return nil }
        var child = align(top.body + top.valueLength)
        while let info = block(child, limit: top.end) {
            if info.key == "StringFileInfo" {
                var table = info.body
                while let t = block(table, limit: info.end) {
                    var string = t.body
                    while let s = block(string, limit: t.end) {
                        if s.key == wanted {
                            var units: [UInt16] = []
                            var p = s.body
                            while p + 2 <= s.end, units.count < s.valueLength {
                                let unit = UInt16(u16(p))
                                if unit == 0 { break }
                                units.append(unit)
                                p += 2
                            }
                            return String(decoding: units, as: UTF16.self)
                        }
                        string = align(string + s.length)
                    }
                    table = align(table + t.length)
                }
            }
            child = align(child + info.length)
        }
        return nil
    }
}
