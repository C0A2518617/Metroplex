std::uint64_t roads_zones_last_checkpoint_tick = 0U;
std::uint64_t roads_zones_industrial_cells = 0, roads_zones_office_cells = 0;
double roads_zones_initial_left = 0.0, roads_zones_initial_bottom = 0.0;
std::uint32_t roads_zones_last_expansion_month = 0;
std::array<std::optional<std::uint32_t>, 3> roads_zones_facility_attempt_month{};
std::uint64_t roads_zones_spiral_step = 1;
std::uint64_t roads_zones_pending_civic_block = 0;
int roads_zones_pending_civic_x = 0, roads_zones_pending_civic_z = 0;
std::vector<std::pair<int, int>> roads_zones_blocks{{0, 0}};
std::array<double, 3> roads_zones_utility_minimum{1.0, 1.0, 1.0};
std::array<double, 3> roads_zones_utility_ratio{1.0, 1.0, 1.0};
std::array<double, 3> roads_zones_utility_supply{};
struct FacilityEffectPending { std::uint32_t month; std::size_t utility, type; double ratio, supply; };
std::vector<FacilityEffectPending> roads_zones_facility_effects;
std::array<unsigned, 4> roads_zones_facility_no_effect{};
std::array<bool, 4> roads_zones_facility_disabled{};
const auto roads_zones_facility_type_name = [](std::size_t type) {
    constexpr std::array<const char*, 4> names{"OilPowerPlant", "WellPump", "WaterPlant", "SewagePlant"};
    return names[type];
};
const bool roads_zones_regional_layout =
    arguments.find(L"--roads-zones-gate-regional-layout") != std::wstring::npos;
const bool roads_zones_public_services =
    arguments.find(L"--roads-zones-gate-public-services") != std::wstring::npos;
const auto roads_zones_policy_seed = [&] {
    const auto text=launch_arguments.value(L"--roads-zones-gate-policy-seed=");
    if (text.empty()) return std::uint64_t{1};
    std::size_t used=0; const auto value=std::stoull(text,&used);
    if (used!=text.size() || text.front()==L'-') throw std::runtime_error("invalid policy seed");
    return static_cast<std::uint64_t>(value);
}();
const bool roads_zones_industry_comparison =
    arguments.find(L"--roads-zones-gate-industry-comparison") != std::wstring::npos;
