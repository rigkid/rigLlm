#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ILlmBackend.h"

namespace rigkit {

/** @brief One chat message in OpenAI shape. Per-call data, never an ECS component. */
struct LlmMessage {
	std::string role; ///< `system`, `user`, `assistant`, `tool`.
	std::string content;
	std::string toolCallId; ///< Set when role is `tool`.
	std::string
		toolCallsJson; ///< Raw `tool_calls` array on an assistant turn that asked for tools.
};

/**
 * @brief One completion request.
 * @details `jsonSchema` (a JSON Schema object as text) constrains the output grammar so the reply
 * is valid JSON of that shape - the way to get a `.rig` fragment out of a small model. `toolsJson`
 * is an OpenAI `tools` array as text; leave empty for plain text. Does not hold the engine
 * choice: the caller passes the endpoint.
 */
struct LlmRequest {
	std::vector<LlmMessage> messages;
	float temperature = 0.7f;
	float topP = 0.95f;
	int maxTokens = 512;
	int64_t seed = -1; ///< -1 = engine picks.
	std::string jsonSchema;
	std::string toolsJson;
	bool stream = true;
};

struct LlmToolCall {
	std::string id;
	std::string name;
	std::string arguments; ///< JSON object as text.
};

/** @brief Outcome of one completion. */
struct LlmReply {
	bool ok = false;
	bool cancelled = false;
	bool toolsRejected = false; ///< The engine refused `tools`; the reply was made without them.
	std::string error;
	std::string content;
	std::string thought; ///< Reasoning text when the engine exposes it.
	std::string finishReason;
	std::vector<LlmToolCall> toolCalls;
	int promptTokens = 0;
	int completionTokens = 0;
	double tokPerSec = 0.0; ///< From the engine's own timings; 0 = not reported.
};

using LlmDeltaFn = std::function<void(const std::string& content, const std::string& thought)>;

/**
 * @brief Ask an OpenAI-compatible loopback engine for one completion and wait for it.
 * @details Usage: call from a worker thread. With `req.stream` the deltas reach @p onDelta as they
 * arrive (worker thread); without it the reply comes whole. If the engine rejects `tools`, the call
 * is retried once without them and `toolsRejected` is set. Honors @p cancel between network reads.
 * Does not keep history: build the message list yourself, or use **LlmChat**.
 */
LlmReply llmComplete(const LlmEndpoint& endpoint, const LlmRequest& req,
					 const std::atomic<bool>* cancel = nullptr, const LlmDeltaFn& onDelta = {});

} // namespace rigkit
