import AppKit
import SwiftUI
import T4PCore

/// A question put to Claude about a level, and what came of it.
struct AskTurn: Identifiable, Equatable {
    let id = UUID()
    var question: String
    /// The savegame and level the facts were read from: only what was said about the same goes along as "earlier".
    var source: HintSession.Question
    var level: Int
    /// Asked inside the running game, about the moment it was held.
    var inGame = false
    /// How many paragraphs of the walkthrough went along; 0: none did.
    var paragraphs = 0
    var answer: ClaudeCode.Answer?
    var problem: String?
}

/// The question on its way.
struct AskRun {
    var game: UUID
    var turn: UUID
    /// The question's number in the running game that asked it; nil for one from the Hints.
    var number: Int?
    let run: ClaudeCode.Run
}

/// Asking Claude about a level (phase 9, part 2): the player's question goes to the Claude Code of this Mac together
/// with the level's part of the walkthrough and the facts the hints are made of. Off until it is turned on, and
/// nothing is sent but for a question.
extension AppModel {
    func showAskSettings() {
        settingsTab = .claude
        settingsRequest += 1
    }

    /// What was asked about the level the pane shows, the newest first.
    func turns(_ game: LibraryGame) -> [AskTurn] {
        guard let level = hintSessions[game.id]?.hints?.facts.level else { return [] }
        return (askTurns[game.id] ?? []).filter { $0.level == level }.reversed()
    }

    func forgetTurns(_ game: LibraryGame) {
        guard let level = hintSessions[game.id]?.hints?.facts.level else { return }
        askTurns[game.id]?.removeAll { $0.level == level && askRun?.turn != $0.id }
    }

    func ask(_ game: LibraryGame, _ text: String) {
        let question = text.trimmingCharacters(in: .whitespacesAndNewlines)
        guard askOn, !question.isEmpty, askRun == nil, let engine, let folder = game.folder,
              let session = hintSessions[game.id], !session.busy, let hints = session.hints else { return }
        claude = ClaudeCode.locate()   // installed since the app was started?
        guard let claude else { return }

        // Only a page that is kept already: the pane has a button that fetches it.
        let part = walkPart(game, level: hints.facts.level)
        let earlier = (askTurns[game.id] ?? []).filter { $0.source == session.question }
            .compactMap { turn in turn.answer.map { (question: turn.question, answer: $0.text) } }
        let turn = AskTurn(question: question, source: session.question, level: hints.facts.level, paragraphs: part?.section.count ?? 0)
        let run = AskRun(game: game.id, turn: turn.id, run: ClaudeCode.Run()), model = askModel, title = game.title
        askTurns[game.id, default: []].append(turn)
        askText[game.id] = ""
        askRun = run
        DispatchQueue.global(qos: .userInitiated).async {
            var answer: ClaudeCode.Answer?
            var problem: ClaudeCode.Problem?
            do {
                // What a lever looks like before it is used. Without it the brief says nothing about the levers' state.
                let built = hints.facts.known ? try? LevelFacts.read(folder, slot: nil, level: hints.facts.level, install: engine) : nil
                let brief = LevelBrief(game: title, hints: hints, built: built, walk: part?.walk, section: part?.section, isWholePage: part?.whole ?? false)
                answer = try claude.ask(LevelBrief.prompt(question, after: earlier), brief: brief.text, model: model, run: run.run)
            } catch let known as ClaudeCode.Problem {
                problem = known
            } catch {
                problem = .noAnswer(error.localizedDescription)
            }
            DispatchQueue.main.async { MainActor.assumeIsolated { self.finish(run, answer, problem) } }
        }
    }

    func stopAsking() { askRun?.run.stop() }

    func finish(_ run: AskRun, _ answer: ClaudeCode.Answer?, _ problem: ClaudeCode.Problem?) {
        askRun = nil
        if run.number != nil { answerInGame(run, answer, problem) }
        let what = answer.map { "answered by \($0.model) in \(String(format: "%.1f", $0.seconds)) s" } ?? problem.map(String.init(describing:)) ?? "-"
        ManagerLog.write("question to Claude\(run.number == nil ? "" : " from the game"): \(what)")   // that one was asked, not what
        guard let at = askTurns[run.game]?.firstIndex(where: { $0.id == run.turn }) else { return }
        if problem == .stopped {
            // As if it had not been asked: the question goes back into the field.
            let turn = askTurns[run.game]!.remove(at: at)
            if run.number == nil, (askText[run.game] ?? "").isEmpty { askText[run.game] = turn.question }
        } else {
            askTurns[run.game]![at].answer = answer
            askTurns[run.game]![at].problem = problem.map(String.init(describing:))
        }
        guard TestClick.enabled else { return }
        print("MANAGER_ASK: \(what) | \((answer?.text ?? "").replacingOccurrences(of: "\n", with: " / "))")
        fflush(stdout)
        if let game = games.first(where: { $0.id == run.game }) { askForTest(game) }
    }

    /// `--ask`: the next question not asked yet in this run.
    func askForTest(_ game: LibraryGame) {
        let asked = askTurns[game.id]?.count ?? 0
        guard asked < options.ask.count, askLink == nil else { return }
        ask(game, options.ask[asked])
    }
}
