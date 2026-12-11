import AppKit

// Separate editor process; reads only the state of the configured key and its own field.
final class TimingEditor: NSTextView {
    let names = ["Warm-up", "English", "Bulgarian", "Mixed"]
    let prompts = ["Testing the microphone before the timing run.", "Please check the project notes and send me an update.", "Днес в Благоевград обсъдихме проекта и следващите задачи.", "Помолих Hermes да провери PostgreSQL и да качи промените в GitHub."]
    var index = 0, down = false, release: TimeInterval?, before = ""
    let key = CGKeyCode(CommandLine.arguments.dropFirst().first.flatMap(UInt16.init) ?? 61)
    func tick() {
        let held = CGEventSource.keyState(.combinedSessionState,key:key)
        if down && !held { release = ProcessInfo.processInfo.systemUptime }
        if !down && held { before = string; release = nil }
        down = held
        if release != nil && string != before { needsDisplay = true }
    }
    override func draw(_ dirtyRect: NSRect) {
        super.draw(dirtyRect)
        guard let start = release, string != before, !string.isEmpty else { return }
        release = nil
        print("TIMING \(names[index]) ms \(Int((ProcessInfo.processInfo.systemUptime-start)*1000))");fflush(stdout)
        index += 1
        if index == names.count { DispatchQueue.main.async { NSApp.terminate(nil) } }
        else { window?.title = names[index] + ": " + prompts[index] }
    }
}
let app = NSApplication.shared
app.setActivationPolicy(.regular)
let window = NSWindow(contentRect:NSRect(x:0,y:0,width:900,height:230),styleMask:[.titled,.closable,.resizable],backing:.buffered,defer:false)
let editor = TimingEditor(frame:window.contentView!.bounds)
editor.autoresizingMask = [.width,.height]
window.contentView = editor
window.title = editor.names[0] + ": " + editor.prompts[0]
window.center();window.makeKeyAndOrderFront(nil);window.makeFirstResponder(editor);app.activate(ignoringOtherApps:true)
let timer = Timer.scheduledTimer(withTimeInterval:0.005,repeats:true){_ in editor.tick()}
app.run()
