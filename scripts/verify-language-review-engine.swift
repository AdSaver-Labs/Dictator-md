import AppKit
import AVFoundation
import Foundation

// Substitute only the storage root, so no test can write personal history.
enum AppPaths {
    static let root = FileManager.default.temporaryDirectory.appendingPathComponent("dictatormd-review-\(UUID())")
    static func supportDirectory() -> URL {
        try! FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
        return root
    }
    static func supportSubdirectory(_ name: String) -> URL {
        let url = supportDirectory().appendingPathComponent(name)
        try! FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }
}

@main
enum LanguageReviewEngineSmoke {
    @MainActor static func main() {
        if CommandLine.arguments.contains("--fixture") { LiveInsertionTest.main(); return }
        let app = NSApplication.shared
        app.setActivationPolicy(.accessory)
        Task { @MainActor in
            do { try await runTests(); exit(0) }
            catch { fputs("Engine verification failed: \(error)\n", stderr); exit(1) }
        }
        app.run()
    }

    @MainActor private static func runTests() async throws {
        guard CommandLine.arguments.count >= 3 else { fatalError("Expected existing model and fixture directory") }
        defer { try? FileManager.default.removeItem(at: AppPaths.root) }
        _ = NSApplication.shared
        let previousSoundSetting = UserDefaults.standard.object(forKey: "soundFeedbackEnabled")
        defer {
            if let previousSoundSetting { UserDefaults.standard.set(previousSoundSetting, forKey: "soundFeedbackEnabled") }
            else { UserDefaults.standard.removeObject(forKey: "soundFeedbackEnabled") }
        }
        AppSettings.shared.soundFeedbackEnabled = false
        let bridge = try WhisperBridge(modelPath: CommandLine.arguments[1])
        let engine = DictationEngine(testBridge: bridge)
        if CommandLine.arguments.contains("--node-click") {
            try await checkPipeline(engine, english: audio("jfk.wav"), bulgarian: [])
            return
        }
        precondition(!engine.shouldPresentReviewSheet(floatingNodeEnabled: true))
        precondition(!engine.shouldPresentReviewSheet(floatingNodeEnabled: false))
        let boardCount = NSPasteboard.general.changeCount
        let bg = try audio("12.caf")
        let en = try audio("13.caf")
        if CommandLine.arguments.contains("--pipeline") {
            try await checkPipeline(engine, english: en, bulgarian: bg)
            return
        }

        engine.testTranscribe([Float](repeating: 0, count: 16000), language: .auto, forcePreview: false)
        try await waitForPreview(engine)
        precondition(engine.languageReviewMessage?.contains("could not confidently") == true)
        precondition(engine.canRetryPreviewLanguage)
        precondition(engine.shouldPresentReviewSheet(floatingNodeEnabled: true))
        precondition(engine.shouldPresentReviewSheet(floatingNodeEnabled: false))
        engine.retryPreviewLanguage(.bulgarian)
        precondition(engine.state == .processing)
        precondition(!engine.shouldPresentReviewSheet(floatingNodeEnabled: true))
        engine.retryPreviewLanguage(.english) // Must be ignored while a retry runs.
        try await waitForPreview(engine)
        precondition(engine.canRetryPreviewLanguage)
        engine.discardPreview()
        precondition(engine.state == .idle && !engine.canRetryPreviewLanguage)

        engine.testTranscribe(bg, language: .bulgarian, forcePreview: true)
        try await waitForPreview(engine)
        precondition(engine.previewText.contains("български"))
        engine.testExpireReviewAudio()
        precondition(engine.shouldPresentReviewSheet(floatingNodeEnabled: true))
        let draft = engine.previewText
        engine.retryPreviewLanguage(.english)
        precondition(!engine.canRetryPreviewLanguage && engine.state == .preview && engine.previewText == draft)
        engine.cancelCurrentOperation()
        precondition(engine.state == .idle && !engine.canRetryPreviewLanguage && engine.previewText.isEmpty)

        engine.testTranscribe(en, language: .english, forcePreview: true)
        try await waitForPreview(engine)
        precondition(engine.previewText.localizedCaseInsensitiveContains("English"))
        engine.retryPreviewLanguage(.english)
        try await Task.sleep(nanoseconds: 200_000_000)
        engine.cancelCurrentOperation()
        try await Task.sleep(nanoseconds: 8_000_000_000)
        precondition(engine.state == .idle && !engine.canRetryPreviewLanguage && engine.previewText.isEmpty)
        engine.acceptPreview() // A stale acceptance must not dispatch anything.
        precondition(engine.state == .idle)
        precondition(DictationMemory.shared.history.isEmpty)
        precondition(NSPasteboard.general.changeCount == boardCount, "Review must never touch the clipboard")
        print("Language review engine passed: uncertain Auto, manual EN/BG, retry serialization, expiry, discard, cancellation, stale accept, no history/clipboard delivery.")
    }

