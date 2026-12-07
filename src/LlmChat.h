#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/json.h"
#include "ILlmBackend.h"
#include "LlmClient.h"

namespace rigkit {

class MEcs;

struct LlmTranscriptLine {
	enum class Kind { System, User, Assistant, Thought, Tool, Error };
	Kind kind = Kind::System;
	std::string text;
};

/**
 * @brief One tool the model may call. The body runs on the main thread.
 * @details `needsConfirm` tools wait for Allow or Deny (see LlmChat::pendingWrite) before they run.
 */
struct LlmToolDef {
	std::string name;
	std::string description;
	json parameters; ///< JSON Schema object for the arguments.
	bool needsConfirm = false;
	std::function<std::string(MEcs&, const json& args, std::string& err)> fn;
};

/** @brief A confirm-gated tool call waiting for the user. */
struct LlmPendingWrite {
	std::string toolCallId;
	std::string name;
	json args;
	std::string summary;
};

/**
 * @brief One agent conversation: streaming completions plus the OpenAI tool loop.
 * @details Usage: `setEndpoint` from a ready backend, `setSystemPrompt`, `addTool` for each tool,
 * then `sendUser` from the UI thread and `pollTools(&ecs)` once per frame. HTTP runs on one
 * worker thread; tool bodies run on the caller of `pollTools` so they may touch the ECS. The
 * destructor cancels and joins. Does not choose an engine or load a model (see **ILlmBackend**),
 * and never retries a failed turn. Transcript and status are safe to read from the UI thread.
 */
class LlmChat {
  public:
	LlmChat() = default;
	~LlmChat();
	LlmChat(const LlmChat&) = delete;
	LlmChat& operator=(const LlmChat&) = delete;

	/**
	 * @brief Where the engine is, asked once per user message (UI thread).
	 * @details The source returns false while no engine is ready, which makes sendUser() refuse.
	 * Later tool rounds of the same message reuse the address it returned.
	 */
	void setEndpointSource(std::function<bool(LlmEndpoint&)> source);
	/** @brief Leading `system` message of every turn; empty = none. */
	void setSystemPrompt(std::string text);
	/** @brief Sampling for later turns. A non-positive @p maxTokens keeps the current cap. */
	void setSampling(float temperature, float topP, int maxTokens);
	/** @brief Per-turn tool round cap; the turn stops with a notice after this many rounds. */
	void setMaxToolRounds(int rounds);

	void addTool(LlmToolDef tool);
	void clearTools();

	bool busy() const;
	std::string statusText() const;
	void setStatusText(std::string text);
	/** @brief Generation speed reported by the engine for the last turn; 0 = unknown. */
	double lastTokPerSec() const;

	std::vector<LlmTranscriptLine> transcriptSnapshot() const;
	void appendLine(LlmTranscriptLine::Kind kind, const std::string& text);
	/** @brief Forget history and transcript. Refused (false) while a turn runs. */
	bool reset();

	/** @brief Start a turn with @p text. False when busy, empty, or no valid endpoint. */
	bool sendUser(const std::string& text);

	/** @brief Main thread, once per frame: run ready tool calls, apply Allow or Deny. */
	void pollTools(MEcs* ecs);

	bool hasPendingWrite() const;
	LlmPendingWrite pendingWrite() const;
	void answerPendingWrite(bool allow);

	/** @brief Ask the running turn to stop at the next network read. */
	void cancel();

  private:
	struct PendingTool {
		std::string id;
		std::string name;
		json args;
	};

	void launchTurn();
	void workerTurn();
	void appendStreaming(LlmTranscriptLine::Kind kind, const std::string& delta);
	void finishToolRound(std::vector<LlmMessage> results);
	std::string toolsText() const;
	std::string runToolOnMain(MEcs& ecs, const std::string& name, const json& args,
							  std::string& err);

	mutable std::mutex m_mu;
	std::thread m_worker;
	std::atomic<bool> m_cancel{false};

	std::function<bool(LlmEndpoint&)> m_endpointSource;
	LlmEndpoint m_endpoint;
	std::string m_system;
	float m_temperature = 0.7f;
	float m_topP = 0.95f;
	int m_maxTokens = 512;
	int m_maxRounds = 8;

	std::vector<LlmToolDef> m_tools;
	std::vector<LlmTranscriptLine> m_lines;
	std::vector<LlmMessage> m_messages;
	std::string m_status;
	double m_tokPerSec = 0.0;
	bool m_busy = false;
	int m_rounds = 0;

	std::vector<PendingTool> m_toolsReady; ///< Filled by the worker; drained on the main thread.
	std::vector<LlmMessage> m_carry;	   ///< Tool results of a round held while a confirm waits.
	LlmMessage m_pendingAssistant;		   ///< Assistant turn with tool_calls awaiting results.
	bool m_hasPendingAssistant = false;
	LlmPendingWrite m_pendingWrite;
	bool m_havePendingWrite = false;
	bool m_writeAnswered = false;
	bool m_writeAllow = false;
};

} // namespace rigkit
