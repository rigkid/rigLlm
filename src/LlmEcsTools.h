#pragma once

namespace rigkit {

class LlmChat;

/**
 * @brief Give @p chat the built-in ECS tools: look at the live scene and change one field.
 * @details Adds `ecs_list_entities` (names and component names), `ecs_inspect_entity` (all
 * registered component fields of one entity as JSON) and `ecs_set_property` (one field of one
 * component; asks for Allow first). They work over the component catalog and `GetProperties()`,
 * so every registered component is visible without per-type code. Entities are addressed by the
 * integer id `ecs_list_entities` returns. Does not create or destroy entities and does not touch
 * the filesystem. Call again to re-add; tools of the same name are replaced.
 */
void llmAddEcsTools(LlmChat& chat);

} // namespace rigkit