// Opt-in adapter only: all authoritative state advances in the normal loop.
const auto roads_zones_sample = [&](bool input_complete) {
    tenk_gate::Sample sample;
    sample.tick = utility_tick;
    sample.month = static_cast<std::uint32_t>(utility_tick / tenk_gate::ticks_per_month);
    sample.population = static_cast<double>(utility_world.total_population());
    const auto completed = parcel_buildings.completed_residential_capacity_by_chunk();
    sample.completed_housing_people_capacity = std::accumulate(completed.begin(), completed.end(), 0.0) * visual_housing.config().residents_per_unit;
    sample.cash = visual_finance.cash_balance();
    sample.monthly_balance = visual_finance.metrics().operating_balance;
    sample.capital_subsidy_enabled = visual_finance.capital_subsidy_enabled();
    sample.facility_subsidy_total = visual_finance.facility_subsidy_metrics().facility_subsidy_total;
    sample.local_allocation_enabled = visual_finance.local_allocation_enabled();
    sample.local_allocation_holdings = visual_finance.local_allocation_mode() == finance::StandardNeedMode::Holdings;
    const auto& allocation = visual_finance.local_allocation_metrics();
    sample.local_allocation_amount = allocation.local_allocation_amount;
    sample.local_allocation_standard_expenditure = allocation.local_allocation_standard_expenditure;
    sample.local_allocation_standard_revenue_counted = allocation.local_allocation_standard_revenue_counted;
    sample.road_commands = roads_zones_gate.roads(); sample.zone_commands = roads_zones_gate.zones();
    sample.forbidden_commands = roads_zones_gate.forbidden();
    sample.public_player_facilities = utility_facility_placements.size() + visual_civic.facilities().size() +
        rail_network.stations().size() + rail_network.depots().size() + rail_network.edges().size() + rail_network.services().size();
    if (roads_zones_expand && roads_zones_gate.input_complete())
        sample.public_player_facilities -= roads_zones_gate.facility_count();
    sample.population_flow_tracked = true;
    const auto& flow=visual_demography.current_month();
    sample.population_flow={flow.month_index,flow.population_before,flow.population_after,
        flow.births,flow.deaths,flow.in_migration,flow.out_migration,flow.reconciled,flow.fully_tracked};
    sample.input_complete = input_complete;
    return sample;
};
const auto roads_zones_details = [&] {
    std::ostringstream out; out.imbue(std::locale::classic()); out << std::setprecision(17);
    const auto session = game_session.capture_persistent_state();
    const auto market = visual_economy.totals();
    const auto& developer = parcel_buildings.private_development_ledger().state();
    bool finite = true;
    const auto number = [&](double value) { finite = finite && std::isfinite(value); return tenk_gate::json_number(value); };
    out << "\"mode\":" << unsigned(session.rules.mode) << ",\"difficulty\":" << unsigned(session.rules.difficulty)
        << ",\"seed\":" << session.rules.seed << ",\"session_hash\":" << game_session.state_hash()
        << ",\"failure_state\":" << unsigned(game_session.failure_state())
        << ",\"roads\":" << road_source.segments().size() << ",\"zones\":" << zoning.designations().size()
        << ",\"formed_parcels\":" << parcel_buildings.parcels().size()
        << ",\"buildings\":" << parcel_buildings.buildings().size()
        << ",\"construction_starts\":" << parcel_buildings.metrics().construction_starts
        << ",\"construction_completions\":" << parcel_buildings.metrics().construction_completions
        << ",\"developer_principal\":" << number(developer.principal)
        << ",\"developer_reserved\":" << number(developer.reserved)
        << ",\"developer_interest\":" << number(developer.unpaid_interest)
        << ",\"developer_cash\":" << number(developer.cash)
        << ",\"developer_supplier_paid\":" << number(developer.supplier_paid)
        << ",\"developer_surplus_received\":" << number(developer.business_surplus_received)
        << ",\"developer_principal_repaid\":" << number(developer.principal_repaid)
        << ",\"developer_inventory\":" << number(developer.inventory_units)
        << ",\"developer_orders\":" << developer.orders.size()
        << ",\"residents_per_unit\":" << number(visual_housing.config().residents_per_unit)
        << ",\"connected_gateways\":" << visual_goods.metrics().connected_gateways
        << ",\"automatic_import_node\":" << road_distribution.import_node
        << ",\"automatic_import_capacity\":" << number(utilities::starter_import_capacity)
        << ",\"automatic_import_monthly_fee\":" << number(utilities::starter_import_monthly_fee)
        << ",\"reserve\":" << number(visual_finance.reserve_balance())
        << ",\"debt\":" << number(visual_finance.outstanding_debt())
        << ",\"unfunded_expenditure\":" << number(visual_finance.metrics().unfunded_expenditure)
        << ",\"household_income\":" << number(market.household_income)
        << ",\"disposable_income\":" << number(market.disposable_income)
        << ",\"consumption\":" << number(market.consumption)
        << ",\"labor_force\":" << number(market.labor_force)
        << ",\"employed\":" << number(market.employed) << ",\"unemployed\":" << number(market.unemployed)
        << ",\"developer_limit\":" << number(developer.terms.principal_limit)
        << ",\"development_attempts\":" << parcel_buildings.metrics().development_attempts
        << ",\"development_rejections\":[" << [&]{ std::string list; for(const auto count:parcel_buildings.metrics().rejected_reasons){ if(!list.empty()) list+=","; list+=std::to_string(count);} return list; }() << "]"
        << ",\"migration_market\":" << number(visual_migration.last_metrics().external_market_attractiveness)
        << ",\"migration_expected\":" << number(visual_migration.last_metrics().external_expected_arrivals)
        << ",\"migration_blocked\":" << visual_migration.last_metrics().external_in_blocked_population
        << ",\"migration_raw\":" << number(visual_migration.states().empty() ? 0.0 : [&]{ double top=0.0; for(const auto& state:visual_migration.states()) top=std::max(top,state.raw_attractiveness); return top; }())
        << ",\"migration_in\":" << visual_migration.last_metrics().external_in_population
        << ",\"migration_out\":" << visual_migration.last_metrics().external_out_population;
    const auto array = [&](std::string_view key, const auto& values) {
        out << ",\"" << key << "\":[";
        for (std::size_t i=0; i<values.size(); ++i) { if (i) out << ','; out << number(values[i]); }
        out << ']';
    };
    array("production", market.production); array("inventory", market.inventory); array("imports", market.imports);
    std::array<double,economy::EssentialServiceCount> public_supply{}, private_supply{}, household_supply{}, informal_supply{}, unmet{};
    std::array<double,economy::HouseholdAdaptationCount> household_installed{}, household_pending{};
    double household_capex=0, household_maintenance=0, household_materials=0;
    for (const auto& service : visual_economy.residual_services()) {
        for (std::size_t i=0; i<unmet.size(); ++i) {
            public_supply[i]+=service.public_delivered[i]; private_supply[i]+=service.private_delivered[i];
            household_supply[i]+=service.household_delivered[i]; informal_supply[i]+=service.informal_delivered[i]; unmet[i]+=service.unmet[i];
        }
        for (std::size_t i=0; i<household_installed.size(); ++i) {
            household_installed[i]+=service.resilience.installed[i]; household_pending[i]+=service.resilience.pending[i];
        }
        household_capex+=service.resilience.investment_cost; household_maintenance+=service.resilience.maintenance_cost;
        household_materials+=service.resilience.materials_consumed;
    }
    array("public_delivered",public_supply); array("private_delivered",private_supply);
    array("household_delivered",household_supply); array("informal_delivered",informal_supply); array("unmet",unmet);
    array("household_installed",household_installed); array("household_pending",household_pending);
    out << ",\"household_capex\":" << number(household_capex) << ",\"household_maintenance\":" << number(household_maintenance)
        << ",\"household_materials\":" << number(household_materials) << ",\"private_utility_assets\":[";
    bool first=true;
    for (const auto& asset : visual_economy.private_utility_assets()) {
        if (!first) out << ',';
        first=false;
        out << "{\"building\":" << asset.building_id << ",\"chunk\":" << asset.chunk_index << ",\"kind\":" << unsigned(asset.kind)
            << ",\"installed\":" << number(asset.installed_capacity) << ",\"pending\":" << number(asset.pending_capacity)
            << ",\"ready_tick\":" << asset.pending_ready_tick << ",\"operating\":" << number(asset.last_operating_capacity)
            << ",\"capex\":" << number(asset.last_capex) << ",\"debt\":" << number(asset.capital_debt)
            << ",\"maintenance\":" << number(asset.last_maintenance) << ",\"materials\":" << number(asset.last_materials_used)
            << ",\"labor\":" << number(asset.last_construction_labor) << '}';
    }
    out << "],\"firm_accounts\":["; first=true;
    double jobs_available = 0.0;
    for (std::size_t chunk=0; chunk<visual_economy.chunks().size(); ++chunk)
        for (const auto& firm : visual_economy.chunks()[chunk].firms) {
            if (roads_zones_expand) jobs_available += firm.jobs_available;
            if (firm.jobs_available==0 && firm.revenue==0 && firm.operating_cost==0) continue;
            if (!first) out << ',';
        first=false;
            out << "{\"chunk\":" << chunk << ",\"industry\":" << unsigned(firm.industry)
                << ",\"jobs\":" << number(firm.jobs_available) << ",\"filled\":" << number(firm.jobs_filled)
                << ",\"revenue\":" << number(firm.revenue) << ",\"cost\":" << number(firm.operating_cost)
                << ",\"viability\":" << number(firm.viability) << ",\"closure_signal\":" << number(firm.closure_pressure)
                << ",\"expansion_signal\":" << number(firm.expansion_pressure) << '}';
        }
    const auto& flow=visual_demography.current_month();
    out << "]";
    if (roads_zones_expand) out << ",\"jobs_available\":" << number(jobs_available);
    out << ",\"population_flow\":{\"month_index\":" << flow.month_index
        << ",\"population_before\":" << flow.population_before << ",\"population_after\":" << flow.population_after
        << ",\"births\":" << flow.births << ",\"deaths\":" << flow.deaths
        << ",\"in_migration\":" << flow.in_migration << ",\"out_migration\":" << flow.out_migration
        << ",\"reconciled\":" << (flow.reconciled?"true":"false")
        << ",\"fully_tracked\":" << (flow.fully_tracked?"true":"false") << '}';
    out << ",\"all_reported_finite\":" << (finite ? "true" : "false");
    if (!finite) roads_zones_gate.fail("non-finite core simulation metric");
    return out.str();
};
// Diagnostic-only state: advance the rejection baseline exactly once per monthly sample.
std::array<std::uint64_t, building::DevelopmentRejectionReasonCount> roads_zones_previous_rejections{};
std::optional<std::chrono::steady_clock::time_point> roads_zones_month_wall_started;
const auto roads_zones_monthly_diagnostics = [&] {
    std::ostringstream out; out.imbue(std::locale::classic()); out << std::setprecision(17);
    const auto number = [](double value) { return tenk_gate::json_number(value); };
    std::array<double, 3> demand{}, supply{}, minimum{1.0, 1.0, 1.0};
    std::size_t below = 0;
    const auto& layout = road_distribution_layout.districts();
    std::string ids, masks;
    for (std::size_t i = 0; i < utility_diagnostic_districts.size(); ++i) {
        const auto& district = utility_diagnostic_districts[i];
        const auto mask = i < layout.size() && !layout[i].roads.empty() ?
            parcel_buildings.road_utility_access(layout[i].roads.front()) : 0;
        if (i) { ids += ','; masks += ','; }
        ids += std::to_string(district.id); masks += std::to_string(mask);
        bool shortage = false;
        for (std::size_t kind = 0; kind < 3; ++kind) {
            demand[kind] += district.demand[kind]; supply[kind] += district.supplied[kind];
            const double ratio = (mask & (1U << kind)) == 0 ? 0.0 : district.demand[kind] > 0.0 ?
                std::clamp(district.supplied[kind] / district.demand[kind], 0.0, 1.0) : 1.0;
            minimum[kind] = std::min(minimum[kind], ratio);
            shortage = shortage || ratio < parcel_buildings.config().minimum_utility_service;
        }
        if (shortage) ++below;
    }
    roads_zones_utility_minimum = minimum;
    roads_zones_utility_supply = supply;
    for (std::size_t i=0; i<3; ++i)
        roads_zones_utility_ratio[i]=demand[i]>0.0 ? std::clamp(supply[i]/demand[i],0.0,1.0) : 1.0;
    const std::array<const char*, 3> names{"power", "water", "sewage"};
    for (std::size_t kind = 0; kind < 3; ++kind) {
        out << ",\"utility_" << names[kind] << "_demand\":" << number(demand[kind])
            << ",\"utility_" << names[kind] << "_supply\":" << number(supply[kind])
            << ",\"utility_" << names[kind] << "_ratio\":" << number(demand[kind] > 0.0 ?
                std::clamp(supply[kind] / demand[kind], 0.0, 1.0) : 1.0)
            << ",\"utility_" << names[kind] << "_ratio_min\":" << number(minimum[kind]);
    }
    out << ",\"utility_district_count\":" << utility_diagnostic_districts.size()
        << ",\"utility_districts_below_threshold\":" << below
        << ",\"utility_threshold\":" << number(parcel_buildings.config().minimum_utility_service)
        << ",\"utility_district_ids\":[" << ids << "],\"utility_connection_masks\":[" << masks << ']';
    double admin_min = 1.0, admin_max = 0.0;
    for (const auto& input : parcel_development_inputs) {
        const double rate = std::isfinite(input.administrative_utility_ratio) ?
            std::clamp(input.administrative_utility_ratio, 0.0, 1.0) : 0.0;
        admin_min = std::min(admin_min, rate); admin_max = std::max(admin_max, rate);
    }
    if (parcel_development_inputs.empty()) admin_max = admin_min;
    std::array<double, 3> jobs{}, filled{};
    for (const auto& input : visual_economy.job_capacity_inputs()) {
        jobs[0] += input.commercial; jobs[1] += input.industrial; jobs[2] += input.office;
    }
    for (const auto& chunk : visual_economy.chunks()) {
        const double services = chunk.sectors[static_cast<std::size_t>(economy::Sector::Services)].employment;
        filled[0] += std::max(0.0, services - chunk.office_jobs_filled);
        filled[1] += chunk.sectors[static_cast<std::size_t>(economy::Sector::Food)].employment +
            chunk.sectors[static_cast<std::size_t>(economy::Sector::Manufacturing)].employment;
        filled[2] += chunk.office_jobs_filled;
    }
    const auto& congestion=visual_transport.congestion_metrics();
    out << ",\"traffic_max_vc\":" << number(congestion.max_volume_capacity)
        << ",\"traffic_weighted_vc\":" << number(congestion.mean_weighted_volume_capacity)
        << ",\"traffic_unrouted_passengers\":" << number(congestion.unrouted_passenger_volume)
        << ",\"traffic_unrouted_freight\":" << number(congestion.unrouted_freight_volume);
    out << ",\"zone_mix\":" << tenk_gate::json_quote(roads_zones_zone_mix)
        << ",\"zone_cells_industrial\":" << roads_zones_industrial_cells
        << ",\"zone_cells_office\":" << roads_zones_office_cells
        << ",\"administrative_utility_rate\":" << number(admin_min)
        << ",\"administrative_utility_rate_max\":" << number(admin_max)
        << ",\"jobs_commercial\":" << number(jobs[0]) << ",\"jobs_industrial\":" << number(jobs[1])
        << ",\"jobs_office\":" << number(jobs[2]) << ",\"jobs_total\":" << number(jobs[0] + jobs[1] + jobs[2])
        << ",\"employed_commercial\":" << number(filled[0]) << ",\"employed_industrial\":" << number(filled[1])
        << ",\"employed_office\":" << number(filled[2]) << ",\"employed_total\":" << number(filled[0] + filled[1] + filled[2])
        << ",\"rejections_month\":[";
    const auto& current = parcel_buildings.metrics().rejected_reasons;
    for (std::size_t i = 0; i < current.size(); ++i) {
        if (i) out << ',';
        out << (current[i] >= roads_zones_previous_rejections[i] ? current[i] - roads_zones_previous_rejections[i] : current[i]);
    }
    roads_zones_previous_rejections = current;
    const auto& built = roads_zones_gate.facilities_built();
    out << "],\"facilities_built\":{\"power\":" << built[0] << ",\"water\":" << built[1]
        << ",\"sewage\":" << built[2] << "},\"facility_spend\":" << number(roads_zones_gate.facility_spend())
        << ",\"facility_skipped_insufficient_cash\":" << roads_zones_gate.facility_skipped_insufficient_cash()
        << ",\"civic_facilities\":[" << built[3] << "," << built[4] << "," << built[5] << "," << built[6] << "]"
        << ",\"parks\":" << built[7] << ",\"waste_facilities\":" << built[8]
        << ",\"waste_generated\":" << number(solid_waste.generated_per_day)
        << ",\"waste_disposed\":" << number(solid_waste.disposed_per_day)
        << ",\"civic_ratios\":[";
    for (std::size_t i=0;i<4;++i) { if (i) out << ","; const auto& service=visual_civic.services()[i];
        out << number(service.total_demand>0.0 ? std::clamp(service.total_delivered/service.total_demand,0.0,1.0) : 1.0); }
    out << "]"
        << ",\"automatic_import_monthly_fee_actual\":"
        << number(utilities::starter_import_monthly_fee);
    if (roads_zones_municipal_bonds) {
        const auto& credit = visual_finance.credit_state();
        out << ",\"bonds_issued_total\":" << number(roads_zones_gate.bonds_issued_total())
            << ",\"bond_debt\":" << number(visual_finance.outstanding_debt())
            << ",\"bond_interest_monthly\":" << number(visual_finance.expenditure().interest)
            << ",\"bond_issue_rejected\":{\"count\":" << roads_zones_gate.bond_issue_rejections()
            << ",\"last_reason\":" << tenk_gate::json_quote(roads_zones_gate.bond_issue_last_reason()) << '}'
            << ",\"bond_overdue_principal\":" << number(visual_finance.overdue_principal())
            << ",\"bond_credit_phase\":" << unsigned(credit.phase);
    }
    return out.str();
};
// CPU profile of the month just simulated, summed over its ~38 gate frames.
// Generic because the diagnostics struct is declared after this file is included.
std::array<double, 14> roads_zones_cpu_accum{};
std::uint64_t roads_zones_cpu_frames = 0, roads_zones_cpu_steps = 0;
const auto roads_zones_cpu_accumulate = [&](const auto& d, std::uint64_t steps) {
    const std::array<double, 14> v{d.rail_ms, d.routing_ms, d.economy_ms, d.utility_ms, d.housing_ms, d.goods_ms,
        d.migration_ms, d.land_use_ms, d.civic_development_ms, d.parcel_updates_ms, d.outcomes_finance_ms,
        d.session_ms, d.visual_projection_ms, d.thread_cpu_ms};
    for (std::size_t i = 0; i < v.size(); ++i) roads_zones_cpu_accum[i] += v[i];
    ++roads_zones_cpu_frames; roads_zones_cpu_steps += steps;
};
const auto roads_zones_cpu_json = [&]() {
    const auto now = std::chrono::steady_clock::now();
    const double wall = roads_zones_month_wall_started ?
        std::chrono::duration<double, std::milli>(now - *roads_zones_month_wall_started).count() : 0.0;
    roads_zones_month_wall_started = now;
    std::ostringstream out; out.imbue(std::locale::classic()); out << std::setprecision(17);
    const auto number = [](double value) { return tenk_gate::json_number(value); };
    static constexpr std::array<const char*, 14> names{"rail", "routing", "economy", "utility", "housing", "goods",
        "migration", "land_use", "civic_development", "parcel_updates", "outcomes_finance", "session",
        "visual_projection", "thread_cpu"};
    out << ",\"cpu_ms\":{\"wall_since_last_month\":" << number(wall) << ",\"frames\":" << roads_zones_cpu_frames
        << ",\"steps\":" << roads_zones_cpu_steps;
    for (std::size_t i = 0; i < names.size(); ++i) out << ",\"" << names[i] << "\":" << number(roads_zones_cpu_accum[i]);
    out << '}';
    roads_zones_cpu_accum = {}; roads_zones_cpu_frames = 0; roads_zones_cpu_steps = 0;
    return out.str();
};
const auto roads_zones_checkpoint = [&](bool restore_live) {
    const auto path = roads_zones_gate.output() / "checkpoint.mplxsave";
    const auto city = capture_city_state();
    const auto expected_world = persistence::authoritative_state_hash(city.world);
    const auto expected_session = game_session.state_hash();
    const auto expected_sections = persistence::authoritative_section_fingerprints(city.world);
    const auto diagnose = [&](std::string_view stage,const auto& actual,std::uint64_t actual_session,bool succeeded,std::string_view error) {
        std::ostringstream out;
        out << "\"stage\":" << tenk_gate::json_quote(stage) << ",\"succeeded\":" << (succeeded?"true":"false")
            << ",\"expected_world_hash\":" << expected_world << ",\"actual_world_hash\":" << persistence::authoritative_state_hash(actual)
            << ",\"expected_session_hash\":" << expected_session << ",\"actual_session_hash\":" << actual_session
            << ",\"error\":" << tenk_gate::json_quote(error) << ",\"expected_sections\":[";
        const auto sections = [&](const auto& values) {
            bool first=true;
            for(const auto& part:values) {
                if(!first) out << ',';
                first=false;
                out << "{\"id\":" << static_cast<std::uint32_t>(part.id) << ",\"version\":" << part.version
                    << ",\"bytes\":" << part.bytes << ",\"hash\":" << part.hash << '}';
            }
        };
        sections(expected_sections); out << "],\"actual_sections\":[";
        sections(persistence::authoritative_section_fingerprints(actual)); out << ']';
        roads_zones_gate.audit("checkpoint_diagnostic",utility_tick,out.str());
    };
    shipping::CitySaveState loaded; std::string error;
    bool equal = shipping::save_city(path,city,{},&error) && shipping::load_city(path,loaded,&error);
    if (equal) {
        game::GameSession restored_session(loaded.session.rules,loaded.session.start);
        const bool restored = restored_session.restore_persistent_state(loaded.session,&error);
        equal = persistence::authoritative_state_hash(loaded.world)==expected_world && restored && restored_session.state_hash()==expected_session;
        diagnose("disk_load",loaded.world,restored_session.state_hash(),equal,error);
    } else roads_zones_gate.audit("checkpoint_io_failure",utility_tick,"\"error\":"+tenk_gate::json_quote(error));
    if (equal && restore_live) {
        const bool restored = restore_city_state(loaded,&error);
        const auto actual = capture_city_state();
        equal = restored && persistence::authoritative_state_hash(actual.world)==expected_world && game_session.state_hash()==expected_session;
        diagnose("normal_live_restore",actual.world,game_session.state_hash(),equal,error);
        if (!equal) {
            // Failure evidence only: never replace the authoritative input checkpoint.
            const auto diagnostic_path=roads_zones_gate.output()/"post-restore.mplxsave";
            std::string diagnostic_error;
            const bool written=!std::filesystem::exists(diagnostic_path) &&
                shipping::save_city(diagnostic_path,actual,{},&diagnostic_error);
            roads_zones_gate.audit("post_restore_diagnostic_save",utility_tick,
                "\"path\":"+tenk_gate::json_quote(diagnostic_path.generic_string())+
                ",\"written\":"+(written?std::string("true"):std::string("false"))+
                ",\"error\":"+tenk_gate::json_quote(diagnostic_error));
        }
    }
    roads_zones_gate.mark_checkpoint(path,utility_tick,expected_world,expected_session,equal);
    core::log_format(equal?core::LogLevel::Info:core::LogLevel::Error,
        "Roads/zones checkpoint tick={} world={} session={} equal={} {}",utility_tick,expected_world,expected_session,equal,error);
};
if (roads_zones_gate_requested) {
    const auto smoke_text=launch_arguments.value(L"--roads-zones-gate-months=");
    const auto wall_text=launch_arguments.value(L"--roads-zones-gate-max-wall-seconds=");
    const auto target_text=launch_arguments.value(L"--roads-zones-gate-target=");
    const auto budget_text=launch_arguments.value(L"--roads-zones-gate-growth-months=");
    const auto unsigned_argument=[](const std::wstring& text,unsigned fallback,unsigned maximum) {
        if(text.empty()) return fallback;
        std::size_t used=0; const auto value=std::stoul(text,&used);
        if(used!=text.size() || value==0 || value>maximum) throw std::runtime_error("invalid roads/zones gate budget argument");
        return static_cast<unsigned>(value);
    };
    roads_zones_gate.open(std::filesystem::path(roads_zones_gate_output_text),
        unsigned_argument(smoke_text,0,120),unsigned_argument(wall_text,600,roads_zones_expand ? 86400 : 3600),roads_zones_expand,
        unsigned_argument(target_text,tenk_gate::target_population,100000000),
        unsigned_argument(budget_text,tenk_gate::growth_budget_months,100000));
    pending_game_difficulty=game::Difficulty::Normal; pending_rail_ready_start=false;
    pending_terrain_config.fixture=terrain::TerrainFixture::Flat;
    // The 300 x 240 m plant exceeds the terrain sampler's 262144-point
    // safety limit at 0.5 m. Flat remains exactly flat at 1 m.
    if (roads_zones_expand) pending_terrain_config.sample_spacing=1.0;
    pending_terrain_config.generator_version=terrain::terrain_generator_current_version;
    pending_terrain_config.water_level=roads_zones_expand ? -20.0 : -100.0; pending_terrain_config.seed=tenk_gate::seed;
    auto_zone_new_roads=false;
    start_new_game(); player_ui.speed=ui::SimulationSpeed::Paused;
    // Fixed and expanded gates retain their historical opt-in assumptions.
    visual_finance.set_capital_subsidy_enabled(roads_zones_capital_subsidy);
    visual_finance.set_local_allocation_enabled(roads_zones_local_grant);
    if (roads_zones_local_grant) {
        if (roads_zones_local_grant_mode == L"holdings")
            visual_finance.set_local_allocation_mode(finance::StandardNeedMode::Holdings);
    }
    const auto initial=roads_zones_sample(false);
    tenk_gate::RunConfig config;
    config.world_seed=game_session.capture_persistent_state().rules.seed;
    config.preset=tenk_gate::WorldPreset::Standard; config.difficulty=tenk_gate::Difficulty::Normal;
    config.from_normal_new_game=game_active && game_session.capture_persistent_state().rules.mode==game::GameMode::Standard &&
        game_session.capture_persistent_state().rules.difficulty==game::Difficulty::Normal && game_start.starting_cash_override<0;
    config.require_population_flow=true;
    config.diagnostic=roads_zones_expand;
    config.initially_blank=utility_tick==0 && utility_world.total_population()==0 && road_source.segments().empty() &&
        zoning.designations().empty() && parcel_buildings.buildings().empty() && visual_economy.private_utility_assets().empty() && initial.public_player_facilities==0;
    roads_zones_gate.start(config,initial,roads_zones_details());
    roads_zones_gate.audit("growth_policy", utility_tick,
        "\"regional_layout\":"+std::string(roads_zones_regional_layout?"true":"false")+
        ",\"public_services\":"+(roads_zones_public_services?"true":"false")+
        ",\"policy_seed\":"+std::to_string(roads_zones_policy_seed));
    roads_zones_gate.audit("input_scenario", utility_tick,
        std::string("\"scenario\":") + tenk_gate::json_quote(std::string(roads_zones_expand ? "EXPANDING_R_C_DIAGNOSTIC_NOT_FROZEN_GATE" : roads_zones_industry_comparison ?
            "R_C_I_DIAGNOSTIC_CHANGED_INPUT_NOT_FROZEN_GATE" : "FROZEN_R_C") + (roads_zones_local_grant ? "+LOCAL_ALLOCATION" : "") +
            (roads_zones_expand ? "+ZONEMIX_" + roads_zones_zone_mix : std::string{})));
    if(!roads_zones_gate.finished()) {
        const double left=camera.center_x-256.0,bottom=camera.center_y-256.0;
        roads_zones_initial_left=left; roads_zones_initial_bottom=bottom;
        ui::BuildRoadGridCommand grid;
        for(unsigned i=0;i<=8;++i) {
            transport::RoadPlacementRequest horizontal,vertical;
            horizontal.points={{left,bottom+i*64.0},{left+512.0,bottom+i*64.0}};
            vertical.points={{left+i*64.0,bottom},{left+i*64.0,bottom+512.0}};
            grid.requests.push_back(horizontal); grid.requests.push_back(vertical);
        }
        player_commands.enqueue(grid); process_player_commands();
        if(!roads_zones_gate.command_failed()) {
            const auto cells=land_use::build_complete_roadside_zoning_grid(road_source,
                {.frontage_depth=12.0,.maximum_cells=std::numeric_limits<std::size_t>::max()});
            ui::ApplyZoneCommand homes,shops,industry; homes.density=2; shops.density=2; shops.type=land_use::ZoningDesignationType::Commercial;
            industry.density=2; industry.type=land_use::ZoningDesignationType::Industrial;
            for(const auto& cell:cells) {
                const auto center=land_use::zoning_rect_center(cell);
                const auto x=static_cast<int>(std::floor((center.x-left)/64.0)),z=static_cast<int>(std::floor((center.z-bottom)/64.0));
                if(x<0 || x>=8 || z<0 || z>=8) continue;
                if((x+8*z)%4==3) shops.areas.push_back(cell);
                else if(roads_zones_industry_comparison && (x+8*z)%8==6) industry.areas.push_back(cell);
                else homes.areas.push_back(cell);
            }
            if(homes.areas.empty() || shops.areas.empty()) roads_zones_gate.fail("grid produced no legal residential/commercial cells");
            else {
                const auto input_zones = [&](const ui::ApplyZoneCommand& full) {
                    constexpr std::size_t limit=16'384U; // Normal public validator contract; never raise or truncate.
                    std::size_t submitted=0;
                    for(std::size_t begin=0;begin<full.areas.size() && !roads_zones_gate.finished();begin+=limit) {
                        ui::ApplyZoneCommand batch;
                        batch.type=full.type; batch.density=full.density;
                        const auto end=std::min(begin+limit,full.areas.size());
                        batch.areas.assign(full.areas.begin()+static_cast<std::ptrdiff_t>(begin),full.areas.begin()+static_cast<std::ptrdiff_t>(end));
                        batch.area=batch.areas.front();
                        std::size_t invalid=0;
                        double minimum_x=std::numeric_limits<double>::infinity(),minimum_z=minimum_x;
                        double maximum_x=-minimum_x,maximum_z=-minimum_x;
                        for(const auto& area:batch.areas) {
                            if(!std::isfinite(area.minimum_x) || !std::isfinite(area.maximum_x) ||
                                !std::isfinite(area.minimum_z) || !std::isfinite(area.maximum_z) ||
                                area.minimum_x>=area.maximum_x || area.minimum_z>=area.maximum_z) ++invalid;
                            minimum_x=std::min(minimum_x,area.minimum_x); minimum_z=std::min(minimum_z,area.minimum_z);
                            maximum_x=std::max(maximum_x,area.maximum_x); maximum_z=std::max(maximum_z,area.maximum_z);
                        }
                        const auto sequence=player_commands.enqueue(batch);
                        std::ostringstream bounds;
                        bounds << "\"sequence\":" << sequence << ",\"type\":" << unsigned(full.type) << ",\"density\":" << full.density
                            << ",\"full_cell_count\":" << full.areas.size() << ",\"begin\":" << begin << ",\"end\":" << end
                            << ",\"batch_count\":" << batch.areas.size() << ",\"invalid_area_count\":" << invalid
                            << ",\"minimum_x\":" << tenk_gate::json_number(minimum_x) << ",\"minimum_z\":" << tenk_gate::json_number(minimum_z)
                            << ",\"maximum_x\":" << tenk_gate::json_number(maximum_x) << ",\"maximum_z\":" << tenk_gate::json_number(maximum_z);
                        roads_zones_gate.audit("zone_input_geometry",utility_tick,bounds.str());
                        if(invalid!=0) { roads_zones_gate.fail("invalid frozen zoning rectangle bounds"); break; }
                        process_player_commands(); submitted+=batch.areas.size();
                    }
                    roads_zones_gate.audit("zone_input_total",utility_tick,"\"type\":"+std::to_string(unsigned(full.type))+
                        ",\"expected_cells\":"+std::to_string(full.areas.size())+",\"submitted_cells\":"+std::to_string(submitted));
                    if(submitted!=full.areas.size() && !roads_zones_gate.finished()) roads_zones_gate.fail("incomplete frozen zoning input");
                };
                input_zones(homes);
                if(!roads_zones_gate.finished()) input_zones(shops);
                if(!roads_zones_gate.finished() && !industry.areas.empty()) input_zones(industry);
            }
        }
        if(!roads_zones_gate.finished()) roads_zones_gate.finish_input(roads_zones_sample(true),roads_zones_details());
    }
    roads_zones_checkpoint(false);
    player_ui.speed=roads_zones_gate.finished()?ui::SimulationSpeed::Paused:ui::SimulationSpeed::One;
}

