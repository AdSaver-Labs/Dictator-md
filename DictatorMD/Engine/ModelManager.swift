import Foundation

final class ModelManager: ObservableObject, @unchecked Sendable {
    static nonisolated(unsafe) let shared = ModelManager()

    @Published var isDownloading = false
    @Published var downloadProgress: Double = 0
    @Published var downloadError: String?

    private let fileManager = FileManager.default

    struct ModelInfo: Identifiable {
        let name: String
        let fileName: String
        let size: String
        let speed: String
        let accuracy: String
        let url: URL
        let isQuantized: Bool

        var id: String { fileName }
        var isEnglishOnly: Bool { fileName.contains(".en") }
        var isMultilingual: Bool { !isEnglishOnly && fileName != Self.vadSilero.fileName }

        // Full precision models
        static let base = ModelInfo(
            name: "Base (Multilingual)", fileName: "ggml-base.bin",
            size: "142 MB", speed: "Fastest", accuracy: "Good",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.bin")!,
            isQuantized: false
        )
        static let small = ModelInfo(
            name: "Small (Multilingual)", fileName: "ggml-small.bin",
            size: "466 MB", speed: "Balanced", accuracy: "Better",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.bin")!,
            isQuantized: false
        )
        static let medium = ModelInfo(
            name: "Medium (Multilingual)", fileName: "ggml-medium.bin",
            size: "1.5 GB", speed: "Slower", accuracy: "Best",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium.bin")!,
            isQuantized: false
        )
        static let largeV3 = ModelInfo(
            name: "Whisper Large v3 (Multilingual)", fileName: "ggml-large-v3.bin",
            size: "3.1 GB", speed: "Slower", accuracy: "Multilingual",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/5359861c739e955e79d9a303bcbc70fb988958b1/ggml-large-v3.bin")!,
            isQuantized: false
        )
        static let baseEn = ModelInfo(
            name: "Base (English)", fileName: "ggml-base.en.bin",
            size: "142 MB", speed: "Fastest", accuracy: "Good",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.en.bin")!,
            isQuantized: false
        )
        static let smallEn = ModelInfo(
            name: "Small (English)", fileName: "ggml-small.en.bin",
            size: "466 MB", speed: "Balanced", accuracy: "Better",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.en.bin")!,
            isQuantized: false
        )
        static let mediumEn = ModelInfo(
            name: "Medium (English)", fileName: "ggml-medium.en.bin",
            size: "1.5 GB", speed: "Slower", accuracy: "Best",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium.en.bin")!,
            isQuantized: false
        )

        // Quantized models — smaller + faster with near-identical accuracy
        static let baseQ5 = ModelInfo(
            name: "Base Q5 (Multilingual)", fileName: "ggml-base-q5_1.bin",
            size: "57 MB", speed: "Fastest", accuracy: "Good",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base-q5_1.bin")!,
            isQuantized: true
        )
        static let smallQ5 = ModelInfo(
            name: "Small Q5 (Multilingual)", fileName: "ggml-small-q5_1.bin",
            size: "181 MB", speed: "Fast", accuracy: "Better",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small-q5_1.bin")!,
            isQuantized: true
        )
        static let mediumQ5 = ModelInfo(
            name: "Medium Q5 (Multilingual)", fileName: "ggml-medium-q5_0.bin",
            size: "515 MB", speed: "Balanced", accuracy: "Best",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium-q5_0.bin")!,
            isQuantized: true
        )
        static let baseEnQ5 = ModelInfo(
            name: "Base Q5 (English)", fileName: "ggml-base.en-q5_1.bin",
            size: "57 MB", speed: "Fastest", accuracy: "Good",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-base.en-q5_1.bin")!,
            isQuantized: true
        )
        static let smallEnQ5 = ModelInfo(
            name: "Small Q5 (English)", fileName: "ggml-small.en-q5_1.bin",
            size: "181 MB", speed: "Fast", accuracy: "Better",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-small.en-q5_1.bin")!,
            isQuantized: true
        )
        static let mediumEnQ5 = ModelInfo(
            name: "Medium Q5 (English)", fileName: "ggml-medium.en-q5_0.bin",
            size: "515 MB", speed: "Balanced", accuracy: "Best",
            url: URL(string: "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-medium.en-q5_0.bin")!,
            isQuantized: true
        )

        // VAD model
        static let vadSilero = ModelInfo(
            name: "Silero VAD v5", fileName: "ggml-silero-v5.1.2.bin",
            size: "2 MB", speed: "", accuracy: "",
            url: URL(string: "https://huggingface.co/ggml-org/whisper-vad/resolve/main/ggml-silero-v5.1.2.bin")!,
            isQuantized: false
        )

        static let all: [ModelInfo] = [
            baseQ5, smallQ5, mediumQ5,
            baseEnQ5, smallEnQ5, mediumEnQ5,
            base, small, medium, largeV3,
            baseEn, smallEn, mediumEn
        ]
        static let recommended: [ModelInfo] = [baseQ5, smallQ5, mediumQ5, smallEnQ5]
    }

