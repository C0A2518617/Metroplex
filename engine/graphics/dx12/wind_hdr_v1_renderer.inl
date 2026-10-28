// Included inside the existing dx12 renderer namespace; owns only explicit
// version1 wind resources. Legacy meshes never call these draw/upload paths.
void Dx12Renderer::set_wind_hdr_v1_enabled(bool enabled) {
    if(initialized_)throw std::logic_error("wind HDRv1 must be selected before initialize");
    wind_hdr_v1_enabled_=enabled;
    wind_hdr_v1_metrics_.enabled=enabled;
}
void Dx12Renderer::set_wind_hdr_v1_diagnostics(bool enabled) {
    if(initialized_)throw std::logic_error("wind diagnostics must be selected before initialize");
    wind_hdr_v1_diagnostics_=enabled;
}

void Dx12Renderer::set_wind_hdr_v1_mesh(WindHdrV1Mesh mesh) {
    if(!wind_hdr_v1_enabled_)throw std::logic_error("wind HDRv1 mesh without explicit initialization");
    std::string error;
    if(!validate_wind_hdr_v1(mesh,&error))throw std::runtime_error(error);
    if(mesh.legacy_geometry.indices.size()>std::numeric_limits<UINT>::max())
        throw std::runtime_error("wind HDRv1 index count exceeds draw range");
    if(mesh.legacy_geometry.vertices.size()>std::numeric_limits<UINT>::max()/sizeof(RoadRenderVertex) ||
       mesh.legacy_geometry.indices.size()>std::numeric_limits<UINT>::max()/sizeof(std::uint32_t))
        throw std::runtime_error("wind HDRv1 vertex/index buffer view byte size overflow");
    pending_wind_hdr_v1_=std::move(mesh);
    ++wind_hdr_v1_revision_;
    auto& m=wind_hdr_v1_metrics_;
    m.enabled=true;m.revision=wind_hdr_v1_revision_;
    m.vertices=pending_wind_hdr_v1_.legacy_geometry.vertices.size();
    m.indices=pending_wind_hdr_v1_.legacy_geometry.indices.size();
    m.hdr_vertices=pending_wind_hdr_v1_.hdr_vertices;
    m.selected_vertices=0;m.selected_source_min=1000.F;m.selected_source_max=0;
    m.emission_stream_hash=14695981039346656037ULL;
    for(float value:pending_wind_hdr_v1_.emission_hdr_v1) {
        const auto bits=std::bit_cast<std::uint32_t>(value);
        for(unsigned byte=0;byte<4U;++byte) {
            m.emission_stream_hash^=(bits>>(byte*8U))&255U;
            m.emission_stream_hash*=1099511628211ULL;
        }
        if(value<0)continue;
        ++m.selected_vertices;
        m.selected_source_min=std::min(m.selected_source_min,value);
        m.selected_source_max=std::max(m.selected_source_max,value);
    }
    if(!m.selected_vertices)m.selected_source_min=0;
    core::log_format(core::LogLevel::Info,
        "WindHDRv1 publication revision={} vertices={} indices={} selected={} hdr={} source_min={} source_max={}",
        m.revision,m.vertices,m.indices,m.selected_vertices,m.hdr_vertices,m.selected_source_min,m.selected_source_max);
}

void Dx12Renderer::upload_wind_hdr_v1() {
    if(!wind_hdr_v1_enabled_ || wind_hdr_v1_buffer_revisions_[frame_index_]==wind_hdr_v1_revision_)return;
    auto& vertices=wind_hdr_v1_vertices_[frame_index_];
    auto& indices=wind_hdr_v1_indices_[frame_index_];
    auto& traffic=wind_hdr_v1_traffic_[frame_index_];
    auto& emission=wind_hdr_v1_emission_[frame_index_];
    const auto& old=pending_wind_hdr_v1_.legacy_geometry;
    if(old.indices.empty()) {
        retire_default_buffer(vertices);retire_default_buffer(indices);
        retire_default_buffer(traffic);retire_default_buffer(emission);
    } else {
        const auto tags=authored_surface_tags(old);
        const auto vertex_bytes=std::as_bytes(std::span(old.vertices));
        const auto index_bytes=std::as_bytes(std::span(old.indices));
        const auto traffic_bytes=std::as_bytes(std::span(tags));
        const auto emission_bytes=std::as_bytes(std::span(pending_wind_hdr_v1_.emission_hdr_v1));
        const auto upload=[&](auto& buffer,std::span<const std::byte> bytes) {
            if(!buffer || buffer->size_bytes()<bytes.size())
                replace_default_buffer(buffer,align_up(std::max<std::size_t>(4096U,bytes.size()),4096U));
            queue_default_upload(*buffer,bytes);
        };
        upload(vertices,vertex_bytes);upload(indices,index_bytes);
        upload(traffic,traffic_bytes);upload(emission,emission_bytes);
    }
    wind_hdr_v1_buffer_revisions_[frame_index_]=wind_hdr_v1_revision_;
}

void Dx12Renderer::draw_wind_hdr_v1(bool shadow) {
    if(!wind_hdr_v1_enabled_ || pending_wind_hdr_v1_.legacy_geometry.indices.empty())return;
    if(wind_hdr_v1_buffer_revisions_[frame_index_]!=wind_hdr_v1_revision_ ||
       !wind_hdr_v1_vertices_[frame_index_] || !wind_hdr_v1_indices_[frame_index_] ||
       !wind_hdr_v1_traffic_[frame_index_] || !wind_hdr_v1_emission_[frame_index_])
        throw std::runtime_error("wind HDRv1 missing matched per-frame vertex streams");
    const D3D12_VERTEX_BUFFER_VIEW views[]{
        wind_hdr_v1_vertices_[frame_index_]->vertex_buffer_view(sizeof(RoadRenderVertex)),
        wind_hdr_v1_traffic_[frame_index_]->vertex_buffer_view(sizeof(std::uint8_t)),
        wind_hdr_v1_emission_[frame_index_]->vertex_buffer_view(sizeof(float))};
    const auto index=wind_hdr_v1_indices_[frame_index_]->index_buffer_view();
    command_list_->IASetVertexBuffers(0U,shadow?2U:3U,views);
    command_list_->IASetIndexBuffer(&index);
    // Shadow coverage uses the unchanged original basicVS/foliageDepthPS pair
    // and same positions/material flags/texture binding. HDR is radiance only.
    command_list_->SetPipelineState(shadow ? road_shadow_pipeline_state_.Get() : wind_hdr_v1_pipeline_state_.Get());
    const auto count=static_cast<UINT>(pending_wind_hdr_v1_.legacy_geometry.indices.size());
    counted_draw_indexed(shadow ? DrawPass::ShadowStatic : DrawPass::BuildingWind, count,1U,0U,0,0U);
    if(shadow)++wind_hdr_v1_metrics_.shadow_draws;
    else {
        ++frame_metrics_.draw_calls;frame_metrics_.triangles+=count/3U;
        wind_hdr_v1_metrics_.color_issued=true;
        command_list_->SetPipelineState(authored_opaque_pipeline_state_.Get());
    }
}
