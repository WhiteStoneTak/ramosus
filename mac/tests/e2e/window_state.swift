// Read-only diagnostics, including hidden/off-screen windows, for one test PID.
import Cocoa
import CoreGraphics

let pid = pid_t(CommandLine.arguments[1])!
let app = NSRunningApplication(processIdentifier: pid)
let windows = (CGWindowListCopyWindowInfo(.optionAll, kCGNullWindowID)
    as? [[String: Any]] ?? []).filter {
    ($0[kCGWindowOwnerPID as String] as? Int) == Int(pid)
}
let state: [String: Any] = [
    "pid": Int(pid),
    "hidden": app?.isHidden ?? false,
    "active": app?.isActive ?? false,
    "terminated": app?.isTerminated ?? true,
    "frontmostPid": Int(NSWorkspace.shared.frontmostApplication?.processIdentifier ?? 0),
    "windows": windows
]
let data = try JSONSerialization.data(withJSONObject: state, options: [.prettyPrinted, .sortedKeys])
print(String(data: data, encoding: .utf8)!)