    @MainActor private static func checkPipeline(_ engine: DictationEngine, english: [Float], bulgarian: [Float]) async throws {
        guard AXIsProcessTrusted() else { fatalError("Pipeline test requires Accessibility permission") }
        let clipboard = PasteboardSnapshot(pasteboard: .general)
        let previousApp = NSWorkspace.shared.frontmostApplication
        let previousPreview = AppSettings.shared.previewBeforeInsert
        let previousKeep = AppSettings.shared.keepTranscriptOnClipboard
        AppSettings.shared.previewBeforeInsert = false
        AppSettings.shared.keepTranscriptOnClipboard = true
        var processes: [Process] = []
        defer {
            for process in processes where process.isRunning { process.terminate() }
            clipboard.restoreIfUnchanged(expectedChangeCount: NSPasteboard.general.changeCount, after: 0)
            AppSettings.shared.previewBeforeInsert = previousPreview
            AppSettings.shared.keepTranscriptOnClipboard = previousKeep
            previousApp?.activate()
        }
        let fixture = try LiveInsertionTest.launchFixture(at: AppPaths.root.appendingPathComponent("editor"), processes: &processes)
        let cases: [(AppSettings.DictationLanguage, [Float], String)] = [
            (.english, english, "English"), (.bulgarian, bulgarian, "Bulgarian"),
            (.auto, english, "English"), (.auto, bulgarian, "Bulgarian")
        ]
        for (index, test) in cases.enumerated() {
            if index > 0 && CommandLine.arguments.contains("--node-click") { break }
            _ = try fixture.command("reset")
            _ = try fixture.command("clipboardOnly")
            _ = try fixture.command("focusOriginal")
            try await Task.sleep(nanoseconds: 250_000_000)
            let target = FocusTracker.shared.currentInsertionTarget()
            guard target.app?.processIdentifier == fixture.pid, target.focusedElement != nil else {
                throw LiveInsertionTest.Failure("Fixture target missing before transcription")
            }
            _ = try fixture.command("focusOtherWindow")
            engine.testTranscribe(test.1, language: test.0, forcePreview: false, target: target)
            for _ in 0..<1200 {
                if engine.state == .idle { break }
                if engine.state == .preview { throw LiveInsertionTest.Failure("Clear synthetic speech unexpectedly required review") }
                try await Task.sleep(nanoseconds: 100_000_000)
            }
            guard engine.state == .idle else { throw LiveInsertionTest.Failure("Pipeline timed out") }
            try await Task.sleep(nanoseconds: 100_000_000)
            let history = DictationMemory.shared.history
            guard history.count == index + 1 else { throw LiveInsertionTest.Failure("History count mismatch") }
            let item = history[0]
            guard item.language == test.2, !item.text.isEmpty,
                  item.delivery?.strategy == "clipboard", item.delivery?.outcome == .confirmed else {
                throw LiveInsertionTest.Failure("Pipeline language/delivery mismatch: \(item.language), \(String(describing: item.delivery))")
            }
            let inserted = item.text + ((item.text.last.map { ".!?。！？".contains($0) } ?? false) ? " " : "")
            let editor = try fixture.command("snapshot")
            guard editor["original"] == "Before \(inserted) tail",
                  editor["other"] == "Other field", editor["otherWindow"] == "Other window" else {
                throw LiveInsertionTest.Failure("Incorrect original-field paste or changed other field")
            }
            print("PASS engine pipeline \(index + 1): \(test.0.rawValue) -> \(test.2), ASR, History, original-field clipboard delivery")
            if CommandLine.arguments.contains("--node-click") {
                _ = try fixture.command("reset")
                _ = try fixture.command("focusOriginal")
                FloatingNodeController.shared.show(engine: engine)
                defer { FloatingNodeController.shared.hide() }
                guard let panel = NSApp.windows.first(where: {$0.title == "Dictator-md Floating Node"}) else { throw LiveInsertionTest.Failure("Node missing") }
                let top = NSScreen.screens[0].frame.maxY
                func post(_ type: CGEventType, _ pt: CGPoint) {
                    CGEvent(mouseEventSource: nil, mouseType: type, mouseCursorPosition: pt, mouseButton: .left)?.post(tap: .cghidEventTap)
                }
                post(.mouseMoved, CGPoint(x: panel.frame.midX, y: top-panel.frame.midY))
                try await Task.sleep(nanoseconds: 650_000_000)
                func attr(_ e: AXUIElement, _ key: String) -> CFTypeRef? {
                    var v: CFTypeRef?
                    AXUIElementCopyAttributeValue(e,key as CFString,&v)
                    return v
                }
                func button(_ e: AXUIElement, _ depth: Int) -> AXUIElement? {
                    if attr(e,"AXDescription") as? String == "Paste last transcript" || attr(e,"AXTitle") as? String == "Paste last transcript" { return e }
                    guard depth < 15 else {return nil}
                    for child in attr(e,"AXChildren") as? [AXUIElement] ?? [] { if let found = button(child,depth+1) {return found} }
                    return nil
                }
                guard let hit = button(AXUIElementCreateApplication(getpid()),0), let origin = attr(hit,"AXPosition"), let size = attr(hit,"AXSize") else { throw LiveInsertionTest.Failure("Expanded recovery control not found") }
                var p = CGPoint.zero, s = CGSize.zero
                AXValueGetValue(origin as! AXValue,.cgPoint,&p)
                AXValueGetValue(size as! AXValue,.cgSize,&s)
                let center = CGPoint(x:p.x+s.width/2,y:p.y+s.height/2)
                post(.mouseMoved,center); post(.leftMouseDown,center); post(.leftMouseUp,center)
                for _ in 0..<40 {
                    try await Task.sleep(nanoseconds: 100_000_000)
                    if try fixture.command("snapshot")["original"] == "Before \(inserted) tail" {print("PASS physical recovery click and exact editor readback"); return}
                }
                throw LiveInsertionTest.Failure("Physical click did not deliver exact text")
            }
        }
        print("All four full engine-to-editor pipeline checks passed; personal History untouched.")
    }

    @MainActor private static func waitForPreview(_ engine: DictationEngine) async throws {
        for _ in 0..<1200 {
            if engine.state == .preview { return }
            precondition(engine.state == .processing, "Unexpected delivery or idle transition")
            try await Task.sleep(nanoseconds: 100_000_000)
        }
        fatalError("Recognition timed out")
    }

    private static func audio(_ name: String) throws -> [Float] {
        let file = try AVAudioFile(forReading: URL(fileURLWithPath: CommandLine.arguments[2]).appendingPathComponent(name))
        let buffer = AVAudioPCMBuffer(pcmFormat: file.processingFormat, frameCapacity: AVAudioFrameCount(file.length))!
        try file.read(into: buffer)
        return Array(UnsafeBufferPointer(start: buffer.floatChannelData![0], count: Int(buffer.frameLength)))
    }
}
