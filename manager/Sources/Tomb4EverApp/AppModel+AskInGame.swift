import Foundation
import T4PCore

/// The player asks Claude inside the running game (phase 10, log 1297): F4 holds the game, the engine shows a window and
/// says how the level stands at that moment; the question goes the way of one from the Hints (AppModel+Ask.swift), with
/// the facts of the moment and a picture of what the player sees. Only when "Ask Claude" is turned on.
extension AppModel {
    /// The line for a game about to be started; nil when the player has not turned the questions on.
    func makeAskLink(for id: UUID) -> AskLink? {
        guard askOn else { return nil }
        return AskLink { [weak self] message in
            DispatchQueue.main.async { MainActor.assumeIsolated { self?.hear(message, from: id) } }
        }
    }

    func endAskLink() {
        if askRun?.number != nil { askRun?.run.stop() }
        askLink = nil
        askPause = nil
    }

    private func hear(_ message: AskLink.Message, from id: UUID) {
        guard let link = askLink, let game = games.first(where: { $0.id == id }) else { return }
        switch message {
        case .paused(let pause):
            askPause = pause
            claude = ClaudeCode.locate()
            sayState(link, game, level: pause.facts.level)
            trace("held in level \(pause.facts.level) | picture \(pause.picture?.count ?? 0) bytes")
        case .unreadable(let why):
            askPause = nil
            ManagerLog.write("the running game’s description of the level is unreadable: \(why)")
            link.say(note: "", problem: "The app could not read what the game says about this level. Its log has the details.")
        case .ask(let number, let question):
            askInGame(game, link, number, question)
        case .stop(let number):
            if askRun?.number == number { stopAsking() }
        case .fetch:
            fetchWalkthrough(game) { data in
                self.sayState(link, game, level: self.askPause?.facts.level ?? 0, problem: data == nil ? self.walkProblem[game.id] : nil)
                self.trace("walkthrough \(data == nil ? "not fetched" : "fetched")")
            }
        case .closed:
            trace("the game goes on")
        }
    }

    /// What the window says before a question.
    private func sayState(_ link: AskLink, _ game: LibraryGame, level: Int, problem: String? = nil) {
        guard askOn else { return link.say(note: "", problem: "“Ask Claude” has been turned off in the app’s settings.") }
        guard claude != nil else { return link.say(note: "", problem: "Claude Code was not found on this Mac. Settings > Claude in the Tomb4Ever app tells more.") }
        let only = "Claude knows only what the level’s data tells."
        if hasWalkthrough(game) {
            link.say(note: walkPart(game, level: level) == nil ? "The walkthrough has no part of its own for this level: \(only)" : "")
        } else if game.entry.trle == nil {
            link.say(note: "This game is not linked to its page on trle.net, so there is no walkthrough: \(only)")
        } else {
            link.say(note: problem.map { "The walkthrough could not be fetched: \($0)" } ?? "The walkthrough of this game is not here yet: \(only)", canFetch: true)
        }
    }

    private func askInGame(_ game: LibraryGame, _ link: AskLink, _ number: Int, _ question: String) {
        guard askRun == nil else { return link.say(problem: number, text: "Claude is still at another question, asked in the app’s Hints. Ask again when that is answered.") }
        guard askOn, let pause = askPause, let claude, let engine, let folder = game.folder else { return link.say(problem: number, text: "The app cannot ask now.") }
        let level = pause.facts.level, part = walkPart(game, level: level)
        // The talk about this level goes on, whether it was begun in the Hints or here.
        let earlier = (askTurns[game.id] ?? []).filter { $0.level == level }
            .compactMap { turn in turn.answer.map { (question: turn.question, answer: $0.text) } }
        let turn = AskTurn(question: question, source: .init(slot: nil, saved: nil, level: level), level: level, inGame: true, paragraphs: part?.section.count ?? 0)
        let run = AskRun(game: game.id, turn: turn.id, number: number, run: ClaudeCode.Run()), model = askModel, title = game.title
        askTurns[game.id, default: []].append(turn)
        askRun = run
        DispatchQueue.global(qos: .userInitiated).async {
            var answer: ClaudeCode.Answer?
            var problem: ClaudeCode.Problem?
            do {
                // The level as it is built, for the levers' state: a second, silent run of the engine beside the game.
                let built = try? LevelFacts.read(folder, slot: nil, level: level, install: engine)
                let brief = LevelBrief(game: title, hints: LevelHints(pause.facts), built: built, walk: part?.walk, section: part?.section, isWholePage: part?.whole ?? false)
                answer = try claude.ask(LevelBrief.prompt(question, after: earlier), about: brief.now, brief: brief.textInGame, jpeg: pause.picture, model: model, run: run.run)
            } catch let known as ClaudeCode.Problem {
                problem = known
            } catch {
                problem = .noAnswer(error.localizedDescription)
            }
            DispatchQueue.main.async { MainActor.assumeIsolated { self.finish(run, answer, problem) } }
        }
    }

    /// Hands the answer to the game that asked.
    func answerInGame(_ run: AskRun, _ answer: ClaudeCode.Answer?, _ problem: ClaudeCode.Problem?) {
        guard let number = run.number, let link = askLink else { return }
        guard let answer else {
            if problem == .stopped { return link.say(stopped: number) }
            return link.say(problem: number, text: problem.map(String.init(describing:)) ?? "No answer has come.")
        }
        var told: [Int: String] = [:], count = 0
        if let turn = askTurns[run.game]?.first(where: { $0.id == run.turn }), let game = games.first(where: { $0.id == run.game }), let part = walkPart(game, level: turn.level) {
            count = turn.paragraphs
            for paragraph in AnswerText.cited(answer.text, paragraphs: count) { told[paragraph] = part.walk.paragraphs[part.section.lowerBound + paragraph].text }
        }
        link.say(answer: number, text: AnswerText.markdown(answer.text, paragraphs: count), foot: "\(answer.model), \(Int(answer.seconds.rounded())) s", paragraphs: told)
    }

    private func trace(_ what: String) {
        guard TestClick.enabled else { return }
        print("MANAGER_ASK_GAME: \(what)")
        fflush(stdout)
    }
}
