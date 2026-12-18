cmake_minimum_required(VERSION 3.18)

include(NV2A_VSH REQUIRED)
include(NV20_CG REQUIRED)
include(XBEUtils REQUIRED)

find_package(NXDK REQUIRED)
find_package(NXDK_SDL2 REQUIRED)
find_package(NXDK_SDL2_Image REQUIRED)
find_package(Threads REQUIRED)

configure_file(configure.h.in configure.h)

include(FetchContent)
FetchContent_Declare(
        nxdkftplib
        GIT_REPOSITORY https://github.com/abaire/nxdk_ftp_client_lib.git
        GIT_TAG a6c469260b5b1dc17bad7ea68f4ed9f7d3940853
)
FetchContent_MakeAvailable(nxdkftplib)

macro(set_opt_compile_and_link_options TARGET_NAME)
    target_compile_options(
            "${TARGET_NAME}"
            PRIVATE
            -O3
            -fno-strict-aliasing
            -Wall
            $<$<COMPILE_LANGUAGE:CXX>:-Wno-builtin-macro-redefined>   # Suppress warning from NXDK undef of __STDC_NO_THREADS__
            -D_USE_MATH_DEFINES
    )
    target_link_options(
            "${TARGET_NAME}"
            PRIVATE
            "/debug:none"
    )
endmacro()

macro(set_compile_and_link_options TARGET_NAME)
    if (CMAKE_BUILD_TYPE MATCHES Debug)
        target_compile_options(
                "${TARGET_NAME}"
                PRIVATE
                -g
                -gdwarf-4
                -O0
                -Wall
                -fstandalone-debug
                $<$<COMPILE_LANGUAGE:CXX>:-Wno-builtin-macro-redefined>   # Suppress warning from NXDK undef of __STDC_NO_THREADS__
                -D_USE_MATH_DEFINES
        )
        target_link_options(
                "${TARGET_NAME}"
                PRIVATE
                "/debug:full"
        )
    else ()
        set_opt_compile_and_link_options("${TARGET_NAME}")
    endif ()
endmacro()

