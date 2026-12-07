#include "LlmWorkspaceTools.h"

#include "core/json.h"
#include "CodeBridge.h"
#include "LlmChat.h"

namespace rigkit {

bool llmPathUnderRoot(const std::string& root, const std::string& absPath) {
	const std::string r = CodeBridge::normalizePath(root);
	const std::string p = CodeBridge::normalizePath(absPath);
	if (p == r) {
		return true;
	}
#if defined(_WIN32)
	const char sep = '\\';
#else
	const char sep = '/';
#endif
	if (p.size() <= r.size() || p.compare(0, r.size(), r) != 0) {
		return false;
	}
	return p[r.size()] == sep;
}

void llmAddWorkspaceTools(LlmChat& chat, std::function<std::string()> workspaceRoot) {
	LlmToolDef readTool;
	readTool.name = "read_text_file";
	readTool.description =
		"Read a UTF-8 text file under the workspace (live CCode buffer preferred).";
	readTool.needsConfirm = false;
	readTool.parameters = {{"type", "object"},
						   {"properties",
							{{"path", {{"type", "string"}}},
							 {"line", {{"type", "integer"}}},
							 {"limit", {{"type", "integer"}}}}},
						   {"required", json::array({"path"})}};
	readTool.fn = [workspaceRoot](MEcs& ecs, const json& args, std::string& err) -> std::string {
		const std::string path = args.value("path", "");
		if (path.empty() || !llmPathUnderRoot(workspaceRoot(), path)) {
			err = "path outside workspace";
			return {};
		}
		const int line = args.value("line", 0);
		const int limit = args.value("limit", 0);
		auto text = CodeBridge::readText(ecs, path, line, limit);
		if (!text) {
			err = "file not found: " + path;
			return {};
		}
		return *text;
	};
	chat.addTool(std::move(readTool));

	LlmToolDef writeTool;
	writeTool.name = "write_text_file";
	writeTool.description = "Write a UTF-8 text file under the workspace (updates CCode + disk).";
	writeTool.needsConfirm = true;
	writeTool.parameters = {
		{"type", "object"},
		{"properties", {{"path", {{"type", "string"}}}, {"content", {{"type", "string"}}}}},
		{"required", json::array({"path", "content"})}};
	writeTool.fn = [workspaceRoot](MEcs& ecs, const json& args, std::string& err) -> std::string {
		const std::string path = args.value("path", "");
		const std::string content = args.value("content", "");
		if (path.empty() || !llmPathUnderRoot(workspaceRoot(), path)) {
			err = "path outside workspace";
			return {};
		}
		if (!CodeBridge::writeText(ecs, path, content)) {
			err = "write failed: " + path;
			return {};
		}
		return "ok";
	};
	chat.addTool(std::move(writeTool));
}

} // namespace rigkit
