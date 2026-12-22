#include "LlmEcsTools.h"

#include "ecs/EcsToolOps.h"
#include "LlmChat.h"

namespace rigkit {
namespace {

std::string listEntities(MEcs& ecs, const json&, std::string&) {
	return ecsListEntities(ecs).dump();
}

std::string inspectEntity(MEcs& ecs, const json& args, std::string& err) {
	json out;
	if (!ecsInspectEntity(ecs, args, out, err)) {
		return {};
	}
	return out.dump();
}

std::string setProperty(MEcs& ecs, const json& args, std::string& err) {
	if (!ecsSetProperty(ecs, args, err)) {
		return {};
	}
	return "ok";
}

} // namespace

void llmAddEcsTools(LlmChat& chat) {
	LlmToolDef list;
	list.name = "ecs_list_entities";
	list.description =
		"List the entities in the open scene: integer id, name, and the names of the "
		"components each carries.";
	list.parameters = {{"type", "object"}, {"properties", json::object()}};
	list.fn = listEntities;
	chat.addTool(std::move(list));

	LlmToolDef inspect;
	inspect.name = "ecs_inspect_entity";
	inspect.description = "Return every registered component of one entity with its field values.";
	inspect.parameters = {{"type", "object"},
						  {"properties", {{"entity", {{"type", "integer"}}}}},
						  {"required", json::array({"entity"})}};
	inspect.fn = inspectEntity;
	chat.addTool(std::move(inspect));

	LlmToolDef set;
	set.name = "ecs_set_property";
	set.description = "Set one field of one component on an entity. Field names and value shapes "
					  "come from ecs_inspect_entity.";
	set.needsConfirm = true;
	set.parameters = {{"type", "object"},
					  {"properties",
					   {{"entity", {{"type", "integer"}}},
						{"component", {{"type", "string"}}},
						{"property", {{"type", "string"}}},
						{"value", json::object()}}},
					  {"required", json::array({"entity", "component", "property", "value"})}};
	set.fn = setProperty;
	chat.addTool(std::move(set));
}

} // namespace rigkit