# Vertex shaders.
generate_nv2a_vshinc_files(
        OUTPUT_VARIABLE _VERTEX_SHADER_FILES
        INCLUDE_DIRECTORIES_VARIABLE _VERTEX_SHADER_INCLUDE_DIRS
        GENERATION_TARGET_VARIABLE _VERTEX_SHADER_GEN_TARGET
        SOURCES
        shaders/attribute_carryover_tests.vsh
        shaders/fixed_function_approximation_shader.vsh
        shaders/fog_infinite_fogc_test.vsh
        shaders/fog_vec4_unset.vsh
        shaders/fog_vec4_w.vsh
        shaders/fog_vec4_w_x.vsh
        shaders/fog_vec4_w_y.vsh
        shaders/fog_vec4_w_z_y_x.vsh
        shaders/fog_vec4_x.vsh
        shaders/fog_vec4_x_y_z_w.vsh
        shaders/fog_vec4_xw.vsh
        shaders/fog_vec4_xy.vsh
        shaders/fog_vec4_xyz.vsh
        shaders/fog_vec4_xyzw.vsh
        shaders/fog_vec4_xz.vsh
        shaders/fog_vec4_xzw.vsh
        shaders/fog_vec4_y.vsh
        shaders/fog_vec4_yw.vsh
        shaders/fog_vec4_yz.vsh
        shaders/fog_vec4_yzw.vsh
        shaders/fog_vec4_z.vsh
        shaders/fog_vec4_zw.vsh
        shaders/passthrough.vsh
        shaders/passthrough_diffuse_from_point_size_mul_const.vsh
        shaders/passthrough_just_position_and_color.vsh
        shaders/passthrough_mul_color_by_constant.vsh
        shaders/projection_vertex_shader_no_lighting.vsh
        shaders/projection_vertex_shader_no_lighting_explicit_fog.vsh
        shaders/projection_vertex_shader_no_lighting_rcp_fog.vsh
        shaders/rcc_clamp_test.vsh
        shaders/surface_displacement.vsh
        shaders/texcoord_carryover_prime_t0_t3_attr.vsh
        shaders/texcoord_carryover_prime_t0_t3_const.vsh
        shaders/vertex_shader_mac_independence_tests.vsh
        shaders/vertex_shader_exceptional/arl.vsh
        shaders/vertex_shader_exceptional/color.vsh
        shaders/vertex_shader_exceptional/fog_attr_p.vsh
        shaders/vertex_shader_exceptional/fog_attr_scalars.vsh
        shaders/vertex_shader_exceptional/fog_const_p.vsh
        shaders/vertex_shader_exceptional/fog_const_scalars.vsh
        shaders/vertex_shader_exceptional/ilu_expp.vsh
        shaders/vertex_shader_exceptional/ilu_lit.vsh
        shaders/vertex_shader_exceptional/ilu_logp.vsh
        shaders/vertex_shader_exceptional/ilu_rcc.vsh
        shaders/vertex_shader_exceptional/ilu_rcp.vsh
        shaders/vertex_shader_exceptional/ilu_rsq.vsh
        shaders/vertex_shader_exceptional/mac_add.vsh
        shaders/vertex_shader_exceptional/mac_dot.vsh
        shaders/vertex_shader_exceptional/mac_dst.vsh
        shaders/vertex_shader_exceptional/mac_mad.vsh
        shaders/vertex_shader_exceptional/mac_max.vsh
        shaders/vertex_shader_exceptional/mac_min.vsh
        shaders/vertex_shader_exceptional/mac_mul.vsh
        shaders/vertex_shader_exceptional/mac_sge.vsh
        shaders/vertex_shader_exceptional/mac_slt.vsh
        shaders/vertex_shader_exceptional/mov_c.vsh
        shaders/vertex_shader_exceptional/mov_c_wzyx.vsh
        shaders/vertex_shader_exceptional/mov_neg_c.vsh
        shaders/vertex_shader_exceptional/mov_neg_c_yxwz.vsh
        shaders/vertex_shader_exceptional/mov_neg_r0.vsh
        shaders/vertex_shader_exceptional/mov_neg_v1.vsh
        shaders/vertex_shader_exceptional/mov_r0.vsh
        shaders/vertex_shader_exceptional/mov_v1.vsh
        shaders/vertex_shader_exceptional/paths_attr_add.vsh
        shaders/vertex_shader_exceptional/paths_attr_dot.vsh
        shaders/vertex_shader_exceptional/paths_attr_mad_ab.vsh
        shaders/vertex_shader_exceptional/paths_attr_mad_ba.vsh
        shaders/vertex_shader_exceptional/paths_attr_max.vsh
        shaders/vertex_shader_exceptional/paths_attr_min.vsh
        shaders/vertex_shader_exceptional/paths_attr_mul_ab.vsh
        shaders/vertex_shader_exceptional/paths_attr_mul_ba.vsh
        shaders/vertex_shader_exceptional/paths_const_add.vsh
        shaders/vertex_shader_exceptional/paths_const_dot.vsh
        shaders/vertex_shader_exceptional/paths_const_mad_ab.vsh
        shaders/vertex_shader_exceptional/paths_const_mad_ba.vsh
        shaders/vertex_shader_exceptional/paths_const_max.vsh
        shaders/vertex_shader_exceptional/paths_const_min.vsh
        shaders/vertex_shader_exceptional/paths_const_mul_ab.vsh
        shaders/vertex_shader_exceptional/paths_const_mul_ba.vsh
        shaders/vertex_shader_exceptional/ref.vsh
        shaders/vertex_shader_ilu_precision/expp.vsh
        shaders/vertex_shader_ilu_precision/lit.vsh
        shaders/vertex_shader_ilu_precision/logp.vsh
        shaders/vertex_shader_ilu_precision/rcp.vsh
        shaders/vertex_shader_ilu_precision/rsq.vsh
        shaders/vertex_shader_rounding_add.vsh
        shaders/vertex_shader_rounding_dp4.vsh
        shaders/vertex_shader_rounding_dp4_sum_ab.vsh
        shaders/vertex_shader_rounding_dp4_sum_ac.vsh
        shaders/vertex_shader_rounding_dp4_sum3.vsh
        shaders/vertex_shader_rounding_mad.vsh
        shaders/vertex_shader_rounding_mad_exact_product.vsh
        shaders/vertex_shader_rounding_mul.vsh
        shaders/weight_to_color.vsh
)

