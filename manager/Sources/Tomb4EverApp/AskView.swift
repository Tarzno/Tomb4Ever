import SwiftUI
import T4PCore

/// The question field in the Hints part, and the answers under it, the newest first.
struct AskSection: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame
    let hints: LevelHints

    private var text: Binding<String> {
        Binding(get: { model.askText[game.id] ?? "" }, set: { model.askText[game.id] = $0 })
    }
    private var isEmpty: Bool { text.wrappedValue.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty }

    var body: some View {
        let turns = model.turns(game), busy = model.askRun != nil
        VStack(alignment: .leading, spacing: 8) {
            HStack(alignment: .firstTextBaseline) {
                HintTitle(text: "Ask Claude")
                Spacer(minLength: 6)
                if turns.contains(where: { $0.id != model.askRun?.turn }) {
                    Button("Clear") { model.forgetTurns(game) }
                        .buttonStyle(.link)
                        .font(.callout)
                        .help("Forgets what was asked about this level")
                }
            }
            if model.claude == nil {
                Text("Claude Code was not found on this Mac.").foregroundStyle(.secondary)
                Button("Settings…") { model.showAskSettings() }.buttonStyle(.link)
            } else {
                HStack(alignment: .bottom, spacing: 8) {
                    TextField("A question about this level", text: text, axis: .vertical)
                        .textFieldStyle(.roundedBorder)
                        .lineLimit(1...5)
                        .onSubmit { model.ask(game, text.wrappedValue) }
                        .testTarget("Question")
                    if busy {
                        Button("Stop") { model.stopAsking() }
                            .testTarget("Stop")
                    } else {
                        Button("Ask") { model.ask(game, text.wrappedValue) }
                            .disabled(isEmpty)
                            .testTarget("Ask")
                    }
                }
                if turns.isEmpty {
                    Button("What do I do next?") { model.ask(game, "What do I do next?") }
                        .buttonStyle(.link)
                        .disabled(busy)
                        .testTarget("Next")
                    note("In the running game F4 asks about the very place you are in.")
                }
                if !model.hasWalkthrough(game) {
                    note(game.entry.trle == nil ? "Without a walkthrough Claude knows only what the level’s data tells."
                         : "Claude can tell more once the walkthrough is here: “Get It from trle.net”, above.")
                }
                ForEach(turns) { TurnView(game: game, turn: $0) }
                if turns.contains(where: { $0.answer != nil }) {
                    note(turns.contains { $0.paragraphs > 0 } ? "Claude can be wrong. A number in brackets opens the walkthrough at that paragraph." : "Claude can be wrong.")
                }
            }
        }
    }

    private func note(_ text: String) -> some View {
        Text(text)
            .font(.caption)
            .foregroundStyle(.secondary)
            .fixedSize(horizontal: false, vertical: true)
    }
}

private struct TurnView: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame
    let turn: AskTurn

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(turn.question)
                .fontWeight(.medium)
                .fixedSize(horizontal: false, vertical: true)
            if let answer = turn.answer {
                Text(styled(answer.text))
                    .textSelection(.enabled)
                    .testTarget("Answer")
                    .fixedSize(horizontal: false, vertical: true)
                    .environment(\.openURL, OpenURLAction { url in
                        // Only our own links are followed: an answer has no business sending the player elsewhere.
                        guard url.scheme == AnswerText.scheme, let number = Int(url.absoluteString.dropFirst(AnswerText.scheme.count + 1)) else { return .discarded }
                        model.openWalkthrough(game, level: turn.level, paragraph: number)
                        return .handled
                    })
                Text(footnote(answer))
                    .font(.caption)
                    .foregroundStyle(.tertiary)
            } else if let problem = turn.problem {
                Text(problem)
                    .foregroundStyle(.orange)
                    .textSelection(.enabled)
                    .fixedSize(horizontal: false, vertical: true)
            } else {
                HStack(spacing: 8) {
                    ProgressView().controlSize(.small)
                    Text("Claude is thinking…").foregroundStyle(.secondary)
                }
            }
        }
        .padding(10)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 8).fill(.quaternary.opacity(0.5)))
    }

    private func styled(_ text: String) -> AttributedString {
        let markdown = AnswerText.markdown(text, paragraphs: turn.paragraphs)
        return (try? AttributedString(markdown: markdown, options: .init(interpretedSyntax: .inlineOnlyPreservingWhitespace))) ?? AttributedString(text)
    }

    private func footnote(_ answer: ClaudeCode.Answer) -> String {
        answer.model + (turn.inGame ? ", asked in the game" : turn.source.slot.map { ", from savegame \($0)" } ?? ", the level as it is at its start")
    }
}

/// Settings > Claude.
struct ClaudeSettings: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        Form {
            Section {
                Toggle("Ask Claude about a level (an experiment)", isOn: $model.askOn)
                Explanation("Puts a question field into the Hints of a game. In a game started from here, F4 pauses it and lets you ask about the place you are in. Claude answers from the walkthrough and from what your game and the level’s data tell. It can be wrong.")
            }
            Section {
                Picker("Model:", selection: $model.askModel) {
                    ForEach(ClaudeCode.Model.allCases) { Text($0.label).tag($0) }
                }
                .disabled(!model.askOn)
                Explanation("Opus is the more careful of the two; Sonnet uses less of what your Claude plan allows.")
            }
            Section {
                LabeledContent("Claude Code:") {
                    Text(model.claude?.program.path ?? "Not found")
                        .lineLimit(2)
                        .truncationMode(.middle)
                        .multilineTextAlignment(.trailing)
                        .textSelection(.enabled)
                }
                if model.claude == nil {
                    HStack {
                        Spacer()
                        Button("Look Again") { model.claude = ClaudeCode.locate() }
                        Button("About Claude Code…") { model.openInBrowser(URL(string: "https://claude.com/claude-code")!) }
                    }
                }
                Explanation("Claude Code is a program of Anthropic’s that you install and sign in to yourself; it is not part of Tomb4Ever. The questions count toward your own Claude account.")
                Explanation("With each question the app sends the level’s part of the walkthrough and the facts of your savegame to Anthropic; with a question asked in the game, a picture of what you see there too. Nothing is sent before you ask.")
            }
        }
        .formStyle(.grouped)
        .onAppear { model.claude = ClaudeCode.locate() }
    }
}
