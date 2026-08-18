#pragma once
#include "engine/assets/asset_builder.h"
#include <filesystem>
#include <string>
#include <vector>
namespace metroplex::assets {
class PublishedAssetCatalog {
public:
    bool publish(const AssetDocument&, const std::filesystem::path& root, AssetRevision&, std::string* error=nullptr);
    bool load_directory(const std::filesystem::path& root, std::string* error=nullptr);
    const AssetDocument* resolve(const AssetRevision&) const noexcept;
    std::vector<AssetRevision> revisions() const;
    std::size_t size() const noexcept { return records_.size(); }
private:
    struct Record { AssetRevision ref; AssetDocument document; std::uint64_t hash=0; };
    std::vector<Record> records_;
};
}
