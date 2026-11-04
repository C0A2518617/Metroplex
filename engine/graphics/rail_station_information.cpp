#include "engine/graphics/rail_station_information.h"
#include "engine/graphics/rail_station_information_anchor.h"
#include "engine/graphics/rail_station_photo_details.h"
#include "engine/ui/world_text.h"
#include "engine/ui/led_text.h"
#include "engine/game/game_session.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <numbers>
#include <unordered_map>

namespace metroplex::graphics {
static_assert(station_information_refresh_ticks == game::realtime_simulation_ticks_per_second);
namespace {
std::string bounded_text(std::string_view input, std::size_t maximum = 24U) {
    auto scalars = ui::utf8_to_codepoints(input.substr(0U, std::min(input.size(), (maximum + 1U) * 4U)));
    if (scalars.size() > maximum) {
        scalars.resize(maximum - 1U);
        scalars.push_back(0x2026U);
    }
    return ui::codepoints_to_utf8(scalars);
}
std::string station_name(const rail::RailNetwork& network, rail::RailStationId id) {
    const auto found = std::find_if(network.stations().begin(), network.stations().end(),
        [id](const auto& station) { return station.id == id; });
    return found == network.stations().end() || found->name.empty() ? "--" : bounded_text(found->name);
}
bool stopping_at(const rail::RailService& service, std::size_t index) {
    return index < service.stop_points.size() &&
        (index >= service.stopping_pattern.size() || service.stopping_pattern[index]);
}
bool serves_board(const rail::RailService& service, const rail::RailStation& station,
    unsigned platform, std::size_t* stop_index = nullptr, int track = -1) {
    if (service.type == rail::RailServiceType::Freight) return false;
    for (std::size_t i = 0; i < service.stop_points.size(); ++i) {
        const auto& stop = service.stop_points[i];
        const auto served_platform = station.layout == rail::RailStationLayout::CentralTenCar ?
            stop.track_index / 2U : station.layout == rail::RailStationLayout::IslandTwoTrack ? 0U : stop.track_index;
        if (stop.station_id == station.id && served_platform == platform && (track<0 || stop.track_index==static_cast<unsigned>(track)) && stopping_at(service, i)) {
            if (stop_index) *stop_index = i;
            return true;
        }
    }
    return false;
}
std::string type_name(const rail::RailService& service) {
    if (!service.display_name.empty()) return bounded_text(service.display_name, 10U);
    switch (service.type) {
    case rail::RailServiceType::Local: return "各停";
    case rail::RailServiceType::Rapid: return "快速";
    case rail::RailServiceType::Express: return "急行";
    default: return "列車";
    }
}
rail::RailStationId destination_for(const rail::RailService& service, bool forward,
    rail::RailStationId current, bool dwelling) {
    const auto endpoint = [&](bool direction) {
        for (std::size_t ordinal = 0; ordinal < service.stop_points.size(); ++ordinal) {
            const auto index = direction ? service.stop_points.size() - 1U - ordinal : ordinal;
            if (stopping_at(service, index)) return service.stop_points[index].station_id;
        }
        return rail::RailStationId{};
    };
    auto destination = endpoint(forward);
    // Normally the runtime reverses at the terminal before starting dwell.
    // A blocked reversal can retain the incoming direction during that dwell;
    // its eventual departure still heads to the opposite end.
    if (dwelling && destination == current) destination = endpoint(!forward);
    return destination;
}
int bounded_seconds(double value) {
    if (!std::isfinite(value) || value < 0.0) return -1;
    return static_cast<int>(std::ceil(std::min(value, 359999.0)));
}
std::string relative_time(RailStationInformationTime kind, int seconds) {
    const std::string prefix = kind == RailStationInformationTime::DepartureEstimate ? "DEP" : "ARR";
    if (seconds < 0) return prefix + " --";
    // Quantize upward to five simulation seconds. The tilde is intentional:
    // a currently clear block is not a promise of an on-time departure.
    const int rounded = ((seconds + 4) / 5) * 5;
    const int minutes = rounded / 60, remainder = rounded % 60;
    return prefix + " ~" + std::to_string(minutes) + ":" +
        (remainder < 10 ? "0" : "") + std::to_string(remainder);
}
void finish_status(RailStationInformationBoard& board) {
    switch (board.status) {
    case RailStationInformationStatus::Live: board.status_label = "運行見込 / SIM ESTIMATE"; break;
    case RailStationInformationStatus::Suspended: board.status_label = "運休 / SUSPENDED"; break;
    case RailStationInformationStatus::Unavailable: board.status_label = "情報なし / UNAVAILABLE"; break;
    case RailStationInformationStatus::NoUpcomingTrain: board.status_label = "接近情報なし / NO UPCOMING TRAIN"; break;
    case RailStationInformationStatus::NoService: board.status_label = "運行なし / NO SERVICE"; break;
    }
}
bool row_before(const RailStationInformationRow& first, const RailStationInformationRow& second) {
    if (first.dwelling != second.dwelling) return first.dwelling;
    if ((first.estimated_seconds >= 0) != (second.estimated_seconds >= 0)) return first.estimated_seconds >= 0;
    if (first.estimated_seconds != second.estimated_seconds) return first.estimated_seconds < second.estimated_seconds;
    if (first.service_id != second.service_id) return first.service_id < second.service_id;
    return first.trainset_index < second.trainset_index;
}
void insert_row(RailStationInformationBoard& board, RailStationInformationRow row) {
    for (std::size_t i = 0; i < board.row_count; ++i)
        if (board.rows[i].service_id == row.service_id && board.rows[i].trainset_index == row.trainset_index) return;
    if (board.row_count < board.rows.size()) board.rows[board.row_count++] = std::move(row);
    else if (row_before(row, board.rows.back())) board.rows.back() = std::move(row);
    else return;
    if (board.row_count == 2U && row_before(board.rows[1], board.rows[0])) std::swap(board.rows[0], board.rows[1]);
}
// Paint is horizontal and only 15 mm above the deck; it creates no physical
// obstacles or relocated drainage. Paired arrows are necessary on a shuttle.
void append_boarding_information(RoadRenderMesh& mesh, const RailStationInformationBoard& board) {
    const auto& marks = board.boarding_marks;
    if (!marks.valid) return;
    auto anchor = board.anchor;
    // Floor marks belong to the platform datum, independent of sign siting.
    anchor.lateral=rail::rail_station_platform_offset(anchor.layout,anchor.platform,2U);
    const double side = rail::rail_station_boarding_side(anchor.layout,anchor.track_index<0?anchor.platform:static_cast<unsigned>(anchor.track_index));
    const double deck = .08; // anchor.elevation is the platform/canopy base.
    const double edge = anchor.lateral - side * rail::rail_station_platform_half_width(anchor.layout);
    station_photo::Builder builder{mesh,anchor.x,anchor.elevation,anchor.z,anchor.heading,
        rail_station_platform_furniture_marker};
    const station_photo::Color paint{.84F,.85F,.75F,1}, ink{.045F,.065F,.060F,1};
    thread_local ui::WorldTextShapeCache text_cache;
    const auto text = [&](std::string_view label, double u, double v, double width,
        double height, double direction, bool upright = false) {
        const auto& shape = text_cache.shape(ui::UiFontSystem::thread_instance(),label,ui::WorldTextDetail::Fine);
        if (shape.runs.empty() || !(shape.width > 0.0)) return;
        double low = std::numeric_limits<double>::max(), high = -low;
        for (const auto& run:shape.runs) { low=std::min(low,run.y); high=std::max(high,run.y+run.height); }
        const double scale=std::min(width/shape.width,height/std::max(1.0,high-low));
        for (const auto& run:shape.runs) {
            const double left=(run.x-shape.width*.5)*scale,right=left+run.width*scale;
            const double bottom=(run.y-(low+high)*.5)*scale,top=bottom+run.height*scale;
            if (upright) {
                builder.face({station_photo::Point{u,deck+2.38+bottom,v+direction*left},
                    {u,deck+2.38+bottom,v+direction*right},{u,deck+2.38+top,v+direction*right},
                    {u,deck+2.38+top,v+direction*left}},ink,rail_station_matte_sign_surface);
            } else {
                builder.face({station_photo::Point{u+direction*left,deck+.016,v-side*bottom},
                    {u+direction*right,deck+.016,v-side*bottom},{u+direction*right,deck+.016,v-side*top},
                    {u+direction*left,deck+.016,v-side*top}},ink,rail_station_matte_sign_surface);
            }
            const auto base=static_cast<std::uint32_t>(mesh.vertices.size()-4U);
            mesh.indices.insert(mesh.indices.end(),{base+2U,base+1U,base,base+3U,base+2U,base});
        }
    };
    for (const auto& door:marks.doors) {
        for (double end:{-.36,.36}) builder.box(door.offset+end,edge+side*.81,deck+.012,.035,.27,.002,
            paint,rail_station_matte_sign_surface);
        builder.box(door.offset,edge+side*.945,deck+.012,.755,.035,.002,paint,rail_station_matte_sign_surface);
        // Each pair states car-door, with the arrow physically aligned along
        // the station axis. Reversal changes the mapping, never the location.
        builder.box(door.offset,edge+side*1.14,deck+.012,.74,.34,.002,paint,rail_station_matte_sign_surface);
        const double read_direction=-side;
        const auto positive=std::to_string(door.positive_car)+"号車"+std::to_string(door.positive_door)+"扉"+
            (read_direction>0.?" >":" <");
        const auto negative=std::to_string(door.negative_car)+"号車"+std::to_string(door.negative_door)+"扉"+
            (read_direction>0.?" <":" >");
        text(positive,door.offset,edge+side*1.06,.64,.11,read_direction);
        text(negative,door.offset,edge+side*1.23,.64,.11,read_direction);
    }
    if(anchor.layout==rail::RailStationLayout::CentralTenCar)return; // No new upright posts in either island aisle.
    builder.marker=rail_station_equipment_marker;
    for (double end:{-1.,1.}) {
        const double u=marks.center_offset+end*marks.front_stop_offset;
        const double v=anchor.lateral+side*1.23;
        builder.box(u,v,deck,.12,.10,.055,station_photo::steel);
        builder.box(u,v,deck+.055,.046,.046,2.325,station_photo::steel);
        const auto diamond=[&](double plane,double radius,station_photo::Color color) {
            std::array<station_photo::Point,4U> points{station_photo::Point{plane,deck+2.38-radius,v},
                {plane,deck+2.38,v-radius},{plane,deck+2.38+radius,v},{plane,deck+2.38,v+radius}};
            if(end>0.)std::reverse(points.begin(),points.end());
            builder.face(points,color,rail_station_matte_sign_surface);
        };
        diamond(u-end*.025,.22,station_photo::black);
        diamond(u-end*.027,.185,paint);
        text(std::to_string(marks.car_count),u-end*.029,v,.18,.20,-end,true);
    }
}

void append_approach_information(RoadRenderMesh& mesh, const RailStationApproachIndicator& display,
    std::size_t& emitted_runs) {
    if(!display.enabled) return;
    auto anchor=display.anchor;
    const double c=std::cos(anchor.heading),s=std::sin(anchor.heading);
    anchor.x+=c*anchor.along-s*anchor.lateral;
    anchor.z+=s*anchor.along+c*anchor.lateral;
    anchor.along=anchor.lateral=0.;
    if(anchor.layout!=rail::RailStationLayout::CentralTenCar)anchor.heading+=std::numbers::pi*.5;
    station_photo::Builder builder{mesh,anchor.x,anchor.elevation,anchor.z,anchor.heading,
        rail_station_sign_structure_marker};
    const station_photo::Color black{.006F,.010F,.012F,1},amber{1.F,.57F,.09F,1};
    thread_local ui::WorldTextShapeCache text_cache;
    for(double face:{-1.,1.}) {
        const double plane=anchor.lateral+face*station_approach_face_depth;
        builder.box(anchor.along,plane,station_approach_panel_bottom,station_approach_panel_width,.002,
            station_approach_panel_top-station_approach_panel_bottom,black,rail_station_display_surface);
        if(!display.lit || display.label.empty() || emitted_runs>=maximum_station_information_glyph_runs) continue;
        const auto& shape=text_cache.shape(ui::UiFontSystem::thread_instance(),display.label,ui::WorldTextDetail::Fine);
        if(shape.runs.empty() || !(shape.width>0.)) continue;
        double low=std::numeric_limits<double>::max(),high=-low;
        for(const auto& run:shape.runs) {low=std::min(low,run.y);high=std::max(high,run.y+run.height);}
        const double scale=std::min(.91/shape.width,.255/std::max(1.,high-low));
        const double center=(station_approach_panel_bottom+station_approach_panel_top)*.5;
        // A fixed 80x24 matrix bounds every face independently of the
        // selected font's raster resolution. Sample source-font coverage
        // once into cells rather than emitting a quad for every atlas pixel.
        constexpr int columns=80,rows=24;
        constexpr double pitch=.91/columns;
        std::array<bool,columns*rows> cells{};
        for(const auto& run:shape.runs) {
            const double left=(run.x-shape.width*.5)*scale;
            const double right=left+run.width*scale;
            const double bottom=(run.y-(low+high)*.5)*scale;
            const double top=bottom+run.height*scale;
            const int first_column=std::clamp(static_cast<int>(std::ceil(left/pitch+columns*.5-.5)),0,columns);
            const int last_column=std::clamp(static_cast<int>(std::floor(right/pitch+columns*.5-.5)),0,columns-1);
            const int first_row=std::clamp(static_cast<int>(std::ceil(bottom/pitch+rows*.5-.5)),0,rows);
            const int last_row=std::clamp(static_cast<int>(std::floor(top/pitch+rows*.5-.5)),0,rows-1);
            for(int row=first_row;row<=last_row;++row)for(int column=first_column;column<=last_column;++column)
                cells[static_cast<std::size_t>(row*columns+column)]=true;
        }
        for(int row=0;row<rows;++row)for(int column=0;column<columns;++column) {
            if(!cells[static_cast<std::size_t>(row*columns+column)]||emitted_runs>=maximum_station_information_glyph_runs)continue;
            ++emitted_runs;
            const double left=(column+.13-columns*.5)*pitch,right=left+.74*pitch;
            const double bottom=center+(row+.13-rows*.5)*pitch,top=bottom+.74*pitch;
            const double v=anchor.lateral+face*station_approach_text_depth,sign=-face;
            const auto before=mesh.vertices.size();
            builder.face({station_photo::Point{anchor.along+sign*left,bottom,v},
                {anchor.along+sign*right,bottom,v},{anchor.along+sign*right,top,v},
                {anchor.along+sign*left,top,v}},amber,rail_station_display_surface);
            const auto base=static_cast<std::uint32_t>(before);
            mesh.indices.insert(mesh.indices.end(),{base+2U,base+1U,base,base+3U,base+2U,base});
            for(auto index=before;index<mesh.vertices.size();++index)mesh.vertices[index].asset_material|=rail_name_text_marker;
        }
    }
}

void hash_value(std::uint64_t& hash, std::uint64_t value) {
    hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U);
}
} // namespace

