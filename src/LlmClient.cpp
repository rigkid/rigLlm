#include "LlmClient.h"

#include "core/json.h"
#include "LlmHttp.h"

#include <map>

namespace rigkit {
namespace {

constexpr int kRequestTimeoutMs = 600000;

std::string clip(std::string s, size_t maxChars) {
	if (s.size() > maxChars) {
		s.resize(maxChars);
		s += "...";
	}
	return s;
}

std::string stringField(const json& obj, const char* key) {
	if (obj.is_object() && obj.contains(key) && obj[key].is_string()) {
		return obj[key].get<std::string>();
	}
	return {};
}

/// Any known "thinking" field on a delta or message.
std::string extractThought(const json& obj) {
	for (const char* key : {"reasoning_content", "reasoning", "thinking", "thought"}) {
		const std::string t = stringField(obj, key);
		if (!t.empty()) {
			return t;
		}
	}
	return {};
}

struct ToolSlot {
	std::string id;
	std::string name;
	std::string arguments;
};

/// Accumulates one streamed (or whole) completion.
struct Accum {
	std::string content;
	std::string thought;
	std::string finishReason;
	std::map<int, ToolSlot> tools;
	std::string parseError;
	int promptTokens = 0;
	int completionTokens = 0;
	double tokPerSec = 0.0;
};

void readUsage(Accum& acc, const json& chunk) {
	if (chunk.contains("usage") && chunk["usage"].is_object()) {
		acc.promptTokens = chunk["usage"].value("prompt_tokens", acc.promptTokens);
		acc.completionTokens = chunk["usage"].value("completion_tokens", acc.completionTokens);
	}
	if (chunk.contains("timings") && chunk["timings"].is_object()) {
		acc.tokPerSec = chunk["timings"].value("predicted_per_second", acc.tokPerSec);
	}
}

void applyChunk(Accum& acc, const json& chunk) {
	readUsage(acc, chunk);
	if (!chunk.contains("choices") || !chunk["choices"].is_array() || chunk["choices"].empty()) {
		return;
	}
	const json& choice = chunk["choices"][0];
	if (choice.contains("finish_reason") && choice["finish_reason"].is_string()) {
		acc.finishReason = choice["finish_reason"].get<std::string>();
	}

	json delta = json::object();
	if (choice.contains("delta") && choice["delta"].is_object()) {
		delta = choice["delta"];
	} else if (choice.contains("message") && choice["message"].is_object()) {
		delta = choice["message"]; // whole reply from an engine that ignored `stream`
	}

	acc.content += stringField(delta, "content");
	acc.thought += extractThought(delta);

	if (delta.contains("tool_calls") && delta["tool_calls"].is_array()) {
		int position = 0;
		for (const auto& tc : delta["tool_calls"]) {
			const int index = tc.value("index", position);
			++position;
			ToolSlot& slot = acc.tools[index];
			const std::string id = stringField(tc, "id");
			if (!id.empty()) {
				slot.id = id;
			}
			if (tc.contains("function") && tc["function"].is_object()) {
				const auto& fn = tc["function"];
				const std::string name = stringField(fn, "name");
				if (!name.empty()) {
					slot.name = name;
				}
				slot.arguments += stringField(fn, "arguments");
			}
		}
	}
}

/// Split server-sent events out of @p lineBuf and apply each `data:` payload.
void feedSse(Accum& acc, std::string& lineBuf, const char* data, size_t len,
			 const LlmDeltaFn& onDelta) {
	lineBuf.append(data, len);
	for (;;) {
		const auto nl = lineBuf.find('\n');
		if (nl == std::string::npos) {
			break;
		}
		std::string line = lineBuf.substr(0, nl);
		lineBuf.erase(0, nl + 1);
		if (!line.empty() && line.back() == '\r') {
			line.pop_back();
		}
		if (line.rfind("data:", 0) != 0) {
			continue;
		}
		std::string payload = line.substr(5);
		while (!payload.empty() && (payload.front() == ' ' || payload.front() == '\t')) {
			payload.erase(payload.begin());
		}
		if (payload.empty() || payload == "[DONE]") {
			continue;
		}
		json chunk;
		try {
			chunk = json::parse(payload);
		} catch (const std::exception& e) {
			acc.parseError = e.what();
			continue;
		}
		const size_t contentBefore = acc.content.size();
		const size_t thoughtBefore = acc.thought.size();
		applyChunk(acc, chunk);
		if (onDelta) {
			const std::string c = acc.content.size() > contentBefore
									  ? acc.content.substr(contentBefore)
									  : std::string{};
			const std::string t = acc.thought.size() > thoughtBefore
									  ? acc.thought.substr(thoughtBefore)
									  : std::string{};
			if (!c.empty() || !t.empty()) {
				onDelta(c, t);
			}
		}
	}
}

json messagesToJson(const std::vector<LlmMessage>& messages) {
	json arr = json::array();
	for (const LlmMessage& m : messages) {
		json j = {{"role", m.role}, {"content", m.content}};
		if (!m.toolCallId.empty()) {
			j["tool_call_id"] = m.toolCallId;
		}
		if (!m.toolCallsJson.empty()) {
			try {
				j["tool_calls"] = json::parse(m.toolCallsJson);
			} catch (...) {
			}
		}
		arr.push_back(std::move(j));
	}
	return arr;
}

/// Build the request body. @p withTools false drops `tools` for the retry path.
std::string buildBody(const LlmEndpoint& ep, const LlmRequest& req, bool withTools,
					  std::string& error) {
	json body = {{"model", ep.model.empty() ? "local" : ep.model},
				 {"messages", messagesToJson(req.messages)},
				 {"max_tokens", req.maxTokens},
				 {"temperature", req.temperature},
				 {"top_p", req.topP},
				 {"stream", req.stream}};
	if (req.seed >= 0) {
		body["seed"] = req.seed;
	}
	if (req.stream) {
		body["stream_options"] = {{"include_usage", true}};
	}
	try {
		if (withTools && !req.toolsJson.empty()) {
			const json tools = json::parse(req.toolsJson);
			if (tools.is_array() && !tools.empty()) {
				body["tools"] = tools;
			}
		}
		if (!req.jsonSchema.empty()) {
			body["response_format"] = {
				{"type", "json_schema"},
				{"json_schema",
				 {{"name", "rig"}, {"strict", true}, {"schema", json::parse(req.jsonSchema)}}}};
		}
	} catch (const std::exception& e) {
		error = std::string("bad tools or schema JSON: ") + e.what();
		return {};
	}
	return body.dump();
}

LlmReply runOnce(const LlmEndpoint& ep, const LlmRequest& req, bool withTools,
				 const std::atomic<bool>* cancel, const LlmDeltaFn& onDelta) {
	LlmReply reply;
	std::string buildError;
	const std::string bodyText = buildBody(ep, req, withTools, buildError);
	if (!buildError.empty()) {
		reply.error = buildError;
		return reply;
	}

	LlmHttpRequest http;
	http.host = ep.host;
	http.port = ep.port;
	http.method = "POST";
	http.path = "/v1/chat/completions";
	http.body = bodyText;
	http.timeoutMs = kRequestTimeoutMs;
	http.cancel = cancel;

	Accum acc;
	std::string lineBuf;
	LlmHttpResponse res;
	if (req.stream) {
		res = llmHttpStream(http, [&](const char* data, size_t len) {
			feedSse(acc, lineBuf, data, len, onDelta);
			return true;
		});
	} else {
		res = llmHttp(http);
	}

	if (res.error == "aborted" || (cancel && cancel->load())) {
		reply.cancelled = true;
		reply.error = "cancelled";
		return reply;
	}
	if (!res.error.empty()) {
		reply.error = res.error;
		return reply;
	}
	if (res.status < 200 || res.status >= 300) {
		reply.finishReason = "http_error";
		reply.error = "HTTP " + std::to_string(res.status) + ": " + clip(res.body, 400);
		return reply;
	}
	// An engine that ignored `stream` (or a non-stream call) answers with one JSON object.
	if (acc.content.empty() && acc.tools.empty() && !res.body.empty() &&
		res.body.find("data:") == std::string::npos) {
		try {
			const json root = json::parse(res.body);
			applyChunk(acc, root);
			if (onDelta && (!acc.content.empty() || !acc.thought.empty())) {
				onDelta(acc.content, acc.thought);
			}
		} catch (const std::exception& e) {
			reply.error = std::string("bad response JSON: ") + e.what();
			return reply;
		}
	}

	reply.content = std::move(acc.content);
	reply.thought = std::move(acc.thought);
	reply.finishReason = acc.finishReason;
	reply.promptTokens = acc.promptTokens;
	reply.completionTokens = acc.completionTokens;
	reply.tokPerSec = acc.tokPerSec;
	for (const auto& [index, slot] : acc.tools) {
		(void)index;
		LlmToolCall call;
		call.id = slot.id.empty() ? "call_" + std::to_string(reply.toolCalls.size()) : slot.id;
		call.name = slot.name;
		call.arguments = slot.arguments.empty() ? "{}" : slot.arguments;
		reply.toolCalls.push_back(std::move(call));
	}
	if (reply.content.empty() && reply.thought.empty() && reply.toolCalls.empty()) {
		reply.error = acc.parseError.empty() ? "empty response" : acc.parseError;
		return reply;
	}
	reply.ok = true;
	return reply;
}

} // namespace

LlmReply llmComplete(const LlmEndpoint& endpoint, const LlmRequest& req,
					 const std::atomic<bool>* cancel, const LlmDeltaFn& onDelta) {
	if (!endpoint.valid()) {
		LlmReply reply;
		reply.error = "no endpoint";
		return reply;
	}
	LlmReply reply = runOnce(endpoint, req, true, cancel, onDelta);
	if (!reply.ok && !reply.cancelled && reply.finishReason == "http_error" &&
		!req.toolsJson.empty() && reply.error.find("tool") != std::string::npos) {
		reply = runOnce(endpoint, req, false, cancel, onDelta);
		reply.toolsRejected = true;
	}
	return reply;
}

} // namespace rigkit
