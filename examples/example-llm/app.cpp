#include "app.h"

#include "rendering/U_gladGlfw.h"
#include <filesystem>
#include <fstream>
#include "core/RigKitEngine.h"
#include "core/pack/MPack.h"
#include "ecs/MEcs.h"
#include "CLlmModel.h"
#include "FakeServer.h"
#include "LlmClient.h"
#include "LlmCodecs.h"
#include "LlmModels.h"
#include "LlmWorkspaceTools.h"
#include "rigLlm.h"
#include "rigLlmComponent.h"

#include <chrono>
#include <spdlog/spdlog.h>
#include <thread>

namespace {

int g_failures = 0;

void check(bool ok, const char* what) {
	if (!ok) {
		++g_failures;
		spdlog::error("example-llm: FAIL {}", what);
	} else {
		spdlog::info("example-llm: ok   {}", what);
	}
}

} // namespace

bool LlmApp::runSelfTest() {
	using namespace rigkit;

	// Codecs: portable strings out, strict parse in.
	{
		ecs::CLlmModel model;
		model.modelId = "qwen";
		model.targetArch = ecs::CLlmModel::TargetArch::Vulkan;
		const json j = llmModelToJson(model);
		check(j["targetArch"] == "vulkan", "model codec writes the enum as its schema string");
		ecs::CLlmModel back;
		check(llmModelFromJson(j, back) && back.targetArch == ecs::CLlmModel::TargetArch::Vulkan &&
				  back.modelId == "qwen",
			  "model codec round trip");
		ecs::CLlmModel keep;
		check(!llmModelFromJson(json{{"targetArch", "tpu"}}, keep), "unknown choice is refused");
		ecs::CLlmSession session;
		session.backendPreference = ecs::CLlmSession::BackendPreference::Cuda;
		ecs::CLlmSession sessionBack;
		check(llmSessionFromJson(llmSessionToJson(session), sessionBack) &&
				  sessionBack.backendPreference == ecs::CLlmSession::BackendPreference::Cuda,
			  "session codec round trip");
	}

	// Workspace file tools: the path guard lets in only paths under the root.
	check(llmPathUnderRoot("C:/ws", "C:/ws/a.txt") && llmPathUnderRoot("C:/ws", "C:/ws"),
		  "workspace path under the root is allowed");
	check(!llmPathUnderRoot("C:/ws", "C:/wsx/a.txt") &&
			  !llmPathUnderRoot("C:/ws", "C:/other/a.txt"),
		  "sibling prefix and other folders are refused");

	// Shared model store browser: list one file, set a favorite, read it back after a reload.
	{
		namespace fs = std::filesystem;
		const fs::path dir = fs::temp_directory_path() / "rigllm_store_check";
		std::error_code ec;
		fs::remove_all(dir, ec);
		fs::create_directories(dir, ec);
		{
			std::ofstream(dir / "tiny-test.gguf") << "x";
		}
		const auto before = llmCatalogModels(dir.string(), {".gguf"});
		check(before.size() == 1 && !before[0].favorite && before[0].label == "tiny-test",
			  "store lists one gguf with its label and no favorite");
		const bool set = !before.empty() && llmSetModelFavorite(dir.string(), before[0].id, true);
		const auto after = llmCatalogModels(dir.string(), {".gguf"});
		check(set && after.size() == 1 && after[0].favorite,
			  "favorite set in the catalog is read back after a reload");
		fs::remove_all(dir, ec);
	}
	FakeServer server;
	check(server.start(), "fake engine listening");
	LlmEndpoint endpoint;
	endpoint.port = server.port();

	// Streaming through chunked transfer cut at awkward boundaries.
	{
		LlmRequest req;
		req.messages = {{"user", "ping", {}, {}}};
		std::string streamed;
		const LlmReply reply =
			llmComplete(endpoint, req, nullptr,
						[&](const std::string& c, const std::string&) { streamed += c; });
		check(reply.ok && reply.content == "pong from the fake engine",
			  "stream decodes chunked SSE");
		check(streamed == reply.content, "deltas add up to the reply");
		check(reply.completionTokens == 9 && reply.tokPerSec > 123.0,
			  "usage and timings read from the last event");
	}

	// Schema request: whole JSON reply parses as rig.llm.model.
	{
		LlmRequest req;
		req.messages = {{"user", "describe a model", {}, {}}};
		req.jsonSchema = llmModelSchema().dump();
		req.stream = false;
		const LlmReply reply = llmComplete(endpoint, req);
		ecs::CLlmModel model;
		bool parsed = false;
		try {
			parsed = reply.ok && llmModelFromJson(json::parse(reply.content), model);
		} catch (...) {
		}
		check(parsed && model.modelId == "fake", "schema reply is a rig.llm.model");
	}

	// Tool call assembled from streamed fragments.
	{
		LlmRequest req;
		req.messages = {{"user", "look", {}, {}}};
		req.toolsJson =
			R"([{"type":"function","function":{"name":"ecs_list_entities","parameters":{"type":"object"}}}])";
		const LlmReply reply = llmComplete(endpoint, req);
		check(reply.ok && reply.toolCalls.size() == 1 &&
				  reply.toolCalls[0].name == "ecs_list_entities" &&
				  reply.toolCalls[0].arguments == "{}" && reply.toolCalls[0].id == "call_1",
			  "tool call fragments are joined");
	}

	// Agent loop: model asks for the scene, the ECS tool answers, the model reads the answer.
	{
		auto* ecsMgr = m_engine->getECSManager();
		const entt::entity e = ecsMgr->createEntity("probe");
		ecs::CLlmModel model;
		model.modelId = "probe-model";
		ecsMgr->addComponent<ecs::CLlmModel>(e, model);

		LlmChat& chat = m_llm->chat();
		chat.setEndpointSource([&](LlmEndpoint& out) {
			out = endpoint;
			return true;
		});
		check(chat.sendUser("what is in the scene?"), "chat accepts a message");
		for (int i = 0; i < 300 && chat.busy(); ++i) {
			chat.pollTools(ecsMgr);
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
		}
		check(!chat.busy(), "tool loop finishes");
		const auto lines = chat.transcriptSnapshot();
		bool sawTool = false;
		bool sawAnswer = false;
		for (const auto& line : lines) {
			sawTool = sawTool || (line.kind == LlmTranscriptLine::Kind::Tool &&
								  line.text.find("ecs_list_entities") != std::string::npos);
			sawAnswer = sawAnswer || (line.kind == LlmTranscriptLine::Kind::Assistant &&
									  line.text.find("I saw LlmModel.") != std::string::npos);
		}
		check(sawTool, "ecs_list_entities ran on the main thread");
		check(sawAnswer, "tool result reached the model (component names listed)");
	}

	server.stop();
	return g_failures == 0;
}

void LlmApp::setup() {
	spdlog::info("example-llm");
	auto* packs = m_engine->getPackManager();
	if (!packs) {
		m_failed = true;
		return;
	}
	packs->registerPack<rigkit::rigLlmComponent>();
	packs->registerPack<rigkit::rigLlm>();
	packs->initAll();
	packs->setupAll();
	m_llm = packs->getPack<rigkit::rigLlm>();

	m_failed = !m_llm || !runSelfTest();
	if (auto* win = m_engine->getWindow()) {
		glfwSetWindowShouldClose(win, GLFW_TRUE);
	}
}