generate_vertexshader_inl_files(
        generated_vp20_vertex_shaders
        SOURCES
        shaders/attribute_explicit_setter_tests.vs.cg
)

# Sources that should be optimized regardless of standard debug settings.
add_library(
        optimized_sources
        STATIC
        debug_output.cpp
        debug_output.h
        file_util.cpp
        file_util.h
        ftp_logger.cpp
        ftp_logger.h
        image_resource.cpp
        image_resource.h
        main.cpp
        menu_item.cpp
        menu_item.h
        models/flat_mesh_grid_model.cpp
        models/flat_mesh_grid_model.h
        models/light_control_test_mesh_cone_model.cpp
        models/light_control_test_mesh_cone_model.h
        models/light_control_test_mesh_cylinder_model.cpp
        models/light_control_test_mesh_cylinder_model.h
        models/light_control_test_mesh_sphere_model.cpp
        models/light_control_test_mesh_sphere_model.h
        models/light_control_test_mesh_suzanne_model.cpp
        models/light_control_test_mesh_suzanne_model.h
        models/light_control_test_mesh_torus_model.cpp
        models/light_control_test_mesh_torus_model.h
        logger.cpp
        logger.h
        pbkit_ext.cpp
        pbkit_ext.h
        pgraph_diff_token.cpp
        pgraph_diff_token.h
        pvideo_control.cpp
        pvideo_control.h
        runtime_config.cpp
        runtime_config.h
        shaders/fixed_function_approximation_shader.cpp
        shaders/fixed_function_approximation_shader.h
        shaders/perspective_vertex_shader_no_lighting.cpp
        shaders/perspective_vertex_shader_no_lighting.h
        test_driver.cpp
        test_driver.h
        test_host.cpp
        test_host.h
        ${_VERTEX_SHADER_FILES}
)

if (NOT NO_OPT)
    set_opt_compile_and_link_options(optimized_sources)
else ()
    set_compile_and_link_options(optimized_sources)
endif ()

target_include_directories(
        optimized_sources
        PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_SOURCE_DIR}/third_party"
        "${CMAKE_CURRENT_BINARY_DIR}"
        PRIVATE
        ${_VERTEX_SHADER_INCLUDE_DIRS}
)

target_link_libraries(
        optimized_sources
        PUBLIC
        generated_vp20_vertex_shaders
        generated_nv2a_vertex_shaders
        nxdk_ftp_client_lib::client
        pbkitplusplus
        PRIVATE
        fpng
        printf
        tiny-json
        NXDK::NXDK
        NXDK::NXDK_CXX
        NXDK::SDL2
        NXDK::SDL2_Image
)

add_dependencies(
        optimized_sources
        ${_VERTEX_SHADER_GEN_TARGET}
)

