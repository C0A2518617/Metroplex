#include "engine/assets/texture_pool_cache.h"
#include <array>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
void check(bool value, const char* message) {
    if (!value) { std::cerr << message << '\n'; std::exit(1); }
}
}
int main() {
    using namespace metroplex::assets;
    // Tight signage atlases must retain their 2048px resident format through
    // both BC7 and the local RGBA fallback, including emissive pool identity.
    for(const auto dimension:{512U,1024U,2048U}) for(const bool compressed:{false,true})
        for(const bool emissive:{false,true}) {
            const auto pool=texture_pool_index(dimension,compressed,emissive);
            const auto format=texture_pool_format(pool);
            check(pool<texture_pool_count && format.dimension==dimension &&
                format.compressed==compressed && format.emissive==emissive,"pool format round trip");
        }
    const auto atlas_bytes=texture_mip_bytes(2048,true);
    TexturePoolCache atlas_cache(atlas_bytes*4U);
    const std::array<std::uint32_t,3> atlas_ids{1442U,1451U,1452U};
    atlas_cache.begin_frame(atlas_ids);
    const auto atlas_pool=texture_pool_index(2048,true,false);
    for (const auto id : atlas_ids)
        check(atlas_cache.acquire(id,atlas_pool).has_value() &&
            atlas_cache.allocated_bytes()<=atlas_cache.budget() && atlas_cache.reference(id).pool==atlas_pool+1U,
            "sign, room and banner atlases have distinct budgeted resident slices");
    check(atlas_cache.reference(1451U).slice!=atlas_cache.reference(1452U).slice,
        "room and banner texture IDs do not alias");
    constexpr auto slice = texture_mip_bytes(512, true);
    check(slice == 349552, "BC7 includes the two minimum-sized tail blocks");
    TexturePoolCache cache(slice * 2);
    const auto initial_generation = cache.reference_generation();
    std::array<std::uint32_t, 2> first{2001, 4000000000U};
    cache.begin_frame(first);
    check(cache.reference_generation() == initial_generation, "usage tracking does not change reference generation");
    check(cache.acquire(first[0], 0).has_value(), "first stable ID uploaded");
    check(cache.reference_generation() != initial_generation, "new mapping invalidates reference tables");
    check(cache.acquire(first[1], 0).has_value(), "large sparse stable ID uploaded");
    check(cache.allocated_bytes() <= cache.budget(), "budget respected");
    check(!cache.acquire(2002, 0), "all requested slots protected");
    const std::array<std::uint32_t, 1> next{2002};
    cache.begin_frame(next);
    const auto replacement = cache.acquire(2002, 0);
    check(replacement && replacement->upload && replacement->evicted_id, "LRU replaced an unused slot");
    check(!cache.reference(replacement->evicted_id).resident, "evicted IDs never alias reused slots");
    check(cache.reference(2002).resident, "new ID resolves");
    const auto resident_generation = cache.reference_generation();
    check(!cache.acquire(2002, 0)->upload, "resident request causes no transfer");
    cache.begin_frame(next);
    check(cache.reference_generation() == resident_generation, "resident reuse preserves reference tables");
    const auto before = cache.allocated_bytes();
    auto candidate = cache;
    candidate.begin_frame(first);
    check(candidate.acquire(first[0], 0).has_value(), "staging copy admits reload");
    check(cache.allocated_bytes() == before && cache.reference(2002).resident,
        "failed/unpublished staging cannot change live mapping");
    check(cache.reference_generation() == resident_generation && candidate.reference_generation() != resident_generation,
        "unpublished staging invalidates only its own reference generation");

    TexturePoolCache aligned(slice * 2);
    aligned.begin_frame(next);
    check(aligned.acquire(2002, 0).has_value(), "aligned pool starts with one physical slot");
    aligned.begin_frame(first);
    check(aligned.acquire(first[0], 0, false).has_value(), "growth rejection can reuse an unrequested slot");
    check(aligned.capacity(0) == 1 && !aligned.reference(2002).resident,
        "alignment fallback preserves capacity and invalidates the reused ID");
    check(!aligned.acquire(first[1], 0, false), "alignment fallback never overwrites a required slot");

    TexturePoolCache mixed(texture_mip_bytes(512, false));
    mixed.begin_frame(next);
    check(mixed.acquire(2002, 0).has_value(), "BC7 group allocated on demand");
    const std::array<std::uint32_t, 1> rgba{3000};
    mixed.begin_frame(rgba);
    check(mixed.acquire(3000, 1).has_value(), "unused group reclaimed for RGBA fallback");
    check(mixed.capacity(0) == 0 && !mixed.reference(2002).resident,
        "reclaimed group invalidates all its IDs");
    check(mixed.reference(3000).pool == 2, "GPU pool numbering is one based");

    TexturePoolCache failed_growth(slice);
    failed_growth.begin_frame(next);
    check(failed_growth.acquire(2002, 0).has_value(), "small pool resident before failed growth");
    const auto before_failed_growth = failed_growth.reference_generation();
    const std::array<std::uint32_t, 1> too_large{3001};
    failed_growth.begin_frame(too_large);
    check(!failed_growth.acquire(3001, 2) && !failed_growth.reference(2002).resident &&
        failed_growth.reference_generation() != before_failed_growth,
        "failed allocation still invalidates references if it reclaimed another pool");

    TexturePoolCache shrink(texture_mip_bytes(512, false) + texture_mip_bytes(1024, true));
    const std::array<std::uint32_t, 2> rgba_pair{3, 2001};
    shrink.begin_frame(rgba_pair);
    check(shrink.acquire(3, 1) && shrink.acquire(2001, 1), "RGBA pair populated");
    const std::array<std::uint32_t, 2> cross_format{3, 2003};
    shrink.begin_frame(cross_format);
    check(shrink.acquire(2003, 2).has_value(), "unused RGBA tail reclaimed for 1024 BC7");
    check(shrink.capacity(1) == 1 && shrink.reference(3).resident && !shrink.reference(2001).resident,
        "shrinking retains the pinned slice and invalidates only the free tail");

    TexturePoolCache many(slice * 8);
    for (std::uint32_t id = 177; id < 2677; ++id) {
        const std::array<std::uint32_t, 1> demand{id};
        many.begin_frame(demand);
        check(many.acquire(id, 0).has_value(), "2500 different IDs stream through the bounded pool");
        check(many.allocated_bytes() <= many.budget(), "streaming never exceeds budget");
    }
    check(many.resident_count() == 8 && many.evictions() == 2492, "bounded residency independent of catalog size");
    check(!many.acquire(0, 0) && !many.acquire(8000, texture_pool_count), "invalid requests rejected");
    std::cout << "texture pool cache checks passed\n";
}
