#include "rigLlm.h"

#include "core/RigKitEngine.h"
#include "core/pack/PackRegistry.h"
#include "core/util/MSettings.h"
#include "ecs/MEcs.h"
#include "LlmEcsTools.h"

#include <spdlog/spdlog.h>

namespace rigkit {

rigLlm::rigLlm() : IPack("rigLlm") {}

rigLlm::~rigLlm() = default;

bool rigLlm::init() {
	m_chat.setEndpointSource([this](LlmEndpoint& out) {
		const ILlmBackend* b = activeBackend();
		return b && b->endpoint(out);
	});
	spdlog::info("[rigLlm] init");
	return true;
}

void rigLlm::setup() {
	auto* engine = getEngine();
	if (!engine) {
		return;
	}

	auto applyPrefs = [this]() {
		m_chat.setSampling(m_prefs.temperature, m_prefs.topP, m_prefs.maxTokens);
	};
	applyPrefs();
	if (auto* settings = engine->getSettingsManager()) {
		settings->registerPreferences("rigLlm.prefs", "rigLlm", &m_prefs, applyPrefs, "AI");
		settings->clearDirty();
	}

	llmAddEcsTools(m_chat);

	if (auto* ecs = engine->getECSManager()) {
		ecs->registerSystem("rigLlm.tick", SystemPhase::Update,
							[this](MEcs& world) { m_chat.pollTools(&world); });
	}
	spdlog::info("[rigLlm] setup - backends={}", m_backends.size());
}

void rigLlm::cleanup() {
	m_chat.cancel();
	for (auto& b : m_backends) {
		b->stop();
	}
	if (auto* engine = getEngine()) {
		if (auto* settings = engine->getSettingsManager()) {
			settings->unregisterPreferences("rigLlm.prefs");
		}
	}
}

void rigLlm::addBackend(std::shared_ptr<ILlmBackend> backend) {
	if (!backend) {
		return;
	}
	for (auto& existing : m_backends) {
		if (existing->id() == backend->id()) {
			existing->stop();
			existing = std::move(backend);
			return;
		}
	}
	m_backends.push_back(std::move(backend));
}

std::vector<ILlmBackend*> rigLlm::backends() const {
	std::vector<ILlmBackend*> out;
	out.reserve(m_backends.size());
	for (const auto& b : m_backends) {
		out.push_back(b.get());
	}
	return out;
}

ILlmBackend* rigLlm::backend(const std::string& id) const {
	for (const auto& b : m_backends) {
		if (b->id() == id) {
			return b.get();
		}
	}
	return nullptr;
}

ILlmBackend* rigLlm::activeBackend() const {
	if (!m_prefs.backend.empty()) {
		if (ILlmBackend* chosen = backend(m_prefs.backend)) {
			return chosen;
		}
	}
	ILlmBackend* firstAvailable = nullptr;
	for (const auto& b : m_backends) {
		const LlmBackendStatus s = b->status();
		if (s.ready) {
			return b.get();
		}
		if (s.available && !firstAvailable) {
			firstAvailable = b.get();
		}
	}
	if (firstAvailable) {
		return firstAvailable;
	}
	return m_backends.empty() ? nullptr : m_backends.front().get();
}

} // namespace rigkit

namespace {
struct rigLlmRegistrar {
	rigLlmRegistrar() {
		rigkit::PackRegistry::instance().addFactory("rigLlm", []() {
			return std::shared_ptr<rigkit::IPack>(std::make_shared<rigkit::rigLlm>());
		});
	}
};
static rigLlmRegistrar rigLlm_auto_reg;
} // namespace