RailStationInformationSnapshot build_rail_station_information(const rail::RailNetwork& network,
    std::span<const rail::RailVehicleRuntime* const> runtimes,
    std::span<const RailStationInformationAnchor> anchors, std::uint64_t simulation_tick) {
    RailStationInformationSnapshot result;
    result.truncated = anchors.size() > maximum_station_information_boards;
    const auto count = std::min(anchors.size(), maximum_station_information_boards);
    result.boards.reserve(count);
    if (count == 0U) return result;
    std::array<const rail::RailStation*, maximum_station_information_boards> stations{};
    std::array<bool, maximum_station_information_boards> live_binding{}, invalid_binding{};
    std::array<rail::RailStationId, maximum_station_information_boards> approach_targets{};
    for (std::size_t i = 0; i < count; ++i) {
        RailStationInformationBoard board;
        board.anchor = anchors[i];
        board.line_name = "列車案内 / TRAIN INFORMATION";
        board.direction = "--";
        const auto found = std::find_if(network.stations().begin(), network.stations().end(),
            [&](const auto& station) { return station.id == anchors[i].station_id; });
        if (found == network.stations().end()) {
            board.status = RailStationInformationStatus::Unavailable;
        } else {
            stations[i] = &*found;
            const auto approach=rail_station_approach_anchor(*found,anchors[i].platform);
            board.approach.enabled=approach.valid;
            if(approach.valid) {
                approach_targets[i]=found->id;
                board.approach.anchor=anchors[i];
                board.approach.anchor.along=approach.along;
                board.approach.anchor.lateral=approach.lateral;
                board.approach.anchor.width=approach.width;
            }
            board.boarding_marks = rail::station_boarding_marks(network, *found, anchors[i].track_index<0?anchors[i].platform:static_cast<unsigned>(anchors[i].track_index));
            bool configured = false, active = false, suspended = false;
            rail::RailServiceId first_line = 0U;
            for (const auto& service : network.services()) {
                if (!serves_board(service, *found, anchors[i].platform,nullptr,anchors[i].track_index)) continue;
                configured = true;
                suspended = suspended || service.state == rail::RailOperatingState::Suspended;
                active = active || (service.state == rail::RailOperatingState::Active && service.assigned_trainsets > 0U);
                const auto line = service.line_id == 0U ? service.id : service.line_id;
                if (first_line == 0U) {
                    first_line = line;
                    board.line_name = service.name.empty() ? "SERVICE" : bounded_text(service.name);
                    board.line_color = {static_cast<float>(service.color_r), static_cast<float>(service.color_g),
                        static_cast<float>(service.color_b)};
                } else if (line != first_line) board.line_name = "複数路線 / MULTIPLE LINES";
            }
            board.status = active ? RailStationInformationStatus::Unavailable :
                suspended ? RailStationInformationStatus::Suspended :
                configured ? RailStationInformationStatus::Unavailable : RailStationInformationStatus::NoService;
        }
        result.boards.push_back(std::move(board));
    }
    std::unordered_map<rail::RailServiceId, const rail::RailService*> services;
    services.reserve(network.services().size());
    for (const auto& service : network.services()) services.emplace(service.id, &service);
    for (const auto* runtime : runtimes) {
        if (!runtime) continue;
        const auto states = runtime->states();
        const auto poses = runtime->poses();
        for (std::size_t vehicle = 0; vehicle < states.size(); ++vehicle) {
            if (result.vehicles_examined >= maximum_station_information_vehicles) { result.truncated = true; break; }
            ++result.vehicles_examined;
            const auto& state = states[vehicle];
            const auto found = services.find(state.service_id);
            if (found == services.end()) continue;
            const auto& service = *found->second;
            if (service.state != rail::RailOperatingState::Active || service.assigned_trainsets == 0U) continue;
            // One physical route query per vehicle, reused by all platform
            // displays. It includes freight and non-stopping encounters even
            // when the passenger departure board has no service at that stop.
            ++result.approach_queries;
            const auto approaches=runtime->station_approaches(network,vehicle,
                std::span(approach_targets.data(),count),station_approach_distance_metres);
            for(const auto& encounter:approaches) for(std::size_t i=0;i<count;++i) {
                auto& display=result.boards[i].approach;
                if(!display.enabled || encounter.station_id!=anchors[i].station_id) continue;
                const auto platform=stations[i]->layout==rail::RailStationLayout::CentralTenCar ?
                    encounter.track_index/2U:stations[i]->layout==rail::RailStationLayout::IslandTwoTrack?0U:encounter.track_index;
                if(platform!=anchors[i].platform || (anchors[i].track_index>=0&&encounter.track_index!=static_cast<unsigned>(anchors[i].track_index))) continue;
                if(display.status!=RailStationApproachStatus::Quiet &&
                    std::abs(display.distance_metres)<=std::abs(encounter.distance_metres)) continue;
                display.status=encounter.stopping?RailStationApproachStatus::Stopping:RailStationApproachStatus::Through;
                display.service_id=service.id;display.trainset_index=state.trainset_index;
                display.track_index=encounter.track_index;display.distance_metres=encounter.distance_metres;
                display.label=encounter.stopping?"列車接近":"通過列車";
                display.lit=rail_station_approach_lit(simulation_tick);
            }
            std::array<bool, maximum_station_information_boards> serves{};
            bool relevant = false;
            for (std::size_t i = 0; i < count; ++i) {
                if (!stations[i] || service.type == rail::RailServiceType::Freight) continue;
                for (std::size_t stop = 0; stop < service.stop_points.size(); ++stop)
                    if (service.stop_points[stop].station_id == anchors[i].station_id && stopping_at(service, stop)) {
                        serves[i] = true;
                        break;
                    }
                relevant = relevant || serves[i];
            }
            if (!relevant) continue;
            const auto timeline = runtime->station_timeline(network, vehicle);
            const bool valid = vehicle < poses.size() && poses[vehicle].valid && !timeline.empty() &&
                state.status != rail::RailVehicleStatus::RouteInvalid &&
                state.status != rail::RailVehicleStatus::ServiceInactive &&
                state.status != rail::RailVehicleStatus::TransitionLimitReached;
            for (std::size_t i = 0; i < count; ++i) {
                if (!serves[i]) continue;
                if (!valid) {
                    invalid_binding[i] = invalid_binding[i] || serves_board(service, *stations[i], anchors[i].platform,nullptr,anchors[i].track_index);
                    continue;
                }
                const auto& pose = poses[vehicle];
                const auto estimate = std::find_if(timeline.begin(), timeline.end(), [&](const auto& row) {
                    if (row.station_id != anchors[i].station_id || !row.track_index) return false;
                    const auto platform = stations[i]->layout == rail::RailStationLayout::CentralTenCar ?
                        *row.track_index / 2U : stations[i]->layout==rail::RailStationLayout::IslandTwoTrack ? 0U : *row.track_index;
                    return platform == anchors[i].platform && (anchors[i].track_index<0 || *row.track_index==static_cast<unsigned>(anchors[i].track_index));
                });
                if (estimate == timeline.end()) continue;
                live_binding[i] = true;
                if (estimate->status == rail::RailVehicleStopStatus::Past) continue;
                RailStationInformationRow row;
                row.service_id = service.id;
                row.trainset_index = state.trainset_index;
                row.track_index = *estimate->track_index;
                row.type = type_name(service);
                row.train_id = bounded_text(std::to_string(service.id) + "-" + std::to_string(state.trainset_index + 1ULL), 16U);
                row.track = std::to_string(row.track_index + 1U);
                row.color = {static_cast<float>(service.color_r), static_cast<float>(service.color_g), static_cast<float>(service.color_b)};
                row.dwelling = estimate->status == rail::RailVehicleStopStatus::Current && pose.dwelling;
                row.time_kind = row.dwelling ? RailStationInformationTime::DepartureEstimate : RailStationInformationTime::ArrivalEstimate;
                const bool held = pose.signal_held || state.status == rail::RailVehicleStatus::SignalHeld ||
                    (row.dwelling && (state.movement_authority_metres <= 0.0 || state.terminal_stop_serviced));
                if (!held) row.estimated_seconds = row.dwelling ? bounded_seconds(state.dwell_remaining_seconds) :
                    estimate->eta_seconds ? bounded_seconds(*estimate->eta_seconds) : -1;
                row.time = relative_time(row.time_kind, row.estimated_seconds);
                const auto destination = destination_for(service, state.travelling_forward, anchors[i].station_id, row.dwelling);
                row.destination = station_name(network, destination);
                row.remarks = held ? "信号待ち" : row.dwelling ? "停車中" :
                    destination == anchors[i].station_id ? "当駅止まり" : row.estimated_seconds < 0 ? "予測なし" : "到着見込";
                insert_row(result.boards[i], std::move(row));
            }
        }
    }
    for (std::size_t i = 0; i < count; ++i) {
        auto& board = result.boards[i];
        if (board.row_count > 0U) {
            board.status = RailStationInformationStatus::Live;
            const auto* first_service = services.at(board.rows[0].service_id);
            board.line_name = first_service->name.empty() ? "SERVICE" : bounded_text(first_service->name);
            board.line_color = {static_cast<float>(first_service->color_r),static_cast<float>(first_service->color_g),
                static_cast<float>(first_service->color_b)};
            if (board.row_count == 2U) {
                const auto* second_service = services.at(board.rows[1].service_id);
                const auto first_line = first_service->line_id == 0U ? first_service->id : first_service->line_id;
                const auto second_line = second_service->line_id == 0U ? second_service->id : second_service->line_id;
                if (first_line != second_line) board.line_name = "複数路線 / MULTIPLE LINES";
            }
            board.direction = board.rows[0].destination + " 方面";
            if (board.row_count == 2U && board.rows[0].destination != board.rows[1].destination)
                board.direction = "各方面 / VARIOUS DESTINATIONS";
        } else if (invalid_binding[i] || result.truncated) {
            if (board.status != RailStationInformationStatus::NoService && board.status != RailStationInformationStatus::Suspended)
                board.status = RailStationInformationStatus::Unavailable;
        } else if (live_binding[i]) board.status = RailStationInformationStatus::NoUpcomingTrain;
        finish_status(board);
    }
    return result;
}

