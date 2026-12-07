#pragma once

#include <string>

#include "core/json.h"
#include "CLlmModel.h"
#include "CLlmSession.h"
#include "LlmClient.h"

namespace rigkit {

/**
 * @brief JSON for `rig.llm.model` and `rig.llm.session` exactly as the RigWorks schemas spell
 * them (enum choices are strings such as `"hailo10h"`, `"vulkan"`).
 * @details The generic property serializer writes enums as integers; these write the portable
 * form. Entity references (`asset`, `model`) are document-local ids owned by the `.rig` layer
 * (**rigProject** remaps them on load), so they are neither written nor read here. The From
 * functions return false and leave @p out untouched when a field has the wrong type or an unknown
 * choice; missing keys keep the value already in @p out.
 */
json llmModelToJson(const ecs::CLlmModel& model);
bool llmModelFromJson(const json& j, ecs::CLlmModel& out);
json llmSessionToJson(const ecs::CLlmSession& session);
bool llmSessionFromJson(const json& j, ecs::CLlmSession& out);

/**
 * @brief JSON Schema (draft 2020-12, no external `$ref`) for one `rig.llm.model` value.
 * @details Self-contained so it can be handed to `LlmRequest::jsonSchema` and compiled into a
 * sampling grammar. Mirrors the RigWorks `rig.llm.model` schema minus entity references.
 */
json llmModelSchema();
/** @brief Same as llmModelSchema() for `rig.llm.session`. */
json llmSessionSchema();

/**
 * @brief Copy a session's sampling into @p req (temperature, topP, maxTokens).
 * @details Does not pick the engine or model; the backend answers the session's preference.
 */
void llmApplySession(const ecs::CLlmSession& session, LlmRequest& req);

} // namespace rigkit
