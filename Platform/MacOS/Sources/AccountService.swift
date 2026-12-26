import Foundation

enum AccountServiceError: LocalizedError {
    case invalidCookie
    case expiredCookie
    case network(String)
    case api(String)

    var errorDescription: String? {
        switch self {
        case .invalidCookie:
            return "That doesn't look like a valid .ROBLOSECURITY cookie."
        case .expiredCookie:
            return "This cookie is invalid or has expired. Copy a fresh .ROBLOSECURITY cookie and try again."
        case .network(let message):
            return message
        case .api(let message):
            return message
        }
    }
}

struct AuthenticatedProfile {
    let id: Int64
    let username: String
    let displayName: String
}

enum AccountService {
    static let userAgent = "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36"

    private static let session: URLSession = {
        let configuration = URLSessionConfiguration.ephemeral
        configuration.httpCookieStorage = nil
        configuration.httpShouldSetCookies = false
        configuration.timeoutIntervalForRequest = 25
        configuration.timeoutIntervalForResource = 40
        configuration.waitsForConnectivity = false
        return URLSession(configuration: configuration)
    }()

    // MARK: - Cookie parsing

    /// Accepts a raw cookie value, `.ROBLOSECURITY=...`, a whole `Cookie:` header,
    /// or a quoted value copied out of browser dev tools.
    static func normalizeCookie(_ raw: String) -> String? {
        var text = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !text.isEmpty else { return nil }

        if let range = text.range(of: ".ROBLOSECURITY=", options: .caseInsensitive) {
            text = String(text[range.upperBound...])
        } else if let range = text.range(of: "ROBLOSECURITY=", options: .caseInsensitive) {
            text = String(text[range.upperBound...])
        }

        if let end = text.firstIndex(where: { $0 == ";" || $0 == "\n" || $0 == "\r" }) {
            text = String(text[..<end])
        }
        text = text.trimmingCharacters(in: .whitespacesAndNewlines)
        text = text.trimmingCharacters(in: CharacterSet(charactersIn: "\"'"))
        text = text.trimmingCharacters(in: .whitespacesAndNewlines)

        guard text.count >= 20 else { return nil }
        guard text.unicodeScalars.allSatisfy({ $0.value >= 0x21 && $0.value <= 0x7E }) else { return nil }
        return text
    }

    static func maskedCookie(_ cookie: String) -> String {
        guard cookie.count > 14 else { return "••••" }
        return "\(cookie.prefix(6))…\(cookie.suffix(4))"
    }

    // MARK: - Roblox web API

    private static func authorizedRequest(url: URL, cookie: String, method: String = "GET") -> URLRequest {
        var request = URLRequest(url: url)
        request.httpMethod = method
        request.setValue(".ROBLOSECURITY=\(cookie)", forHTTPHeaderField: "Cookie")
        request.setValue("application/json", forHTTPHeaderField: "Accept")
        request.setValue(userAgent, forHTTPHeaderField: "User-Agent")
        return request
    }

    private static func send(_ request: URLRequest) async throws -> (HTTPURLResponse, Data) {
        do {
            let (data, response) = try await session.data(for: request)
            guard let http = response as? HTTPURLResponse else {
                throw AccountServiceError.network("Roblox returned an unexpected response.")
            }
            return (http, data)
        } catch let error as AccountServiceError {
            throw error
        } catch {
            throw AccountServiceError.network("Couldn't reach Roblox. Check your internet connection and try again.")
        }
    }

    static func fetchProfile(cookie: String) async throws -> AuthenticatedProfile {
        let url = URL(string: "https://users.roblox.com/v1/users/authenticated")!
        let (http, data) = try await send(authorizedRequest(url: url, cookie: cookie))

        if http.statusCode == 401 || http.statusCode == 403 {
            throw AccountServiceError.expiredCookie
        }
        guard http.statusCode == 200 else {
            throw AccountServiceError.api("Roblox returned an unexpected response (HTTP \(http.statusCode)).")
        }
        guard let object = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              let id = (object["id"] as? NSNumber)?.int64Value,
              let username = object["name"] as? String,
              let displayName = object["displayName"] as? String else {
            throw AccountServiceError.api("Roblox returned an unexpected profile.")
        }
        return AuthenticatedProfile(id: id, username: username, displayName: displayName)
    }

    static func fetchAvatarData(userId: Int64) async -> Data? {
        guard let url = URL(string: "https://thumbnails.roblox.com/v1/users/avatar-headshot?userIds=\(userId)&size=150x150&format=Png&isCircular=true") else {
            return nil
        }
        var request = URLRequest(url: url)
        request.setValue("application/json", forHTTPHeaderField: "Accept")
        request.setValue(userAgent, forHTTPHeaderField: "User-Agent")
        guard let (http, data) = try? await send(request), http.statusCode == 200,
              let object = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              let entries = object["data"] as? [[String: Any]],
              let first = entries.first,
              let imageString = first["imageUrl"] as? String,
              let imageURL = URL(string: imageString) else {
            return nil
        }
        var imageRequest = URLRequest(url: imageURL)
        imageRequest.setValue(userAgent, forHTTPHeaderField: "User-Agent")
        guard let (imageHTTP, imageData) = try? await send(imageRequest), imageHTTP.statusCode == 200,
              imageData.count > 64, imageData.count < 4_000_000 else {
            return nil
        }
        return imageData
    }
}
