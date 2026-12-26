import Foundation

enum SessionLog {
    /// Reads the verification events written by WraithSpoofer.dylib. When pid is
    /// nil every line is considered (single launch per log file).
    static func evidence(pid: Int32?, logURL: URL) -> InjectionEvidence {
        var result = InjectionEvidence()
        guard let text = try? String(contentsOf: logURL, encoding: .utf8) else { return result }

        for rawLine in text.split(separator: "\n") {
            var fields: [String: String] = [:]
            for token in rawLine.split(separator: " ") {
                guard let eq = token.firstIndex(of: "=") else { continue }
                let key = String(token[..<eq])
                let value = String(token[token.index(after: eq)...])
                fields[key] = value
            }
            if let linePid = fields["pid"].flatMap({ Int32($0) }), let pid = pid, linePid != pid {
                continue
            }
            switch fields["event"] {
            case "rebind":
                if let patched = fields["patched"].flatMap({ Int($0) }) {
                    result.rebindPatched = patched
                }
            case "hit":
                if let kind = fields["kind"] {
                    result.hits.insert(kind)
                    if kind == "getifaddrs" {
                        result.macFrom = fields["orig"]
                        result.macTo = fields["value"]
                        result.macInterface = fields["if"]
                    }
                }
            default:
                break
            }
        }
        return result
    }
}
