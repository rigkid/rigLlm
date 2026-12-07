#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>

namespace rigkit {

/** @brief Result of one loopback HTTP call. `error` is empty on a completed exchange. */
struct LlmHttpResponse {
	int status = 0;
	std::string body; ///< Decoded body (chunked transfer is undone).
	std::string error;
};

struct LlmHttpRequest {
	std::string host = "127.0.0.1";
	std::uint16_t port = 8080;
	std::string method = "GET";
	std::string path = "/";
	std::string body;
	std::string contentType = "application/json";
	std::string authorization; ///< Full header value, e.g. "Bearer x" (optional).
	int timeoutMs = 120000;
	const std::atomic<bool>* cancel = nullptr; ///< Polled about every 200 ms; aborts the call.
};

/**
 * @brief One HTTP/1.1 request to a loopback host (plain TCP, never HTTPS).
 * @details Usage: call from a worker thread. Refuses non-loopback hosts so a prompt never
 * leaves the machine through this path. Does not follow redirects and does not reuse sockets.
 */
LlmHttpResponse llmHttp(const LlmHttpRequest& req);

/**
 * @brief Same as llmHttp, but also hands each decoded body fragment to a callback.
 * @param onBodyChunk Called for each fragment after the headers. Return false to abort; the
 * result then carries `error == "aborted"`.
 * @details `out.body` still accumulates the full body. Chunked transfer (llama-server streams
 * server-sent events that way) is decoded before the callback, so fragments are plain bytes.
 */
LlmHttpResponse llmHttpStream(const LlmHttpRequest& req,
							  const std::function<bool(const char*, size_t)>& onBodyChunk);

/** @brief Bind loopback port 0 and return the OS-assigned free port (0 on failure). */
std::uint16_t llmClaimFreePort();

} // namespace rigkit