std::vector<RailStationInformationAnchor> rail_station_information_anchors(const rail::RailNetwork& network,
    const terrain::TerrainHeightfield* terrain, const RoadRenderBounds* bounds, CorridorRenderLod lod) {
    std::vector<RailStationInformationAnchor> result;
    if (lod != CorridorRenderLod::Near) return result;
    if (bounds && (!std::isfinite(bounds->minimum_x) || !std::isfinite(bounds->minimum_y) ||
        !std::isfinite(bounds->maximum_x) || !std::isfinite(bounds->maximum_y) ||
        bounds->minimum_x > bounds->maximum_x || bounds->minimum_y > bounds->maximum_y)) return result;
    result.reserve(maximum_station_information_boards);
    for (const auto& station : network.stations()) {
        // These reference boards belong to the ordinary surface Local modules.
        // An authored or civic station owns a different physical sign layout.
        const bool central=station.layout==rail::RailStationLayout::CentralTenCar;
        if ((!central && station.layout != rail::RailStationLayout::LocalThreeCar) || station.document_revision.bound() ||
            station.elevation_mode != rail::RailElevationMode::Surface || (!central && rail::rail_station_has_civic_concourse(station))) continue;
        const double reach = rail::rail_station_spec(station).platform_length * .5 + 12.0;
        if (bounds && (station.x + reach < bounds->minimum_x || station.x - reach > bounds->maximum_x ||
            station.z + reach < bounds->minimum_y || station.z - reach > bounds->maximum_y)) continue;
        const auto platforms = central?4U:std::min(station.platforms, rail::rail_station_spec(station).platforms);
        for (unsigned platform = 0; platform < platforms; ++platform) {
            const auto local = central?rail_station_central_information_anchor(station,platform):rail_station_information_anchor(station, platform);
            if (!local.valid) continue;
            RailStationInformationAnchor anchor;
            anchor.station_id = station.id; anchor.platform = central?platform/2:platform;
            anchor.layout=station.layout;anchor.track_index=central?static_cast<int>(platform):-1;
            anchor.x = station.x; anchor.z = station.z;
            anchor.elevation = rail::station_formation_elevation(network, station, terrain) + local.roof_base_height;
            anchor.heading = network.station_heading_radians(station.id);
            anchor.along = local.along; anchor.lateral = local.lateral; anchor.width = local.width;
            result.push_back(anchor);
            if (result.size() >= maximum_station_information_boards) return result;
        }
    }
    return result;
}

