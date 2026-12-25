import Foundation

/// What trle.net says about a game - kept in the library once the player has confirmed the match.
/// Nothing here is asked of the site unless the player clicks for it.
public struct TRLELevel: Codable, Equatable, Identifiable, Sendable {
    /// The site's level id (`lid`).
    public var id: Int
    public var title: String
    /// The builders' nicknames.
    public var authors: [String]
    public var rating: Double?
    public var reviews: Int?
    public var difficulty: String
    public var duration: String
    /// The site's class: "nc", "Egypt", "Cave/Cat" ...
    public var levelClass: String
    /// "TR4", "TEN" ...
    public var engine: String
    /// As the site writes it: 24-Dec-2011.
    public var released: String
    public var fetched: Date?

    public init(id: Int, title: String, authors: [String] = [], rating: Double? = nil, reviews: Int? = nil,
                difficulty: String = "", duration: String = "", levelClass: String = "", engine: String = "",
                released: String = "", fetched: Date? = nil) {
        self.id = id
        self.title = title
        self.authors = authors
        self.rating = rating
        self.reviews = reviews
        self.difficulty = difficulty
        self.duration = duration
        self.levelClass = levelClass
        self.engine = engine
        self.released = released
        self.fetched = fetched
    }

    public var page: URL { TRLE.page(id) }
    public var walkthrough: URL { TRLE.site.appendingPathComponent("sc/Levelwalk.php").appending(queryItems: [URLQueryItem(name: "lid", value: String(id))]) }
    public var reviewsPage: URL { TRLE.site.appendingPathComponent("sc/reviews.php").appending(queryItems: [URLQueryItem(name: "lid", value: String(id))]) }
    public var cover: URL { TRLE.site.appendingPathComponent("screens/\(id).jpg") }

    /// The release date as a manifest writes it (dd/mm/yyyy), or nil when the site's text is not a date.
    public var releaseDateForManifest: String? {
        let parts = released.split(separator: "-")
        let months = ["jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec"]
        guard parts.count == 3, let day = Int(parts[0]), let year = Int(parts[2]),
              let month = months.firstIndex(of: parts[1].lowercased()), (1...31).contains(day), year > 1990 else { return nil }
        return String(format: "%02d/%02d/%04d", day, month + 1, year)
    }
}

public enum TRLE {
    public static let site = URL(string: "https://www.trle.net")!

    public static func page(_ id: Int) -> URL {
        site.appendingPathComponent("sc/levelfeatures.php").appending(queryItems: [URLQueryItem(name: "lid", value: String(id))])
    }

    public static func searchURL(title: String) -> URL {
        site.appendingPathComponent("pFind.php").appending(queryItems: [
            URLQueryItem(name: "atype", value: "1"), URLQueryItem(name: "level", value: title)])
    }