// Retry deferred public-service plans independently of the next expansion.
const auto roads_zones_public_services_month = [&](const tenk_gate::Sample& sample, int x, int z) {
    if (!roads_zones_public_services) return;
    // Do not spend the infrastructure reserve on discretionary facilities.
    // A later expansion gets another opportunity once basic supply recovers.
    const auto weakest_utility=*std::min_element(roads_zones_utility_minimum.begin(),roads_zones_utility_minimum.end());
    if (weakest_utility < 0.5 || visual_finance.available_construction_cash() < 4500.0) {
        roads_zones_gate.audit("public_services_deferred",utility_tick,
            "\"utility_minimum\":"+tenk_gate::json_number(weakest_utility)+
            ",\"construction_cash\":"+tenk_gate::json_number(visual_finance.available_construction_cash()));
        return;
    }
    // Create a small real bus service only when congestion warrants it. The
    // same placement, finance and route-building functions are used by the UI.
    if (roads_zones_regional_layout && roads_zones_blocks.size()>=2 &&
        visual_transport.congestion_metrics().max_volume_capacity>=0.8 &&
        regional_transport.state().lines.empty()) {
        const auto old_tool=regional_transport_tool;
        const auto old_rotation=regional_transport_rotation;
        const auto old_selected=regional_transport_selected;
        const auto old_status=regional_transport_status;
        regional_transport_tool=0; regional_transport_rotation=0;
        std::vector<std::uint64_t> stops;
        for (const auto& f:regional_transport.state().facilities)
            if (f.kind==transport::RegionalTransportKind::BusStop) stops.push_back(f.id);
        for (const auto& block:roads_zones_blocks) {
            if (stops.size()>=2) break;
            const double bx=roads_zones_initial_left+block.first*512.0;
            const double bz=roads_zones_initial_bottom+block.second*512.0;
            for (int row=1;row<8 && stops.size()<2;++row) {
                std::string reason;
                const double sx=bx+256.0, sz=bz+row*64.0+8.0;
                if (!regional_transport_site(0,sx,sz,reason)) continue;
                const auto count=regional_transport.state().facilities.size();
                regional_transport_click(sx,sz);
                if (regional_transport.state().facilities.size()==count+1) {
                    const auto id=regional_transport.state().facilities.back().id;
                    stops.push_back(id);
                    roads_zones_gate.audit("bus_stop_built",utility_tick,"\"id\":"+std::to_string(id));
                    break; // Prefer stops in distinct expansion blocks.
                } else {
                    roads_zones_gate.audit("bus_stop_rejected",utility_tick,"\"reason\":"+tenk_gate::json_quote(regional_transport_status));
                    break;
                }
            }
        }
        if (stops.size()>=2) {
            auto history_before=capture_infrastructure_history(false,true);
            std::string reason;
            const auto id=regional_transport.add_line("診断バス",{stops[0],stops[1]},road_source,&reason);
            if (id) { push_regional_transport_history(std::move(history_before)); refresh_regional_transport(true); }
            roads_zones_gate.audit("bus_line_attempt",utility_tick,"\"id\":"+std::to_string(id)+
                ",\"reason\":"+tenk_gate::json_quote(reason));
        }
        regional_transport_tool=old_tool; regional_transport_rotation=old_rotation;
        regional_transport_selected=old_selected; regional_transport_status=old_status;
    }
    // Optional facilities use exactly the regular command and placement rules.
    // Scan road-facing sites within this or a western block, clearing zoning
    // only through the normal command. Failed attempts remain in the trace.
    const auto place_optional = [&](std::size_t kind, bool west) -> bool {
        const bool is_civic = kind >= 3 && kind <= 6;
        const auto service=static_cast<civic::CivicServiceType>(is_civic ? kind-3 : 0);
        const auto utility = kind==7 ? ui::UtilityFacilityKind::PocketPark : ui::UtilityFacilityKind::Landfill;
        const auto dims=is_civic ? civic_facility_dimensions(service) : utility_facility_dimensions(utility);
        const auto obstacles=placement_obstacles();
        const double half_road=transport::road_corridor_type(transport::RoadProfile::Local).total_width*0.5;
        int western=0; for (const auto& block:roads_zones_blocks) western=std::min(western,block.first);
        if (west && western>=0) {
            roads_zones_gate.audit("optional_facility_no_western_district",utility_tick,"\"kind\":"+std::to_string(kind));
            return false;
        }
        // Newer western blocks have fewer occupied parcels and are checked first.
        for (auto it=roads_zones_blocks.rbegin(); it!=roads_zones_blocks.rend(); ++it) {
            const auto& block=*it;
            if ((west && block.first!=western) || (!west && (block.first!=x || block.second!=z))) continue;
            const double bx=roads_zones_initial_left+block.first*512.0;
            const double bz=roads_zones_initial_bottom+block.second*512.0;
            for (int row=0;row<8;++row) for (int col=0;col<8;++col) {
                placement::PlacementRequest request{};
                request.x=bx+col*64.0+half_road+0.5+dims.first*0.5;
                request.z=bz+row*64.0+32.0;
                request.width=dims.first; request.depth=dims.second; request.rotation=0;
                request.construction_cost=scaled_construction_cost(is_civic ? civic_facility_cost : utility_facility_gameplay_spec(utility).construction_cost);
                request.capacity=is_civic ? civic_facility_capacity : utility_facility_gameplay_spec(utility).capacity;
                request.service_coverage=0.85; request.road_connection_radius=3.0;
                request.align_to_road=false; request.require_road_connection=true;
                const auto candidate=placement::solve(request,road_source,obstacles);
                if (!candidate.valid) continue;
                const auto& f=candidate.footprint;
                if (footprint_intersects_surface_road(road_source,{f.x,f.z,f.width,f.depth,f.rotation}) ||
                    footprint_intersects_surface_rail(rail_network,{f.x,f.z,f.width,f.depth,f.rotation}) ||
                    !terrain_supports_parcel_facility(terrain_heightfield,{f.x,f.z,f.width,f.depth,f.rotation})) continue;
                std::uint64_t id=0;
                if (is_civic) {
                    const auto* chunk=utility_world.find_nearest_world_chunk(f.x,f.z,zoning.config().chunk_world_size);
                    if (!chunk) continue;
                    id=player_commands.enqueue(ui::PlaceCivicCommand{service,chunk->coord(),f.x,f.z,0.0,civic_facility_capacity});
                } else id=player_commands.enqueue(ui::PlaceUtilityFacilityCommand{utility,f.x,f.z,0.0,request.capacity});
                const auto before=roads_zones_gate.facilities_built()[kind];
                roads_zones_gate.register_facility_command(id,kind,f.x,f.z);
                process_player_commands();
                return roads_zones_gate.facilities_built()[kind]>before;
            }
        }
        // Fall back to full road-network siting so civic services can place along
        // block edges or outer avenues when block interiors are already zoned.
        placement::PlacementRequest request{};
        request.width=dims.first; request.depth=dims.second;
        request.construction_cost=scaled_construction_cost(is_civic ? civic_facility_cost : utility_facility_gameplay_spec(utility).construction_cost);
        request.capacity=is_civic ? civic_facility_capacity : utility_facility_gameplay_spec(utility).capacity;
        request.service_coverage=0.85; request.road_connection_radius=3.0;
        int min_bx=0, max_bx=0, min_bz=0, max_bz=0;
        for (const auto& b : roads_zones_blocks) {
            min_bx=std::min(min_bx,b.first); max_bx=std::max(max_bx,b.first);
            min_bz=std::min(min_bz,b.second); max_bz=std::max(max_bz,b.second);
        }
        const double band=std::max(dims.first,dims.second)+8.0;
        const placement::FacilitySitingBounds bounds{
            roads_zones_initial_left+min_bx*512.0-band, roads_zones_initial_bottom+min_bz*512.0-band,
            roads_zones_initial_left+(max_bx+1)*512.0+band, roads_zones_initial_bottom+(max_bz+1)*512.0+band};
        const placement::FacilitySitingPoint target{
            roads_zones_initial_left+x*512.0+256.0, roads_zones_initial_bottom+z*512.0+256.0};
        const auto sited=placement::find_facility_site(request,road_source,obstacles,bounds,target,{},
            [&](const placement::PlacementObstacle& f) -> placement::FacilitySitingCheck {
                const building::ParcelFootprint fp{f.x,f.z,f.width,f.depth,f.rotation};
                if (footprint_intersects_surface_road(road_source,fp)) return {"RoadOccupied"};
                if (footprint_intersects_surface_rail(rail_network,fp)) return {"RailOccupied"};
                if (!terrain_supports_parcel_facility(terrain_heightfield,fp)) return {"TerrainUneven"};
                const auto extrema=terrain::sample_footprint_render_height_extrema(terrain_heightfield,
                    {f.x,f.z,f.width,f.depth,f.rotation});
                if (!extrema) return {"TerrainUneven"};
                return {"",extrema->relief()};
            });
        if (sited.site) {
            const auto& f=sited.site->footprint;
            std::uint64_t id=0;
            if (is_civic) {
                const auto* chunk=utility_world.find_nearest_world_chunk(f.x,f.z,zoning.config().chunk_world_size);
                if (chunk) id=player_commands.enqueue(ui::PlaceCivicCommand{service,chunk->coord(),f.x,f.z,f.rotation,civic_facility_capacity});
            } else {
                id=player_commands.enqueue(ui::PlaceUtilityFacilityCommand{utility,f.x,f.z,f.rotation,request.capacity});
            }
            if (id) {
                const auto before=roads_zones_gate.facilities_built()[kind];
                roads_zones_gate.register_facility_command(id,kind,f.x,f.z);
                process_player_commands();
                return roads_zones_gate.facilities_built()[kind]>before;
            }
        }
        roads_zones_gate.audit("optional_facility_no_site",utility_tick,"\"kind\":"+std::to_string(kind));
        return false;
    };
    const auto& counts=roads_zones_gate.facilities_built();
    if (sample.population>500 && sample.population > counts[8]*3000.0*0.8)
        place_optional(8,true);
    if (roads_zones_pending_civic_block==0 &&
        game_session.is_unlocked(game::UnlockId::CivicServices) &&
        weakest_utility >= 0.60 && visual_finance.available_construction_cash() >= 5500.0) {
        const bool rich_for_extra = visual_finance.available_construction_cash() >= 18000.0;
        std::size_t best_service = 0;
        double lowest_ratio = 0.50;
        for (std::size_t i = 0; i < 4; ++i) {
            if (counts[3 + i] > 0 && !rich_for_extra) continue;
            const auto& service = visual_civic.services()[i];
            if (service.total_demand <= 0.0) continue;
            const double ratio = std::clamp(service.total_delivered / service.total_demand, 0.0, 1.0);
            if (ratio < lowest_ratio) { lowest_ratio = ratio; best_service = i; }
        }
        if (lowest_ratio < 0.50) {
            roads_zones_gate.audit("civic_selection",utility_tick,"\"policy_seed\":"+std::to_string(roads_zones_policy_seed)+",\"choice\":"+std::to_string(best_service));
            place_optional(3 + best_service, false);
        }
    }
    if (roads_zones_pending_civic_block!=0) {
        std::array<double,4> ratios{};
        for (std::size_t i=0;i<ratios.size();++i) {
            const auto& service=visual_civic.services()[i];
            ratios[i]=service.total_demand>0.0 ? std::clamp(service.total_delivered/service.total_demand,0.0,1.0) : 1.0;
        }
        const auto choice=tenk_gate::civic_choice(roads_zones_policy_seed,roads_zones_pending_civic_block,ratios,counts[7],sample.population);
        roads_zones_gate.audit("civic_selection",utility_tick,"\"policy_seed\":"+std::to_string(roads_zones_policy_seed)+",\"choice\":"+std::to_string(choice));
        if (place_optional(choice==4 ? 7 : 3+choice,false)) roads_zones_pending_civic_block=0;
    }
};
// Expansions use only normal player commands. The occupied-block list also
// identifies every shared edge, including edges touching older spiral turns.
const auto roads_zones_expand_month = [&](const tenk_gate::Sample& sample) {
    if (!roads_zones_expand || roads_zones_gate.finished() || roads_zones_gate.expansion_stopped()) return;
    for (auto it=roads_zones_facility_effects.begin(); it!=roads_zones_facility_effects.end();) {
        if (sample.month<=it->month) { ++it; continue; }
        const double after=roads_zones_utility_ratio[it->utility];
        const double after_supply=roads_zones_utility_supply[it->utility];
        const bool improved=(after_supply>it->supply+1e-6) || (after>it->ratio+1e-9) || (after>=1.0-1e-9);
        auto& failures=roads_zones_facility_no_effect[it->type];
        failures=improved ? 0U : failures+1U;
        roads_zones_gate.audit("facility_effect",utility_tick,
            "\"facility\":"+tenk_gate::json_quote(roads_zones_facility_type_name(it->type))+",\"month_before\":"+std::to_string(it->month)+
            ",\"ratio_before\":"+tenk_gate::json_number(it->ratio)+",\"ratio_after\":"+tenk_gate::json_number(after)+
            ",\"supply_before\":"+tenk_gate::json_number(it->supply)+",\"supply_after\":"+tenk_gate::json_number(after_supply)+
            ",\"improved\":"+(improved ? "true" : "false"));
        if (failures>=2 && !roads_zones_facility_disabled[it->type]) {
            roads_zones_facility_disabled[it->type]=true;
            roads_zones_gate.audit("facility_disabled",utility_tick,"\"facility\":"+tenk_gate::json_quote(roads_zones_facility_type_name(it->type))+
                ",\"reason\":\"two consecutive builds without ratio improvement\"");
        }
        it=roads_zones_facility_effects.erase(it);
    }
    if (roads_zones_public_services && roads_zones_blocks.size()>1 &&
        (visual_finance.available_construction_cash() >= 15000.0 ||
         (visual_finance.available_construction_cash() >= 5500.0 &&
          (roads_zones_gate.facilities_built()[3] == 0 || roads_zones_gate.facilities_built()[4] == 0 ||
           roads_zones_gate.facilities_built()[5] == 0 || roads_zones_gate.facilities_built()[6] == 0)))) {
        const auto last=roads_zones_blocks.back();
        roads_zones_public_services_month(sample,
            roads_zones_pending_civic_block ? roads_zones_pending_civic_x : last.first,
            roads_zones_pending_civic_block ? roads_zones_pending_civic_z : last.second);
        if (roads_zones_gate.finished() || roads_zones_gate.expansion_stopped()) return;
    }
    int x=0, z=0, direction=0, length=1, traversed=0;
    const int dx[]={1,0,-1,0}, dz[]={0,1,0,-1};
    const auto steps=roads_zones_spiral_step;
    for (std::uint64_t i=0; i<steps; ++i) {
        x+=dx[direction]; z+=dz[direction];
        if (++traversed == length) {
            traversed=0; direction=(direction+1)%4;
            if (direction==0 || direction==2) ++length;
        }
    }
    // Reserve the side opposite the next spiral block first. Search only the
    // outside of the current block bounding rectangle, where no zones were applied.
    if (*std::min_element(roads_zones_utility_minimum.begin(), roads_zones_utility_minimum.end()) < 0.70) {
        int min_x=0, max_x=0, min_z=0, max_z=0;
        for (const auto& block : roads_zones_blocks) {
            min_x=std::min(min_x,block.first); max_x=std::max(max_x,block.first);
            min_z=std::min(min_z,block.second); max_z=std::max(max_z,block.second);
        }
        std::array<std::size_t, 3> order{0,1,2};
        std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
            return roads_zones_utility_minimum[a] < roads_zones_utility_minimum[b];
        });
        const std::array<ui::UtilityFacilityKind, 3> kinds{ui::UtilityFacilityKind::OilPowerPlant,
            ui::UtilityFacilityKind::WaterPlant, ui::UtilityFacilityKind::SewagePlant};
        bool facility_built = false;
        for (const auto kind_index : order) {
            if (roads_zones_utility_minimum[kind_index] >= 0.70) break;
            if (roads_zones_facility_attempt_month[kind_index] == sample.month) continue;
            const auto cash=visual_finance.cash_balance();
            auto kind=kinds[kind_index];
            if (kind_index==1) {
                // These are the active totals used by WaterNetwork::solve, including
                // the automatic external connection already present in sources().
                double source=0.0, treatment=0.0;
                for (const auto& item:water_network.sources()) if (item.active) source+=item.capacity;
                for (const auto& item:water_network.treatments()) if (item.active) treatment+=item.capacity;
                if (water_network.treatments().empty()) treatment=source;
                kind=tenk_gate::water_facility_choice(source,treatment)==tenk_gate::WaterFacilityChoice::Source ?
                    ui::UtilityFacilityKind::WellPump : ui::UtilityFacilityKind::WaterPlant;
                roads_zones_gate.audit("water_facility_selection",utility_tick,
                    "\"source_capacity\":"+tenk_gate::json_number(source)+
                    ",\"treatment_capacity\":"+tenk_gate::json_number(treatment)+
                    ",\"facility\":"+tenk_gate::json_quote(kind==ui::UtilityFacilityKind::WellPump ? "WellPump" : "WaterPlant"));
            }
            const std::size_t effect_type=kind_index==0 ? 0 : kind_index==2 ? 3 :
                kind==ui::UtilityFacilityKind::WellPump ? 1 : 2;
            if (roads_zones_facility_disabled[effect_type]) continue;
            const auto spec=utility_facility_gameplay_spec(kind);
            const double base_cost = scaled_construction_cost(spec.construction_cost) *
                (visual_finance.capital_subsidy_enabled() ? (1.0 - ui::facility_capital_subsidy_rate(kind)) : 1.0);
            const double minimum_cash = std::max(base_cost * 1.1, 1000.0);
            if (cash < minimum_cash && roads_zones_municipal_bonds && roads_zones_utility_minimum[kind_index] < 0.55) {
                const auto capacity = visual_finance.borrowing_capacity(20U);
                const auto amount = tenk_gate::facility_bond_amount(cash, minimum_cash, capacity,
                    visual_finance.config().maximum_borrowing_per_period,
                    visual_finance.current_cash_flow().borrowing);
                if (amount <= 0.0) {
                    roads_zones_gate.reject_bond(utility_tick, cash, visual_finance.outstanding_debt(),
                        "no borrowing capacity or period limit exhausted (credit may restrict borrowing)");
                    roads_zones_gate.skip_facility_cash(utility_tick, kind_index, cash, "bond unavailable");
                    continue;
                }
                const auto sequence = player_commands.enqueue(ui::IssueMunicipalBondCommand{amount, 20U});
                roads_zones_gate.register_bond_command(sequence);
                process_player_commands();
                if (!tenk_gate::facility_funded_after_bond(visual_finance.cash_balance(), minimum_cash,
                    roads_zones_gate.last_bond_issued())) {
                    roads_zones_gate.audit("bond_facility_deferred", utility_tick,
                        "\"cash\":" + tenk_gate::json_number(visual_finance.cash_balance()) +
                        ",\"bond_debt\":" + tenk_gate::json_number(visual_finance.outstanding_debt()) +
                        ",\"required\":" + tenk_gate::json_number(minimum_cash) +
                        ",\"reason\":" + tenk_gate::json_quote(roads_zones_gate.last_bond_issued() ?
                            "borrowing limit below required cash" : roads_zones_gate.bond_issue_last_reason()));
                    roads_zones_gate.skip_facility_cash(utility_tick, kind_index, visual_finance.cash_balance(),
                        "bond rejected or insufficient to fund facility");
                    continue;
                }
            } else if (cash < minimum_cash) {
                roads_zones_gate.skip_facility_cash(utility_tick,kind_index,cash,
                    visual_finance.capital_subsidy_enabled() ? "cash below facility reserve threshold" : "cash below 7500");
                continue;
            }
            const auto [width, depth]=utility_facility_dimensions(kind);
            const auto obstacles=placement_obstacles();
            placement::PlacementRequest request{};
            request.width=width; request.depth=depth;
            request.construction_cost=scaled_construction_cost(spec.construction_cost);
            request.upkeep_cost=spec.upkeep*game_session.difficulty_config().maintenance_cost_multiplier;
            request.capacity=2500.0; request.service_coverage=0.85; request.road_connection_radius=3.0;
            const double band=std::max(width,depth)+8.0;
            const placement::FacilitySitingBounds bounds{
                roads_zones_initial_left+min_x*512.0-band,
                roads_zones_initial_bottom+min_z*512.0-band,
                roads_zones_initial_left+(max_x+1)*512.0+band,
                roads_zones_initial_bottom+(max_z+1)*512.0+band};
            placement::FacilitySitingPoint demand{};
            std::size_t demand_count=0;
            for (const auto& building : parcel_buildings.buildings()) {
                const auto* parcel=parcel_buildings.find(building.parcel);
                if (!parcel) continue;
                demand.x+=parcel->footprint.center_x; demand.z+=parcel->footprint.center_z;
                ++demand_count;
            }
            if (demand_count) { demand.x/=demand_count; demand.z/=demand_count; }
            else { demand.x=(bounds.min_x+bounds.max_x)*0.5; demand.z=(bounds.min_z+bounds.max_z)*0.5; }
            std::vector<placement::FacilitySitingPoint> peers;
            for (const auto& facility : utility_facility_placements)
                if (facility.kind==kind) peers.push_back({facility.x,facility.z});
            // Keep the next spiral blocks free: a facility placed there would later make
            // the block's zone command fail with OccupiedByFacility and stop expansion.
            std::vector<std::array<double,4>> reserved_blocks;
            {
                int rx=0, rz=0, rdir=0, rlen=1, rtrav=0;
                const int rdx[]={1,0,-1,0}, rdz[]={0,1,0,-1};
                for (std::uint64_t i=0; i<roads_zones_spiral_step+4U; ++i) {
                    rx+=rdx[rdir]; rz+=rdz[rdir];
                    if (++rtrav==rlen) { rtrav=0; rdir=(rdir+1)%4; if (rdir==0 || rdir==2) ++rlen; }
                    if (i<roads_zones_spiral_step) continue;
                    if (std::find(roads_zones_blocks.begin(),roads_zones_blocks.end(),std::make_pair(rx,rz))!=roads_zones_blocks.end()) continue;
                    const double bl=roads_zones_initial_left+rx*512.0, bb=roads_zones_initial_bottom+rz*512.0;
                    reserved_blocks.push_back({bl,bb,bl+512.0,bb+512.0});
                }
            }
            roads_zones_facility_attempt_month[kind_index]=sample.month;
            const auto siting=placement::find_facility_site(request,road_source,obstacles,bounds,demand,peers,
                [&](const placement::PlacementObstacle& f) -> placement::FacilitySitingCheck {
                    const building::ParcelFootprint footprint{f.x,f.z,f.width,f.depth,f.rotation};
                    if (water::ground_facility(kind) || water::shore_facility(kind)) {
                        if (kind == ui::UtilityFacilityKind::WellPump) {
                            const auto cell_x = static_cast<std::int64_t>(std::floor(f.x / 128.0));
                            const auto cell_z = static_cast<std::int64_t>(std::floor(f.z / 128.0));
                            for (const auto& existing : utility_facility_placements) {
                                if (existing.kind == ui::UtilityFacilityKind::WellPump &&
                                    static_cast<std::int64_t>(std::floor(existing.x / 128.0)) == cell_x &&
                                    static_cast<std::int64_t>(std::floor(existing.z / 128.0)) == cell_z)
                                    return {"AquiferCellOccupied"};
                            }
                        }
                        const auto water_site=water::facility_site(kind,f.x,f.z,f.width,f.depth,f.rotation,
                            terrain_heightfield,hydrology.snapshot());
                        if (!water_site.valid) return {water_site.reason};
                    }
                    {
                        const double reach=std::hypot(f.width,f.depth)*0.5;
                        for (const auto& r : reserved_blocks)
                            if (f.x+reach>r[0] && f.x-reach<r[2] && f.z+reach>r[1] && f.z-reach<r[3]) return {"ReservedExpansionBlock"};
                    }
                    if (footprint_intersects_surface_road(road_source,footprint)) return {"RoadOccupied"};
                    if (footprint_intersects_surface_rail(rail_network,footprint)) return {"RailOccupied"};
                    if (!terrain_supports_parcel_facility(terrain_heightfield,footprint)) return {"TerrainUneven"};
                    const auto extrema=terrain::sample_footprint_render_height_extrema(terrain_heightfield,
                        {f.x,f.z,f.width,f.depth,f.rotation});
                    if (!extrema) return {"TerrainUneven"};
                    return {"",extrema->relief()};
                });
            if (!siting.site) {
                std::string histogram="{";
                for (const auto& [reason,count] : siting.rejected) {
                    if (histogram.size()>1) histogram+=",";
                    histogram+=tenk_gate::json_quote(reason)+":"+std::to_string(count);
                }
                histogram+="}";
                roads_zones_gate.audit("facility_siting_failed",utility_tick,
                    "\"kind\":"+std::to_string(kind_index)+",\"histogram\":"+histogram);
                if (kind==ui::UtilityFacilityKind::WellPump &&
                    terrain_heightfield.config().fixture==terrain::TerrainFixture::Flat &&
                    siting.rejected.contains("WaterSiteNoGroundwater")) {
                    roads_zones_facility_disabled[effect_type]=true;
                    roads_zones_gate.audit("facility_disabled",utility_tick,
                        "\"facility\":"+tenk_gate::json_quote(roads_zones_facility_type_name(effect_type))+
                        ",\"reason\":\"no suitable groundwater site in current search\"");
                }
                continue;
            }
            const auto& chosen=siting.site->footprint;
            const auto sequence=player_commands.enqueue(ui::PlaceUtilityFacilityCommand{kind,chosen.x,chosen.z,chosen.rotation,2500.0});
            roads_zones_gate.register_facility_command(sequence,kind_index,chosen.x,chosen.z);
            const auto built_before=roads_zones_gate.facilities_built()[kind_index];
            process_player_commands();
            facility_built = roads_zones_gate.facilities_built()[kind_index]>built_before || facility_built;
            if (roads_zones_gate.facilities_built()[kind_index]>built_before)
                roads_zones_facility_effects.push_back({sample.month,kind_index,effect_type,
                    roads_zones_utility_ratio[kind_index],roads_zones_utility_supply[kind_index]});
            if (roads_zones_gate.expansion_stopped() || roads_zones_gate.finished()) return;
        }
        if (facility_built && visual_finance.available_construction_cash() < 9216.0) return;
    }
    if (sample.completed_housing_people_capacity <= 0.0 ||
        sample.population < 0.65 * sample.completed_housing_people_capacity ||
        sample.month - roads_zones_last_expansion_month < 2) {
        if (roads_zones_public_services && roads_zones_blocks.size() > 1) {
            const auto last = roads_zones_blocks.back();
            roads_zones_public_services_month(sample,
                roads_zones_pending_civic_block ? roads_zones_pending_civic_x : last.first,
                roads_zones_pending_civic_block ? roads_zones_pending_civic_z : last.second);
        }
        return;
    }
    const bool western_district=std::any_of(roads_zones_blocks.begin(),roads_zones_blocks.end(),
        [](const auto& block) { return block.first<0; });
    const bool waste_shortage=western_district && sample.population>500 &&
        sample.population>roads_zones_gate.facilities_built()[8]*3000.0*0.8;
    const auto& fac_counts = roads_zones_gate.facilities_built();
    const bool needs_first_civic = fac_counts[3] == 0 || fac_counts[4] == 0 || fac_counts[5] == 0 || fac_counts[6] == 0;
    if (roads_zones_public_services && waste_shortage &&
        visual_finance.available_construction_cash()<4500.0) {
        roads_zones_gate.audit("expansion_waiting_for_service_reserve",utility_tick,
            "\"construction_cash\":"+tenk_gate::json_number(visual_finance.available_construction_cash()));
        return;
    }
    (void)needs_first_civic;
    const auto occupied = [&](int bx, int bz) {
        return std::find(roads_zones_blocks.begin(), roads_zones_blocks.end(), std::make_pair(bx,bz)) != roads_zones_blocks.end();
    };
    if (!occupied(x-1,z) && !occupied(x+1,z) && !occupied(x,z-1) && !occupied(x,z+1)) {
        roads_zones_gate.audit("expansion_skipped_disconnected",utility_tick,
            "\"kx\":"+std::to_string(x)+",\"kz\":"+std::to_string(z));
        ++roads_zones_spiral_step;
        return;
    }
    const double left=roads_zones_initial_left+x*512.0, bottom=roads_zones_initial_bottom+z*512.0;
    roads_zones_gate.audit("expansion_attempt", utility_tick,
        "\"kx\":"+std::to_string(x)+",\"kz\":"+std::to_string(z)+",\"month\":"+std::to_string(sample.month)+
        ",\"regional_layout\":"+(roads_zones_regional_layout ? "true" : "false"));
    roads_zones_last_expansion_month=sample.month;
    ui::BuildRoadGridCommand grid;
    const bool collector_spine=roads_zones_regional_layout &&
        game_session.is_unlocked(game::UnlockId::Collector) &&
        visual_transport.congestion_metrics().max_volume_capacity>=0.8;
    roads_zones_gate.audit("transport_plan",utility_tick,
        "\"max_vc\":"+tenk_gate::json_number(visual_transport.congestion_metrics().max_volume_capacity)+
        ",\"collector_spine\":"+(collector_spine ? "true" : "false"));
    for (unsigned i=0; i<=8; ++i) {
        if (!((i==0 && occupied(x,z-1)) || (i==8 && occupied(x,z+1)))) {
            transport::RoadPlacementRequest road;
            road.points={{left,bottom+i*64.0},{left+512.0,bottom+i*64.0}};
            if (collector_spine && i==4) { road.profile=transport::RoadProfile::Collector; road.capacity=224.0; road.free_flow_cost=1.15; }
            grid.requests.push_back(road);
        }
        if (!((i==0 && occupied(x-1,z)) || (i==8 && occupied(x+1,z)))) {
            transport::RoadPlacementRequest road;
            road.points={{left+i*64.0,bottom},{left+i*64.0,bottom+512.0}};
            if (collector_spine && i==4) { road.profile=transport::RoadProfile::Collector; road.capacity=224.0; road.free_flow_cost=1.15; }
            grid.requests.push_back(road);
        }
    }
    auto sequence=player_commands.enqueue(grid);
    roads_zones_gate.register_expansion_command(sequence); process_player_commands();
    bool road_deferred = roads_zones_gate.take_expansion_road_deferred();
    if (road_deferred && roads_zones_municipal_bonds) {
        const double available_cash = visual_finance.available_construction_cash();
        const double required_cash = static_cast<double>(grid.requests.size()) * 512.0;
        const auto capacity = visual_finance.borrowing_capacity(20U);
        const auto amount = tenk_gate::facility_bond_amount(available_cash, required_cash, capacity,
            visual_finance.config().maximum_borrowing_per_period,
            visual_finance.current_cash_flow().borrowing);
        if (amount > 0.0 && available_cash + amount >= required_cash) {
            const auto bond_seq = player_commands.enqueue(ui::IssueMunicipalBondCommand{amount, 20U});
            roads_zones_gate.register_bond_command(bond_seq);
            process_player_commands();
            if (roads_zones_gate.last_bond_issued()) {
                sequence = player_commands.enqueue(grid);
                roads_zones_gate.register_expansion_command(sequence);
                process_player_commands();
                road_deferred = roads_zones_gate.take_expansion_road_deferred();
            }
        }
    }
    if (road_deferred) {
        // Not enough cash for the road grid: retry next month instead of ending the expansion.
        roads_zones_last_expansion_month = sample.month > 2 ? sample.month - 2 : 0;
        roads_zones_gate.audit("expansion_deferred_insufficient_funds", utility_tick, "\"kx\":"+std::to_string(x)+",\"kz\":"+std::to_string(z)+",\"cash\":"+std::to_string(sample.cash));
        return;
    }
    if (roads_zones_gate.take_expansion_site_blocked()) {
        roads_zones_gate.audit("expansion_skipped_occupied",utility_tick,
            "\"kx\":"+std::to_string(x)+",\"kz\":"+std::to_string(z));
        ++roads_zones_spiral_step;
        roads_zones_last_expansion_month=sample.month>2 ? sample.month-2 : 0;
        return;
    }
    if (roads_zones_gate.expansion_stopped() || roads_zones_gate.finished()) return;
    const auto cells=land_use::build_complete_roadside_zoning_grid(road_source,
        {.frontage_depth=12.0,.maximum_cells=std::numeric_limits<std::size_t>::max()});
    ui::ApplyZoneCommand homes, shops, industry, office;
    homes.density=2; shops.density=2; shops.type=land_use::ZoningDesignationType::Commercial;
    industry.density=2; industry.type=land_use::ZoningDesignationType::Industrial;
    office.density=2; office.type=land_use::ZoningDesignationType::Office;
    const auto region_market=visual_economy.totals();
    const bool jobs_shortage=region_market.labor_force>0.0 && region_market.unemployed/region_market.labor_force>0.15;
    roads_zones_gate.audit("region_demand",utility_tick,"\"labor_force\":"+tenk_gate::json_number(region_market.labor_force)+
        ",\"unemployed\":"+tenk_gate::json_number(region_market.unemployed)+",\"jobs_shortage\":"+(jobs_shortage?"true":"false"));
    std::size_t skipped_facility_cells=0;
    for (const auto& cell:cells) {
        const auto center=land_use::zoning_rect_center(cell);
        const int cx=static_cast<int>(std::floor((center.x-left)/64.0));
        const int cz=static_cast<int>(std::floor((center.z-bottom)/64.0));
        if (cx<0 || cx>=8 || cz<0 || cz>=8) continue;
        {
            // Zone commands are rejected as a whole when one cell touches a facility,
            // so leave out cells that overlap placed utility facilities.
            const auto corners=land_use::zoning_rect_corners(cell);
            double cmin_x=corners[0].x, cmax_x=corners[0].x, cmin_z=corners[0].z, cmax_z=corners[0].z;
            for (const auto& corner : corners) {
                cmin_x=std::min(cmin_x,corner.x); cmax_x=std::max(cmax_x,corner.x);
                cmin_z=std::min(cmin_z,corner.z); cmax_z=std::max(cmax_z,corner.z);
            }
            bool under_facility=false;
            for (const auto& facility : utility_facility_placements) {
                const double c=std::abs(std::cos(facility.rotation)), sn=std::abs(std::sin(facility.rotation));
                const double hx=(facility.width*c+facility.depth*sn)*0.5+1.0, hz=(facility.width*sn+facility.depth*c)*0.5+1.0;
                if (cmax_x>facility.x-hx && cmin_x<facility.x+hx && cmax_z>facility.z-hz && cmin_z<facility.z+hz) { under_facility=true; break; }
            }
            if (under_facility) { ++skipped_facility_cells; continue; }
        }
        const int index = cx + 8*cz;
        if (index%4==3) shops.areas.push_back(cell);
        else if (roads_zones_regional_layout && x < 0 && (jobs_shortage ? index%2==0 : index%8==6)) industry.areas.push_back(cell);
        else if (roads_zones_regional_layout && x >= 0 && (jobs_shortage ? index%4==2 : index%8==2)) office.areas.push_back(cell);
        else if ((roads_zones_zone_mix == "industrial" || roads_zones_zone_mix == "both") && index%8==6)
            industry.areas.push_back(cell);
        else if ((roads_zones_zone_mix == "office" || roads_zones_zone_mix == "both") && index%8==2)
            office.areas.push_back(cell);
        else homes.areas.push_back(cell);
    }
    if (skipped_facility_cells) roads_zones_gate.audit("zone_cells_skipped_for_facilities",utility_tick,"\"count\":"+std::to_string(skipped_facility_cells));
    if (homes.areas.empty() || shops.areas.empty()) {
        roads_zones_gate.stop_expansion(utility_tick,"grid produced no legal residential/commercial cells"); return;
    }
    const auto zone = [&](const ui::ApplyZoneCommand& full, bool mixed = false) {
        constexpr std::size_t limit=16'384U;
        for (std::size_t begin=0; begin<full.areas.size() && !roads_zones_gate.expansion_stopped() && !roads_zones_gate.finished(); begin+=limit) {
            ui::ApplyZoneCommand batch;
            batch.type=full.type; batch.density=full.density;
            const auto end=std::min(begin+limit,full.areas.size());
            batch.areas.assign(full.areas.begin()+static_cast<std::ptrdiff_t>(begin),full.areas.begin()+static_cast<std::ptrdiff_t>(end));
            batch.area=batch.areas.front();
            const auto id=player_commands.enqueue(batch);
            if (mixed) roads_zones_gate.register_zone_mix_command(id);
            else roads_zones_gate.register_expansion_command(id);
            process_player_commands();
            if (mixed && roads_zones_gate.take_zone_mix_locked()) {
                roads_zones_gate.audit("zone_mix_fallback", utility_tick,
                    "\"type\":" + tenk_gate::json_quote(full.type == land_use::ZoningDesignationType::Industrial ? "industrial" : "office") +
                    ",\"count\":" + std::to_string(batch.areas.size()));
                batch.type=land_use::ZoningDesignationType::Residential; batch.density=2;
                const auto fallback_id=player_commands.enqueue(batch);
                roads_zones_gate.register_expansion_command(fallback_id); process_player_commands();
            } else if (mixed && !roads_zones_gate.expansion_stopped() && !roads_zones_gate.finished()) {
                (full.type == land_use::ZoningDesignationType::Industrial ? roads_zones_industrial_cells : roads_zones_office_cells) += batch.areas.size();
            }
        }
    };
    zone(homes); zone(shops); zone(industry, true); zone(office, true);
    if (roads_zones_gate.expansion_stopped() || roads_zones_gate.finished()) return;
    roads_zones_blocks.emplace_back(x,z);
    ++roads_zones_spiral_step;
    roads_zones_gate.completed_expansion(utility_tick,x,z);
    if (roads_zones_public_services &&
        tenk_gate::civic_opportunity(roads_zones_policy_seed,roads_zones_gate.expansion_blocks())) {
        if (roads_zones_pending_civic_block==0) {
            roads_zones_pending_civic_block=roads_zones_gate.expansion_blocks();
            roads_zones_pending_civic_x=x; roads_zones_pending_civic_z=z;
        } else roads_zones_gate.audit("civic_opportunity_queued_full",utility_tick,"");
    }
    roads_zones_public_services_month(sample,
        roads_zones_pending_civic_block ? roads_zones_pending_civic_x : x,
        roads_zones_pending_civic_block ? roads_zones_pending_civic_z : z);
};
