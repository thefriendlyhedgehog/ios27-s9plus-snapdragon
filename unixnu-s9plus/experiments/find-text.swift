// find-text PNG PHRASE...: where each PHRASE is in a screenshot (centre, 0..1 from the top left). Text that contains none of them is never
// printed, only counted, so a page with private text on it (Settings' network list) can be driven by phrases known beforehand.
import Vision
import AppKit
let a = CommandLine.arguments
guard a.count > 2, let i = NSImage(contentsOfFile: a[1]), let c = i.cgImage(forProposedRect: nil, context: nil, hints: nil) else { exit(2) }
let r = VNRecognizeTextRequest(); r.recognitionLevel = .accurate; r.usesLanguageCorrection = false
try VNImageRequestHandler(cgImage: c).perform([r])
var other = 0
for o in r.results ?? [] {
  let s = o.topCandidates(1).first?.string ?? ""
  let hits = a[2...].filter { s.localizedCaseInsensitiveContains($0) }
  if hits.isEmpty { other += 1; continue }
  for h in hits { print(String(format: "%.3f %.3f %@", o.boundingBox.midX, 1 - o.boundingBox.midY, h)) }
}
print("other lines: \(other)")