add_executable(
        nxdk_pgraph_tests
        tests/alpha_func_tests.cpp
        tests/alpha_func_tests.h
        tests/alpha_test_stencil_tests.cpp
        tests/alpha_test_stencil_tests.h
        tests/antialiasing_tests.cpp
        tests/antialiasing_tests.h
        tests/attribute_carryover_tests.cpp
        tests/attribute_carryover_tests.h
        tests/attribute_explicit_setter_tests.cpp
        tests/attribute_explicit_setter_tests.h
        tests/attribute_float_tests.cpp
        tests/attribute_float_tests.h
        tests/blend_surface_tests.cpp
        tests/blend_surface_tests.h
        tests/blend_tests.cpp
        tests/blend_tests.h
        tests/bump_env_lum_tests.cpp
        tests/bump_env_lum_tests.h
        tests/bump_map_tests.cpp
        tests/bump_map_tests.h
        tests/clear_tests.cpp
        tests/clear_tests.h
        tests/clipping_precision_tests.cpp
        tests/clipping_precision_tests.h
        tests/color_interpolation_tests.cpp
        tests/color_interpolation_tests.h
        tests/color_key_tests.cpp
        tests/color_key_tests.h
        tests/color_mask_blend_tests.cpp
        tests/color_mask_blend_tests.h
        tests/color_space_convert_tests.cpp
        tests/color_space_convert_tests.h
        tests/color_zeta_disable_tests.cpp
        tests/color_zeta_disable_tests.h
        tests/color_zeta_overlap_tests.cpp
        tests/color_zeta_overlap_tests.h
        tests/combiner_tests.cpp
        tests/combiner_tests.h
        tests/context_switch_tests.cpp
        tests/context_switch_tests.h
        tests/degenerate_begin_end_tests.cpp
        tests/degenerate_begin_end_tests.h
        tests/depth_clamp_tests.cpp
        tests/depth_clamp_tests.h
        tests/depth_format_fixed_function_tests.cpp
        tests/depth_format_fixed_function_tests.h
        tests/depth_format_tests.cpp
        tests/depth_format_tests.h
        tests/depth_function_tests.cpp
        tests/depth_function_tests.h
        tests/dma_corruption_around_surface_tests.cpp
        tests/dma_corruption_around_surface_tests.h
        tests/dot_str3d_cube_q_tests.cpp
        tests/dot_str3d_cube_q_tests.h
        tests/dot_zw_gradient_tests.cpp
        tests/dot_zw_gradient_tests.h
        tests/edge_flag_tests.cpp
        tests/edge_flag_tests.h
        tests/ff_composite_rounding_tests.cpp
        tests/ff_composite_rounding_tests.h
        tests/ff_w_exceptional_tests.cpp
        tests/ff_w_exceptional_tests.h
        tests/fog_carryover_tests.cpp
        tests/fog_carryover_tests.h
        tests/fog_exceptional_value_tests.cpp
        tests/fog_exceptional_value_tests.h
        tests/fog_eye_space_w_tests.cpp
        tests/fog_eye_space_w_tests.h
        tests/fog_gen_tests.cpp
        tests/fog_gen_tests.h
        tests/fog_param_tests.cpp
        tests/fog_param_tests.h
        tests/fog_test_helpers.cpp
        tests/fog_test_helpers.h
        tests/fog_tests.cpp
        tests/fog_tests.h
        tests/front_face_tests.cpp
        tests/front_face_tests.h
        tests/high_vertex_count_tests.cpp
        tests/high_vertex_count_tests.h
        tests/huge_screen_xy_tests.cpp
        tests/huge_screen_xy_tests.h
        tests/image_blit_tests.cpp
        tests/image_blit_tests.h
        tests/inline_array_attribute_alignment_tests.cpp
        tests/inline_array_attribute_alignment_tests.h
        tests/inline_array_size_mismatch.cpp
        tests/inline_array_size_mismatch.h
        tests/lighting_accumulation_tests.cpp
        tests/lighting_accumulation_tests.h
        tests/lighting_control_tests.cpp
        tests/lighting_control_tests.h
        tests/lighting_normal_tests.cpp
        tests/lighting_normal_tests.h
        tests/lighting_range_tests.cpp
        tests/lighting_range_tests.h
        tests/lighting_spotlight_tests.cpp
        tests/lighting_spotlight_tests.h
        tests/lighting_two_sided_tests.cpp
        tests/lighting_two_sided_tests.h
        tests/line_width_tests.cpp
        tests/line_width_tests.h
        tests/logic_op_tests.cpp
        tests/logic_op_tests.h
        tests/material_alpha_tests.cpp
        tests/material_alpha_tests.h
        tests/material_color_source_tests.cpp
        tests/material_color_source_tests.h
        tests/material_color_tests.cpp
        tests/material_color_tests.h
        tests/null_surface_tests.cpp
        tests/null_surface_tests.h
        tests/overlapping_draw_modes_tests.cpp
        tests/overlapping_draw_modes_tests.h
        tests/pixel_shader_tests.cpp
        tests/pixel_shader_tests.h
        tests/point_params_tests.cpp
        tests/point_params_tests.h
        tests/point_size_tests.cpp
        tests/point_size_tests.h
        tests/point_sprite_tests.cpp
        tests/point_sprite_tests.h
        tests/polygon_offset_slope_tests.cpp
        tests/polygon_offset_slope_tests.h
        tests/pvideo_tests.cpp
        tests/pvideo_tests.h
        tests/screen_z_precision_tests.cpp
        tests/screen_z_precision_tests.h
        tests/set_vertex_data_tests.cpp
        tests/set_vertex_data_tests.h
        tests/shade_model_tests.cpp
        tests/shade_model_tests.h
        tests/smoothed_line_coverage_tests.cpp
        tests/smoothed_line_coverage_tests.h
        tests/smoothing_tests.cpp
        tests/smoothing_tests.h
        tests/specular_back_tests.cpp
        tests/specular_back_tests.h
        tests/specular_tests.cpp
        tests/specular_tests.h
        tests/stencil_func_tests.cpp
        tests/stencil_func_tests.h
        tests/stencil_tests.cpp
        tests/stencil_tests.h
        tests/stipple_tests.cpp
        tests/stipple_tests.h
        tests/surface_alpha_tests.cpp
        tests/surface_alpha_tests.h
        tests/surface_as_vertex_array_tests.cpp
        tests/surface_as_vertex_array_tests.h
        tests/surface_clip_tests.cpp
        tests/surface_clip_tests.h
        tests/surface_format_tests.cpp
        tests/surface_format_tests.h
        tests/surface_pitch_tests.cpp
        tests/surface_pitch_tests.h
        tests/swath_width_tests.cpp
        tests/swath_width_tests.h
        tests/test_suite.cpp
        tests/test_suite.h
        tests/texcoord_carryover_tests.cpp
        tests/texcoord_carryover_tests.h
        tests/texgen_matrix_tests.cpp
        tests/texgen_matrix_tests.h
        tests/texgen_normal_map_tests.cpp
        tests/texgen_normal_map_tests.h
        tests/texgen_tests.cpp
        tests/texgen_tests.h
        tests/texture_2d_as_cubemap_tests.cpp
        tests/texture_2d_as_cubemap_tests.h
        tests/texture_3d_as_2d_tests.cpp
        tests/texture_3d_as_2d_tests.h
        tests/texture_anisotropy_tests.cpp
        tests/texture_anisotropy_tests.h
        tests/texture_border_color_tests.cpp
        tests/texture_border_color_tests.h
        tests/texture_border_tests.cpp
        tests/texture_border_tests.h
        tests/texture_brdf_tests.cpp
        tests/texture_brdf_tests.h
        tests/texture_cpu_update_tests.cpp
        tests/texture_cpu_update_tests.h
        tests/texture_cubemap_tests.cpp
        tests/texture_cubemap_tests.h
        tests/texture_filter_tests.cpp
        tests/texture_filter_tests.h
        tests/texture_format_dxt_tests.cpp
        tests/texture_format_dxt_tests.h
        tests/texture_format_tests.cpp
        tests/texture_format_tests.h
        tests/texture_framebuffer_blit_tests.cpp
        tests/texture_framebuffer_blit_tests.h
        tests/texture_lod_bias_tests.cpp
        tests/texture_lod_bias_tests.h
        tests/texture_matrix_tests.cpp
        tests/texture_matrix_tests.h
        tests/texture_palette_tests.cpp
        tests/texture_palette_tests.h
        tests/texture_perspective_enable_tests.cpp
        tests/texture_perspective_enable_tests.h
        tests/texture_perspective_tests.cpp
        tests/texture_perspective_tests.h
        tests/texture_projective_2d_tests.cpp
        tests/texture_projective_2d_tests.h
        tests/texture_render_target_tests.cpp
        tests/texture_render_target_tests.h
        tests/texture_render_update_in_place_tests.cpp
        tests/texture_render_update_in_place_tests.h
        tests/texture_shadow_comparator_tests.cpp
        tests/texture_shadow_comparator_tests.h
        tests/texture_signed_component_tests.cpp
        tests/texture_signed_component_tests.h
        tests/texture_wrap_mode_tests.cpp
        tests/texture_wrap_mode_tests.h
        tests/three_d_primitive_tests.cpp
        tests/three_d_primitive_tests.h
        tests/two_d_blend_format_tests.cpp
        tests/two_d_blend_format_tests.h
        tests/two_d_line_tests.cpp
        tests/two_d_line_tests.h
        tests/ub_attribute_fill_tests.cpp
        tests/ub_attribute_fill_tests.h
        tests/vertex_shader_independence_tests.cpp
        tests/vertex_shader_independence_tests.h
        tests/vertex_shader_exceptional_value_tests.cpp
        tests/vertex_shader_exceptional_value_tests_generated.cpp
        tests/vertex_shader_exceptional_value_tests.h
        tests/vertex_shader_ilu_precision_tests.cpp
        tests/vertex_shader_ilu_precision_tests.h
        tests/vertex_shader_rounding_tests.cpp
        tests/vertex_shader_rounding_tests.h
        tests/vertex_shader_swizzle_tests.cpp
        tests/vertex_shader_swizzle_tests.h
        tests/viewport_tests.cpp
        tests/viewport_tests.h
        tests/volume_texture_tests.cpp
        tests/volume_texture_tests.h
        tests/w_param_tests.cpp
        tests/w_param_tests.h
        tests/wbuf_tests.cpp
        tests/wbuf_tests.h
        tests/weight_setter_tests.cpp
        tests/weight_setter_tests.h
        tests/window_clip_tests.cpp
        tests/window_clip_tests.h
        tests/xemu_enhancement_tests.cpp
        tests/xemu_enhancement_tests.h
        tests/z_min_max_control_tests.cpp
        tests/z_min_max_control_tests.h
        tests/zero_stride_tests.cpp
        tests/zero_stride_tests.h
        tests/zpass_pixel_count_tests.cpp
        tests/zpass_pixel_count_tests.h
)

