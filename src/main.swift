import AppKit

let socketPath = ProcessInfo.processInfo.environment["FANBAR_SOCKET"] ?? "/var/run/fanbar.sock"

/// Sends one command to the helper. Returns nil when the helper is not running.
func ask(_ command: String) -> String? {
    let fd = socket(AF_UNIX, SOCK_STREAM, 0)
    guard fd >= 0 else { return nil }
    defer { close(fd) }
    var tv = timeval(tv_sec: 1, tv_usec: 0), on: Int32 = 1
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, socklen_t(MemoryLayout<timeval>.size))
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, socklen_t(MemoryLayout<timeval>.size))
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, socklen_t(MemoryLayout<Int32>.size))
    var addr = sockaddr_un()
    addr.sun_family = sa_family_t(AF_UNIX)
    guard socketPath.utf8.count < MemoryLayout.size(ofValue: addr.sun_path) else { return nil }
    withUnsafeMutableBytes(of: &addr.sun_path) { $0.copyBytes(from: socketPath.utf8) }
    let ok = withUnsafePointer(to: &addr) {
        $0.withMemoryRebound(to: sockaddr.self, capacity: 1) { connect(fd, $0, socklen_t(MemoryLayout<sockaddr_un>.size)) }
    }
    guard ok == 0 else { return nil }
    let line = Array((command + "\n").utf8)
    guard write(fd, line, line.count) == line.count else { return nil }
    var buf = [UInt8](repeating: 0, count: 512)
    let n = read(fd, &buf, buf.count)
    return n > 0 ? String(decoding: buf[0..<n], as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines) : nil
}

enum Choice: Equatable { case auto, fixed(Int), rule }

