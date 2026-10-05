#include "engine/rail/train_builder.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>

namespace metroplex::rail {
namespace {
constexpr std::uintmax_t max_document_bytes = 16ULL * 1024ULL * 1024ULL;
constexpr std::size_t max_line_bytes = 64ULL * 1024ULL;
constexpr std::size_t max_cars = 1024;

bool fail(std::string* error, std::string message) {
    if (error) *error = std::move(message);
    return false;
}

bool safe_line_field(std::string_view value) {
    return std::none_of(value.begin(), value.end(), [](unsigned char c) {
        return c < 0x20 || c == 0x7f;
    });
}

bool read_line(std::istream& input, std::string& line, std::string* error, const char* description) {
    if (!std::getline(input, line)) return fail(error, std::string("missing ") + description);
    if (line.size() > max_line_bytes) return fail(error, std::string(description) + " exceeds 64 KiB");
    return true;
}

bool parse_unsigned(std::string_view text, std::uint64_t maximum, std::uint64_t& value) {
    if (text.empty() || !std::all_of(text.begin(), text.end(), [](unsigned char c) { return std::isdigit(c) != 0; })) return false;
    try {
        std::size_t consumed = 0;
        const auto parsed = std::stoull(std::string(text), &consumed, 10);
        if (consumed != text.size() || parsed > maximum) return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_finite_double(std::string_view text, double& value) {
    if (text.empty() || std::any_of(text.begin(), text.end(), [](unsigned char c) { return std::isspace(c) != 0; })) return false;
    try {
        std::size_t consumed = 0;
        const auto parsed = std::stod(std::string(text), &consumed);
        if (consumed != text.size() || !std::isfinite(parsed)) return false;
        value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t begin = 0;
    for (;;) {
        const auto end = line.find('\t', begin);
        fields.push_back(line.substr(begin, end == std::string::npos ? end : end - begin));
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return fields;
}

bool replace_file(const std::filesystem::path& temporary, const std::filesystem::path& destination, std::string* error) {
    auto backup = destination;
    backup += L".backup";
    std::error_code ec;
    std::filesystem::remove(backup, ec);
    if (ec) {
        std::filesystem::remove(temporary, ec);
        return fail(error, "cannot remove stale train backup");
    }
    const bool had_destination = std::filesystem::exists(destination, ec);
    if (ec) {
        std::filesystem::remove(temporary, ec);
        return fail(error, "cannot inspect train destination");
    }
    if (had_destination) {
        std::filesystem::rename(destination, backup, ec);
        if (ec) {
            std::filesystem::remove(temporary, ec);
            return fail(error, "cannot create train backup");
        }
    }
    std::filesystem::rename(temporary, destination, ec);
    if (ec) {
        std::error_code restore_error;
        if (had_destination) std::filesystem::rename(backup, destination, restore_error);
        std::error_code cleanup_error;
        std::filesystem::remove(temporary, cleanup_error);
        return fail(error, restore_error ? "train replace and restore failed" : "train replace failed");
    }
    std::error_code cleanup_error;
    std::filesystem::remove(backup, cleanup_error);
    return true;
}
}

TrainDocument make_orange_line_commuter_preset(assets::AssetRevision vehicle_asset,
    RailServiceId service_id, std::uint32_t trainsets) {
    constexpr double acceleration_metres_per_second_squared = 3.0 / 3.6;
    constexpr double service_deceleration_metres_per_second_squared = 4.0 / 3.6;
    TrainDocument result{"Orange Line 10-car Commuter", {}, trainsets, service_id};
    result.cars.reserve(10);
    for (std::size_t index = 0; index < 10; ++index) {
        const bool lead = index == 0 || index == 9;
        const bool motor = index == 1 || index == 2 || index == 4 || index == 5 || index == 7 || index == 8;
        result.cars.push_back({vehicle_asset, lead ? 19.57 : 19.5,
            lead ? 143U : 160U, 120.0, acceleration_metres_per_second_squared,
            service_deceleration_metres_per_second_squared, motor, "Orange Line"});
    }
    return result;
}

bool validate_train(const TrainDocument& document, std::string* error) {
    auto invalid = [&](const char* message) { return fail(error, message); };
    if (document.name.empty() || !safe_line_field(document.name) || document.name.size() > max_line_bytes || document.cars.empty() || document.cars.size() > max_cars || document.trainsets == 0 || document.trainsets > 10000) return invalid("invalid train");
    bool has_motor = false;
    std::uint64_t capacity = 0;
    for (const auto& car : document.cars) {
        if (car.asset.id == assets::AssetUuid{} || car.asset.revision == 0 || !std::isfinite(car.length) || car.length <= 0 ||
            !std::isfinite(car.max_speed_kmh) || car.max_speed_kmh <= 0 || !std::isfinite(car.acceleration) || car.acceleration <= 0 ||
            !std::isfinite(car.deceleration) || car.deceleration <= 0 || !safe_line_field(car.destination_display)) {
            return invalid("invalid car");
        }
        has_motor |= car.motor;
        capacity += car.capacity;
        if (capacity > std::numeric_limits<std::uint32_t>::max()) return invalid("capacity overflow");
    }
    return has_motor ? true : invalid("formation needs motor");
}

bool compile_train(const TrainDocument& document, const RailNetwork& network, TrainRuntimeSpec& out, std::string* error) {
    if (!validate_train(document, error)) return false;
    if (document.service_id) {
        bool found = false;
        for (const auto& service : network.services()) found |= service.id == document.service_id;
        if (!found) return fail(error, "service missing");
    }
    TrainRuntimeSpec result{};
    result.name = document.name;
    result.length = train_formation_envelope_length(document);
    result.trainsets = document.trainsets;
    result.service_id = document.service_id;
    result.max_speed_kmh = std::numeric_limits<double>::max();
    std::uint64_t hash = 1469598103934665603ULL;
    auto add = [&](std::uint64_t value) { hash ^= value; hash *= 1099511628211ULL; };
    auto text = [&](std::string_view value) { add(value.size()); for (unsigned char c : value) add(c); };
    auto real = [&](double value) { add(std::bit_cast<std::uint64_t>(value)); };
    text(document.name);
    add(document.trainsets);
    add(document.service_id);
    for (const auto& car : document.cars) {
        result.capacity += car.capacity;
        result.max_speed_kmh = std::min(result.max_speed_kmh, car.max_speed_kmh);
        result.acceleration = std::min(result.acceleration == 0 ? car.acceleration : result.acceleration, car.acceleration);
        result.deceleration = std::min(result.deceleration == 0 ? car.deceleration : result.deceleration, car.deceleration);
        if (car.motor) ++result.motor_cars;
        for (auto word : car.asset.id.words) add(word);
        add(car.asset.revision);
        real(car.length);
        add(car.capacity);
        real(car.max_speed_kmh);
        real(car.acceleration);
        real(car.deceleration);
        add(car.motor);
        text(car.destination_display);
    }
    real(result.length);
    add(result.capacity);
    real(result.max_speed_kmh);
    real(result.acceleration);
    real(result.deceleration);
    result.formation_hash = hash;
    out = std::move(result);
    return true;
}

bool bind_train(RailNetwork& network, const TrainRuntimeSpec& specification, std::string* error) {
    if (!specification.service_id || specification.trainsets == 0) return fail(error, "train has no service");
    if (!network.assign_trainsets(specification.service_id, specification.trainsets)) return fail(error, "assign trainsets failed");
    return network.set_service_formation(specification.service_id,
        {specification.length, specification.max_speed_kmh, specification.acceleration, specification.deceleration}, specification.capacity);
}

bool compile_train(const TrainDocument& document, const RailNetwork& network, const assets::PublishedAssetCatalog& catalog, TrainRuntimeSpec& out, std::string* error) {
    for (const auto& car : document.cars) {
        if (catalog.resolve(car.asset) == nullptr) return fail(error, "train references unpublished asset revision");
    }
    TrainRuntimeSpec candidate;
    if (!compile_train(document, network, candidate, error)) return false;
    out = std::move(candidate);
    return true;
}

bool save_train_document(const std::filesystem::path& path, const TrainDocument& document, std::string* error) {
    if (error) error->clear();
    if (!validate_train(document, error)) return false;

    std::ostringstream serialized;
    serialized << std::setprecision(std::numeric_limits<double>::max_digits10)
               << "MPLX_TRAIN 1\n" << document.name << '\n' << document.trainsets << '\t' << document.service_id << '\n'
               << document.cars.size() << '\n';
    for (const auto& car : document.cars) {
        std::ostringstream line;
        line << std::setprecision(std::numeric_limits<double>::max_digits10)
             << assets::to_string(car.asset.id) << '\t' << car.asset.revision << '\t' << car.length << '\t' << car.capacity << '\t'
             << car.max_speed_kmh << '\t' << car.acceleration << '\t' << car.deceleration << '\t' << (car.motor ? 1 : 0) << '\t'
             << car.destination_display;
        const auto car_line = line.str();
        if (car_line.size() > max_line_bytes) return fail(error, "train car line exceeds 64 KiB");
        serialized << car_line << '\n';
    }
    const auto bytes = serialized.str();
    if (bytes.size() > max_document_bytes) return fail(error, "train document exceeds 16 MiB");

    auto temporary = path;
    temporary += L".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) return fail(error, "cannot open train temporary file");
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.flush();
    if (!output) {
        output.close();
        std::error_code cleanup_error;
        std::filesystem::remove(temporary, cleanup_error);
        return fail(error, "cannot write train temporary file");
    }
    output.close();
    if (!output) {
        std::error_code cleanup_error;
        std::filesystem::remove(temporary, cleanup_error);
        return fail(error, "cannot close train temporary file");
    }
    return replace_file(temporary, path, error);
}

bool load_train_document(const std::filesystem::path& path, TrainDocument& out, std::string* error) {
    if (error) error->clear();
    std::error_code size_error;
    const auto size = std::filesystem::file_size(path, size_error);
    if (size_error) return fail(error, "cannot inspect train document");
    if (size > max_document_bytes) return fail(error, "train document exceeds 16 MiB");
    std::ifstream input(path, std::ios::binary);
    if (!input) return fail(error, "cannot open train document");

    TrainDocument candidate;
    std::string line;
    if (!read_line(input, line, error, "train version") || line != "MPLX_TRAIN 1") return fail(error, "unsupported train document version");
    if (!read_line(input, candidate.name, error, "train name") || candidate.name.empty() || !safe_line_field(candidate.name)) return fail(error, "invalid train name");
    if (!read_line(input, line, error, "train header")) return false;
    const auto header = split_tabs(line);
    if (header.size() != 2) return fail(error, "train header must contain exactly 2 fields");
    std::uint64_t parsed = 0;
    if (!parse_unsigned(header[0], std::numeric_limits<std::uint32_t>::max(), parsed)) return fail(error, "invalid trainset count");
    candidate.trainsets = static_cast<std::uint32_t>(parsed);
    if (!parse_unsigned(header[1], std::numeric_limits<RailServiceId>::max(), candidate.service_id)) return fail(error, "invalid train service id");
    if (!read_line(input, line, error, "train car count")) return false;
    std::uint64_t count = 0;
    if (!parse_unsigned(line, max_cars, count)) return fail(error, "invalid train car count");

    candidate.cars.reserve(static_cast<std::size_t>(count));
    for (std::uint64_t index = 0; index < count; ++index) {
        if (!read_line(input, line, error, "train car")) return false;
        const auto fields = split_tabs(line);
        if (fields.size() != 9) return fail(error, "train car must contain exactly 9 fields");
        TrainCar car;
        if (!assets::parse_uuid(fields[0], car.asset.id)) return fail(error, "invalid train asset UUID");
        if (!parse_unsigned(fields[1], std::numeric_limits<std::uint64_t>::max(), car.asset.revision)) return fail(error, "invalid train asset revision");
        if (!parse_finite_double(fields[2], car.length)) return fail(error, "invalid train car length");
        if (!parse_unsigned(fields[3], std::numeric_limits<std::uint32_t>::max(), parsed)) return fail(error, "invalid train car capacity");
        car.capacity = static_cast<std::uint32_t>(parsed);
        if (!parse_finite_double(fields[4], car.max_speed_kmh)) return fail(error, "invalid train maximum speed");
        if (!parse_finite_double(fields[5], car.acceleration)) return fail(error, "invalid train acceleration");
        if (!parse_finite_double(fields[6], car.deceleration)) return fail(error, "invalid train deceleration");
        if (fields[7] == "0") car.motor = false;
        else if (fields[7] == "1") car.motor = true;
        else return fail(error, "invalid train motor flag");
        if (!safe_line_field(fields[8])) return fail(error, "invalid train destination display");
        car.destination_display = fields[8];
        candidate.cars.push_back(std::move(car));
    }
    if (std::getline(input, line)) return fail(error, "unexpected data after train document");
    if (!input.eof()) return fail(error, "cannot finish reading train document");
    if (!validate_train(candidate, error)) {
        if (error && error->empty()) *error = "invalid train document";
        return false;
    }
    out = std::move(candidate);
    return true;
}
}
