# Test coverage by spec section

This file maps the GL 4.6 core spec, and the compatibility features MooGL supports, to the tests that check them. **Fast tier** names the main `tests/gpu` suites (and `tests/unit` where marked), with a few tests in brackets; it is not a full list. **Full tier adds** names `tests/spec` suites and CTS groups. CTS lists are shortened: KHR = `KHR-GL46`, Single = `KHR-Single-GL46`, ES3 = `dEQP-GL45-ES3.functional`, ES31 = `dEQP-GL45-ES31.functional`. **Fast coverage** says how well the fast tier alone covers the section: `good` means its main rules have fast tests, `basic` means it is drawn or used end to end but some main rules are only checked in the full tier, and `thin` means little or nothing in the fast tier checks it. `n/a` means the section has no rules of its own to test.

The `tests/gpu` cases marked `REAL_GPU_TEST` run in the full tier, not the fast tier, so a fast suite named here may run only some of its tests there. The **Fast coverage** grades were set before those were moved.

## Core profile

| Chapter | Fast tier | Full tier adds | Fast coverage |
| --- | --- | --- | --- |
| 1 Introduction | - | - | n/a |
| 2 Fundamentals (errors, command syntax, get conversions, objects) | sweep, nocrash, errors, objects, basic, misc_core (get_reads_caps_hints_and_scaled_values) | spec_core_fundamentals; ES3 negative_api.*; ES31 debug.negative_coverage | good |
| 3 Dataflow model | - | - | n/a |
| 4 Event model: fences, queries, timers | sync, query, occlusion_query, core_advanced (timer_queries_measure_work_between_timestamps) | gap_async, spec_core_fundamentals; KHR sync | good |
| 5 Shared objects and multiple contexts | shared_contexts | gap_async (each_context_counts_only_its_own_draws_and_keeps_its_own_queries); window tests | good |
| 6 Buffer objects | buffer_dsa, buffer_storage_map, buffer, dsa_buffer, ssbo (too-small ranges) | spec_core_buffers, gap_vertex_data; KHR buffer_objects, buffer_storage, map_buffer_alignment, sparse_buffer_tests; ES3 negative_api.buffer, state_query.buffer_object | good |
| 7.1 Shader objects | shader, shader_compile, stage_honesty, cts_findings (delete_shader_*) | spec_core_programs; KHR shaders, CommonBugs; ES3 negative_api.shader | good |
| 7.2 Shader binaries (SPIR-V) | spirv (a_spirv_program_draws_and_takes_a_specialization_constant), shader_query | KHR gl_spirv, spirv_extensions | good |
| 7.3 Program objects and linking | program_uniform, prog_introspect, program_introspect, geometry_blocks, varying_layouts, core_basics (compile_and_link_failures_leave_a_log) | spec_core_programs, gap_programs; KHR sepshaderobjs, parallel_shader_compile, layout_location; Single enhanced_layouts | good |
| 7.4 Program pipelines | prog_introspect (program_pipelines), misc_core (pipeline_*), misc_state (program_pipeline_queries), core_basics (pipeline_swaps_its_fragment_program) | spec_core_programs; KHR separable_programs_tf; ES31 separate_shader.* | basic: matching separate programs by location only in full |
| 7.5 Program binaries | core_basics (program_binary_loads_into_a_new_program), spirv (program_parameteri_and_binary), shader_cache | - | basic |
| 7.6 Uniforms and uniform blocks | uniform_scalar, uniform_matrix, uniform_query, uniform_block_names, buffer_uniform, plain_uniforms, core_basics (std140_block_offsets_match_the_rules_and_reach_the_shader) | gap_programs; KHR explicit_uniform_location, layout_binding, get_uniform_tests; ES31 ubo.*, uniform_location.*, program_uniform.* | good |
| 7.7 Atomic counters | atomics | KHR shader_atomic_counters, shader_atomic_counter_ops_tests; ES31 atomic_counter.* | good |
| 7.8 Shader storage blocks | ssbo | KHR shader_storage_buffer_object; ES31 ssbo.* | good |
| 7.10 Subroutines | subroutines, subroutine_rules (unit) | KHR shader_subroutine | good |
| 7.11-7.13 Samplers, images, memory access and barriers | image_store, atomics (barriers), sync (memory_barrier_*), misc_core (texture_barrier_shows_earlier_rendering) | KHR shader_image_load_store, shader_image_size, texture_barrier; ES31 image_load_store.*, synchronization.* | good |
| 7.14 Program queries | program_query, prog_iface, uniform_query | KHR program_interface_query; ES31 program_interface_query.*, state_query.program | good |
| GLSL language (its own spec) | shading, core_advanced, fp64, subgroups, shaders (unit), core_coverage (float_built_ins_stay_within_the_glsl_precision_table) | gap_raster; KHR shaders, shaders30, constant_expressions, gpu_shader5, gpu_shader_fp64, shader_bitfield_operation, shading_language_420pack; Single arrays_of_arrays_gl; ES31 shaders.* | good |
| 8.1-8.3 Texture and sampler objects | texture_storage (create_textures_*), tex_sampler_params, objects | spec_core_textures_a; KHR multi_bind; ES31 state_query.sampler | good |
| 8.4-8.6 Pixel unpack, image upload, copies into textures | texture_storage, texture_array, pixel_unpack_buffer, packed_formats, texture_copy, convert (unit) | spec_core_textures_a, gap_pixels; KHR packed_pixels, pixelstoragemodes; ES31 texture.specification, texture.format; ES3 negative_api.texture | basic: unpack row length and skips only on compressed and depth-stencil uploads, no image height test |
| 8.7 Compressed images | texture_compressed, format_query, format_table (unit) | spec_core_textures_a | good (ETC: see D) |
| 8.8 Multisample textures | core_pipeline (a_shader_resolve_reads_each_sample_of_a_multisample_texture), image_store (multisampled_*), multisample | spec_core_textures_a; ES31 texture.multisample | basic |
| 8.9 Buffer textures | buffer_texture, misc_core (tex_buffer_*) | KHR texture_buffer, texture_buffer_size_clamping; ES31 texture.texture_buffer | good |
| 8.10-8.11 Texture parameters and queries | tex_sampler_params, texture_query, tex_level, texture_channels (swizzle) | spec_core_textures_a, spec_core_textures_b; KHR texture_swizzle, get_texture_sub_image, texture_query_levels; ES31 state_query.texture, state_query.texture_level | good |
| 8.12, 8.16, 8.23 Depth and stencil textures, depth compare | core_advanced (shadow_map_lookup_separates_lit_from_shadowed), shading (pcf_averages_four_offset_shadow_comparisons), texture_channels (depth_texture_reads_zero_and_one_elsewhere, stencil_mode_reads_the_stencil) | spec_core_textures_b (depth_compare_functions_follow_table_8_23); KHR stencil_texturing, texture_stencil8, ext_texture_shadow_lod; ES31 stencil_texturing.* | basic: not every compare function is drawn |
| 8.13 Cube map selection | core_advanced (cube_map_faces_follow_direction_and_reflection), tex_sampler_params (seamless) | gap_texture_sampling (cube_faces_and_their_orientation_follow_table_8_19); KHR texture_cube_map_array | good |
| 8.14-8.15 Minification and magnification (filters, wrap modes, LOD) | tex_sampler_params (texture_lod_bias_moves_the_level, min_lod_keeps_a_draw_off_level_zero, linear_filtering_blends_an_exact_border), core_basics (float_texture_reads_by_texel_fetch_and_repeating_coordinates), core_coverage (wrap_modes_pick_texels_as_table_8_20_says, mipmap_level_follows_lod_and_the_lod_clamps, linear_filtering_weights_the_nearest_texels_on_each_target, min_and_mag_filters_switch_at_lod_zero_and_mipmap_filters_blend_levels) | gap_texture_sampling, spec_core_textures_b; KHR texture_repeat_mode, texture_gather, texture_lod_bias, texture_border_clamp, texture_filter_anisotropic, texture_filter_minmax_tests; ES31 texture.filtering, texture.gather, texture.border_clamp | good |
| 8.17 Texture completeness | texture_storage (a_wrong_size_level_makes_the_texture_incomplete), copy_image (rejects_a_mipmap_incomplete_texture), tex_sampler_params (every_kind_of_sampler_with_nothing_bound_reads_black) | spec_core_textures_b, gap_texture_sampling; KHR incomplete_texture_access | basic |
| 8.18-8.19 Texture views, immutable storage | texture_view, texture_storage | spec_core_textures_b; KHR texture_view, texture_storage | good |
| 8.20-8.21 Invalidate and clear texture images | clear_texture, texture_copy (clear_tex_*, invalidate_*) | KHR clear_tex_image | good |
| 8.22 Proxy state | texture_query (proxy_textures_report_what_would_fit) | spec_core_textures_b | basic |
| 8.24 sRGB texture decode | core_coverage (srgb_texels_are_decoded_to_linear) | ES31 srgb_texture_decode.* | basic |
| 8.25 Shared exponent | packed_formats (rgb9e5_*), convert (unit) | spec_core_textures_b | good |
| 8.26 Image loads and stores | image_store, bindless | spec_core_textures_b; KHR shader_image_load_store | good |
| 9.1-9.2 Framebuffer and renderbuffer objects, attachments | framebuffer, framebuffer_dsa, dsa_fbo, dsa_rbo, fbo_query, rbo, framebuffer_layers | spec_core_framebuffers, gap_framebuffers; ES31 fbo.*, state_query.framebuffer_default; ES3 state_query.fbo, state_query.rbo | good |
| 9.3 Feedback loops | misc_core (texture_barrier_shows_earlier_rendering, rendering_into_a_texture_it_reads_disjointly) | gap_framebuffers (a_draw_into_one_mip_level_can_read_another_level_of_the_same_texture); KHR texture_barrier | basic |
| 9.4 Framebuffer completeness | framebuffer_status, framebuffer (incomplete cases) | gap_framebuffers; ES31 fbo.completeness, fbo.no_attachments | good |
| 9.5-9.7 Pixel mapping and colour conversion | framebuffer (reads_from_snorm_clamp_by_default, rgb_formats_keep_alpha_at_one), texture_channels | gap_framebuffers (shader_colours_are_clamped_by_each_buffers_format) | basic |
| 9.8 Layered framebuffers | layered_rendering, framebuffer_layers | gap_framebuffers; KHR shader_viewport_layer_array; ES31 geometry_shading.layered | good |
| 10.1 Primitive types | draw, geometry_shader (adjacency), index_restart (strips, fans) | spec_core_vertex, gap_raster | good |
| 10.2 Current attribute values | attrib_const, vertex_attrib_imm, vertex_attrib_int | spec_core_vertex | good |
| 10.3 Vertex arrays (formats, bindings, divisors, restart) | vertex_array_dsa, vertex_binding_stride, attrib_const (packed formats), index_restart, fp64 (double attributes) | spec_core_vertex, gap_vertex_data; KHR vertex_attrib_binding, vertex_attrib_64bit, primitive_restart; ES31 vertex_attribute_binding.* | good |
| 10.4 Drawing commands | draw, draw_variants, draw_indirect, core_pipeline (instanced_attributes_step_per_instance_from_the_base_instance) | gap_vertex_data; KHR draw_indirect, draw_elements_base_vertex_tests, indirect_parameters_tests, shader_draw_parameters_tests; ES31 draw_indirect.*, draw_base_vertex.* | good |
| 10.5 Vertex array queries | vao_query, vertex_array_dsa (get_vertex_attrib_*) | spec_core_vertex; ES31 state_query.vertex_attribute_binding | good |
| 10.9 Conditional rendering | conditional_render, misc_state (conditional_render_pairs_up), core_coverage (conditional_render_by_region_and_any_samples) | spec_core_vertex, gap_async; KHR conditional_render_inverted | basic: inverted modes only in full |
| 10.10 Submission queries | pipeline_statistics | KHR pipeline_statistics_query_tests_ARB | good |
| 11.1 Vertex shaders | draw, vertex_texture, varying_layouts, fp64, core_basics | gap_vertex_data; KHR vertex_attrib_64bit | good |
| 11.2 Tessellation | tessellation, tess_geometry, tessellator (unit), core_pipeline (bezier_patch_evaluates_to_the_cpu_surface) | spec_core_vertex; KHR tessellation_shader; ES31 tessellation.*, tessellation_geometry_interaction.* | good |
| 11.3 Geometry shaders | geometry_shader, geometry_blocks, geometry_rewrite (unit), transform_feedback_gs | spec_core_vertex; KHR geometry_shader; ES31 geometry_shading.* | good |
| 12 (empty in 4.6) | - | - | n/a |
| 13.2-13.3 Transform feedback | transform_feedback, transform_feedback_gs, xfb, query_xfb | gap_async, spec_core_raster; KHR transform_feedback, transform_feedback2, transform_feedback3, separable_programs_tf; ES31 program_interface_query.transform_feedback_varying | good |
| 13.4 Primitive queries | occlusion_query (primitives_generated_counts_primitives), transform_feedback_gs (primitives_generated_counts_geometry_output), query_xfb | gap_async | basic |
| 13.5 Transform feedback overflow queries | transform_feedback (query state), core_coverage (a_triangle_that_does_not_fit_is_not_recorded_and_overflows) | KHR transform_feedback_overflow_query_ARB | basic |
| 13.6 Flatshading | draw (flat_inputs_take_the_provoking_vertex), compat_profile (a_programs_flat_input_takes_each_primitives_provoking_vertex) | gap_raster (flat_values_come_from_the_provoking_vertex_of_lines_strips_loops_and_fans) | good |
| 13.7 Primitive clipping | core_pipeline (two_clip_distances_cut_by_a_plane_and_a_sphere), cull_distance, misc_core (clip_depth_mode_zero_to_one_keeps_z) | gap_raster, spec_core_raster; KHR clip_distance, cull_distance | basic: no fast depth clamp test (its full-tier tests fail) |
| 13.8 Coordinate transforms (viewport, depth range, clip control) | viewport_array, misc_state (clip_control_round_trips), draw (clip_control_changed_after_a_new_pass_clips), frame (partial_viewport_on_the_default_framebuffer) | spec_core_raster, gap_raster; KHR clip_control, clip_control_ARB, viewport_array | good |
| 14.1 Rasterizer discard | draw (rasterizer_discard_after_a_new_pass_draws_nothing), transform_feedback (rasterizing_off_draws_nothing_but_still_records) | spec_core_raster | good |
| 14.2 Invariance | see A | - | - |
| 14.3 Multisampling | multisample | spec_core_raster, gap_fragment_ops; KHR sample_shading, sample_variables, shader_multisample_interpolation; ES31 sample_shading.*, shaders.sample_variables, shaders.multisample_interpolation | good |
| 14.4 Points | core_basics (point_size_covers_a_square_of_that_many_pixels), core_pipeline (program_point_size_and_point_coord_shape_round_points), misc_core (point_coord_follows_the_sprite_origin) | spec_core_raster, gap_raster | good |
| 14.5 Lines | fixed_function (lines_strips_and_loops_join_vertices_differently), compat_profile (wide_lines_*), misc_core (polygon_mode_line_leaves_the_middle_empty) | gap_raster, spec_core_raster (a_thin_line_has_one_fragment_per_major_step) | basic: line pixels are only checked in compatibility contexts |
| 14.6 Polygons (rasterization, culling, polygon mode, offset) | draw (half_covering_triangle_leaves_background, discard_cull_and_depth_range_rules, front_facing_follows_front_face_without_culling), misc_core (polygon_offset_moves_depth), polygon_smooth (edges_take_the_covered_part_of_each_pixel), state | gap_raster, spec_core_raster; KHR polygon_offset_clamp | good |
| 14.9 Early per-fragment tests (scissor, multisample, early_fragment_tests) | draw, framebuffer (scissored clears and draws), multisample (sample_mask_*), core_coverage (early_fragment_tests_skip_the_shader_for_hidden_fragments) | spec_core_raster; KHR post_depth_coverage_tests; ES31 image_load_store.early_fragment_tests | good |
| 15 Fragment shaders (inputs, outputs, frag depth, derivatives) | core_basics (colour_from_frag_coord_follows_the_pixel_centre), framebuffer_layers (frag_depth_*), legacy_glsl (four_frag_data_outputs_reach_four_draw_buffers), multisample (sample variables), prog_introspect (frag_data_binding), core_coverage (derivatives_follow_window_x_and_y) | spec_core_raster, gap_raster (frag_coord_z_is_window_depth_and_w_is_one_over_clip_w); KHR frag_coord_conventions, glsl_noperspective; ES31 shaders.helper_invocation | basic: helper invocations only in full |
| 16 (empty in 4.6) | - | - | n/a |
| 17.3.1, 17.3.10 Alpha to coverage, sample coverage and mask | multisample | gap_fragment_ops | good |
| 17.3.3 Stencil test | stencil_ops, core_pipeline (separate_front_and_back_stencil_marks_a_border), framebuffer_dsa (stencil_saturates_and_gates_later_draws) | gap_fragment_ops, spec_core_framebuffers | good |
| 17.3.4 Depth test | draw (depth_test_hides_far_geometry, depth_func_changed_between_draws_in_one_pass), frame | spec_core_framebuffers (each_depth_function_compares_incoming_to_stored_depth) | good |
| 17.3.5 Occlusion queries | occlusion_query, core_advanced (occlusion_queries_count_only_unoccluded_samples) | gap_async | good |
| 17.3.6 Blending | draw (blending_averages_two_layers, blend_uses_the_blend_color), core_pipeline (every_blend_factor_pair_blends_as_the_table_says), state_indexed, core_coverage (blend_equations_subtract_reverse_min_and_max) | gap_fragment_ops, spec_core_framebuffers; KHR blend_equation_advanced; ES3 draw_buffers_indexed.*; ES31 blend_equation_advanced.* | good |
| 17.3.7 sRGB conversion | framebuffer (srgb_clears_match_in_and_out_of_a_pass, framebuffer_srgb_enabled_after_a_new_pass_encodes), texture_channels (framebuffer_srgb_decides_the_encoding) | gap_fragment_ops, spec_core_framebuffers; ES31 fbo.srgb_write_control | good |
| 17.3.8 Dithering | - | - | n/a (MooGL does not dither, which the spec allows) |
| 17.3.9 Logical operation | logic_op (every_op_combines_the_source_and_destination_bits, packed_and_integer_buffers_use_their_own_bit_widths) | spec_core_framebuffers (logic_op_*) | good |
| 17.4.1-17.4.2 Draw buffers and write masks | framebuffer, framebuffer_layers (draw_buffer_picks_the_attachment), draw (colour_mask_blocks_channels, clear_respects_write_masks), state_indexed | gap_fragment_ops, gap_framebuffers; KHR draw_buffers | good |
| 17.4.3 Clears | clear, clear_buffer, framebuffer (clear_buffer_*), frame | gap_fragment_ops, spec_core_framebuffers | good |
| 17.4.4 Invalidating framebuffers | invalidation, fbo_invalidate | - | good |
| 18.2 Reading pixels | readpixels, readback_rules, pixel_unpack_buffer (read_pixels_into_a_buffer_then_upload_from_it), convert (unit) | spec_core_framebuffers, gap_pixels; KHR packed_pixels, packed_depth_stencil | good |
| 18.3.1 Blits | framebuffer (blit_*), framebuffer_dsa (named_blit), dsa_rules (blit_stretches_and_carries_depth), cts_findings | gap_framebuffers, spec_core_framebuffers; KHR framebuffer_blit | good |
| 18.3.2 Copying between images | copy_image, texture_array (copy_image_*) | spec_core_framebuffers; KHR copy_image; ES31 copy_image.non_compressed | good |
| 19 Compute shaders | compute, compute_remaining, core_advanced (shared_memory_prefix_sum_is_exact) | spec_core_raster (compute_built_in_ids_agree_with_the_dispatch); KHR compute_shader; ES31 compute.*, synchronization.* | good |
| 20 Debug output | khr_debug, core_advanced (debug_callback_reports_an_api_error_synchronously), misc_core (object_label_*) | spec_core_fundamentals; ES31 debug.* | good |
| 21 Special functions (hints) | misc_core (get_reads_caps_hints_and_scaled_values) | spec_core_fundamentals (hints_round_trip_and_reject_unknown_targets) | basic: hints are only stored |
| 22 Context state queries | ctx, state, state_indexed, indexed_get, format_query, misc_core (get_internalformati64v_matches_32_bit), query_xfb (get_transform_feedbackiv) | spec_core_fundamentals; KHR limits, internalformat, info, exposed_extensions; ES3 state_query.*; ES31 state_query.* | good |
| A Invariance | tessellator (unit), golden_frame, compat_coverage (depth_prepass_then_equal_additive_passes_with_masks) | ES31 tessellation.invariance, tessellation.common_edge | basic: the multi-pass check needs a compatibility context; no `invariant` output check |
| C SPIR-V environment | spirv (a_spirv_program_draws_and_takes_a_specialization_constant) | KHR gl_spirv, spirv_extensions | basic: one program, one constant |
| D Compressed formats | texture_compressed (RGTC, BPTC, S3TC, ASTC), core_advanced (rgtc_blocks_decode_and_gather_in_block_order) | spec_core_textures_a (a_bptc_block_decodes_to_its_endpoint) | basic: ETC2 and EAC are never sampled |
| Extensions beyond core | bindless, subgroups, fragment_interlock | mesh_shader (Metal on the hosted runner's virtual GPU crashes on mesh draws); sparse_texture (the virtual GPU has no sparse pages); KHR sparse_texture_tests, sparse_texture2_tests, sparse_texture_clamp_tests, fragment_shading_rate, shader_ballot_tests, shader_group_vote; Single meshShader.*, subgroups.* | basic |

## Compatibility profile

`KHR-GL42-COMPAT` is the only CTS list that touches the compatibility profile. Its 14 cases (`shaders42`) cover old GLSL built-ins and varyings.

| Feature | Fast tier | Full tier adds | Fast coverage |
| --- | --- | --- | --- |
| Core context refuses compatibility calls | compat_profile (core_context_*), errors (compatibility_calls_error_not_crash) | - | good |
| Immediate mode (`glBegin`, current values, `glRect`) | compat_profile (immediate_mode_draws_a_coloured_triangle, glbegin_draws_reuse_the_pipeline, a_multi_draw_inside_begin_and_end_is_an_error_and_draws_nothing) | spec_compat_vertex | basic: `glRect` and starting values only in full |
| Client arrays and interleaved arrays | compat_profile (client_arrays_and_quads_draw, integer_attributes_from_client_memory, a_multi_draw_from_client_arrays_draws_its_draws), legacy_pixels (interleaved_arrays_set_up_and_draw, legacy_pointers_read_buffer_objects_at_offsets) | spec_compat_vertex, gap_compat_render (interleaved_formats_set_their_arrays_and_draw_with_indices) | good |
| Matrix stacks | compat_profile (matrix_stack_places_geometry), fixed_function (nested_rotate_then_translate_orbits_a_moon_around_its_planet, frustum_projects_farther_objects_smaller, planar_shadow_matrix_flattens_geometry_onto_the_plane) | spec_compat_vertex (matrix_*), gap_compat_render (an_ortho_hud_inside_push_and_pop_leaves_the_3d_matrices) | good |
| Lighting and materials | fixed_function (global_ambient_times_tracked_colour_plus_emission, diffuse_light_at_sixty_degrees_gives_half, specular_follows_the_shininess_power, spotlight_lights_inside_its_cone_only), compat_profile (lighting_shades_by_the_normal) | spec_compat_vertex (two_sided_lighting_*, attenuation_*, local_viewer_*), gap_compat_render (directional_point_and_spot_lights_add_on_one_surface) | good (two-sided lighting and attenuation only in full) |
| Texture coordinate generation | legacy_pixels (linear_texgen_uses_object_or_eye_planes, sphere_map_texgen_follows_the_normal, cube_map_texgen_picks_the_face) | spec_compat_vertex (texgen_state_defaults_errors_and_units), gap_compat_render (texture_matrix_moves_coords_per_unit_and_after_texgen) | good |
| User clip planes | compat_profile (clip_vertex_clips_against_enabled_planes), compat_coverage (clip_planes_are_kept_in_eye_space_and_clip_fixed_function) | spec_compat_vertex | good |
| Texture environment and multitexture | compat_profile (texture_environment_combines: modulate, replace, luminance), legacy_pixels (two_modulating_units_multiply), compat_coverage (decal_*, add_*, combine_interpolate_*, three_units_chain_replace_add_and_modulate) | spec_compat_fragment (tex_env_*, blend_*, combine_*) | good |
| Fog and colour sum | compat_profile (fog_blends_toward_its_colour), fixed_function (exponential_fog_factors), legacy_glsl (a_shader_fog_coordinate_drives_fixed_function_fog, secondary_colour_reaches_the_fragment_shader) | spec_compat_fragment (fog_*, colour_sum_*), gap_compat_render (linear_exp_and_exp2_fog_follow_eye_distance) | good |
| Alpha test | compat (alpha_test_*), compat_profile (two_programs_alternate_alpha_refs) | gap_compat_render (alpha_test_drops_fragments_before_blending_and_depth_writes) | good |
| Point sprites and point parameters | compat_profile (point_sprites_size_and_texture), legacy_pixels (point_sprite_lower_left_origin_flips_the_texture), state_indexed (point_parameter*) | spec_compat_fragment (coord_replace_applies_only_to_the_units_that_ask_for_it) | basic |
| Line and polygon stipple | fixed_function (line_stipple_repeats_the_pattern_by_factor, polygon_stipple_is_aligned_to_the_window) | spec_compat_fragment (line_stipple_*, polygon_stipple_*) | basic |
| Smooth points and lines | fixed_function (smooth_points_and_lines_blend_their_edges) | - | basic |
| Wide lines and per-face polygon mode | compat_profile (wide_lines_*, front_and_back_rasterise_differently) | - | good |
| Raster position and pixel rectangles (`glRasterPos`, `glWindowPos`, `glBitmap`, `glDrawPixels`, `glCopyPixels`, zoom) | legacy_pixels (bitmaps_tile_from_raster_pos_with_padded_rows, draw_pixels_zooms_and_flips_padded_rows), compat_profile (raster_operations_reach_the_framebuffer) | spec_compat_fragment (raster_*, bitmap_*, draw_pixels_*, copy_pixels_*), spec_compat_vertex (raster_pos_transforms_like_a_vertex) | basic |
| Pixel transfer and pixel maps | legacy_pixels (pixel_transfer_scales_and_biases_draws_and_reads, pixel_map_inverts_colours_when_map_color_is_on) | spec_compat_fragment (pixel_transfer_and_zoom_*, read_pixels_luminance_*) | basic |
| Accumulation buffer | fixed_function (accumulation_buffer_averages_frames, accumulation_return_keeps_to_the_scissor_and_colour_mask), compat_profile (clear_takes_the_accumulation_buffer_bit) | spec_compat_fragment (accum_*, accumulation_*) | basic |
| Display lists | compat_profile (display_lists_record_and_replay, evaluators_in_a_list_use_the_map_at_call_time, a_multi_draw_in_a_display_list_draws_its_draws) | spec_compat_special (list_*, call_lists_*, gen_lists_*), gap_compat_render (a_display_list_replays_its_texture_bind_matrix_push_and_colour) | basic: nesting and `glCallLists` offsets only in full |
| Evaluators | compat_profile (evaluators_draw_a_bezier_patch, auto_normal_lights_an_evaluated_patch), legacy_pixels (one_dimensional_evaluator_draws_a_bezier_curve) | spec_compat_special (eval_*, get_map_*) | good |
| Selection | compat_profile (selection_reports_what_is_hit), legacy_pixels (selection_records_the_name_stack_and_depth_range) | spec_compat_special (name_stack_*, hit_records_*, selection_skips_*) | basic |
| Feedback | legacy_pixels (feedback_returns_window_coordinates_and_markers), compat_profile (a_multi_draw_in_feedback_mode_draws_nothing) | spec_compat_special (feedback_*) | basic |
| Attribute stacks | compat_profile (push_and_pop_attrib_restore_state), compat_coverage (color_buffer_bit_*, enable_bit_*, client_vertex_array_bit_*, attribute_stacks_overflow_and_underflow_at_their_depths) | spec_compat_special (other *_bit_restores_*) | good |
| ARB vertex and fragment programs | compat_profile (arb_vertex_and_fragment_programs, fragment_only_program_runs_fixed_function_vertices, vertex_only_program_runs_fixed_function_fragments), compat_coverage (arb_arithmetic_instructions) | gap_compat_programs (arb_*) | good |
| Old GLSL built-ins and ARB shader objects | legacy_glsl, compat_profile (old_glsl_reads_the_fixed_function_state, arb_shader_objects_build_and_draw, texture_matrix_changes_reach_a_glsl_program) | gap_compat_programs (glsl_builtin_*, glsl_ftransform_matches_fixed_function); KHR-GL42-COMPAT shaders42 | good |
| Quads, quad strips and polygons | compat_profile (client_arrays_and_quads_draw, a_multi_draw_of_quads_draws_its_draws, polygon_mode_quads_leave_out_their_diagonals), compat_coverage (indexed_quads_quad_strips_polygons_and_fans_fill_their_shapes, a_program_draws_polygons_and_quad_strips_from_client_memory) | gap_compat_render, spec_compat_special | good |
| Edge flags | compat_profile (edge_flags_hide_wireframe_edges, a_wireframe_multi_draw_leaves_out_the_edges_flagged_off) | spec_compat_special (current_bit_restores_*) | basic |
| Old texture formats and modes (luminance, intensity, alpha, `GL_CLAMP`, `GL_GENERATE_MIPMAP`, depth texture mode, fixed-function shadow maps) | compat (legacy_clamp_*), compat_profile (copy_tex_image_into_alpha_formats_takes_alpha), legacy_pixels (shadow_map_compares_eye_linear_r_with_the_depth_texture) | spec_compat_fragment (depth_texture_mode_*, generate_mipmap_*), gap_compat_render | basic: `GL_GENERATE_MIPMAP` only in full |
| Apple extensions (4:2:2 video, client storage, texture range, row bytes) | compat_profile (ycbcr_422_textures_read_as_rgb, apple_texture_storage_hints, alpha_texture_with_apple_row_bytes) | - | basic |

## Closed GTF suite

`GTF-GL46` is only open to Khronos members. Its public case names (the GLES2 and GLES3 GTF lists) show what it covers. These suites stand in for each area.

| GTF area | Our stand-ins |
| --- | --- |
| GLSL compile, preprocessor, operators, swizzles, structs, control flow, built-in functions | shading, core_advanced, fp64, shaders (unit), stage_honesty; full: gap_raster, KHR shaders, constant_expressions, ES31 shaders.* |
| Shader and program API (attach, detach, link, validate, active attributes and uniforms, `glGetUniform`) | shader, program_uniform, uniform_query, prog_introspect, misc_state; full: spec_core_programs, gap_programs, ES3 negative_api.shader |
| Fixed pipeline checks (clear, blend, depth, stencil, scissor, culling, clipping, viewport, triangle and point rasterization, mipmap selection, edge clamp, user clip planes) | draw, clear, stencil_ops, fixed_function, compat_profile; full: gap_raster, gap_fragment_ops, gap_texture_sampling. Dither does not apply |
| Vertex data (instancing, instanced arrays, 32-bit indices, restart, 2_10_10_10_rev, half float, explicit locations) | draw, index_restart, attrib_const, vertex_attrib_int, core_pipeline; full: gap_vertex_data |
| Buffers (copy, map range, pixel buffers, uniform buffers, sync) | buffer_*, pixel_unpack_buffer, buffer_uniform, uniform_block_names, sync; full: spec_core_buffers, ES31 ubo.* |
| Framebuffers (blit, sRGB, draw buffers, float colour, depth24, packed depth-stencil) | framebuffer, framebuffer_dsa, readback_rules, packed_formats; full: gap_framebuffers, spec_core_framebuffers, KHR framebuffer_blit, packed_depth_stencil |
| Textures (NPOT, storage, float, depth, shadow, LOD bias and clamps, packed pixels) | texture_storage, tex_sampler_params, core_advanced; full: gap_texture_sampling, spec_core_textures_b, KHR packed_pixels, texture_lod_bias |
| Compressed formats (ETC2, EAC, ASTC) | texture_compressed (ASTC). ETC2 and EAC are not sampled (D). ETC1 and paletted are ES only |
| Queries and transform feedback | occlusion_query, transform_feedback, query_xfb; full: gap_async, KHR transform_feedback* |
| Extensions (derivatives, debug, vertex arrays, half-float vertices) | khr_debug, vertex_array_dsa, attrib_const, core_coverage (derivatives) |
| Entry point coverage | sweep, nocrash |
| EGL tests | do not apply |

## Left out

Compatibility features MooGL does not implement, besides `GL_ARB_imaging` and colour-index mode, which are out of scope (legacy_pixels has one imaging test, not counted above):

- Texture borders: a `border` of 1 gives `GL_INVALID_VALUE`.
- Packed immediate-mode attributes (`glVertexP*`, `glNormalP*`, `glColorP*`, `glSecondaryColorP*`, `glTexCoordP*`, `glMultiTexCoordP*`) do nothing.
- Point size limits and distance attenuation (`GL_POINT_SIZE_MIN`, `GL_POINT_SIZE_MAX`, `GL_POINT_DISTANCE_ATTENUATION`) are accepted and ignored.
- `glClampColor` takes only `GL_CLAMP_READ_COLOR`; vertex and fragment colour clamping can't be turned off.
- `glPrioritizeTextures`, `glAreTexturesResident` and `glGetnPolygonStipple` give `GL_INVALID_OPERATION`.

