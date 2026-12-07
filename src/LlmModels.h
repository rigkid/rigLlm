#pragma once

#include <string>
#include <vector>

namespace rigkit {

/**
 * @brief Model files of the shared `llm` lane (or any folder) found on disk.
 * @details Usage: `llmScanModels(AppPaths::getSharedModelsDir("llm"), {".gguf"})` from a leaf
 * backend's refresh. Indexes the folder with a rigAssetLib catalog (so ids and favorites are
 * shared by every app using it) and returns absolute paths sorted by path. Walks the disk once
 * per call - never call per frame. Returns empty when the folder does not exist; never creates
 * it and never downloads.
 */
std::vector<std::string> llmScanModels(const std::string& dir,
									   const std::vector<std::string>& extensions);

/** @brief One model file in a shared store folder, with its catalog record. */
struct LlmModelEntry {
	std::string id;	   ///< Catalog id; pass to llmSetModelFavorite().
	std::string path;  ///< Absolute path of the file.
	std::string label; ///< Catalog label, or the file name without its extension.
	bool favorite = false;
};

/**
 * @brief Catalog view of a model folder for panels: present files with ids and favorites.
 * @details Usage: a store browser calls this from a Refresh button, not per frame. Same scan and
 * `.rigkit-catalog.json` as llmScanModels(), so favorites set here are shared with other apps.
 * Sorted favorites first, then by label. Empty when @p dir does not exist.
 */
std::vector<LlmModelEntry> llmCatalogModels(const std::string& dir,
											const std::vector<std::string>& extensions);

/**
 * @brief Set or clear the favorite flag of one catalog record in @p dir and save the catalog.
 * @return false when the catalog cannot be read or written, or the id is unknown.
 */
bool llmSetModelFavorite(const std::string& dir, const std::string& id, bool on);

} // namespace rigkit