final class App: NSObject, NSApplicationDelegate {
    private let item = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
    private let queue = DispatchQueue(label: "helper")
    private let info = NSMenuItem(title: "Reading…", action: nil, keyEquivalent: "")
    private let note = NSMenuItem(title: "", action: nil, keyEquivalent: "")
    private let autoItem = NSMenuItem(title: "Automatic (macOS)", action: #selector(pickAuto), keyEquivalent: "")
    private let ruleItem = NSMenuItem(title: "", action: #selector(pickRule), keyEquivalent: "")
    private let fixedItem = NSMenuItem(title: "Fixed Speed", action: nil, keyEquivalent: "")
    private let startItem = NSMenuItem(title: "Speed Up From", action: nil, keyEquivalent: "")
    private let fullItem = NSMenuItem(title: "Full Speed At", action: nil, keyEquivalent: "")
    private let defaults = UserDefaults.standard
    private var choice = Choice.auto
    private var start: Int { defaults.integer(forKey: "start") }
    private var full: Int { defaults.integer(forKey: "full") }

    func applicationDidFinishLaunching(_ n: Notification) {
        if defaults.object(forKey: "rule") == nil, let old = UserDefaults(suiteName: "local.macminifan.app") {
            for key in ["start", "full", "rule"] {   // settings from before the rename, when it was Mac Mini Fan
                if let value = old.object(forKey: key) { defaults.set(value, forKey: key) }
            }
        }
        defaults.register(defaults: ["start": 75, "full": 90, "rule": false])
        if defaults.bool(forKey: "rule") { choice = .rule }   // a fixed speed is never restored on launch

        item.button?.image = NSImage(systemSymbolName: "fanblades", accessibilityDescription: "Fan")
        item.button?.imagePosition = .imageLeading
        item.button?.font = .monospacedDigitSystemFont(ofSize: NSFont.systemFontSize, weight: .regular)
        var limits = FanInfo()
        let fast = smc_read_fan(&limits) && limits.max > 5000   // MacBook Pro: 2317 to 6800; Mac mini: 1700 to 4499
        fixedItem.submenu = submenu(fast ? [2500, 3000, 4000, 5000, 6000, 6800] : [2000, 2500, 3000, 3500, 4000, 4450], #selector(pickFixed)) { "\($0) rpm" }
        startItem.submenu = submenu(Array(stride(from: 50, through: 85, by: 5)), #selector(pickStart)) { "\($0) °C" }
        fullItem.submenu = submenu([70, 75, 80, 85, 88, 90], #selector(pickFull)) { "\($0) °C" }

        let menu = NSMenu()
        menu.autoenablesItems = false
        for i in [info, note] { i.isEnabled = false }
        note.isHidden = true
        let quit = NSMenuItem(title: "Quit", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q")
        for i in [info, note, .separator(), autoItem, ruleItem, fixedItem, .separator(), startItem, fullItem, .separator(), quit] {
            menu.addItem(i)
        }
        for i in [autoItem, ruleItem] { i.target = self }
        item.menu = menu

        let timer = Timer(timeInterval: 2, repeats: true) { [weak self] _ in self?.refresh() }
        RunLoop.main.add(timer, forMode: .common)   // keeps updating while the menu is open
        refresh()
    }

    func applicationWillTerminate(_ n: Notification) { queue.sync { _ = ask("auto") } }

    private func submenu(_ values: [Int], _ action: Selector, _ title: (Int) -> String) -> NSMenu {
        let m = NSMenu()
        m.autoenablesItems = false
        for v in values {
            let i = NSMenuItem(title: title(v), action: action, keyEquivalent: "")
            i.tag = v
            i.target = self
            m.addItem(i)
        }
        return m
    }

    @objc private func pickAuto() { set(.auto) }
    @objc private func pickRule() { set(.rule) }
    @objc private func pickFixed(_ s: NSMenuItem) { set(.fixed(s.tag)) }
    @objc private func pickStart(_ s: NSMenuItem) {
        defaults.set(s.tag, forKey: "start")
        if full < s.tag + 5 { defaults.set(min(s.tag + 5, 90), forKey: "full") }
        refresh()
    }
    @objc private func pickFull(_ s: NSMenuItem) {
        defaults.set(s.tag, forKey: "full")
        if start > s.tag - 5 { defaults.set((s.tag - 5) / 5 * 5, forKey: "start") }
        refresh()
    }
    private func set(_ c: Choice) {
        choice = c
        defaults.set(c == .rule, forKey: "rule")
        refresh(userAction: true)
    }

    /// Sends the current choice every 2 s. The helper returns to Auto if these messages stop.
    private func refresh(userAction: Bool = false) {
        let command: String
        switch choice {
        case .auto: command = userAction ? "auto" : "status"
        case .fixed(let rpm): command = "fixed \(rpm)"
        case .rule: command = "curve \(start) \(full)"
        }
        queue.async {
            let reply = ask(command)
            var fan = FanInfo(), avg: Float = 0, peak: Float = 0
            let ok = smc_read_fan(&fan) && smc_read_temps(&avg, &peak)
            let left = Int(fan.rpm.0.rounded()), right = Int(fan.rpm.1.rounded())
            let rpm = fan.count > 1 ? "Fans \(left) / \(right) rpm" : "Fan \(left) rpm"
            DispatchQueue.main.async { self.show(reply, ok ? (Int(avg.rounded()), rpm) : nil) }
        }
    }

    private func show(_ reply: String?, _ now: (temp: Int, rpm: String)?) {
        item.button?.title = now.map { " \($0.temp)°" } ?? " –"
        info.title = now.map { "CPU \($0.temp) °C   ·   \($0.rpm)" } ?? "Cannot read the sensors"

        var f: [String: String] = [:]
        for p in (reply ?? "").split(separator: " ") {
            let kv = p.split(separator: "=", maxSplits: 1)
            if kv.count == 2 { f[String(kv[0])] = String(kv[1]) }
        }
        let messages = [
            "sensor-failure": "Sensor problem: macOS is controlling the fan",
            "write-rejected": "macOS refused the change: back on Automatic",
            "control-taken-back": "macOS or another app took the fan back",
            "could-not-restore-auto": "Could not return to Automatic. Restart the Mac",
        ]
        var text = ""
        if reply == nil { text = "Helper not running: run install.sh" }
        else if let r = reply, !r.hasPrefix("ok") { text = "Helper: \(r)" }
        else if let e = f["err"], e != "none" { text = messages[e] ?? e }
        else if f["overheat"] == "1" { text = "Very hot: running at full speed" }
        note.title = text
        note.isHidden = text.isEmpty

        let usable = reply != nil
        for i in [autoItem, ruleItem, fixedItem] { i.isEnabled = usable }
        autoItem.state = choice == .auto ? .on : .off
        ruleItem.state = choice == .rule ? .on : .off
        ruleItem.title = "Temperature Rule (\(start)–\(full) °C)"
        var rpm = 0
        if case .fixed(let r) = choice { rpm = r }
        fixedItem.state = rpm > 0 ? .on : .off
        fixedItem.submenu?.items.forEach { $0.state = $0.tag == rpm ? .on : .off }
        startItem.submenu?.items.forEach { $0.state = $0.tag == start ? .on : .off }
        fullItem.submenu?.items.forEach { $0.state = $0.tag == full ? .on : .off }
    }
}

let app = NSApplication.shared
let delegate = App()
app.delegate = delegate
app.setActivationPolicy(.accessory)
app.run()