RoadRenderMesh build_rail_station_information_mesh(const RailStationInformationSnapshot& snapshot) {
    RoadRenderMesh mesh;
    thread_local ui::LedTextShapeCache text_cache;
    std::size_t emitted_runs = 0U;
    const station_photo::Color white{.86F,.94F,.94F,1}, amber{1.F,.70F,.29F,1},
        muted{.57F,.67F,.69F,1}, black{.006F,.010F,.016F,1};
    for (const auto& board : snapshot.boards) {
        append_boarding_information(mesh,board);
        append_approach_information(mesh,board.approach,emitted_runs);
        auto anchor = board.anchor;
    const double c=std::cos(anchor.heading),s=std::sin(anchor.heading);
    anchor.x+=c*anchor.along-s*anchor.lateral;
    anchor.z+=s*anchor.along+c*anchor.lateral;
    anchor.along=anchor.lateral=0.;
    if(anchor.layout!=rail::RailStationLayout::CentralTenCar)anchor.heading+=std::numbers::pi*.5;
        if (!(anchor.width > 0.0) || !std::isfinite(anchor.width)) continue;
        station_photo::Builder builder{mesh,anchor.x,anchor.elevation,anchor.z,anchor.heading,
            rail_station_sign_structure_marker};
        const double width = anchor.width - .16;
        // Three passenger-facing columns, identical on both faces. Dedicated
        // cell typography stays within each box without sub-cell shrinking.

        for (double face : {-1.,1.}) {
            const double plane = anchor.lateral + face * station_information_face_depth;
            builder.box(anchor.along,plane,station_information_panel_bottom,width,.002,
                station_information_panel_top-station_information_panel_bottom,black,rail_station_display_surface);
            auto text = [&](std::string_view label, double horizontal, double center_y,
                double box_width, double box_height, station_photo::Color color) {
                if (label.empty() || emitted_runs >= maximum_station_information_glyph_runs) return;
                // The complete face shares a 4 mm matrix. Fit by integer font
                // sizes; long labels ellipsize at 16 cells instead of becoming
                // arbitrarily small. Origins, glyph advances and UVs are cells.
                constexpr double pitch=.004;
                const int columns=static_cast<int>(std::floor(box_width/pitch));
                const int rows=static_cast<int>(std::floor(box_height/pitch));
                const auto& shape=text_cache.shape(ui::UiFontSystem::thread_instance(),label,columns,rows);
                if(shape.runs.empty())return;
                const int origin_x=static_cast<int>(std::lround((horizontal+width*.5)/pitch-shape.width*.5));
                const int origin_y=static_cast<int>(std::lround((center_y-station_information_panel_bottom)/pitch-shape.height*.5));
                for(const auto& run:shape.runs) {
                    if(emitted_runs++>=maximum_station_information_glyph_runs)break;
                    const double gx=origin_x+run.x,gy=origin_y+run.y;
                    const double left=gx*pitch-width*.5,right=left+run.width*pitch;
                    const double bottom=station_information_panel_bottom+gy*pitch,top=bottom+run.height*pitch;
                    const double sign=-face,v=anchor.lateral+face*station_information_text_depth;
                    const auto before=mesh.vertices.size();
                    builder.face({station_photo::Point{anchor.along+sign*left,bottom,v},
                        {anchor.along+sign*right,bottom,v},{anchor.along+sign*right,top,v},
                        {anchor.along+sign*left,top,v}},color,rail_station_led_matrix_surface,
                        {{{gx,gy},{gx+run.width,gy},{gx+run.width,gy+run.height},{gx,gy+run.height}}});
                    if(mesh.vertices.size()==before+4U) {
                        const auto base=static_cast<std::uint32_t>(before);
                        mesh.indices.insert(mesh.indices.end(),{base+2U,base+1U,base,base+3U,base+2U,base});
                        for(auto i=before;i<mesh.vertices.size();++i)mesh.vertices[i].asset_material|=rail_name_text_marker;
                    }
                }
            };
            const station_photo::Color line{board.line_color[0],board.line_color[1],board.line_color[2],1};
            const double stripe_u=anchor.along+face*(width*.5-.055);
            builder.box(stripe_u,plane+face*.003,2.795,.035,.002,.13,line,rail_station_display_surface);
            text(anchor.track_index<0?board.line_name:std::to_string(anchor.track_index+1)+"番線 "+board.line_name,-width*.225,2.87,width*.47,.125,white);
            text(board.direction,width*.265,2.87,width*.45,.105,white);
            // Passenger-facing priorities: time, destination and platform.
            // Technical train IDs and remarks stay in the information UI.
            constexpr std::array<double,4U> columns{0.,.36,.82,1.};
            constexpr std::array<std::string_view,3U> headings{"発車見込","行先","番線"};
            for(std::size_t column=0;column<3U;++column) {
                const double cw=(columns[column+1]-columns[column])*width;
                const double u=(columns[column]+columns[column+1]-1.)*.5*width;
                text(headings[column],u,2.73,cw-.035,.094,white);
            }
            builder.box(anchor.along,plane+face*.003,2.78,width-.035,.002,.007,muted,rail_station_display_surface);
            for(std::size_t row_index=0;row_index<2U;++row_index) {
                const double y=row_index==0U?2.585:2.43;
                if(row_index>=board.row_count) {
                    if(row_index==0U)text(board.status_label,0.,y,width-.10,.15,amber);
                    continue;
                }
                const auto& row=board.rows[row_index];
                // Keep the complete estimate legible at the physical cell
                // pitch. The detailed UI retains its original DEP/ARR fields.
                std::string passenger_time=row.time;
                if(passenger_time.starts_with("DEP "))passenger_time.replace(0U,4U,"発");
                else if(passenger_time.starts_with("ARR "))passenger_time.replace(0U,4U,"着");
                const std::array<std::string_view,3U> cells{passenger_time,row.destination,row.track};
                for(std::size_t column=0;column<3U;++column) {
                    const double cw=(columns[column+1]-columns[column])*width;
                    const double u=(columns[column]+columns[column+1]-1.)*.5*width;
                    text(cells[column],u,y,cw-.035,.15,column==0U?amber:white);
                }
            }
        }
    }
    return mesh;
}

