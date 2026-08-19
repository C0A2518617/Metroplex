#include "engine/rail/train_builder.h"
#include <cmath>
#include <bit>
#include <limits>
namespace metroplex::rail {
bool validate_train(const TrainDocument&d,std::string*e){auto f=[&](const char*x){if(e)*e=x;return false;};if(d.name.empty()||d.cars.empty()||d.cars.size()>1024||d.trainsets==0||d.trainsets>10000)return f("invalid train");bool motor=false;std::uint64_t cap=0;for(auto&c:d.cars){if(c.asset.id==assets::AssetUuid{}||c.asset.revision==0||!std::isfinite(c.length)||c.length<=0||!std::isfinite(c.max_speed_kmh)||c.max_speed_kmh<=0||!std::isfinite(c.acceleration)||c.acceleration<=0||!std::isfinite(c.deceleration)||c.deceleration<=0||c.destination_display.find('\n')!=std::string::npos||c.destination_display.find('\r')!=std::string::npos||c.destination_display.find('\t')!=std::string::npos)return f("invalid car");motor|=c.motor;cap+=c.capacity;if(cap>std::numeric_limits<std::uint32_t>::max())return f("capacity overflow");}return motor?true:f("formation needs motor");}
bool compile_train(const TrainDocument& d, const RailNetwork& network, TrainRuntimeSpec& out, std::string* error) {
    if (!validate_train(d, error)) return false; if (d.service_id) { bool found=false; for (const auto& service: network.services()) found |= service.id==d.service_id; if(!found){if(error)*error="service missing";return false;} }
    TrainRuntimeSpec result{}; result.name=d.name; result.trainsets=d.trainsets; result.service_id=d.service_id; result.max_speed_kmh=std::numeric_limits<double>::max(); std::uint64_t hash=1469598103934665603ULL; auto add=[&](std::uint64_t v){hash^=v;hash*=1099511628211ULL;}; auto text=[&](std::string_view v){add(v.size());for(unsigned char c:v)add(c);}; auto real=[&](double v){add(std::bit_cast<std::uint64_t>(v));}; text(d.name);add(d.trainsets);add(d.service_id);
    for(const auto& car:d.cars){result.length+=car.length;result.capacity+=car.capacity;result.max_speed_kmh=std::min(result.max_speed_kmh,car.max_speed_kmh);result.acceleration=std::min(result.acceleration==0?car.acceleration:result.acceleration,car.acceleration);result.deceleration=std::min(result.deceleration==0?car.deceleration:result.deceleration,car.deceleration);if(car.motor)++result.motor_cars;for(auto word:car.asset.id.words)add(word);add(car.asset.revision);real(car.length);add(car.capacity);real(car.max_speed_kmh);real(car.acceleration);real(car.deceleration);add(car.motor);text(car.destination_display);}
    real(result.length);add(result.capacity);real(result.max_speed_kmh);real(result.acceleration);real(result.deceleration);result.formation_hash=hash;out=std::move(result);return true;
}bool bind_train(RailNetwork&n,const TrainRuntimeSpec&s,std::string*e){if(!s.service_id||s.trainsets==0){if(e)*e="train has no service";return false;}if(!n.assign_trainsets(s.service_id,s.trainsets)){if(e)*e="assign trainsets failed";return false;}return true;}
bool compile_train(const TrainDocument& document, const RailNetwork& network, const assets::PublishedAssetCatalog& catalog, TrainRuntimeSpec& out, std::string* error) {
    for (const auto& car : document.cars) if (catalog.resolve(car.asset) == nullptr) { if (error) *error = "train references unpublished asset revision"; return false; }
    TrainRuntimeSpec candidate;
    if (!compile_train(document, network, candidate, error)) return false;
    out = std::move(candidate); return true;
}
}

