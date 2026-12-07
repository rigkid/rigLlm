#include "LlmModels.h"

#include "ModelCatalog.h"

#include <algorithm>
#include <filesystem>

namespace rigkit {

std::vector<std::string> llmScanModels(const std::string& dir,
									   const std::vector<std::string>& extensions) {
	asset::Catalog catalog;
	if (!asset::scanModelLane(catalog, dir, extensions)) {
		return {};
	}
	return asset::modelFiles(catalog);
}

std::vector<LlmModelEntry> llmCatalogModels(const std::string& dir,
											const std::vector<std::string>& extensions) {
	namespace fs = std::filesystem;
	asset::Catalog catalog;
	if (!asset::scanModelLane(catalog, dir, extensions)) {
		return {};
	}
	std::vector<LlmModelEntry> out;
	for (const auto& rec : catalog.assets()) {
		if (!catalog.present(rec)) {
			continue;
		}
		LlmModelEntry e;
		e.id = rec.id;
		e.path = catalog.absolutePath(rec);
		e.label = rec.label.empty() ? fs::path(rec.rel).stem().string() : rec.label;
		e.favorite = rec.favorite;
		out.push_back(std::move(e));
	}
	std::sort(out.begin(), out.end(), [](const LlmModelEntry& a, const LlmModelEntry& b) {
		if (a.favorite != b.favorite) {
			return a.favorite;
		}
		return a.label < b.label;
	});
	return out;
}

bool llmSetModelFavorite(const std::string& dir, const std::string& id, bool on) {
	namespace fs = std::filesystem;
	std::error_code ec;
	if (dir.empty() || !fs::is_directory(dir, ec)) {
		return false;
	}
	// Load only: no root walk, so the catalog keeps every record it already has.
	asset::Catalog catalog;
	catalog.setPath((fs::path(dir) / ".rigkit-catalog.json").string());
	if (!catalog.load() || !catalog.setFavorite(id, on)) {
		return false;
	}
	return catalog.save();
}

} // namespace rigkit