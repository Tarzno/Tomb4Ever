import Foundation

/// leikkuri.py: the font table and the four text measures of the exe (Leikkuri's font editor writes them).
enum FontTable {
    static func read(_ exe: URL, into font: inout PyDict) throws {
        let f = try PyFile(exe)
        try f.seek(ExtractorTables.fontTableAddress)
        let places = ExtractorTables.fontRoundingPoint

        var table: [(u: Double, v: Double, w: Int, h: Int, y: Int, top: Int, bottom: Int)] = []
        for _ in 0..<106 {
            let u = Py.round(try f.readFloat(), places)
            let v = Py.round(try f.readFloat(), places)
            let w = Py.intLE(try f.exactly(2), signed: true)
            let h = Py.intLE(try f.exactly(2), signed: true)
            let y = Py.intLE(try f.exactly(2), signed: true)
            let top = Py.intLE(try f.exactly(1), signed: true)
            let bottom = Py.intLE(try f.exactly(1), signed: true)
            table.append((u, v, w, h, y, top, bottom))
        }
        // (The Python also writes the table to a font_table.txt in its working folder; nothing reads that file.)

        let width = Py.round(try f.float(ExtractorTables.fontWidthAddress), places)
        let height = Py.round(try f.float(ExtractorTables.fontHeightAddress), places)
        let verticalSpacing = Py.round(try f.float(ExtractorTables.fontVerticalSpacingAddress), places)
        let compressedTextFactor = Py.round(try f.float(ExtractorTables.fontCompressedTextFactorAddress), places)

        let wholeWidth = try Py.int(width)
        if wholeWidth != .int(512) { font["custom_glyph_scale_width"] = wholeWidth }
        let wholeHeight = try Py.int(height)
        if wholeHeight != .int(240) { font["custom_glyph_scale_height"] = wholeHeight }
        if verticalSpacing != 0.075 { font["custom_vertical_spacing"] = .float(verticalSpacing) }
        if compressedTextFactor != 0.75 { font["custom_compressed_text_factor"] = .float(compressedTextFactor) }

        for (stock, read) in zip(ExtractorTables.defaultFont, table)
        where stock.u != read.u || stock.v != read.v || stock.w != read.w || stock.h != read.h || stock.y != read.y
            || stock.top != read.top || stock.bottom != read.bottom {
            font["custom_font_table"] = .list(table.map { glyph in
                .dict(PyDict([("u", .float(glyph.u)), ("v", .float(glyph.v)), ("w", .int(glyph.w)), ("h", .int(glyph.h)),
                              ("y_offset", .int(glyph.y)), ("top_shade", .int(glyph.top)), ("bottom_shade", .int(glyph.bottom))]))
            })
            break
        }
    }
}
