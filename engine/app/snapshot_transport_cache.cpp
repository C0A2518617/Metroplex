#include "engine/app/snapshot_transport_cache.h"
#include <stdexcept>
#include <utility>

namespace metroplex::app {
SnapshotTransportPacket SnapshotTransportCache::prepare(std::string_view full,
    SnapshotFieldRange history_range, SnapshotFieldRange feed_range,
    std::string_view history, std::string_view feed,
    std::uint64_t bridge_generation, std::uint64_t city_generation) const {
    if (history_range.begin > history_range.end || history_range.end > feed_range.begin ||
        feed_range.begin > feed_range.end || feed_range.end > full.size())
        throw std::invalid_argument("invalid snapshot field ranges");
    const bool same_generation = valid_ && bridge_generation_ == bridge_generation && city_generation_ == city_generation;
    const bool skip_history = same_generation && history_ == history;
    const bool skip_feed = same_generation && feed_ == feed;
    SnapshotTransportPacket packet;
    packet.bridge_generation=bridge_generation; packet.city_generation=city_generation;
    if(!skip_history)packet.history.emplace(history);
    if(!skip_feed)packet.feed.emplace(feed);
    // An explicit marker lets a fresh/reloaded document reject a partial
    // packet even if an old document's delayed ready message reaches the host.
    constexpr std::string_view delta_marker=",\"snapshotDelta\":true";
    const bool partial=skip_history || skip_feed;
    packet.is_delta=partial;
    packet.json.reserve(full.size()-(skip_history?history_range.end-history_range.begin:0U)-
        (skip_feed?feed_range.end-feed_range.begin:0U)+(partial?delta_marker.size():0U));
    packet.json.append(full.substr(0,history_range.begin));
    if(partial)packet.json.append(delta_marker);
    if (!skip_history) packet.json.append(full.substr(history_range.begin,history_range.end-history_range.begin));
    packet.json.append(full.substr(history_range.end,feed_range.begin-history_range.end));
    if (!skip_feed) packet.json.append(full.substr(feed_range.begin,feed_range.end-feed_range.begin));
    packet.json.append(full.substr(feed_range.end));
    return packet;
}
void SnapshotTransportCache::commit(SnapshotTransportPacket&& packet) {
    bridge_generation_=packet.bridge_generation; city_generation_=packet.city_generation;
    if(packet.history)history_=std::move(*packet.history);
    if(packet.feed)feed_=std::move(*packet.feed);
    valid_=true;
}
}
