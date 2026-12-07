#include "LlmChat.h"

#include "ecs/MEcs.h"

namespace rigkit {
namespace {

constexpr size_t kMaxToolResultChars = 200000;

std::string clip(std::string s, size_t maxChars) {
	if (s.size() <= maxChars) {
		return s;
	}
	s.resize(maxChars);
	s += "\n...[truncated]";
	return s;
}

LlmMessage toolMessage(const std::string& id, const std::string& content) {
	LlmMessage m;
	m.role = "tool";
	m.toolCallId = id;
	m.content = content;
	return m;
}

} // namespace

LlmChat::~LlmChat() {
	m_cancel = true;
	if (m_worker.joinable()) {
		m_worker.join();
	}
}

void LlmChat::setEndpointSource(std::function<bool(LlmEndpoint&)> source) {
	std::lock_guard lock(m_mu);
	m_endpointSource = std::move(source);
}

void LlmChat::setSystemPrompt(std::string text) {
	std::lock_guard lock(m_mu);
	m_system = std::move(text);
}

void LlmChat::setSampling(float temperature, float topP, int maxTokens) {
	std::lock_guard lock(m_mu);
	m_temperature = temperature;
	m_topP = topP;
	if (maxTokens > 0) {
		m_maxTokens = maxTokens;
	}
}

void LlmChat::setMaxToolRounds(int rounds) {
	std::lock_guard lock(m_mu);
	m_maxRounds = rounds > 0 ? rounds : 1;
}

void LlmChat::addTool(LlmToolDef tool) {
	std::lock_guard lock(m_mu);
	for (auto& existing : m_tools) {
		if (existing.name == tool.name) {
			existing = std::move(tool);
			return;
		}
	}
	m_tools.push_back(std::move(tool));
}

void LlmChat::clearTools() {
	std::lock_guard lock(m_mu);
	m_tools.clear();
}

bool LlmChat::busy() const {
	std::lock_guard lock(m_mu);
	return m_busy;
}

std::string LlmChat::statusText() const {
	std::lock_guard lock(m_mu);
	return m_status;
}

void LlmChat::setStatusText(std::string text) {
	std::lock_guard lock(m_mu);
	m_status = std::move(text);
}

double LlmChat::lastTokPerSec() const {
	std::lock_guard lock(m_mu);
	return m_tokPerSec;
}

std::vector<LlmTranscriptLine> LlmChat::transcriptSnapshot() const {
	std::lock_guard lock(m_mu);
	return m_lines;
}

void LlmChat::appendLine(LlmTranscriptLine::Kind kind, const std::string& text) {
	std::lock_guard lock(m_mu);
	m_lines.push_back({kind, text});
}

void LlmChat::appendStreaming(LlmTranscriptLine::Kind kind, const std::string& delta) {
	if (delta.empty()) {
		return;
	}
	std::lock_guard lock(m_mu);
	if (m_lines.empty() || m_lines.back().kind != kind) {
		m_lines.push_back({kind, delta});
	} else {
		m_lines.back().text += delta;
	}
}

bool LlmChat::reset() {
	std::lock_guard lock(m_mu);
	if (m_busy) {
		return false;
	}
	m_messages.clear();
	m_lines.clear();
	m_toolsReady.clear();
	m_carry.clear();
	m_hasPendingAssistant = false;
	m_havePendingWrite = false;
	m_writeAnswered = false;
	m_status.clear();
	return true;
}

std::string LlmChat::toolsText() const {
	json arr = json::array();
	for (const auto& t : m_tools) {
		arr.push_back({{"type", "function"},
					   {"function",
						{{"name", t.name},
						 {"description", t.description},
						 {"parameters", t.parameters.is_null() ? json::object() : t.parameters}}}});
	}
	return arr.empty() ? std::string{} : arr.dump();
}

bool LlmChat::sendUser(const std::string& text) {
	std::function<bool(LlmEndpoint&)> source;
	{
		std::lock_guard lock(m_mu);
		source = m_endpointSource;
	}
	LlmEndpoint endpoint;
	if (text.empty() || !source || !source(endpoint) || !endpoint.valid()) {
		return false;
	}
	{
		std::lock_guard lock(m_mu);
		if (m_busy) {
			return false;
		}
		m_endpoint = endpoint;
		m_busy = true;
		m_rounds = 0;
		LlmMessage user;
		user.role = "user";
		user.content = text;
		m_messages.push_back(std::move(user));
		m_lines.push_back({LlmTranscriptLine::Kind::User, text});
		m_status = "Thinking...";
	}
	m_cancel = false;
	launchTurn();
	return true;
}

void LlmChat::launchTurn() {
	if (m_worker.joinable()) {
		m_worker.join(); // the previous turn has finished or is returning
	}
	m_worker = std::thread([this]() { workerTurn(); });
}

void LlmChat::cancel() {
	m_cancel = true;
}

bool LlmChat::hasPendingWrite() const {
	std::lock_guard lock(m_mu);
	return m_havePendingWrite;
}

LlmPendingWrite LlmChat::pendingWrite() const {
	std::lock_guard lock(m_mu);
	return m_pendingWrite;
}

void LlmChat::answerPendingWrite(bool allow) {
	std::lock_guard lock(m_mu);
	if (!m_havePendingWrite) {
		return;
	}
	m_writeAllow = allow;
	m_writeAnswered = true;
}

std::string LlmChat::runToolOnMain(MEcs& ecs, const std::string& name, const json& args,
								   std::string& err) {
	std::function<std::string(MEcs&, const json&, std::string&)> fn;
	{
		std::lock_guard lock(m_mu);
		for (const auto& t : m_tools) {
			if (t.name == name) {
				fn = t.fn;
				break;
			}
		}
	}
	if (!fn) {
		err = "unknown tool: " + name;
		return {};
	}
	return fn(ecs, args, err);
}

void LlmChat::finishToolRound(std::vector<LlmMessage> results) {
	{
		std::lock_guard lock(m_mu);
		if (m_hasPendingAssistant) {
			m_messages.push_back(std::move(m_pendingAssistant));
			m_pendingAssistant = {};
			m_hasPendingAssistant = false;
		}
		for (auto& r : results) {
			m_messages.push_back(std::move(r));
		}
		m_status = "Thinking...";
	}
	launchTurn();
}

void LlmChat::pollTools(MEcs* ecs) {
	if (!ecs) {
		return;
	}

	PendingTool answered;
	bool finishWrite = false;
	bool allowWrite = false;
	{
		std::lock_guard lock(m_mu);
		if (m_havePendingWrite && m_writeAnswered) {
			answered.id = m_pendingWrite.toolCallId;
			answered.name = m_pendingWrite.name;
			answered.args = m_pendingWrite.args;
			allowWrite = m_writeAllow;
			m_havePendingWrite = false;
			m_writeAnswered = false;
			if (!m_toolsReady.empty() && m_toolsReady.front().id == answered.id) {
				m_toolsReady.erase(m_toolsReady.begin());
			}
			finishWrite = true;
		} else if (m_havePendingWrite) {
			return;
		}
	}

	std::vector<LlmMessage> results;
	if (finishWrite) {
		if (!allowWrite) {
			appendLine(LlmTranscriptLine::Kind::Tool, "Denied " + answered.name);
			results.push_back(toolMessage(answered.id, "denied by user"));
		} else {
			std::string err;
			const std::string out = runToolOnMain(*ecs, answered.name, answered.args, err);
			if (!err.empty()) {
				appendLine(LlmTranscriptLine::Kind::Error, err);
				results.push_back(toolMessage(answered.id, err));
			} else {
				appendLine(LlmTranscriptLine::Kind::Tool, "Ran " + answered.name);
				results.push_back(toolMessage(answered.id, clip(out, kMaxToolResultChars)));
			}
		}
		// Other calls from the same round may still wait; run them in this same pass.
	}

	std::vector<PendingTool> ready;
	{
		std::lock_guard lock(m_mu);
		ready.swap(m_toolsReady);
	}
	if (ready.empty() && !finishWrite) {
		return;
	}

	for (size_t i = 0; i < ready.size(); ++i) {
		const PendingTool& call = ready[i];
		bool needsConfirm = false;
		{
			std::lock_guard lock(m_mu);
			for (const auto& t : m_tools) {
				if (t.name == call.name) {
					needsConfirm = t.needsConfirm;
					break;
				}
			}
		}
		if (needsConfirm) {
			std::lock_guard lock(m_mu);
			m_pendingWrite.toolCallId = call.id;
			m_pendingWrite.name = call.name;
			m_pendingWrite.args = call.args;
			m_pendingWrite.summary = call.name + " " + clip(call.args.dump(), 200);
			m_havePendingWrite = true;
			m_writeAnswered = false;
			m_status = "Allow " + call.name + "?";
			// This call and the rest wait; results gathered so far ride with the next pass.
			m_toolsReady.assign(ready.begin() + static_cast<std::ptrdiff_t>(i), ready.end());
			for (auto& r : results) {
				m_carry.push_back(std::move(r));
			}
			return;
		}

		std::string err;
		const std::string out = runToolOnMain(*ecs, call.name, call.args, err);
		appendLine(LlmTranscriptLine::Kind::Tool, "Tool: " + call.name);
		results.push_back(toolMessage(call.id, err.empty() ? clip(out, kMaxToolResultChars) : err));
	}

	{
		// Every call of the round has an answer; earlier results (before a confirm) go first.
		std::lock_guard lock(m_mu);
		results.insert(results.begin(), std::make_move_iterator(m_carry.begin()),
					   std::make_move_iterator(m_carry.end()));
		m_carry.clear();
	}
	finishToolRound(std::move(results));
}

void LlmChat::workerTurn() {
	LlmRequest req;
	LlmEndpoint endpoint;
	{
		std::lock_guard lock(m_mu);
		if (m_cancel) {
			m_busy = false;
			m_status = "Cancelled";
			return;
		}
		if (m_rounds >= m_maxRounds) {
			m_busy = false;
			m_status = "Stopped after tool round limit";
			m_lines.push_back({LlmTranscriptLine::Kind::System, m_status});
			return;
		}
		++m_rounds;
		endpoint = m_endpoint;
		if (!m_system.empty()) {
			LlmMessage sys;
			sys.role = "system";
			sys.content = m_system;
			req.messages.push_back(std::move(sys));
		}
		req.messages.insert(req.messages.end(), m_messages.begin(), m_messages.end());
		req.toolsJson = toolsText();
		req.temperature = m_temperature;
		req.topP = m_topP;
		req.maxTokens = m_maxTokens;
		m_status = "Thinking...";
	}

	auto onDelta = [this](const std::string& content, const std::string& thought) {
		if (!thought.empty()) {
			appendStreaming(LlmTranscriptLine::Kind::Thought, thought);
			setStatusText("Thinking...");
		}
		if (!content.empty()) {
			appendStreaming(LlmTranscriptLine::Kind::Assistant, content);
			setStatusText("Writing...");
		}
	};

	const LlmReply reply = llmComplete(endpoint, req, &m_cancel, onDelta);
	if (reply.toolsRejected) {
		appendLine(LlmTranscriptLine::Kind::System,
				   "This model rejected tools - answered as text only");
	}
	if (reply.cancelled) {
		std::lock_guard lock(m_mu);
		m_busy = false;
		m_status = "Cancelled";
		return;
	}
	if (!reply.ok) {
		appendLine(LlmTranscriptLine::Kind::Error, reply.error);
		std::lock_guard lock(m_mu);
		m_busy = false;
		m_status = reply.error;
		return;
	}

	if (!reply.toolCalls.empty()) {
		json calls = json::array();
		std::vector<PendingTool> pending;
		for (const LlmToolCall& c : reply.toolCalls) {
			calls.push_back({{"id", c.id},
							 {"type", "function"},
							 {"function", {{"name", c.name}, {"arguments", c.arguments}}}});
			PendingTool p;
			p.id = c.id;
			p.name = c.name;
			try {
				p.args = json::parse(c.arguments);
			} catch (...) {
				p.args = json::object();
			}
			pending.push_back(std::move(p));
		}
		LlmMessage assistant;
		assistant.role = "assistant";
		assistant.content = reply.content;
		assistant.toolCallsJson = calls.dump();
		std::lock_guard lock(m_mu);
		m_pendingAssistant = std::move(assistant);
		m_hasPendingAssistant = true;
		m_toolsReady = std::move(pending);
		m_tokPerSec = reply.tokPerSec > 0.0 ? reply.tokPerSec : m_tokPerSec;
		m_status = "Running tools...";
		return;
	}

	LlmMessage assistant;
	assistant.role = "assistant";
	assistant.content = reply.content;
	std::lock_guard lock(m_mu);
	m_messages.push_back(std::move(assistant));
	m_busy = false;
	m_tokPerSec = reply.tokPerSec > 0.0 ? reply.tokPerSec : m_tokPerSec;
	m_status = "Ready";
}

} // namespace rigkit