    /// The level id in what a player pasted: the number itself, or any trle.net address with `lid=`.
    public static func levelID(in text: String) -> Int? {
        let clean = text.trimmingCharacters(in: .whitespacesAndNewlines)
        if let number = Int(clean), number > 0 { return number }
        guard clean.lowercased().contains("trle.net"), let range = clean.range(of: #"[?&]lid=(\d+)"#, options: .regularExpression) else { return nil }
        return Int(clean[range].drop { !$0.isNumber })
    }

    // MARK: reading the site's pages

    /// The text of a piece of HTML: tags out, the common entities resolved, space collapsed.
    static func plain(_ html: Substring) -> String {
        var text = html.replacingOccurrences(of: #"<[^>]*>"#, with: " ", options: .regularExpression)
        for (entity, character) in [("&amp;", "&"), ("&#039;", "'"), ("&#39;", "'"), ("&quot;", "\""), ("&lt;", "<"),
                                    ("&gt;", ">"), ("&nbsp;", " "), ("&rsquo;", "’"), ("&ndash;", "–")] {
            text = text.replacingOccurrences(of: entity, with: character)
        }
        text = text.replacingOccurrences(of: #"&#(\d+);"#, with: "", options: .regularExpression)
        return text.split(whereSeparator: \.isWhitespace).joined(separator: " ")
    }

    private static func matches(_ pattern: String, in text: Substring) -> [[Substring]] {
        guard let regex = try? NSRegularExpression(pattern: pattern, options: [.dotMatchesLineSeparators, .caseInsensitive]) else { return [] }
        let whole = String(text)
        let range = NSRange(whole.startIndex..., in: whole)
        return regex.matches(in: whole, range: range).map { match in
            (0..<match.numberOfRanges).map { Range(match.range(at: $0), in: whole).map { whole[$0] } ?? "" }
        }
    }

    /// The levels of a search result (`pFind.php`): one per `<tbody class="find-level-group">`.
    /// A level by several builders has one row per builder; the level's own cells span them.
    public static func parseSearch(_ html: String) -> [TRLELevel] {
        var found: [TRLELevel] = []
        for group in matches(#"<tbody class="find-level-group">(.*?)</tbody>"#, in: html[...]) {
            let body = group[1]
            guard let link = matches(#"<td[^>]*class="level-title"[^>]*>\s*<a href="[^"]*levelfeatures\.php\?lid=(\d+)"[^>]*>(.*?)</a>"#, in: body).first,
                  let id = Int(link[1]) else { continue }
            let authors = matches(#"authorfeatures\.php\?aid=\d+"[^>]*>(.*?)</a>"#, in: body).map { plain($0[1]) }
            // The cells after the title, in the page's order: difficulty, duration, class, size, engine, rating, reviews, released.
            guard let titleEnd = body.range(of: "level-title")?.upperBound,
                  let cellStart = body[titleEnd...].range(of: "</td>")?.upperBound else { continue }
            let cells = matches(#"<td[^>]*>(.*?)</td>"#, in: body[cellStart...]).map { plain($0[1]) }
            func cell(_ at: Int) -> String { at < cells.count ? cells[at] : "" }
            found.append(TRLELevel(id: id, title: plain(link[2]), authors: unique(authors), rating: Double(cell(5)),
                                   reviews: Int(cell(6)), difficulty: cell(0), duration: cell(1), levelClass: cell(2),
                                   engine: cell(4), released: cell(7)))
        }
        return found
    }

    /// One level's own page (`sc/levelfeatures.php?lid=N`); nil when the page shows no level.
    public static func parseLevel(_ html: String, id: Int) -> TRLELevel? {
        guard let heading = matches(#"<h2 id="level-detail-title">(.*?)</h2>"#, in: html[...]).first else { return nil }
        let title = plain(heading[1])
        guard !title.isEmpty else { return nil }
        var facts: [String: String] = [:]
        for fact in matches(#"<dt>(.*?)</dt>\s*<dd[^>]*>(.*?)</dd>"#, in: html[...]) {
            facts[plain(fact[1]).lowercased()] = plain(fact[2])
        }
        // A builder's card: `<h3>Nickname <span class="builder-name-arrow" ...`.
        let authors = matches(#"<div class="builder-card-copy">.*?<h3>(.*?)<span"#, in: html[...]).map { plain($0[1]) }
        let reviews = matches(#"Reviews\s*<span>\((\d+)\)</span>"#, in: html[...]).first.flatMap { Int($0[1]) }
        return TRLELevel(id: id, title: title, authors: unique(authors), rating: facts["average rating"].flatMap(Double.init),
                         reviews: reviews, difficulty: facts["difficulty"] ?? "", duration: facts["duration"] ?? "",
                         levelClass: facts["class"] ?? "", engine: facts["engine"] ?? "", released: facts["release date"] ?? "")
    }

    private static func unique(_ names: [String]) -> [String] {
        var seen: [String] = []
        for name in names where !name.isEmpty && !seen.contains(name) { seen.append(name) }
        return seen
    }

    // MARK: finding a game

    /// The words of a title that say which game it is: lower case, without punctuation.
    static func words(_ text: String) -> [String] {
        let letters = String(text.lowercased().map { (character: Character) -> Character in
            character.isLetter || character.isNumber ? character : " "
        })
        return letters.split(separator: " ").map(String.init)
    }

    /// What to ask the site for, most telling first: the title as it is, then its parts - a manifest
    /// often says more than the site's level name ("BtB2024 - Peak Pyramid", "Louvre Galleries (Demo)").
    public static func queries(for title: String) -> [String] {
        var queries: [String] = []
        func add(_ text: String) {
            let clean = text.trimmingCharacters(in: CharacterSet.whitespaces.union(CharacterSet(charactersIn: "-:–!?.")))
            if clean.count >= 3, !queries.contains(where: { $0.caseInsensitiveCompare(clean) == .orderedSame }) { queries.append(clean) }
        }
        add(title)
        let withoutBrackets = title.replacingOccurrences(of: #"\([^)]*\)"#, with: " ", options: .regularExpression)
        add(withoutBrackets)
        let parts = withoutBrackets.components(separatedBy: " - ").flatMap { $0.components(separatedBy: ": ") }
        if parts.count > 1 {
            for part in parts.reversed() { add(part) }   // the game's own name usually comes last
        }
        return queries
    }

    /// How well a site's level fits a game: the share of the title's words they have in common,
    /// a little more when a builder's name is among the game's authors.
    public static func score(_ level: TRLELevel, title: String, authors: String) -> Double {
        let wanted = Set(words(title)), found = Set(words(level.title))
        guard !wanted.isEmpty, !found.isEmpty else { return 0 }
        let common = Double(wanted.intersection(found).count)
        var score = common / Double(max(wanted.count, found.count)) + common / Double(found.count) * 0.5
        let named = Set(words(authors))
        if level.authors.contains(where: { !Set(words($0)).isDisjoint(with: named) }) { score += 0.5 }
        return score
    }

    /// The site's levels in the order of how well they fit, the best first.
    public static func ranked(_ levels: [TRLELevel], title: String, authors: String) -> [TRLELevel] {
        var unique: [TRLELevel] = []
        for level in levels where !unique.contains(where: { $0.id == level.id }) { unique.append(level) }
        return unique.enumerated().sorted {
            let a = score($0.element, title: title, authors: authors), b = score($1.element, title: title, authors: authors)
            return a == b ? $0.offset < $1.offset : a > b
        }.map(\.element)
    }
}

/// Asks trle.net. Every call is one page of the site; none is made without the player's click.
public struct TRLEClient: Sendable {
    public enum Problem: Error, Equatable, CustomStringConvertible {
        case network(String)
        case status(Int)
        case noLevel(Int)
        case noWalkthrough

        public var description: String {
            switch self {
            case .network(let text): return "trle.net could not be reached (\(text))."
            case .status(let code): return "trle.net answered with status \(code)."
            case .noWalkthrough: return "trle.net has no walkthrough for this level."
            case .noLevel(let id): return "trle.net shows no level with the number \(id)."
            }
        }
    }

    /// Fetches a page. Tests give their own.
    public var fetch: @Sendable (URL) async throws -> Data

    public init(fetch: @escaping @Sendable (URL) async throws -> Data = TRLEClient.download) {
        self.fetch = fetch
    }

    public static let download: @Sendable (URL) async throws -> Data = { url in
        var request = URLRequest(url: url, timeoutInterval: 20)
        // The site is told what asks, and nothing about who.
        request.setValue("TRLE level library for macOS", forHTTPHeaderField: "User-Agent")
        do {
            let (data, response) = try await URLSession.shared.data(for: request)
            if let http = response as? HTTPURLResponse, http.statusCode != 200 { throw Problem.status(http.statusCode) }
            return data
        } catch let problem as Problem {
            throw problem
        } catch {
            throw Problem.network(error.localizedDescription)
        }
    }

    public func search(_ query: String) async throws -> [TRLELevel] {
        TRLE.parseSearch(String(decoding: try await fetch(TRLE.searchURL(title: query)), as: UTF8.self))
    }

    /// The levels that may be this game, best first: the title is asked for as it is and then by
    /// its parts, until the site finds something.
    public func candidates(title: String, authors: String) async throws -> [TRLELevel] {
        for query in TRLE.queries(for: title) {
            let found = try await search(query)
            if !found.isEmpty { return TRLE.ranked(found, title: title, authors: authors) }
        }
        return []
    }

    public func level(_ id: Int) async throws -> TRLELevel {
        let html = String(decoding: try await fetch(TRLE.page(id)), as: UTF8.self)
        guard var level = TRLE.parseLevel(html, id: id) else { throw Problem.noLevel(id) }
        level.fetched = Date().wholeSeconds
        return level
    }

    /// The level's walkthrough page as the site has it.
    public func walkthrough(_ id: Int) async throws -> Data {
        do {
            return try await fetch(TRLE.site.appendingPathComponent("walk/\(id).htm"))
        } catch Problem.status(404) {
            throw Problem.noWalkthrough
        }
    }

    /// The level's small cover picture, or nil when the site has none.
    public func cover(_ id: Int) async -> Data? {
        guard let data = try? await fetch(TRLE.site.appendingPathComponent("screens/\(id).jpg")),
              data.count > 200, data.starts(with: [0xFF, 0xD8]) else { return nil }
        return data
    }
}
