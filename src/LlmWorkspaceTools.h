#pragma once

#include <functional>
#include <string>

namespace rigkit {

class LlmChat;

/**
 * @brief Give @p chat `read_text_file` and `write_text_file` under a workspace root.
 * @details Usage: call once per chat, after the app picks its workspace. @p workspaceRoot is asked
 * on every tool call, so a root that changes in Preferences applies at once. Paths must be absolute
 * and under the root; anything else is refused. Reads prefer the live `CCode` buffer (via
 * **rigAcp** CodeBridge). Writes update the buffer and the disk file, and wait for Allow first.
 * Does not choose a root for you and does not add tools to a chat that never calls it.
 */
void llmAddWorkspaceTools(LlmChat& chat, std::function<std::string()> workspaceRoot);

/** @brief True when @p absPath is @p root or lies below it (both are normalized first). */
bool llmPathUnderRoot(const std::string& root, const std::string& absPath);

} // namespace rigkit
