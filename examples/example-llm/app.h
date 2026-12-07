#pragma once

#include "core/U_core.h"

#include <memory>

namespace rigkit {
class rigLlm;
} // namespace rigkit

class LlmApp : public rigkit::IApp {
  public:
	void setup() override;
	void update(float) override {}

	bool failed() const { return m_failed; }

  private:
	bool runSelfTest();

	std::shared_ptr<rigkit::rigLlm> m_llm;
	bool m_failed = false;
};
