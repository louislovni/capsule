import Foundation

/// Capsule's co-op relay (relay/ in the repository, a Cloudflare Worker): players far apart reach each other's device
/// through it, and a 6-character code stands for a device's key while pairing. It only moves bytes; the link inside is
/// end-to-end encrypted.
enum Relay {
    /// Where it runs; nil in a build without one (then co-op is Wi-Fi only).
    static let base: URL? = {
        let configured = (Bundle.main.object(forInfoDictionaryKey: "CapsuleRelayURL") as? String) ?? ""
        return configured.isEmpty ? nil : URL(string: configured)
    }()

    enum Failure: Error { case unknownCode, server }

    static func socketURL(_ path: String) -> URL? {
        guard let base = base, var parts = URLComponents(url: base, resolvingAgainstBaseURL: false) else { return nil }
        parts.scheme = parts.scheme == "http" ? "ws" : "wss"
        parts.path = "/" + path
        return parts.url
    }

    static func makeCode(key: String) async throws -> String {
        guard let base = base else { throw Failure.server }
        var request = URLRequest(url: base.appendingPathComponent("code"))
        request.httpMethod = "POST"
        request.setValue("application/json", forHTTPHeaderField: "Content-Type")
        request.httpBody = try JSONSerialization.data(withJSONObject: ["key": key])
        request.timeoutInterval = 10
        let (data, response) = try await URLSession.shared.data(for: request)
        guard (response as? HTTPURLResponse)?.statusCode == 200,
              let object = try JSONSerialization.jsonObject(with: data) as? [String: Any],
              let code = object["code"] as? String else { throw Failure.server }
        return code
    }

    static func key(for code: String) async throws -> String {
        let clean = code.uppercased().filter { $0.isLetter || $0.isNumber }
        guard let base = base, !clean.isEmpty else { throw Failure.unknownCode }
        var request = URLRequest(url: base.appendingPathComponent("code").appendingPathComponent(clean))
        request.timeoutInterval = 10
        let (data, response) = try await URLSession.shared.data(for: request)
        let status = (response as? HTTPURLResponse)?.statusCode ?? 0
        if status == 404 { throw Failure.unknownCode }
        guard status == 200, let object = try JSONSerialization.jsonObject(with: data) as? [String: Any],
              let key = object["key"] as? String, key.count == 64 else { throw Failure.server }
        return key
    }
}

/// The relay session's delegate: which WebSocket opened, which ended.
final class RelayEvents: NSObject, URLSessionWebSocketDelegate {
    var opened: ((URLSessionWebSocketTask) -> Void)?
    var completed: ((URLSessionTask, Error?) -> Void)?

    func urlSession(_ session: URLSession, webSocketTask: URLSessionWebSocketTask, didOpenWithProtocol protocol: String?) {
        opened?(webSocketTask)
    }

    func urlSession(_ session: URLSession, task: URLSessionTask, didCompleteWithError error: Error?) {
        completed?(task, error)
    }
}