bool RailStationInformationCache::update(const rail::RailNetwork& network,
    std::span<const rail::RailVehicleRuntime* const> runtimes, std::uint64_t simulation_tick,
    std::uint64_t content_revision, const terrain::TerrainHeightfield* terrain,
    const RoadRenderBounds* bounds, CorridorRenderLod lod,
    std::optional<std::uint64_t> presentation_milliseconds) {
    std::uint64_t key=0x517cc1b727220a95ULL;
    hash_value(key,content_revision);
    hash_value(key,static_cast<std::uint64_t>(lod));
    hash_value(key,bounds?1U:0U);
    RoadRenderBounds coverage{};
    if (bounds) {
        coverage=*bounds;
        constexpr double cell=64.0;
        if (std::isfinite(bounds->minimum_x) && std::isfinite(bounds->minimum_y) &&
            std::isfinite(bounds->maximum_x) && std::isfinite(bounds->maximum_y) &&
            bounds->minimum_x<=bounds->maximum_x && bounds->minimum_y<=bounds->maximum_y) {
            coverage.minimum_x=std::floor(bounds->minimum_x/cell)*cell;
            coverage.minimum_y=std::floor(bounds->minimum_y/cell)*cell;
            coverage.maximum_x=std::ceil(bounds->maximum_x/cell)*cell;
            coverage.maximum_y=std::ceil(bounds->maximum_y/cell)*cell;
        }
        for(double value:{coverage.minimum_x,coverage.minimum_y,coverage.maximum_x,coverage.maximum_y})
            hash_value(key,std::bit_cast<std::uint64_t>(value));
    }
    for(const auto* runtime:runtimes) {
        hash_value(key,static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(runtime)));
        hash_value(key,runtime?runtime->binding_revision():0U);
    }
    const auto content_key=key;
    hash_value(key,simulation_tick/station_information_refresh_ticks);
    const bool backwards=valid_&&simulation_tick<last_observed_simulation_tick_;
    last_observed_simulation_tick_=simulation_tick;
    if(valid_&&key_==key&&!backwards)return false;
    const bool content_changed=!valid_||content_key_!=content_key||backwards;
    if(!content_changed&&presentation_milliseconds&&last_presentation_milliseconds_&&
        *presentation_milliseconds>=*last_presentation_milliseconds_&&
        *presentation_milliseconds-*last_presentation_milliseconds_<250U)return false;
    const auto anchors=rail_station_information_anchors(network,terrain,bounds?&coverage:nullptr,lod);
    snapshot_=build_rail_station_information(network,runtimes,anchors,simulation_tick);
    mesh_=build_rail_station_information_mesh(snapshot_);
    key_=key;content_key_=content_key;valid_=true;++refresh_count_;
    last_presentation_milliseconds_=presentation_milliseconds;
    return true;
}

} // namespace metroplex::graphics
