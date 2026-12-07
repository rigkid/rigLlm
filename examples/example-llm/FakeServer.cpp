#include "FakeServer.h"

#include "core/json.h"

#include <chrono>
#include <string>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using Sock = SOCKET;
static void closeSock(Sock s) {
	closesocket(s);
}
static const Sock kBad = INVALID_SOCKET;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using Sock = int;
static void closeSock(Sock s) {
	close(s);
}
static const Sock kBad = -1;
#endif

namespace {

using rigkit::json;

bool readRequest(Sock c, std::string& body) {
	std::string data;
	char buf[2048];
	size_t headerEnd = std::string::npos;
	size_t want = 0;
	for (int spins = 0; spins < 400; ++spins) {
		fd_set fds;
		FD_ZERO(&fds);
		FD_SET(c, &fds);
		timeval tv{0, 50000};
		if (select(static_cast<int>(c) + 1, &fds, nullptr, nullptr, &tv) <= 0) {
			continue;
		}
		const int n = recv(c, buf, sizeof(buf), 0);
		if (n <= 0) {
			return false;
		}
		data.append(buf, static_cast<size_t>(n));
		if (headerEnd == std::string::npos) {
			headerEnd = data.find("\r\n\r\n");
			if (headerEnd != std::string::npos) {
				const size_t cl = data.find("Content-Length: ");
				want = cl == std::string::npos ? 0 : std::stoul(data.substr(cl + 16));
			}
		}
		if (headerEnd != std::string::npos && data.size() >= headerEnd + 4 + want) {
			body = data.substr(headerEnd + 4, want);
			return true;
		}
	}
	return false;
}

void sendAll(Sock c, const std::string& s) {
	size_t off = 0;
	while (off < s.size()) {
		const int n = send(c, s.data() + off, static_cast<int>(s.size() - off), 0);
		if (n <= 0) {
			return;
		}
		off += static_cast<size_t>(n);
	}
}

void sendChunk(Sock c, const std::string& payload) {
	char hex[32];
	snprintf(hex, sizeof(hex), "%zx\r\n", payload.size());
	sendAll(c, std::string(hex) + payload + "\r\n");
}

std::string sse(const json& j) {
	return "data: " + j.dump() + "\n\n";
}

void respond(Sock c, const json& req) {
	bool hasToolMessage = false;
	std::string toolContent;
	for (const auto& m : req["messages"]) {
		if (m.value("role", "") == "tool") {
			hasToolMessage = true;
			toolContent = m.value("content", "");
		}
	}
	const bool wantsTools = req.contains("tools") && !hasToolMessage;
	const bool stream = req.value("stream", false);

	std::string text = "pong from the fake engine";
	if (req.contains("response_format")) {
		text = R"({"modelId":"fake","targetArch":"cpu","contextTokens":2048,"maxTokens":64})";
	} else if (hasToolMessage) {
		text = toolContent.find("LlmModel") != std::string::npos ? "I saw LlmModel."
																 : "I saw nothing.";
	}

	if (!stream) {
		const json body = {
			{"choices", json::array({{{"message", {{"role", "assistant"}, {"content", text}}},
									  {"finish_reason", "stop"}}})},
			{"usage", {{"prompt_tokens", 5}, {"completion_tokens", 4}}}};
		const std::string b = body.dump();
		sendAll(c, "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
					   std::to_string(b.size()) + "\r\nConnection: close\r\n\r\n" + b);
		return;
	}

	sendAll(c,
			"HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nTransfer-Encoding: chunked\r\n"
			"Connection: close\r\n\r\n");
	std::string events;
	if (wantsTools) {
		events +=
			sse({{"choices",
				  json::array({{{"delta",
								 {{"tool_calls", json::array({{{"index", 0},
															   {"id", "call_1"},
															   {"type", "function"},
															   {"function",
																{{"name", "ecs_list_entities"},
																 {"arguments", ""}}}}})}}}}})}});
		events += sse(
			{{"choices",
			  json::array(
				  {{{"delta",
					 {{"tool_calls",
					   json::array({{{"index", 0}, {"function", {{"arguments", "{}"}}}}})}}}}})}});
		events +=
			sse({{"choices",
				  json::array({{{"delta", json::object()}, {"finish_reason", "tool_calls"}}})}});
	} else {
		const size_t half = text.size() / 2;
		events +=
			sse({{"choices", json::array({{{"delta", {{"content", text.substr(0, half)}}}}})}});
		events += sse({{"choices", json::array({{{"delta", {{"content", text.substr(half)}}}}})}});
		events += sse(
			{{"choices", json::array({{{"delta", json::object()}, {"finish_reason", "stop"}}})}});
	}
	events += sse({{"choices", json::array()},
				   {"usage", {{"prompt_tokens", 7}, {"completion_tokens", 9}}},
				   {"timings", {{"predicted_per_second", 123.5}}}});
	events += "data: [DONE]\n\n";

	// Chunk boundaries deliberately ignore event boundaries (7 bytes at a time).
	for (size_t i = 0; i < events.size(); i += 7) {
		sendChunk(c, events.substr(i, 7));
	}
	sendAll(c, "0\r\n\r\n");
}

} // namespace

FakeServer::~FakeServer() {
	stop();
}

bool FakeServer::start() {
#if defined(_WIN32)
	WSADATA wsa{};
	WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
	Sock s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (s == kBad) {
		return false;
	}
	sockaddr_in addr{};
	addr.sin_family = AF_INET;
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	addr.sin_port = 0;
	if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(s, 4) != 0) {
		closeSock(s);
		return false;
	}
	sockaddr_in got{};
#if defined(_WIN32)
	int len = sizeof(got);
#else
	socklen_t len = sizeof(got);
#endif
	getsockname(s, reinterpret_cast<sockaddr*>(&got), &len);
	m_port = ntohs(got.sin_port);
	m_listen = static_cast<long long>(s);
	m_thread = std::thread([this]() { run(); });
	return true;
}

void FakeServer::stop() {
	m_stop = true;
	if (m_thread.joinable()) {
		m_thread.join();
	}
	if (m_listen >= 0) {
		closeSock(static_cast<Sock>(m_listen));
		m_listen = -1;
	}
}

void FakeServer::run() {
	const Sock l = static_cast<Sock>(m_listen);
	while (!m_stop) {
		fd_set fds;
		FD_ZERO(&fds);
		FD_SET(l, &fds);
		timeval tv{0, 50000};
		if (select(static_cast<int>(l) + 1, &fds, nullptr, nullptr, &tv) <= 0) {
			continue;
		}
		Sock c = accept(l, nullptr, nullptr);
		if (c == kBad) {
			continue;
		}
		std::string body;
		if (readRequest(c, body)) {
			++m_requests;
			try {
				respond(c, json::parse(body));
			} catch (...) {
			}
		}
		closeSock(c);
	}
}
