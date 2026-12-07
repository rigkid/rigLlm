#include "LlmCodecs.h"

#include <array>

namespace rigkit {
namespace {

constexpr std::array<const char*, 5> kArch = {"hailo10h", "cpu", "gpu", "vulkan", "cuda"};
constexpr std::array<const char*, 6> kPref = {"auto", "hailo", "cpu", "gpu", "vulkan", "cuda"};

template <size_t N>
bool choiceIndex(const std::array<const char*, N>& names, const std::string& s, int& out) {
	for (size_t i = 0; i < N; ++i) {
		if (s == names[i]) {
			out = static_cast<int>(i);
			return true;
		}
	}
	return false;
}

template <size_t N> json choiceSchema(const std::array<const char*, N>& names) {
	json arr = json::array();
	for (const char* n : names) {
		arr.push_back(n);
	}
	return {{"type", "string"}, {"enum", arr}};
}

/// Read an optional field; false means present but the wrong type.
bool readInt(const json& j, const char* key, int& v) {
	if (!j.contains(key)) {
		return true;
	}
	if (!j[key].is_number_integer()) {
		return false;
	}
	v = j[key].get<int>();
	return true;
}

bool readFloat(const json& j, const char* key, float& v) {
	if (!j.contains(key)) {
		return true;
	}
	if (!j[key].is_number()) {
		return false;
	}
	v = j[key].get<float>();
	return true;
}

} // namespace

json llmModelToJson(const ecs::CLlmModel& m) {
	return {{"modelId", m.modelId},
			{"targetArch", kArch[static_cast<size_t>(m.targetArch)]},
			{"contextTokens", m.contextTokens},
			{"maxTokens", m.maxTokens}};
}

bool llmModelFromJson(const json& j, ecs::CLlmModel& out) {
	if (!j.is_object()) {
		return false;
	}
	ecs::CLlmModel m = out;
	if (j.contains("modelId")) {
		if (!j["modelId"].is_string()) {
			return false;
		}
		m.modelId = j["modelId"].get<std::string>();
	}
	if (j.contains("targetArch")) {
		int idx = 0;
		if (!j["targetArch"].is_string() ||
			!choiceIndex(kArch, j["targetArch"].get<std::string>(), idx)) {
			return false;
		}
		m.targetArch = static_cast<ecs::CLlmModel::TargetArch>(idx);
	}
	if (!readInt(j, "contextTokens", m.contextTokens) || !readInt(j, "maxTokens", m.maxTokens)) {
		return false;
	}
	out = m;
	return true;
}

json llmSessionToJson(const ecs::CLlmSession& s) {
	return {{"backendPreference", kPref[static_cast<size_t>(s.backendPreference)]},
			{"temperature", s.temperature},
			{"topP", s.topP},
			{"maxTokens", s.maxTokens},
			{"contextTokens", s.contextTokens}};
}

bool llmSessionFromJson(const json& j, ecs::CLlmSession& out) {
	if (!j.is_object()) {
		return false;
	}
	ecs::CLlmSession s = out;
	if (j.contains("backendPreference")) {
		int idx = 0;
		if (!j["backendPreference"].is_string() ||
			!choiceIndex(kPref, j["backendPreference"].get<std::string>(), idx)) {
			return false;
		}
		s.backendPreference = static_cast<ecs::CLlmSession::BackendPreference>(idx);
	}
	if (!readFloat(j, "temperature", s.temperature) || !readFloat(j, "topP", s.topP) ||
		!readInt(j, "maxTokens", s.maxTokens) || !readInt(j, "contextTokens", s.contextTokens)) {
		return false;
	}
	out = s;
	return true;
}

json llmModelSchema() {
	return {{"$schema", "https://json-schema.org/draft/2020-12/schema"},
			{"title", "rig.llm.model"},
			{"type", "object"},
			{"additionalProperties", false},
			{"properties",
			 {{"modelId", {{"type", "string"}}},
			  {"targetArch", choiceSchema(kArch)},
			  {"contextTokens", {{"type", "integer"}, {"minimum", 1}}},
			  {"maxTokens", {{"type", "integer"}, {"minimum", 1}}}}},
			{"required", json::array({"modelId", "targetArch", "contextTokens", "maxTokens"})}};
}

json llmSessionSchema() {
	return {{"$schema", "https://json-schema.org/draft/2020-12/schema"},
			{"title", "rig.llm.session"},
			{"type", "object"},
			{"additionalProperties", false},
			{"properties",
			 {{"backendPreference", choiceSchema(kPref)},
			  {"temperature", {{"type", "number"}}},
			  {"topP", {{"type", "number"}}},
			  {"maxTokens", {{"type", "integer"}, {"minimum", 1}}},
			  {"contextTokens", {{"type", "integer"}, {"minimum", 1}}}}},
			{"required", json::array({"backendPreference", "temperature", "topP", "maxTokens",
									  "contextTokens"})}};
}

void llmApplySession(const ecs::CLlmSession& session, LlmRequest& req) {
	req.temperature = session.temperature;
	req.topP = session.topP;
	req.maxTokens = session.maxTokens;
}

} // namespace rigkit
