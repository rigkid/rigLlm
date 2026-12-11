#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/pack/IPack.h"
#include "ILlmBackend.h"
#include "LlmChat.h"
#include "LlmPrefs.h"

namespace rigkit {

/**
 * @brief Local LLM trunk pack.
 * @details No ImGui and no engine. Owns the backend registry and one agent conversation
 * (@ref chat). Leaf packs (**rigLlama**, **rigColibri**) call addBackend() from `setup()`;
 * panels (**rigLlmUi**) and apps read status and drive chat. The chat finds its engine through
 * the active backend (refused while none is ready) and each Update runs ready tool calls on the
 * main thread. Does not start an engine by itself: call `activeBackend()->start(model)` or let a
 * panel do it.
 */
class rigLlm : public IPack {
  public:
	rigLlm();
	~rigLlm() override;

	bool init() override;
	void setup() override;
	void update(float deltaTime) override;
	void cleanup() override;

	/**
	 * @brief Register a backend; one with the same id is replaced.
	 * @details Shared ownership: a leaf pack or its window may keep the same pointer, so the
	 * backend outlives whichever pack is torn down first.
	 */
	void addBackend(std::shared_ptr<ILlmBackend> backend);
	std::vector<ILlmBackend*> backends() const;
	/** @brief Backend by id, or nullptr. */
	ILlmBackend* backend(const std::string& id) const;

	/**
	 * @brief Backend that chat uses.
	 * @details `prefs().backend` when set and registered; otherwise the first that is ready, then
	 * the first that is available, then the first registered. nullptr when none is registered.
	 */
	ILlmBackend* activeBackend() const;
	/** @brief Choose the active backend (stored in prefs; empty = automatic). */
	void setActiveBackend(const std::string& id) { m_prefs.backend = id; }

	LlmChat& chat() { return m_chat; }
	LlmPrefs& prefs() { return m_prefs; }
	const LlmPrefs& prefs() const { return m_prefs; }

  private:
	LlmPrefs m_prefs;
	std::vector<std::shared_ptr<ILlmBackend>> m_backends;
	LlmChat m_chat;
};

} // namespace rigkit
