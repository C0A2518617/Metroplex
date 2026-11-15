void write_regional_transport(Writer& w,const transport::RegionalTransportState& s) {
    w.u64(s.next_id);w.f64(s.elapsed_seconds);w.f64(s.passenger_journeys);w.f64(s.external_arrivals);w.f64(s.fares);
    const auto point=[&](const auto& p){w.f64(p.x);w.f64(p.y);w.f64(p.z);};
    write_count(w,s.connections);
    for(const auto& p:s.connections){w.u64(p.id);w.u8(static_cast<std::uint8_t>(p.kind));point(p.position);w.string(p.name);w.boolean(p.enabled);}
    write_count(w,s.facilities);
    for(const auto& f:s.facilities){
        w.u64(f.id);w.u8(static_cast<std::uint8_t>(f.kind));point(f.position);w.f64(f.rotation);w.string(f.name);w.boolean(f.enabled);
        if(f.kind==transport::RegionalTransportKind::BusStop){
            w.u64(f.bus_curb.segment);w.f64(f.bus_curb.center_x);w.f64(f.bus_curb.center_z);
            w.u8(static_cast<std::uint8_t>(f.bus_curb.style));
        }
    }
    write_count(w,s.lines);
    for(const auto& l:s.lines){w.u64(l.id);w.string(l.name);write_count(w,l.stops);for(auto id:l.stops)w.u64(id);w.u32(l.buses);w.boolean(l.enabled);w.f64(l.passengers);}
}
bool read_regional_transport(Reader& r,transport::RegionalTransportState& s,std::uint32_t version) {
    if(!r.u64(s.next_id)||!r.f64(s.elapsed_seconds)||!r.f64(s.passenger_journeys)||!r.f64(s.external_arrivals)||!r.f64(s.fares))return false;
    const auto point=[&](auto& p){return r.f64(p.x)&&r.f64(p.y)&&r.f64(p.z);};
    if(!read_vector(r,s.connections,64,[&](Reader&,auto& p){std::uint8_t kind; if(!r.u64(p.id)||!r.u8(kind)||kind>3||!point(p.position)||!r.string(p.name)||!r.boolean(p.enabled))return false;p.kind=static_cast<transport::OutsideConnectionKind>(kind);return true;}))return false;
    if(!read_vector(r,s.facilities,4096,[&](Reader&,auto& f){
        std::uint8_t kind;
        if(!r.u64(f.id)||!r.u8(kind)||!point(f.position)||!r.f64(f.rotation)||!r.string(f.name)||!r.boolean(f.enabled))return false;
        f.kind=static_cast<transport::RegionalTransportKind>(kind);
        if((version==1U && kind>2)||!transport::valid_regional_transport_kind(f.kind))return false;
        if(version>=2U && f.kind==transport::RegionalTransportKind::BusStop){
            std::uint8_t style;
            if(!r.u64(f.bus_curb.segment)||!r.f64(f.bus_curb.center_x)||!r.f64(f.bus_curb.center_z)||!r.u8(style))return false;
            f.bus_curb.style=static_cast<transport::BusStopStyle>(style);
        }
        return true;
    }))return false;
    if(!read_vector(r,s.lines,512,[&](Reader&,auto& l){return r.u64(l.id)&&r.string(l.name)&&read_vector(r,l.stops,128,[](Reader& reader,auto& id){return reader.u64(id);})&&r.u32(l.buses)&&r.boolean(l.enabled)&&r.f64(l.passengers);} ))return false;
    return transport::valid_regional_transport_state(s);
}
