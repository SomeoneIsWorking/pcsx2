add_pcsx2_test(core_test
	avpe_button_injection_tests.cpp
	avpe_native_pad_readiness_tests.cpp
	avpe_native_menu_items_tests.cpp
	avpe_native_input_callbacks_tests.cpp
	avpe_native_unit_commands_tests.cpp
	avpe_native_stat_panel_tests.cpp
	avpe_native_drag_select_tests.cpp
	avpe_native_drawn_items_tests.cpp
	avpe_native_saves_tests.cpp
	avpe_native_camera_orbit_tests.cpp
	avpe_mission_records_tests.cpp
	avpe_tutorials_done_tests.cpp
	avpe_tutorial_line_tests.cpp
	avpe_controls_page_tests.cpp
	avpe_settings_page_tests.cpp
	avpe_texture_tests.cpp
	avpe_decor_fog_tests.cpp
	avpe_world_light_tests.cpp
	avpe_leaf_edges_tests.cpp
	avpe_prepared_pipelines_tests.cpp
	avpe_key_bindings_tests.cpp
	avpe_draw_list_wait_tests.cpp
	avpe_texture_gate_tests.cpp
	avpe_frame_pace_tests.cpp
	avpe_load_pace_tests.cpp
	avpe_firmware_tests.cpp
	avpe_game_disc_tests.cpp
	avpe_quick_save_tests.cpp
	avpe_save_slots_tests.cpp
	avpe_native_mission_end_tests.cpp
	avpe_native_profile_name_tests.cpp
	avpe_camera_scroll_tests.cpp
	avpe_game_cursor_tests.cpp
	avpe_mission_hud_tests.cpp
	avpe_setup_look_tests.cpp
	avpe_start_scene_tests.cpp
	avpe_svg_art_tests.cpp
	avpe_glyph_trace_tests.cpp
	avpe_panel_shape_tests.cpp
	avpe_over_picture_tests.cpp
	avpe_sharp_text_tests.cpp
	avpe_pad_buttons_tests.cpp
	avpe_pad_controls_page_tests.cpp
	avpe_mission_portraits_tests.cpp
	avpe_native_wide_view_tests.cpp
	avpe_native_minimap_tests.cpp
	avpe_native_mouse_buttons_tests.cpp
	avpe_native_movie_input_tests.cpp
	avpe_native_prompt_keys_tests.cpp
	avpe_native_prompt_overlay_tests.cpp
	avpe_native_prompt_placement_tests.cpp
	avpe_native_prompt_trace_tests.cpp
	avpe_native_tbd_text_tests.cpp
	avpe_native_mesh_bounds_trace_tests.cpp
	avpe_native_snapshot_route_tests.cpp
	avpe_native_cdvd_completion_tests.cpp
	avpe_native_bios_trace_tests.cpp
	avpe_native_window_tests.cpp
	avpe_runtime_config_tests.cpp
	avpe_game_disc_files_tests.cpp
	avpe_native_asset_store_tests.cpp
	ee_block_tests.cpp
	ee_program_tests.cpp
	iop_program_tests.cpp
	vu_program_tests.cpp
	console_rom_tests.cpp
	ground_layer_tests.cpp
	loading_sign_tests.cpp
	game_run_tests.cpp
	world_look_tests.cpp
	WholeConsole.cpp
	WholeConsole.h
	upstream_fix_tests.cpp
	EeMachine.cpp
	EeMachine.h
	patch_tests.cpp
	MockMemoryInterface.h
	StubHost.cpp
	StubHost.h
)
set_target_properties(core_test PROPERTIES
	RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

set(avpe_test_data "${CMAKE_BINARY_DIR}/avpe-test-data")
set(avpe_test_resources "${CMAKE_SOURCE_DIR}/bin/resources")
if(CMAKE_CROSSCOMPILING)
	set(avpe_test_data "avpe-test-data") # it runs on another computer, in a folder of its own
	set(avpe_test_resources "resources") # beside it, as the program has them
endif()
target_compile_definitions(core_test PRIVATE
	AVPE_TEST_SCRATCH_ROOT="${avpe_test_data}"
	AVPE_TEST_RESOURCES="${avpe_test_resources}")

if(APPLE)
	target_sources(core_test PRIVATE TestWindow.h TestWindow.mm)
	set_source_files_properties(TestWindow.mm PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
endif()

if(ARCH_ARM64)
	target_sources(core_test PRIVATE arm64_emit_test.cpp)
endif()

set(multi_isa_sources
	GS/swizzle_test_main.cpp
)

target_link_libraries(core_test PUBLIC
	PCSX2_FLAGS
	PCSX2
	common
)

if(TARGET avpe-host-pointer)
	target_sources(core_test PRIVATE avpe_host_pointer_input_tests.cpp avpe_input_queue_tests.cpp avpe_render_scale_tests.cpp avpe_control_channel_tests.cpp)
	target_link_libraries(core_test PRIVATE avpe-host-pointer avpe-control-channel lucent::lucent)
endif()

if(DISABLE_ADVANCE_SIMD AND ARCH_X86)
	if(WIN32)
		set(compile_options_avx2 /arch:AVX2)
		set(compile_options_avx  /arch:AVX)
	elseif(USE_GCC)
		# GCC can't inline into multi-isa functions if we use march and mtune, but can if we use feature flags
		set(compile_options_avx2 -msse4.1 -mavx -mavx2 -mbmi -mbmi2 -mfma)
		set(compile_options_avx  -msse4.1 -mavx)
		set(compile_options_sse4 -msse4.1)
	else()
		set(compile_options_avx2 -march=haswell -mtune=haswell)
		set(compile_options_avx  -march=sandybridge -mtune=sandybridge)
		set(compile_options_sse4 -msse4.1 -mtune=nehalem)
	endif()

	# This breaks when running on Apple Silicon, because even though we skip the test itself, the
	# gtest constructor still generates AVX code, and that's a global object which gets constructed
	# at binary load time. So, for now, only compile SSE4 if running on ARM64.
	if (NOT APPLE OR "${CMAKE_HOST_SYSTEM_PROCESSOR}" STREQUAL "x86_64")
		set(isa_list "sse4" "avx" "avx2")
	else()
		set(isa_list "sse4")
	endif()

	# ODR violation time!
	# Everything would be fine if we only defined things in cpp files, but C++ tends to like inline functions (STL anyone?)
	# Each ISA will bring with it its own copies of these inline header functions, and the linker gets to choose whichever one it wants!  Not fun if the linker chooses the avx2 version and uses it with everything
	# Thankfully, most linkers don't choose at random.  When presented with a bunch of .o files, most linkers seem to choose the first implementation they see, so make sure you order these from oldest to newest
	# Note: ld64 (macOS's linker) does not act the same way when presented with .a files, unless linked with `-force_load` (cmake WHOLE_ARCHIVE).
	set(is_first_isa "1")
	foreach(isa IN LISTS isa_list)
		add_library(core_test_${isa} STATIC ${multi_isa_sources})
		target_link_libraries(core_test_${isa} PRIVATE PCSX2_FLAGS gtest)
		target_compile_definitions(core_test_${isa} PRIVATE MULTI_ISA_UNSHARED_COMPILATION=isa_${isa} MULTI_ISA_IS_FIRST=${is_first_isa} ${pcsx2_defs_${isa}})
		target_compile_options(core_test_${isa} PRIVATE ${compile_options_${isa}})
		if (${CMAKE_VERSION} VERSION_GREATER_EQUAL 3.24)
			target_link_libraries(core_test PRIVATE $<LINK_LIBRARY:WHOLE_ARCHIVE,core_test_${isa}>)
		elseif(APPLE)
			message(FATAL_ERROR "MacOS builds with DISABLE_ADVANCE_SIMD=ON require CMake 3.24")
		else()
			target_link_libraries(core_test PRIVATE core_test_${isa})
		endif()
		set(is_first_isa "0")
	endforeach()
else()
	target_sources(core_test PRIVATE ${multi_isa_sources})
endif()

if(WIN32 AND TARGET SDL3::SDL3)
	# Copy SDL3 DLL to binary directory.
	if(CMAKE_BUILD_TYPE STREQUAL "Debug")
		get_property(SDL3_DLL_PATH TARGET SDL3::SDL3 PROPERTY IMPORTED_LOCATION_DEBUG)
	else()
		get_property(SDL3_DLL_PATH TARGET SDL3::SDL3 PROPERTY IMPORTED_LOCATION_RELEASE)
	endif()
	if(SDL3_DLL_PATH)
		add_custom_command(TARGET core_test POST_BUILD
			COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:core_test>"
			COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${SDL3_DLL_PATH}" "$<TARGET_FILE_DIR:core_test>")
	endif()
endif()
