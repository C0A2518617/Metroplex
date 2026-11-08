namespace {

enum class MtpxPart { Body, Door, Bogie, Axle };
enum class MtpxModel : std::size_t { Cab, Tail, Motor, Pantograph, Trailer, Joint, Count };

struct MtpxVertex {
    product::Point position, normal;
    RoadRenderVertex appearance;
};

struct MtpxMeshPart {
    MtpxPart type = MtpxPart::Body;
    double side = 0., slide_direction = 0., bogie = 0., axle = 0.;
    std::vector<MtpxVertex> vertices;
    std::vector<std::uint32_t> indices;
};

using MtpxKit = std::array<std::vector<MtpxMeshPart>, static_cast<std::size_t>(MtpxModel::Count)>;
std::array<MtpxKit, 2> mtpx_lods;
bool mtpx_meshes_ready = false;

bool read_mtpx_part(std::string_view path, MtpxMeshPart& part) {
    if (path == "body") return true;
    const auto split = path.find('/');
    if (split == path.npos) return false;
    const auto kind = path.substr(0, split);
    path.remove_prefix(split + 1);
    const auto parameter = [&](double& value) {
        const auto end = path.find('/');
        const auto token = path.substr(0, end);
        const auto result = std::from_chars(token.data(), token.data() + token.size(), value);
        path = end == path.npos ? std::string_view{} : path.substr(end + 1);
        return result.ec == std::errc{} && result.ptr == token.data() + token.size() && std::isfinite(value);
    };
    if (kind == "door") {
        part.type = MtpxPart::Door;
        return parameter(part.side) && parameter(part.slide_direction) && path.empty() &&
            std::abs(part.side) == 1. && std::abs(part.slide_direction) == 1.;
    }
    if (kind == "bogie") {
        part.type = MtpxPart::Bogie;
        return parameter(part.bogie) && path.empty();
    }
    if (kind == "axle") {
        part.type = MtpxPart::Axle;
        return parameter(part.bogie) && parameter(part.axle) && path.empty();
    }
    return false;
}

bool load_mtpx_kit(const std::filesystem::path& path, MtpxKit& kit) {
    assets::TrainMeshAsset model;
    if (!assets::load_train_mesh(path, model)) return false;
    constexpr std::array<std::string_view, 6> names{"Cab", "Tail", "M", "Mp", "T", "Joint"};
    for (const auto& node : model.nodes) {
        const auto split = node.name.find('/');
        if (split == node.name.npos) return false;
        const auto car = std::find(names.begin(), names.end(), std::string_view(node.name).substr(0, split));
        if (car == names.end()) return false;
        MtpxMeshPart part;
        if (!read_mtpx_part(std::string_view(node.name).substr(split + 1), part)) return false;
        // The exported tail shares the cab's parts, turned 180 degrees in glTF.
        const double facing = car == names.begin() + static_cast<std::size_t>(MtpxModel::Tail) ? -1. : 1.;
        part.side *= facing;
        part.slide_direction *= facing;
        part.bogie *= facing;
        part.axle *= facing;
        for (const auto& primitive : node.primitives) {
            if (primitive.material < 0) return false;
            const auto& material = model.materials[primitive.material];
            RoadRenderVertex appearance{};
            std::copy(material.color.begin(), material.color.end(), appearance.color);
            auto finish = vehicle_material_paint;
            if (material.name.find("glass") != std::string::npos ||
                material.name.find("glazing") != std::string::npos) finish = vehicle_material_glass;
            else if (material.metallic >= .65f) finish = vehicle_material_metal;
            else if (material.roughness >= .60f) finish = vehicle_material_rubber;
            appearance.road_flags = product::smooth_normal_flag | finish;
            appearance.asset_material = 0x80000000U |
                (static_cast<std::uint32_t>(std::lround(std::clamp(material.roughness, .04f, 1.f) * 255.f))) |
                (static_cast<std::uint32_t>(std::lround(std::clamp(material.alpha_cutoff, 0.f, 1.f) * 255.f)) << 8U) |
                (static_cast<std::uint32_t>(std::lround(std::clamp(material.emission, 0.f, 3.98f) * 64.f)) << 16U);
            if (material.image >= 0) {
                appearance.authored_texture_id = model.images[material.image].texture_id;
                appearance.color[3] = 1.f; // Alpha decals use the same cutout in colour and depth.
            }
            const auto first = static_cast<std::uint32_t>(part.vertices.size());
            for (const auto& vertex : primitive.vertices) {
                auto paint = appearance;
                paint.road_coordinates[0] = vertex.uv[0];
                paint.road_coordinates[1] = vertex.uv[1];
                const auto& p = vertex.position;
                const auto& n = vertex.normal;
                part.vertices.push_back({{facing*p[2], p[1], facing*p[0]},
                    {facing*n[2], n[1], facing*n[0]}, paint});
            }
            // glTF X/Y/Z -> along/up/lateral reverses the winding.
            for (std::size_t i=0; i<primitive.indices.size(); i+=3)
                part.indices.insert(part.indices.end(), {first+primitive.indices[i],
                    first+primitive.indices[i+2], first+primitive.indices[i+1]});
        }
        kit[static_cast<std::size_t>(car - names.begin())].push_back(std::move(part));
    }
    return std::all_of(kit.begin(), kit.end(), [](const auto& parts) {
        return !parts.empty() && std::any_of(parts.begin(), parts.end(), [](const auto& part) {
            return part.type == MtpxPart::Body && !part.indices.empty();
        });
    });
}

void append_mtpx_model(RoadRenderMesh& mesh, MtpxModel model, bool near,
    const rail::RailVehiclePose& pose, const RailVehicleRenderRig& rig,
    double wheel_travel, const rail::RailDoorState& doors, bool turn_middle = false) {
    const auto& parts = mtpx_lods[near ? 0 : 1][static_cast<std::size_t>(model)];
    const double direction = turn_middle ? -1. : 1.;
    const double spin = std::remainder(wheel_travel / .425, 2. * std::numbers::pi);
    const double wheel_cos = std::cos(spin), wheel_sin = std::sin(spin);
    for (const auto& part : parts) {
        std::size_t frame_index = 0;
        double pivot = 0.;
        if (rig.active && (part.type == MtpxPart::Bogie || part.type == MtpxPart::Axle)) {
            const bool front = part.bogie * direction > 0.;
            if (part.type == MtpxPart::Axle) {
                frame_index = (front ? 5U : 3U) + ((part.axle-part.bogie)*direction > 0. ? 1U : 0U);
                pivot = part.axle * direction;
            } else {
                frame_index = front ? 2U : 1U;
                pivot = part.bogie * direction;
            }
        }
        const auto frame = rig.active ? rig.frames[frame_index] :
            RailVehicleRenderFrame{pose.x,pose.z,pose.elevation,pose.heading_radians,0.,0.};
        const double ch=std::cos(frame.heading), sh=std::sin(frame.heading);
        const double cr=std::cos(frame.roll), sr=std::sin(frame.roll);
        const double cp=std::cos(frame.pitch), sp=std::sin(frame.pitch);
        const product::Point forward{cp*ch,sp,cp*sh};
        const product::Point up{-cr*sp*ch+sr*sh,cr*cp,-cr*sp*sh-sr*ch};
        const product::Point side{-sr*sp*ch-cr*sh,sr*cp,-sr*sp*sh+cr*ch};
        const product::Point origin{frame.x, frame.elevation+rail::rail_train_contact_height, frame.z};
        const double slide = part.type == MtpxPart::Door && part.side*direction == doors.side ?
            .69*doors.opening*part.slide_direction*direction : 0.;
        const auto first = static_cast<std::uint32_t>(mesh.vertices.size());
        const auto rotate = [&](product::Point value) {
            return product::Point{value[0]*forward[0]+value[1]*up[0]+value[2]*side[0],
                value[0]*forward[1]+value[1]*up[1]+value[2]*side[1],
                value[0]*forward[2]+value[1]*up[2]+value[2]*side[2]};
        };
        for (const auto& vertex : part.vertices) {
            auto paint = vertex.appearance;
            auto p = vertex.position;
            auto n = vertex.normal;
            p[0] = p[0]*direction - pivot + slide;
            p[2] *= direction;
            n[0] *= direction;
            n[2] *= direction;
            if (part.type == MtpxPart::Axle) {
                const double axle = part.axle*direction - pivot;
                const double along = p[0] - axle, vertical = p[1] - .425;
                p[0] = axle + along*wheel_cos + vertical*wheel_sin;
                p[1] = .425 + vertical*wheel_cos - along*wheel_sin;
                const double nx = n[0];
                n[0] = nx*wheel_cos + n[1]*wheel_sin;
                n[1] = n[1]*wheel_cos - nx*wheel_sin;
            }
            p = rotate(p);
            for (std::size_t axis=0; axis<3; ++axis) paint.position[axis] = static_cast<float>(origin[axis]+p[axis]);
            paint.road_profile = product::pack_normal(rotate(n));
            mesh.vertices.push_back(paint);
        }
        mesh.structural_values.insert(mesh.structural_values.end(), part.vertices.size(), rail_train_visual_code);
        for (const auto index : part.indices) mesh.indices.push_back(first + index);
    }
}

} // namespace

bool initialize_mtpx_train_meshes(const std::filesystem::path& root) {
    std::array<MtpxKit, 2> loaded;
    const auto kit = root / "models/mtpx_1326";
    if (!load_mtpx_kit(kit / "lod1.mtn", loaded[0]) || !load_mtpx_kit(kit / "lod2.mtn", loaded[1]))
        return false;
    mtpx_lods = std::move(loaded);
    mtpx_meshes_ready = true;
    return true;
}
