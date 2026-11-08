#include "engine/assets/growable_buildings.h"
#include "engine/assets/first4_baseline/photo_house_0.h"
#include "engine/assets/first4_pass1/photo_house_0.h"
#include "engine/assets/first4_baseline/industrial_small.h"
#include "engine/assets/first4_pass1/industrial_small.h"
#include "engine/assets/industrial_small.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

using namespace metroplex::assets;

namespace {
void require(bool condition,const std::string& message) {
    if(!condition)throw std::runtime_error(message);
}

// Inventory comparisons must use a pre-change capture from the same toolchain
// and build flags. Authored geometry uses libm (atan/sqrt in growable_buildings,
// sin/cos/atan2/tan in first4 grocery), so float-bit hashes are not portable
// constants. --inventory emits a capture; --compare-inventory PATH verifies it.
// The GCC 14.2/Linux pre-extraction capture at 9776fba had SHA256:
// 04e9caf1cb7a3aabcc19ad988a06338c7c1fc47b05a32fe7a076a66fecabfb9e.
// Include document.revision (excluded by deterministic_hash) and boundaries.
struct Digest {
    std::uint64_t value=1469598103934665603ULL;
    void add(std::uint64_t item) { value^=item;value*=1099511628211ULL; }
    void document(const AssetRevision& revision,const AssetDocument& document) {
        for(const auto word:revision.id.words)add(word);
        add(revision.revision);add(document.revision);add(deterministic_hash(document));
        add(document.materials.size());add(document.objects.size());add(document.appearances.size());
    }
};

std::uint64_t palette_digest(std::span<const PublishedBuildingAsset> assets) {
    Digest digest;digest.add(assets.size());
    for(const auto& item:assets)digest.document(item.revision,item.document);
    return digest.value;
}

struct HistoryDigest { std::uint64_t value;std::size_t resolved; };
HistoryDigest history_digest(const GrowableBuildingCatalog& catalog) {
    Digest digest;digest.add(catalog.size());
    std::size_t resolved=0;
    for(const auto& item:catalog.assets()) {
        // Include absent revisions too: filling a previously missing revision
        // or leaking a future revision changes this compatibility inventory.
        require(item.revision.revision<256,"revision exceeds baseline probe range");
        for(std::uint64_t revision=0;revision<256;++revision) {
            const AssetRevision reference{item.revision.id,revision};
            const auto* document=catalog.resolve(reference);
            digest.add(document?1U:0U);
            if(document) { ++resolved;digest.document(reference,*document); }
        }
    }
    return {digest.value,resolved};
}

void print_item(std::ostream& output,const char* mode,const char* path,std::size_t slot,
    const AssetRevision& revision,const AssetDocument& document) {
    output<<mode<<' '<<path<<' '<<slot<<' '<<to_string(revision.id)<<' '
        <<revision.revision<<' '<<document.revision<<' '<<deterministic_hash(document)<<' '
        <<document.materials.size()<<' '<<document.objects.size()<<' '<<document.appearances.size()<<'\n';
}

void check_mode(BuiltinBuildingRevisions mode,std::ostream* inventory) {
    const bool current=mode==BuiltinBuildingRevisions::Current;
    const char* name=current?"current":"before";
    GrowableBuildingCatalog catalog;catalog.reset_to_builtins(mode, GeneratedBuildingMode::Off);
    const auto generated=make_builtin_growable_buildings(mode, GeneratedBuildingMode::Off);
    require(catalog.size()==94 && generated.size()==94,"baseline palette size changed");
    const auto history=history_digest(catalog);
    require(history.resolved==(current?401U:241U),std::string(name)+" historical resolution count changed");
    for(std::size_t slot=0;slot<catalog.size();++slot) {
        const auto& item=catalog.assets()[slot];
        const auto& factory=generated[slot];
        require(item.revision==factory.revision && item.document.revision==factory.document.revision &&
            deterministic_hash(item.document)==deterministic_hash(factory.document),
            std::string(name)+" factory/reset mismatch at slot "+std::to_string(slot));
        require(catalog.resolve(item.revision)==&item.document,"current revision does not resolve to palette");
        if(inventory) {
            print_item(*inventory,name,"factory",slot,factory.revision,factory.document);
            print_item(*inventory,name,"catalog",slot,item.revision,item.document);
            for(std::uint64_t revision=0;revision<256;++revision) {
                const AssetRevision reference{item.revision.id,revision};
                if(const auto* document=catalog.resolve(reference))
                    print_item(*inventory,name,"resolve",slot,reference,*document);
            }
        }
    }
    if(inventory)*inventory<<"SUMMARY "<<name<<" assets="<<generated.size()<<" resolved="<<history.resolved
        <<" factory="<<palette_digest(generated)<<" catalog="<<palette_digest(catalog.assets())
        <<" history="<<history.value<<'\n';
}

void check_reference_ancestry() {
    GrowableBuildingCatalog current,before;
    current.reset_to_builtins(BuiltinBuildingRevisions::Current, GeneratedBuildingMode::Off);before.reset_to_builtins(BuiltinBuildingRevisions::BeforeReferenceBatch);
    for(std::size_t slot=0;slot<before.size();++slot) {
        const auto& old=before.assets()[slot];
        const auto& latest=current.assets()[slot];
        require(old.revision.id==latest.revision.id && old.revision.revision<=latest.revision.revision,
            "reference batch changed a building identity or regressed its revision");
        const auto* archived=current.resolve(old.revision);
        require(archived && deterministic_hash(*archived)==deterministic_hash(old.document),
            "pre-reference document no longer resolves unchanged");
        for(auto revision=old.revision.revision;revision<=latest.revision.revision;++revision)
            require(current.resolve({old.revision.id,revision})!=nullptr,"reference revision chain has a hole");
    }
    // These intermediate stages exist only along the archiving path and must
    // survive even though later registrations replace their palette entries.
    for(const auto& [slot,last]:{std::pair{0U,4U},{8U,9U},{9U,3U},{15U,6U}})
        for(std::uint64_t revision=1;revision<=last;++revision)
            require(before.resolve({before.assets()[slot].revision.id,revision})!=nullptr,
                "first4/grocery/cafe historical stage was lost");
}


// Compare archived shapes and materials against their retained authoring
// definitions on the running toolchain, rather than foreign float-bit hashes.
void check_archived_shapes() {
    GrowableBuildingCatalog catalog;
    catalog.reset_to_builtins(BuiltinBuildingRevisions::BeforeReferenceBatch);
    const auto frozen=[&](std::uint64_t revision,AssetDocument expected) {
        const auto* actual=catalog.resolve({expected.id,revision});
        require(actual!=nullptr,"frozen historical shape missing");
        auto geometry=*actual;
        // Industrial palette variants are appended by the catalog, outside
        // these frozen shape generators; their counts are checked below.
        geometry.appearances.clear();expected.appearances.clear();
        require(geometry.revision==expected.revision &&
            deterministic_hash(geometry)==deterministic_hash(expected),
            "frozen historical shape/material mismatch for "+to_string(expected.id)+
            " revision "+std::to_string(revision));
    };
    frozen(2,first4_baseline_house::document());
    auto house=first4_pass1_house::document();house.provenance+="; first4 reference house v1";
    frozen(3,std::move(house));
    frozen(2,industrial_small::revision2_workshop_document());
    frozen(3,industrial_small::revision3_workshop_document());
    frozen(4,first4_baseline_industrial::document(15));
    frozen(5,first4_pass1_industrial::document(15));

    // Stable structural checks cover each grocery/cafe stage even when a
    // same-toolchain pre-change inventory is not supplied to this test run.
    struct Stage {std::size_t slot;std::uint64_t revision;std::size_t materials,objects,appearances;};
    for(const auto& stage:{
        Stage{8,1,29,383,0},Stage{8,2,32,259,3},Stage{8,3,34,303,3},
        Stage{8,4,36,303,3},Stage{8,5,44,328,3},Stage{8,6,51,365,3},
        Stage{8,7,63,393,3},Stage{8,8,60,410,3},Stage{8,9,60,410,3},
        Stage{9,1,24,213,5},Stage{9,2,25,232,3},Stage{9,3,36,273,3},
        Stage{15,2,10,177,3},Stage{15,3,14,182,3},
        Stage{15,4,24,222,3},Stage{15,5,33,341,3}}) {
        const auto* document=catalog.resolve({catalog.assets()[stage.slot].revision.id,stage.revision});
        require(document && document->materials.size()==stage.materials &&
            document->objects.size()==stage.objects && document->appearances.size()==stage.appearances,
            "historical shape/material/palette structure changed at slot "+std::to_string(stage.slot)+
            " revision "+std::to_string(stage.revision));
    }
}

struct TemporaryDirectory {
    std::filesystem::path path=std::filesystem::temp_directory_path()/
        ("metroplex-catalog-compatibility-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~TemporaryDirectory() { std::error_code error;std::filesystem::remove_all(path,error); }
};

void check_immutable_snapshots() {
    GrowableBuildingCatalog catalog;catalog.reset_to_builtins(BuiltinBuildingRevisions::Current, GeneratedBuildingMode::Off);
    const auto snapshot=catalog;
    const auto original_palette=palette_digest(snapshot.assets());
    const auto original_history=history_digest(snapshot).value;
    const auto active_revision=snapshot.assets()[9].revision;
    const AssetRevision historical_revision{active_revision.id,1U};
    const auto* active=snapshot.resolve(active_revision);
    const auto* historical=snapshot.resolve(historical_revision);
    require(active && historical,"snapshot fixture revisions missing");
    const auto active_hash=deterministic_hash(*active),historical_hash=deterministic_hash(*historical);
    catalog.reset_to_builtins(BuiltinBuildingRevisions::BeforeReferenceBatch);
    require(snapshot.resolve(active_revision)==active && deterministic_hash(*active)==active_hash &&
        snapshot.resolve(historical_revision)==historical && deterministic_hash(*historical)==historical_hash,
        "reset mutated a shared snapshot");

    TemporaryDirectory temporary;
    PublishedAssetCatalog published;
    auto replacement=*historical;replacement.provenance+="; compatibility archive replacement";
    AssetRevision replacement_revision;std::string error;
    require(published.publish(replacement,temporary.path/"first",replacement_revision,&error),error);
    require(replacement_revision==historical_revision,"published fixture did not target historical revision");
    auto extra=snapshot.assets()[0].document;
    extra.id=make_test_asset_uuid(0x434154414c4f4755ULL);extra.name="Snapshot compatibility fixture";
    AssetRevision extra_revision;
    require(published.publish(extra,temporary.path/"first",extra_revision,&error),error);
    const auto before_append=catalog;
    catalog.append(published);
    require(catalog.size()==95 && before_append.size()==94,"append changed a previous snapshot's palette");
    require(deterministic_hash(*catalog.resolve(historical_revision))==deterministic_hash(replacement),
        "append did not replace the requested historical document");
    require(deterministic_hash(*before_append.resolve(historical_revision))==historical_hash &&
        deterministic_hash(*historical)==historical_hash,"append mutated historical documents in a snapshot");
    require(catalog.resolve(extra_revision)!=nullptr && before_append.resolve(extra_revision)==nullptr,
        "new publication leaked into a previous snapshot");

    const auto extended_snapshot=catalog;
    const auto* extra_before=extended_snapshot.resolve(extra_revision);
    PublishedAssetCatalog changed;
    extra.provenance+="; compatibility active replacement";
    AssetRevision changed_revision;
    require(changed.publish(extra,temporary.path/"second",changed_revision,&error),error);
    require(changed_revision==extra_revision,"published fixture did not target active revision");
    catalog.append(changed);
    require(deterministic_hash(*catalog.resolve(extra_revision))==deterministic_hash(extra) &&
        deterministic_hash(*extra_before)!=deterministic_hash(extra),"active replacement mutated a shared snapshot");
    require(palette_digest(snapshot.assets())==original_palette &&
        history_digest(snapshot).value==original_history,"original snapshot changed after publication");
}
} // namespace

int main(int argc,char** argv) try {
    const bool inventory=argc==2 && std::string_view(argv[1])=="--inventory";
    const bool compare=argc==3 && std::string_view(argv[1])=="--compare-inventory";
    require(argc==1 || inventory || compare,
        "usage: building_catalog_compatibility_tests [--inventory | --compare-inventory SAME_TOOLCHAIN_BASELINE]");
    std::ostringstream captured;
    std::ostream* output=inventory?&std::cout:compare?&captured:nullptr;
    check_mode(BuiltinBuildingRevisions::Current,output);
    check_mode(BuiltinBuildingRevisions::BeforeReferenceBatch,output);
    check_reference_ancestry();
    check_archived_shapes();
    check_immutable_snapshots();
    if(compare) {
        // Text mode also normalizes a same-platform Windows stdout capture (CRLF).
        std::ifstream baseline(argv[2]);
        require(baseline.is_open(),"cannot open same-toolchain baseline inventory");
        const std::string expected{std::istreambuf_iterator<char>{baseline},std::istreambuf_iterator<char>{}};
        require(!baseline.bad(),"cannot read same-toolchain baseline inventory");
        require(captured.str()==expected,"same-toolchain baseline inventory changed");
    }
    if(!inventory)std::cout<<"Building catalog compatibility: 94 entries per mode, 401/241 resolutions, frozen shapes and immutable snapshots passed"
        <<(compare?"; same-toolchain baseline inventory matched\n":"\n");
    return 0;
} catch(const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
