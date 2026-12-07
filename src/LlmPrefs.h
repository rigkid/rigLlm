#pragma once

#include <string>
#include <vector>

#include "ecs/PropertyReflection.h"

namespace rigkit {

/**
 * @brief Preferences for **rigLlm** (File > Preferences).
 * @details `backend` is the chosen backend id, empty = automatic (first backend that is ready,
 * then first that can start). `model` is the last model picked for that backend; empty = the
 * backend's default. Engine-specific knobs (ports, GPU layers) live in the leaf packs' prefs.
 */
struct LlmPrefs {
	std::string backend;
	std::string model;
	float temperature = 0.7f;
	float topP = 0.95f;
	int maxTokens = 512;

	std::vector<sProp> GetProperties() {
		return {
			{0, "Backend", EPT_STRING, &backend},		 {1, "Model", EPT_STRING, &model},
			{2, "Temperature", EPT_FLOAT, &temperature}, {3, "Top P", EPT_FLOAT, &topP},
			{4, "Max Tokens", EPT_INT, &maxTokens},
		};
	}
};

} // namespace rigkit