    var modelsDirectory: URL {
        AppPaths.supportSubdirectory("Models")
    }

    func activeModelInfo(for language: AppSettings.DictationLanguage = AppSettings.shared.dictationLanguage) -> ModelInfo? {
        let selectedModel = AppSettings.shared.selectedModel
        let selectedInfo = ModelInfo.all.first { $0.fileName == "ggml-\(selectedModel).bin" }
            ?? ModelInfo.all.first { $0.fileName.contains(selectedModel) }

        let downloaded = downloadedModels()
        let downloadedSelected = selectedInfo.flatMap { info in
            downloaded.first { $0.fileName == info.fileName }
        }

        if downloadedSelected?.id == ModelInfo.largeV3.id { return downloadedSelected }
        switch language {
        case .english:
            return downloadedSelected
                ?? downloaded.first { $0.fileName == ModelInfo.smallEnQ5.fileName }
                ?? downloaded.first { $0.fileName == ModelInfo.smallQ5.fileName }
                ?? downloaded.first
        case .auto:
            return bestDownloadedMultilingual(from: downloaded)
                ?? downloadedSelected
                ?? downloaded.first
        case .bulgarian:
            // Bulgarian quality depends on a multilingual model. Prefer the strongest
            // downloaded multilingual checkpoint instead of an English-only selection.
            return bestDownloadedMultilingual(from: downloaded)
                ?? downloadedSelected
                ?? downloaded.first
        }
    }

    func activeModelPath() -> String? {
        activeModelPath(for: AppSettings.shared.dictationLanguage)
    }

    func activeModelPath(for language: AppSettings.DictationLanguage) -> String? {
        guard let info = activeModelInfo(for: language) else { return nil }
        let path = modelsDirectory.appendingPathComponent(info.fileName).path
        return fileManager.fileExists(atPath: path) ? path : nil
    }

    func bestDownloadedMultilingual(from downloaded: [ModelInfo]? = nil) -> ModelInfo? {
        let downloaded = downloaded ?? downloadedModels()
        let preferredOrder = [
            ModelInfo.medium.fileName,
            ModelInfo.mediumQ5.fileName,
            ModelInfo.small.fileName,
            ModelInfo.smallQ5.fileName,
            ModelInfo.base.fileName,
            ModelInfo.baseQ5.fileName
        ]
        return preferredOrder.compactMap { fileName in
            downloaded.first { $0.fileName == fileName }
        }.first
    }

    func vadModelPath() -> String? {
        let path = modelsDirectory.appendingPathComponent(ModelInfo.vadSilero.fileName).path
        return fileManager.fileExists(atPath: path) ? path : nil
    }

    func isModelDownloaded(_ model: ModelInfo) -> Bool {
        fileManager.fileExists(atPath: modelsDirectory.appendingPathComponent(model.fileName).path)
    }

    func downloadedModels() -> [ModelInfo] {
        ModelInfo.all.filter { isModelDownloaded($0) }
    }

    func downloadModel(_ model: ModelInfo) async throws {
        // Prevent concurrent downloads
        let alreadyDownloading = await MainActor.run { isDownloading }
        guard !alreadyDownloading else { return }

        await MainActor.run {
            isDownloading = true
            downloadProgress = 0
            downloadError = nil
        }

        let destination = modelsDirectory.appendingPathComponent(model.fileName)

        do {
            let (tempURL, _) = try await URLSession.shared.download(from: model.url, delegate: DownloadDelegate { progress in
                Task { @MainActor in
                    self.downloadProgress = progress
                }
            })

            try? fileManager.removeItem(at: destination)
            try fileManager.moveItem(at: tempURL, to: destination)

            await MainActor.run {
                isDownloading = false
                downloadProgress = 1.0
            }
        } catch {
            await MainActor.run {
                isDownloading = false
                downloadError = error.localizedDescription
            }
            throw error
        }
    }

    func deleteModel(_ model: ModelInfo) throws {
        let path = modelsDirectory.appendingPathComponent(model.fileName)
        try fileManager.removeItem(at: path)
    }
}

private final class DownloadDelegate: NSObject, URLSessionDownloadDelegate {
    let progressHandler: (Double) -> Void

    init(progressHandler: @escaping (Double) -> Void) {
        self.progressHandler = progressHandler
    }

    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didFinishDownloadingTo location: URL) {}

    func urlSession(_ session: URLSession, downloadTask: URLSessionDownloadTask, didWriteData bytesWritten: Int64, totalBytesWritten: Int64, totalBytesExpectedToWrite: Int64) {
        guard totalBytesExpectedToWrite > 0 else { return }
        progressHandler(Double(totalBytesWritten) / Double(totalBytesExpectedToWrite))
    }
}
