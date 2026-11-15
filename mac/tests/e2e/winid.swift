// winid <owner name>: prints "<windowNumber> <pid> <w> <h> <x> <y>" for each on-screen
// normal window of that app, so tests can screenshot only the app's own window.
import CoreGraphics
import Foundation
let owner = CommandLine.arguments[1]
let list = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as! [[String: Any]]
for w in list where (w[kCGWindowOwnerName as String] as? String) == owner && (w[kCGWindowLayer as String] as? Int) == 0 {
  let b = w[kCGWindowBounds as String] as! [String: Any]
  print(w[kCGWindowNumber as String]!, w[kCGWindowOwnerPID as String]!, b["Width"]!, b["Height"]!, b["X"]!, b["Y"]!)
}
