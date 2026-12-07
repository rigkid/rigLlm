#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rigkit {

/**
 * @brief What one LLM backend can do right now, for panels and agent tools.
 * @details `actualBackend` is what is really computing (`vulkan`, `cuda`, `metal`, `hailo10h`,
 * `cpu`, or `unavailable`) - never only what prefs asked for. A backend that cannot run fills
 * `unavailableReason`; it is never a silent no-op. `requestedBackend` echoes the preference so
 * a panel can show a mismatch ("asked vulkan, got cpu").
 */
struct LlmBackendStatus {
	bool available = false; ///< Engine and a model are present; start() can be tried.
	bool running = false;	///< Engine process is up (may still be loading).
	bool ready = false;		///< Answers requests: endpoint() is valid.
	bool pending = false;	///< Starting or probing; state may change soon.
	std::string backendId;
	std::string label;			  ///< Panel text, e.g. "llama.cpp (local)".
	std::string requestedBackend; ///< `auto`, `vulkan`, `cuda`, `metal`, `cpu`.
	std::string actualBackend;
	std::string actualDevice;	///< GPU / NPU / CPU name when known.
	std::string loadedModel;	///< Model file or id currently served; empty when none.
	std::string detail;			///< Short line: loading, error text, or unavailable reason.
	double lastTokPerSec = 0.0; ///< Last measured generation speed; 0 = unknown.
};

/** @brief Loopback address of a ready backend (OpenAI-compatible `/v1/chat/completions`). */
struct LlmEndpoint {
	std::string host = "127.0.0.1";
	std::uint16_t port = 0;
	std::string model; ///< Value for the request's `model` field; empty = engine default.
	bool valid() const { return port != 0; }
};

/**
 * @brief One local LLM engine registered on the **rigLlm** trunk.
 * @details Usage: a leaf pack builds its backend and calls `rigLlm::addBackend(...)` from
 * `setup()`. A backend owns its engine process and model loading; the protocol client
 * (`llmComplete`, `LlmChat`) is shared and talks to whatever `endpoint()` returns. Methods are
 * called from the UI thread while the engine loads on a worker, so implementations guard their
 * own state. Does not own chat history, tools, or prompts.
 */
class ILlmBackend {
  public:
	virtual ~ILlmBackend() = default;

	/** @brief Stable id used in prefs and requests (`llama`, `colibri`). */
	virtual std::string id() const = 0;

	/** @brief Current availability and what actually runs. Thread-safe. */
	virtual LlmBackendStatus status() const = 0;

	/**
	 * @brief Models this backend can serve, for pickers (values for start()).
	 * @details A local backend lists the shared model store it reads. Empty when none found.
	 */
	virtual std::vector<std::string> modelChoices() const = 0;

	/**
	 * @brief Load @p model and start serving. Returns at once; poll status().
	 * @param model One of modelChoices(), or empty for the backend's default.
	 * @return false when it cannot start (reason in status().detail).
	 */
	virtual bool start(const std::string& model) = 0;

	/** @brief Stop the engine process. Safe when nothing runs. */
	virtual void stop() = 0;

	/** @brief Address to talk to. True only while status().ready. */
	virtual bool endpoint(LlmEndpoint& out) const = 0;
};

} // namespace rigkit
