import Foundation
import Observation
import Cocoa

enum DictationState: String {
    case idle
    case recording
    case processing
    case preview
    case typing
}

@Observable
final class DictationEngine {
    enum Trial: String, CaseIterable { case normal = "Saved model", large = "Whisper Large v3", bg = "BGmASR · Bulgarian" }
    var nextTrial: Trial = .normal
    private var recordingTrial: Trial = .normal

    private static func runBulgarianTrial(_ samples: [Float]) throws -> String {
        let lab = AppPaths.supportSubdirectory("ModelLab")
        let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: false, attributes: [.posixPermissions: 0o700])
        defer { try? FileManager.default.removeItem(at: directory) }
        let input = directory.appendingPathComponent("audio.f32"), output = directory.appendingPathComponent("text")
        try samples.withUnsafeBytes { try Data($0).write(to: input) }
        let task = Process()
        task.executableURL = lab.appendingPathComponent("runtime/bin/python")
        task.arguments = ["-c", """
        import sys, pathlib, os
        os.environ.update(HF_HUB_OFFLINE='1',TRANSFORMERS_OFFLINE='1')
        sys.path.insert(0,str(pathlib.Path(sys.argv[1])/'bgmasr'))
        import numpy as np
        from bgmasr import BgASR
        model=BgASR.from_pretrained(str(pathlib.Path(sys.argv[1])/'bgmasr'), device='cpu')
        pathlib.Path(sys.argv[3]).write_text(model.transcribe(np.fromfile(sys.argv[2],dtype='<f4'),sr=16000)['text'],encoding='utf-8')
        """,lab.path,input.path,output.path]
        try task.run();task.waitUntilExit()
        guard task.terminationStatus == 0 else { throw CocoaError(.executableRuntimeMismatch) }
        return try String(contentsOf: output, encoding: .utf8)
    }
    private(set) var state: DictationState = .idle
    private(set) var lastTranscription: String = ""
    private(set) var isModelLoaded: Bool = false
    private(set) var modelLoadError: String?
    private(set) var userFacingError: String?
    private(set) var partialTranscription: String = ""
    var previewText: String = ""
    private(set) var languageReviewMessage: String?
    var canRetryPreviewLanguage: Bool { pendingLanguageAudio?.samples() != nil }
    func shouldPresentReviewSheet(floatingNodeEnabled: Bool) -> Bool {
        state == .preview && (!floatingNodeEnabled || languageReviewMessage != nil)
    }
    private(set) var canUndoLastInsertion = false

    /// True while the user is holding the hotkey but the toggle-mode threshold hasn't yet fired.
    /// Drives the menu bar hold indicator.
    private(set) var isHoldingForToggle: Bool = false

    private var whisperBridge: WhisperBridge?
    private var loadedModelPath: String?
    private let audioCapture = AudioCapture()
    private let textInjector = TextInjector()
    private let soundFeedback = SoundFeedback()
    private var hotkeyMonitor: HotkeyMonitor?

    private let minRecordingDuration: TimeInterval = 0.3
    private var recordingStartTime: Date?
    private var recordingLanguage: AppSettings.DictationLanguage = .auto
    private var insertionTargetApp: NSRunningApplication?
    private var insertionTarget: InsertionTarget?
    private var pendingPreviewTarget: InsertionTarget?
    private var pendingPreviewLanguage: AppSettings.DictationLanguage?
    private var pendingPreviewAudioDuration: Double = 0
    private var pendingPreviewCleanupCutCount: Int = 0
    private var pendingPreviewRawText: String?
    private var pendingLanguageAudio: LanguageReviewAudio?
    private var languageReviewExpiryTimer: Timer?
    private var operationID = UUID()
    private var operationGate = DictationOperationGate()
    private var escapeMonitor: Any?
    private var localEscapeMonitor: Any?

    private var accessibilityPoller: Timer?

    /// Pending toggle-mode hold timer. Cancelled if the user releases the key
    /// before the threshold; cleared after firing.
    private var holdWorkItem: DispatchWorkItem?
    private var lastUIStartAt: Date?

    private enum ActiveRecordingMode {
        case pushHold
        case doubleTapToggle
    }

    private var activeRecordingMode: ActiveRecordingMode?
    private var pendingPushHoldStart: DispatchWorkItem?
    private var hotkeyDownAt: Date?
    private var lastQuickTapAt: Date?
    private var ignoreNextPushKeyUp = false

    private let pushHoldStartDelay: TimeInterval = 0.16
    private let quickTapMaxDuration: TimeInterval = 0.24
    private let doubleTapInterval: TimeInterval = 0.42

    #if LANGUAGE_REVIEW_TESTING
    // Test-only entry points skip microphones, global hooks, windows and delivery.
    init(testBridge: WhisperBridge) {
        whisperBridge = testBridge
        isModelLoaded = true
    }

    func testTranscribe(_ audio: [Float], language: AppSettings.DictationLanguage, forcePreview: Bool, target: InsertionTarget? = nil) {
        operationGate = DictationOperationGate()
        operationID = UUID()
        transcribeCapturedAudio(audio, language: language, target: target, forcePreview: forcePreview)
    }

    func testExpireReviewAudio() { expireLanguageReviewAudio() }
    #endif

    init() {
        let axTrusted = AXIsProcessTrusted()
        fputs("[DictationEngine] Init. Accessibility: \(axTrusted)\n", stderr)
        DebugLog.shared.clear()
        DebugLog.shared.log("[DictationEngine] init AX=\(axTrusted) log=\(DebugLog.shared.path)")
        setupHotkeyMonitor()
        hotkeyMonitor?.start()
        PermissionManager.shared.checkPermissions()
        loadModelAsync()
        installEscapeMonitor()
        LaunchAtLoginHelper.reconcile()

        if !axTrusted {
            startAccessibilityPoller()
        }
    }

    deinit {
        languageReviewExpiryTimer?.invalidate()
        if let escapeMonitor { NSEvent.removeMonitor(escapeMonitor) }
        if let localEscapeMonitor { NSEvent.removeMonitor(localEscapeMonitor) }
    }

    private func startAccessibilityPoller() {
        accessibilityPoller?.invalidate()
        let timer = Timer(timeInterval: 1.0, repeats: true) { [weak self] timer in
            if AXIsProcessTrusted() {
                fputs("[DictationEngine] Accessibility granted! Restarting hotkey monitor.\n", stderr)
                timer.invalidate()
                self?.accessibilityPoller = nil
                self?.restartHotkeyMonitor()
            }
        }
        RunLoop.main.add(timer, forMode: .common)
        accessibilityPoller = timer
    }

    func restartHotkeyMonitor() {
        cancelPendingHotkeyActions()
        hotkeyMonitor?.stop()
        setupHotkeyMonitor()
        hotkeyMonitor?.start()
    }

    // MARK: - Model Loading

    private func loadModelAsync() {
        Task.detached(priority: .userInitiated) { [weak self] in
            guard let self else { return }
            do {
                let language = AppSettings.shared.dictationLanguage
                let modelPath = ModelManager.shared.activeModelPath(for: language)
                guard let modelPath else {
                    await MainActor.run {
                        self.modelLoadError = "No model found. Open Settings to download a model."
                    }
                    return
                }
                let bridge = try WhisperBridge(modelPath: modelPath)

                // Pre-warm GPU: JIT-compile Metal shaders with a tiny dummy inference
                bridge.warmup()

                await MainActor.run {
                    self.whisperBridge = bridge
                    self.loadedModelPath = modelPath
                    self.isModelLoaded = true
                    self.modelLoadError = nil
                    DebugLog.shared.log("[DictationEngine] modelLoaded path=\(modelPath) language=\(language.whisperCode)")
                }
            } catch {
                await MainActor.run {
                    self.modelLoadError = "Failed to load model: \(error.localizedDescription)"
                    DebugLog.shared.log("[DictationEngine] modelLoadFailed error=\(error.localizedDescription)")
                }
            }
        }
    }

    func reloadModel() {
        // Model/language edits during a recording take effect on the next start.
        // Keep the current operation's decoder alive until its work is finished.
        guard state == .idle else {
            DebugLog.shared.log("[DictationEngine] model reload deferred until idle")
            return
        }
        isModelLoaded = false
        modelLoadError = nil
        whisperBridge = nil
        loadedModelPath = nil
        loadModelAsync()
    }

    // MARK: - Hotkey

    private func setupHotkeyMonitor() {
        hotkeyMonitor = HotkeyMonitor(
            onKeyDown: { [weak self] in self?.handleKeyDown() },
            onKeyUp: { [weak self] in self?.handleKeyUp() }
        )
    }

    func startMonitoring() {
        hotkeyMonitor?.start()
    }

    func stopMonitoring() {
        cancelPendingHotkeyActions()
        hotkeyMonitor?.stop()
    }

    func toggleDictationFromUI() {
        DebugLog.shared.log("[DictationEngine] toggleFromUI state=\(state.rawValue)")
        switch state {
        case .idle:
            lastUIStartAt = Date()
            startRecording()
        case .recording:
            if let lastUIStartAt, Date().timeIntervalSince(lastUIStartAt) < 0.7 {
                return
            }
            self.lastUIStartAt = nil
            stopRecordingAndTranscribe()
        case .processing, .preview, .typing:
            break
        }
    }

    func startDictationFromUI() {
        lastUIStartAt = Date()
        startRecording()
    }

    func stopDictationFromUI() {
        lastUIStartAt = nil
        stopRecordingAndTranscribe()
    }

    // MARK: - Hotkey Mode Dispatch

    private func handleKeyDown() {
        DebugLog.shared.log("[DictationEngine] handleKeyDown mode=\(AppSettings.shared.hotkeyMode.rawValue) state=\(state.rawValue)")
        switch AppSettings.shared.hotkeyMode {
        case .pushToTalk:
            handlePushToTalkKeyDown()
        case .toggle:
            scheduleToggleAction()
        }
    }

    private func handleKeyUp() {
        DebugLog.shared.log("[DictationEngine] handleKeyUp mode=\(AppSettings.shared.hotkeyMode.rawValue) state=\(state.rawValue)")
        switch AppSettings.shared.hotkeyMode {
        case .pushToTalk:
            handlePushToTalkKeyUp()
        case .toggle:
            cancelPendingToggle()
        }
    }

    private func handlePushToTalkKeyDown() {
        let now = Date()
        hotkeyDownAt = now

        if activeRecordingMode == .doubleTapToggle, state == .recording {
            DebugLog.shared.log("[DictationEngine] doubleTapToggle stop")
            ignoreNextPushKeyUp = true
            activeRecordingMode = nil
            lastQuickTapAt = nil
            cancelPendingPushHoldStart()
            stopRecordingAndTranscribe()
            return
        }

        if let lastQuickTapAt, now.timeIntervalSince(lastQuickTapAt) <= doubleTapInterval {
            DebugLog.shared.log("[DictationEngine] doubleTapToggle start")
            ignoreNextPushKeyUp = true
            self.lastQuickTapAt = nil
            activeRecordingMode = .doubleTapToggle
            cancelPendingPushHoldStart()
            startRecording()
            return
        }

        cancelPendingPushHoldStart()
        let work = DispatchWorkItem { [weak self] in
            guard let self else { return }
            guard self.hotkeyDownAt == now else { return }
            guard AppSettings.shared.hotkeyMode == .pushToTalk else { return }
            guard self.state == .idle else { return }
            self.activeRecordingMode = .pushHold
            DebugLog.shared.log("[DictationEngine] pushHold start afterDelay=\(String(format: "%.2f", self.pushHoldStartDelay))")
            self.startRecording()
        }
        pendingPushHoldStart = work
        DispatchQueue.main.asyncAfter(deadline: .now() + pushHoldStartDelay, execute: work)
    }

    private func handlePushToTalkKeyUp() {
        let now = Date()
        let heldDuration = hotkeyDownAt.map { now.timeIntervalSince($0) } ?? 0
        hotkeyDownAt = nil

        if ignoreNextPushKeyUp {
            ignoreNextPushKeyUp = false
            DebugLog.shared.log("[DictationEngine] pushKeyUp ignored after doubleTap held=\(String(format: "%.2f", heldDuration))")
            return
        }

        cancelPendingPushHoldStart()

        if activeRecordingMode == .pushHold, state == .recording {
            DebugLog.shared.log("[DictationEngine] pushHold stop held=\(String(format: "%.2f", heldDuration))")
            activeRecordingMode = nil
            lastQuickTapAt = nil
            stopRecordingAndTranscribe()
            return
        }

        if activeRecordingMode == .doubleTapToggle {
            DebugLog.shared.log("[DictationEngine] doubleTapToggle keyUp keptRecording")
            return
        }

        if heldDuration <= quickTapMaxDuration {
            lastQuickTapAt = now
            DebugLog.shared.log("[DictationEngine] quickTap armed held=\(String(format: "%.2f", heldDuration))")
            DispatchQueue.main.asyncAfter(deadline: .now() + doubleTapInterval) { [weak self] in
                guard let self, self.lastQuickTapAt == now else { return }
                self.lastQuickTapAt = nil
                DebugLog.shared.log("[DictationEngine] quickTap expired")
            }
        } else {
            lastQuickTapAt = nil
            DebugLog.shared.log("[DictationEngine] pushKeyUp noRecording held=\(String(format: "%.2f", heldDuration))")
        }
    }

    /// Toggle mode: schedule a deferred start/stop after `toggleHoldDuration` seconds.
    /// If the user releases the key first, `cancelPendingToggle()` aborts the work item.
    private func scheduleToggleAction() {
        cancelPendingToggle()
        isHoldingForToggle = true
        // Capture the duration ONCE at schedule time. We pass this same value to the
        // trim path so the audio trimmed at stop matches what was actually waited out,
        // even if the slider value changes between schedule and stop.
        let duration = AppSettings.shared.toggleHoldDuration
        let work = DispatchWorkItem { [weak self] in
            guard let self else { return }
            self.isHoldingForToggle = false
            self.holdWorkItem = nil
            // Defensive: settings may have changed mid-hold.
            guard AppSettings.shared.hotkeyMode == .toggle else { return }
            switch self.state {
            case .idle:
                self.startRecording()
            case .recording:
                self.stopRecordingAndTranscribe(trimTrailingSeconds: duration)
            case .processing, .preview, .typing:
                // Silent no-op: app is busy, ignore the gesture.
                break
            }
        }
        holdWorkItem = work
        DispatchQueue.main.asyncAfter(deadline: .now() + duration, execute: work)
    }

    private func cancelPendingToggle() {
        holdWorkItem?.cancel()
        holdWorkItem = nil
        if isHoldingForToggle { isHoldingForToggle = false }
    }

    private func cancelPendingPushHoldStart() {
        pendingPushHoldStart?.cancel()
        pendingPushHoldStart = nil
    }

    private func cancelPendingHotkeyActions() {
        cancelPendingToggle()
        cancelPendingPushHoldStart()
        hotkeyDownAt = nil
        lastQuickTapAt = nil
        ignoreNextPushKeyUp = false
        activeRecordingMode = nil
    }

    // MARK: - Recording Flow

    private func startRecording() {
        guard state == .idle else {
            DebugLog.shared.log("[DictationEngine] startRecording ignored state=\(state.rawValue)")
            return
        }
        let language = AppSettings.shared.dictationLanguage
        if let requiredModelPath = ModelManager.shared.activeModelPath(for: language),
           loadedModelPath != requiredModelPath {
            DebugLog.shared.log("[DictationEngine] startRecording reloadModelForLanguage language=\(language.whisperCode) loaded=\(loadedModelPath ?? "nil") required=\(requiredModelPath)")
            userFacingError = "Loading the best local model for \(language.label). Try again in a moment."
            reloadModel()
            return
        }
        guard isModelLoaded else {
            DebugLog.shared.log("[DictationEngine] startRecording ignored modelLoaded=false error=\(modelLoadError ?? "nil")")
            userFacingError = modelLoadError ?? "The speech model is still loading."
            return
        }

        operationGate.cancel()
        operationGate = DictationOperationGate()
        operationID = UUID()
        userFacingError = nil
        partialTranscription = ""
        previewText = ""
        clearPendingPreview()
        canUndoLastInsertion = false
        insertionTarget = currentInsertionTarget()
        insertionTargetApp = insertionTarget?.app
        recordingLanguage = language
        DebugLog.shared.log("[DictationEngine] startRecording target=\(insertionTargetApp?.localizedName ?? "nil") bundle=\(insertionTargetApp?.bundleIdentifier ?? "nil")")
        state = .recording
        recordingStartTime = Date()
        soundFeedback.playStartSound()

        do {
            try audioCapture.startRecording()
            recordingTrial = nextTrial
            nextTrial = .normal
        } catch {
            fputs("[DictationEngine] Failed to start recording: \(error)\n", stderr)
            DebugLog.shared.log("[DictationEngine] startRecording failed error=\(error.localizedDescription)")
            insertionTarget = nil
            insertionTargetApp = nil
            state = .idle
            userFacingError = "Could not start the microphone. Check microphone permission and the selected input device."
        }
    }

    func cancelCurrentOperation() {
        guard state != .idle else { return }
        operationGate.cancel()
        operationID = UUID()
        cancelPendingHotkeyActions()
        if state == .recording {
            _ = audioCapture.stopRecording()
            soundFeedback.playStopSound()
        }
        partialTranscription = ""
        previewText = ""
        clearPendingPreview()
        insertionTarget = nil
        insertionTargetApp = nil
        userFacingError = state == .typing
            ? "Cancelled. If insertion had already started, check the destination. Your text remains in History."
            : "Dictation cancelled."
        state = .idle
        DebugLog.shared.log("[DictationEngine] operation cancelled")
    }

    func acceptPreview() {
        guard state == .preview else { return }
        let text = previewText.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !text.isEmpty else {
            cancelCurrentOperation()
            return
        }
        let target = pendingPreviewTarget
        let language = pendingPreviewLanguage ?? AppSettings.shared.dictationLanguage
        let audioDuration = pendingPreviewAudioDuration
        let cleanupCutCount = pendingPreviewCleanupCutCount
        let rawText = pendingPreviewRawText
        let gate = operationGate
        let currentOperationID = operationID
        state = .typing
        lastTranscription = text
        clearPendingPreview()
        let historyID = DictationMemory.shared.record(
            text: text,
            language: language,
            targetApp: target?.app,
            audioDuration: audioDuration,
            cleanupCutCount: cleanupCutCount,
            rawText: rawText
        )
        let injector = textInjector
        Task.detached(priority: .userInitiated) { [weak self] in
            let delivery = injector.insertWithDelivery(text: text, target: target, shouldProceed: { gate.isActive })
            DictationMemory.shared.recordDelivery(delivery, for: historyID)
            await MainActor.run { [weak self] in
                guard gate.isActive, self?.operationID == currentOperationID else { return }
                self?.userFacingError = Self.insertionMessage(for: delivery)
                self?.soundFeedback.playDoneSound()
                self?.state = .idle
            }
        }
    }

    func discardPreview() {
        clearPendingPreview()
        previewText = ""
        partialTranscription = ""
        userFacingError = "Preview discarded."
        state = .idle
    }

    func retryPreviewLanguage(_ language: AppSettings.DictationLanguage) {
        guard state == .preview, language != .auto else { return }
        guard let retained = pendingLanguageAudio, let audio = retained.samples() else {
            expireLanguageReviewAudio()
            return
        }
        let target = pendingPreviewTarget
        clearPendingPreview()
        operationGate.cancel()
        operationGate = DictationOperationGate()
        operationID = UUID()
        transcribeCapturedAudio(audio, language: language, target: target,
                                reviewAudio: retained, forcePreview: true)
    }

    private func retainLanguageReviewAudio(_ audio: [Float], previous: LanguageReviewAudio?, uncertain: Bool) {
        pendingLanguageAudio = previous ?? LanguageReviewAudio(audio)
        languageReviewMessage = uncertain
            ? "Auto could not confidently distinguish English from Bulgarian. Nothing has been pasted."
            : "Review this transcription before inserting it."
        guard let retained = pendingLanguageAudio, retained.samples() != nil else {
            expireLanguageReviewAudio()
            return
        }
        languageReviewExpiryTimer?.invalidate()
        let timer = Timer(timeInterval: max(0.01, retained.expiresAt.timeIntervalSinceNow), repeats: false) { [weak self] _ in
            self?.expireLanguageReviewAudio()
        }
        languageReviewExpiryTimer = timer
        RunLoop.main.add(timer, forMode: .common)
    }

    private func expireLanguageReviewAudio() {
        pendingLanguageAudio = nil
        languageReviewExpiryTimer?.invalidate()
        languageReviewExpiryTimer = nil
        languageReviewMessage = "Audio retry is unavailable or expired. You can still edit and insert the draft, or record again with EN or BG selected."
    }

    func undoLastInsertion() {
        userFacingError = "Automatic undo is unavailable because the destination may have changed. Your text is in History."
    }

    func pasteLastTranscript() {
        guard state == .idle, !lastTranscription.isEmpty else { return }
        let target = currentInsertionTarget()
        guard !target.isSecure, let app = target.app, app.isActive,
              app.processIdentifier != ProcessInfo.processInfo.processIdentifier else {
            userFacingError = "Select an editable field in another app first."
            return
        }
        let text = lastTranscription
        let injector = textInjector
        state = .typing
        Task.detached(priority: .userInitiated) { [weak self] in
            let delivery = injector.insertWithDelivery(text: text, target: target)
            await MainActor.run { [weak self] in
                self?.userFacingError = Self.insertionMessage(for: delivery)
                self?.state = .idle
            }
        }
    }

    func copyLastTranscription() {
        guard !lastTranscription.isEmpty else { return }
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(lastTranscription, forType: .string)
    }

    private static func insertionMessage(for delivery: InsertionDelivery) -> String? {
        switch delivery.outcome {
        case .confirmed: nil
        case .sentUnverified: "Paste sent but not confirmed. Check the destination before pasting again. Your text is in History and copied unless you copied something else."
        case .failed: "\(delivery.explanation) Your text is in History and copied unless you copied something else."
        }
    }

    private func clearPendingPreview() {
        pendingLanguageAudio = nil
        languageReviewExpiryTimer?.invalidate()
        languageReviewExpiryTimer = nil
        languageReviewMessage = nil
        pendingPreviewTarget = nil
        pendingPreviewLanguage = nil
        pendingPreviewAudioDuration = 0
        pendingPreviewCleanupCutCount = 0
        pendingPreviewRawText = nil
    }

    private func installEscapeMonitor() {
        escapeMonitor = NSEvent.addGlobalMonitorForEvents(matching: .keyDown) { [weak self] event in
            guard event.keyCode == 53, AppSettings.shared.escapeToCancelEnabled else { return }
            DispatchQueue.main.async { self?.cancelCurrentOperation() }
        }
        localEscapeMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { [weak self] event in
            guard event.keyCode == 53,
                  AppSettings.shared.escapeToCancelEnabled,
                  self?.state != .idle else {
                return event
            }
            self?.cancelCurrentOperation()
            return nil
        }
    }

    /// - Parameter trimTrailingSeconds: number of seconds to trim from the end of the audio
    ///   buffer before transcription. Used by toggle mode to discard the silent hold-to-stop
    ///   interval (otherwise Whisper hallucinates trailing punctuation/filler from the silence).
    ///   Push-to-talk passes 0.
    private func stopRecordingAndTranscribe(trimTrailingSeconds: TimeInterval = 0) {
        defer {
            // The detached operation (or its preview) owns the snapshot now.
            insertionTarget = nil
            insertionTargetApp = nil
        }
        guard state == .recording else {
            DebugLog.shared.log("[DictationEngine] stopRecording ignored state=\(state.rawValue)")
            return
        }

        let audioBuffer = audioCapture.stopRecording(trimTrailingSeconds: trimTrailingSeconds)
        soundFeedback.playStopSound()

        // Check minimum duration
        if let start = recordingStartTime,
           Date().timeIntervalSince(start) < minRecordingDuration {
            DebugLog.shared.log("[DictationEngine] dropped tooShort seconds=\(String(format: "%.2f", Date().timeIntervalSince(start)))")
            state = .idle
            return
        }

        guard !audioBuffer.isEmpty else {
            DebugLog.shared.log("[DictationEngine] dropped emptyAudioBuffer")
            state = .idle
            return
        }

        transcribeCapturedAudio(audioBuffer, language: recordingLanguage, target: insertionTarget)
    }

    private func transcribeCapturedAudio(
        _ audioBuffer: [Float],
        language: AppSettings.DictationLanguage,
        target: InsertionTarget?,
        reviewAudio: LanguageReviewAudio? = nil,
        forcePreview: Bool = false
    ) {
        let audioDuration = Double(audioBuffer.count) / 16000.0
        state = .processing
        partialTranscription = ""
        userFacingError = nil
        let currentOperationID = operationID
        let gate = operationGate

        let bridge = self.whisperBridge
        let trial = reviewAudio == nil ? recordingTrial : .normal
        // A language switch in the UI applies to the next recording, not audio
        // already captured with this operation's model and destination.
        let basePrompt = AppSettings.shared.vocabularyPrompt
        let customTerms = AppSettings.shared.customTerms
        let learnedTerms = DictationMemory.shared.topPromptTerms(for: language)
        let corrections = AppSettings.shared.personalCorrectionsEnabled ? PersonalCorrections.shared.items : []
        let recognitionRecheckEnabled = AppSettings.shared.recognitionRecheckEnabled
        let voiceEnergy = Self.voiceEnergy(audioBuffer)
        let prosody = AppSettings.shared.intonationFormattingEnabled ? ProsodyAnalyzer.analyze(audioBuffer) : nil
        if let prosody {
            DebugLog.shared.log("[DictationEngine] prosody \(prosody.debugSummary)")
        }
        let vocabulary = RecognitionVocabulary.Context(customTerms: customTerms,
            confirmedCorrections: corrections,
            learnedTerms: learnedTerms, basePrompt: basePrompt)
        let injector = self.textInjector
        let feedback = self.soundFeedback
        let targetApp = target?.app

        Task.detached(priority: .userInitiated) { [weak self] in
            func resetToIdle() async {
                await MainActor.run { [weak self] in
                    guard gate.isActive, self?.operationID == currentOperationID else { return }
                    feedback.playDoneSound()
                    self?.state = .idle
                }
            }

            guard let bridge else {
                await resetToIdle()
                return
            }

            guard gate.isActive else { return }

            let trialBridge: WhisperBridge
            do {
                trialBridge = trial == .large ? try WhisperBridge(modelPath: ModelManager.shared.modelsDirectory.appendingPathComponent("ggml-large-v3.bin").path) : bridge
            } catch {
                await resetToIdle()
                await MainActor.run { self?.userFacingError = "Whisper Large v3 could not be loaded." }
                return
            }
            var transcription: WhisperBridge.Transcription
            if trial == .bg {
                do { transcription = .init(text: try Self.runBulgarianTrial(audioBuffer), language: .bulgarian) }
                catch {
                    await resetToIdle()
                    await MainActor.run { self?.userFacingError = "BGmASR could not transcribe this recording." }
                    return
                }
            } else {
            transcription = trialBridge.transcribe(
                audioBuffer: audioBuffer,
                language: language,
                vocabulary: vocabulary,
                recheckUncertainSegments: recognitionRecheckEnabled,
                onSegment: AppSettings.shared.streamingPreviewEnabled ? { [weak self] segment in
                    Task { @MainActor in
                        guard let self, gate.isActive, self.operationID == currentOperationID else { return }
                        let separator = self.partialTranscription.isEmpty ? "" : " "
                        self.partialTranscription += separator + segment
                    }
                } : nil
            )
            }
            DebugLog.shared.log("[DictationEngine] firstTranscription length=\(transcription.text.count) language=\(transcription.language.whisperCode)")

            if trial != .bg, transcription.text.trimmingCharacters(in: .whitespacesAndNewlines).isEmpty, audioDuration >= 0.45 {
                if Self.shouldRetryWithoutVAD(voiceEnergy) {
                    fputs("[DictationEngine] Empty VAD result; retrying without VAD.\n", stderr)
                    DebugLog.shared.log("[DictationEngine] retryWithoutVAD audioDuration=\(String(format: "%.2f", audioDuration)) rms=\(String(format: "%.5f", voiceEnergy.rms)) peak=\(String(format: "%.5f", voiceEnergy.peak))")
                    transcription = trialBridge.transcribe(
                        audioBuffer: audioBuffer,
                        language: transcription.requiresLanguageReview ? language : transcription.language,
                        useVAD: false,
                        vocabulary: vocabulary,
                        recheckUncertainSegments: recognitionRecheckEnabled
                    )
                } else {
                    DebugLog.shared.log("[DictationEngine] skipRetryLowEnergy audioDuration=\(String(format: "%.2f", audioDuration)) rms=\(String(format: "%.5f", voiceEnergy.rms)) peak=\(String(format: "%.5f", voiceEnergy.peak))")
                }
            }

            let requiresLanguageReview = transcription.requiresLanguageReview
            if trial != .bg && Self.shouldRetryForLanguageViolation(transcription.text, language: transcription.language) {
                let fallbackLanguage = Self.fallbackLanguage(for: transcription.language)
                DebugLog.shared.log("[DictationEngine] retryLanguageViolation requested=\(language.whisperCode) fallback=\(fallbackLanguage.whisperCode)")
                transcription = trialBridge.transcribe(
                    audioBuffer: audioBuffer,
                    language: fallbackLanguage,
                    useVAD: false,
                    vocabulary: vocabulary,
                    recheckUncertainSegments: recognitionRecheckEnabled
                )
            }

            let detectedLanguage = transcription.language
            let rawText = transcription.text
            let outputStyle = AppSettings.shared.effectiveOutputStyle(for: target?.bundleIdentifier)
            let correctedText = TextCorrector.shared.correct(rawText, prosody: prosody, style: outputStyle, language: detectedLanguage, corrections: corrections)
            let fullText = Self.guardLanguageOutput(correctedText, language: detectedLanguage)
            let cleanupCutCount = DictationMemory.estimatedCleanupCutCount(raw: rawText, final: fullText)
            DebugLog.shared.log("[DictationEngine] finalText length=\(fullText.count)")

            guard gate.isActive,
                  await MainActor.run(body: { [weak self] in self?.operationID == currentOperationID }) else {
                DebugLog.shared.log("[DictationEngine] discarded cancelled transcription")
                return
            }

            if requiresLanguageReview || forcePreview || (!Self.isLikelySilenceHallucination(fullText, audioDuration: audioDuration) && !fullText.isEmpty) {
                if requiresLanguageReview || forcePreview || AppSettings.shared.previewBeforeInsert {
                    await MainActor.run { [weak self] in
                        guard let self, gate.isActive, self.operationID == currentOperationID else { return }
                        self.previewText = fullText
                        self.partialTranscription = fullText
                        self.pendingPreviewTarget = target
                        self.pendingPreviewLanguage = detectedLanguage
                        self.pendingPreviewAudioDuration = audioDuration
                        self.pendingPreviewCleanupCutCount = cleanupCutCount
                        self.pendingPreviewRawText = rawText
                        if requiresLanguageReview || forcePreview {
                            self.retainLanguageReviewAudio(audioBuffer, previous: reviewAudio, uncertain: requiresLanguageReview)
                        }
                        self.state = .preview
                        #if !LANGUAGE_REVIEW_TESTING
                        if AppSettings.shared.floatingNodeEnabled {
                            FloatingNodeController.shared.setPresentation(.preview)
                        }
                        if requiresLanguageReview || forcePreview || !AppSettings.shared.floatingNodeEnabled {
                            SettingsWindowController.shared.show(engine: self)
                        }
                        #endif
                    }
                    return
                }
                DebugLog.shared.log("[DictationEngine] insertingText target=\(targetApp?.localizedName ?? "nil")")
                let historyID: UUID? = await MainActor.run {
                    guard gate.isActive else { return nil }
                    return DictationMemory.shared.record(
                        text: fullText,
                        language: detectedLanguage,
                        targetApp: targetApp,
                        audioDuration: audioDuration,
                        cleanupCutCount: cleanupCutCount,
                        rawText: rawText
                    )
                }
                guard gate.isActive else { return }
                let delivery = injector.insertWithDelivery(text: fullText, target: target, shouldProceed: { gate.isActive })
                DictationMemory.shared.recordDelivery(delivery, for: historyID)
                DebugLog.shared.log("[DictationEngine] insertionResult outcome=\(delivery.outcome.rawValue)")
                await MainActor.run { [weak self] in
                    guard gate.isActive, self?.operationID == currentOperationID else { return }
                    self?.canUndoLastInsertion = false
                    self?.userFacingError = Self.insertionMessage(for: delivery)
                }
            } else {
                DebugLog.shared.log("[DictationEngine] insertionSkipped emptyOrSilence audioDuration=\(String(format: "%.2f", audioDuration))")
                await MainActor.run { [weak self] in
                    guard gate.isActive, self?.operationID == currentOperationID else { return }
                    self?.userFacingError = "No clear speech was detected."
                }
            }

            await MainActor.run { [weak self] in
                guard gate.isActive, self?.operationID == currentOperationID else { return }
                if !fullText.isEmpty {
                    self?.lastTranscription = fullText
                    self?.partialTranscription = ""
                }
            }

            await resetToIdle()
        }
    }

    private func currentInsertionTargetApp() -> NSRunningApplication? {
        FocusTracker.shared.currentTargetApp()
    }

    private func currentInsertionTarget() -> InsertionTarget {
        FocusTracker.shared.currentInsertionTarget()
    }

    private static func isLikelySilenceHallucination(_ text: String, audioDuration: Double) -> Bool {
        guard audioDuration < 1.0 else { return false }
        let normalized = text
            .trimmingCharacters(in: .whitespacesAndNewlines)
            .lowercased()
            .trimmingCharacters(in: .punctuationCharacters)
        return [
            "thank you",
            "thanks for watching",
            "please subscribe"
        ].contains(normalized)
    }

    private static func voiceEnergy(_ audioBuffer: [Float]) -> (rms: Double, peak: Float) {
        guard !audioBuffer.isEmpty else { return (0, 0) }

        var sumSquares = 0.0
        var maxPeak: Float = 0
        for sample in audioBuffer {
            sumSquares += Double(sample * sample)
            maxPeak = max(maxPeak, abs(sample))
        }

        return (sqrt(sumSquares / Double(audioBuffer.count)), maxPeak)
    }

    private static func shouldRetryWithoutVAD(_ energy: (rms: Double, peak: Float)) -> Bool {
        energy.rms >= 0.001 || energy.peak >= 0.006
    }

    private static func fallbackLanguage(for language: AppSettings.DictationLanguage) -> AppSettings.DictationLanguage {
        switch language {
        case .bulgarian:
            return .bulgarian
        case .english, .auto:
            return .english
        }
    }

    private static func shouldRetryForLanguageViolation(_ text: String, language: AppSettings.DictationLanguage) -> Bool {
        switch language {
        case .english:
            return containsCyrillic(text)
        case .auto, .bulgarian:
            return looksRussian(text)
        }
    }

    private static func guardLanguageOutput(_ text: String, language: AppSettings.DictationLanguage) -> String {
        switch language {
        case .english:
            if containsCyrillic(text) {
                DebugLog.shared.log("[DictationEngine] blockedCyrillicInEnglish")
                return ""
            }
        case .auto, .bulgarian:
            if looksRussian(text) {
                DebugLog.shared.log("[DictationEngine] blockedRussianLikeOutput language=\(language.whisperCode)")
                return ""
            }
        }
        return text
    }

    private static func containsCyrillic(_ text: String) -> Bool {
        text.unicodeScalars.contains { scalar in
            (0x0400...0x04FF).contains(Int(scalar.value))
        }
    }

    private static func looksRussian(_ text: String) -> Bool {
        let lowercased = text.lowercased()
        if lowercased.unicodeScalars.contains(where: { ["ы", "э", "ё"].contains(String($0)) }) {
            return true
        }

        let russianMarkers = [
            "мы", "вы", "для", "чтобы", "который", "которая", "которые",
            "должен", "должна", "сделайте", "внутри", "существует",
            "существуют", "анализируете", "представьте", "ставит"
        ]
        return russianMarkers.contains { marker in
            lowercased.range(of: "\\b\(marker)\\b", options: .regularExpression) != nil
        }
    }
}