# Pull debug info out of the binary into a host-side linked binary.
split_debug(nxdk_pgraph_tests)

set(EXECUTABLE_BINARY "${CMAKE_CURRENT_BINARY_DIR}/nxdk_pgraph_tests.exe")
set_compile_and_link_options(nxdk_pgraph_tests)
target_include_directories(
        nxdk_pgraph_tests
        PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_SOURCE_DIR}/third_party"
        "${CMAKE_CURRENT_BINARY_DIR}"
)

target_link_libraries(
        nxdk_pgraph_tests
        PRIVATE
        fpng
        optimized_sources
        printf
        swizzle
        xbox_math3d
        NXDK::NXDK
        NXDK::NXDK_CXX
        NXDK::SDL2
        NXDK::SDL2_Image
        nxdk_ftp_client_lib::client
)

add_xbe(
        xbe_file "${EXECUTABLE_BINARY}"
        TITLE "PGRAPH Tests"
        RESOURCE_ROOTS
        "${CMAKE_SOURCE_DIR}/resources"
        RESOURCE_DIRS
        "${CMAKE_SOURCE_DIR}/resources"
)
add_xiso(nxdk_pgraph_tests_xiso xbe_file)


# Deployment via xbdm_gdb_bridge - https://github.com/abaire/xbdm_gdb_bridge
#set(XBDM_GDB_BRIDGE $ENV{XBDM_GDB_BRIDGE})
#set(XBOX $ENV{XBOX})
#if (DEFINED ENV{REMOTE_PATH})
#    set(REMOTE_PATH $ENV{REMOTE_PATH})
#else ()
#    set(REMOTE_PATH "e:\\\\cmake_pgraph")
#endif ()
#
#add_custom_target(
#        deploy_with_xbdm
#        COMMAND "${XBDM_GDB_BRIDGE}" "${XBOX}" -- %syncdir "${XBE_STAGING_DIR}" "${REMOTE_PATH}" -d
#        DEPENDS "${XBE_OUTPUT_PATH}"
#)
