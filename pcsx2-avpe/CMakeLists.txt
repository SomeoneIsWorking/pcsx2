set(CMAKE_AUTOMOC ON)

include(GNUInstallDirs)

# The one menu key table; the control-test frontend links it to draw the same labels.
add_library(avpe-menu-bindings STATIC
	HostMenuBindings.cpp
	HostMenuBindings.h
)
target_include_directories(avpe-menu-bindings PUBLIC "${CMAKE_SOURCE_DIR}")
target_link_libraries(avpe-menu-bindings PRIVATE PCSX2_FLAGS PCSX2 Qt6::Core)
target_compile_definitions(avpe-menu-bindings PRIVATE QT_NO_EXCEPTIONS)

# Mouse policy, Qt-free so core_test exercises it.
add_library(avpe-host-pointer STATIC
	HostPointerInput.cpp
	HostPointerInput.h
	InputQueue.cpp
	InputQueue.h
)
target_include_directories(avpe-host-pointer PUBLIC "${CMAKE_SOURCE_DIR}")
target_link_libraries(avpe-host-pointer PUBLIC PCSX2_FLAGS PCSX2 lucent::lucent)

# Commands for the port's own checks, Qt-free too.
add_library(avpe-control-channel STATIC
	ControlChannel.cpp
	ControlChannel.h
)
target_include_directories(avpe-control-channel PUBLIC "${CMAKE_SOURCE_DIR}")
target_link_libraries(avpe-control-channel PUBLIC PCSX2_FLAGS PCSX2 lucent::lucent)

add_executable(avpe
	EmulationThread.cpp
	EmulationThread.h
	FirstRun.cpp
	FirstRun.h
	HostBackend.h
	HostControllers.cpp
	HostControllers.h
	HostServices.cpp
	HostInputRouter.cpp
	HostInputRouter.h
	HostTermination.cpp
	HostTermination.h
	HostWindow.cpp
	HostWindow.h
	Main.cpp
	MouseHold.cpp
	MouseHold.h
	NativeWindow.cpp
	NativeWindow.h
	Opening.h
	RenderScale.h
	RenderSurface.cpp
	RenderSurface.h
	Runtime.cpp
	Runtime.h
	Settings.cpp
	Settings.h
	SetupScreen.cpp
	SetupScreen.h
)

target_include_directories(avpe PRIVATE
	${Qt6Gui_PRIVATE_INCLUDE_DIRS}
	"${CMAKE_BINARY_DIR}/common/include"
	"${CMAKE_SOURCE_DIR}"
)
target_link_libraries(avpe PRIVATE
	PCSX2_FLAGS
	PCSX2
	avpe-menu-bindings
	avpe-host-pointer
	avpe-control-channel
	lucent::lucent
	setup_ui::setup_ui
	bug_report::bug_report
	Qt6::Core
	Qt6::Gui
	Qt6::Widgets
)
if(NOT WIN32 AND NOT APPLE)
	find_package(Qt6 COMPONENTS WaylandClient WaylandScannerTools REQUIRED)
	find_package(WaylandScanner REQUIRED)
	# C, which the program's precompiled header is not for.
	add_library(avpe-pointer-constraints STATIC)
	qt6_generate_wayland_protocol_client_sources(avpe-pointer-constraints
		FILES "${CMAKE_CURRENT_SOURCE_DIR}/linux/pointer-constraints-unstable-v1.xml")
	target_include_directories(avpe-pointer-constraints PUBLIC "${CMAKE_CURRENT_BINARY_DIR}")
	target_link_libraries(avpe-pointer-constraints PUBLIC Qt6::WaylandClient)
	target_link_libraries(avpe PRIVATE Qt6::GuiPrivate avpe-pointer-constraints X11::X11)
endif()
if(WIN32)
	target_sources(avpe PRIVATE windows/avpe.manifest windows/avpe.rc)
	set_target_properties(avpe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin") # where the resources are
	qt6_import_plugins(avpe INCLUDE Qt6::QWindowsIntegrationPlugin) # for a static Qt
	# The core opens it by name, beside the program.
	get_target_property(avpe_shaderc Shaderc::shaderc_shared IMPORTED_LOCATION)
	get_filename_component(avpe_shaderc_folder "${avpe_shaderc}" DIRECTORY)
	install(FILES "${avpe_shaderc_folder}/../bin/shaderc_shared.dll" DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT avpe)
endif()
target_compile_definitions(avpe PRIVATE QT_NO_EXCEPTIONS)

fixup_file_properties(avpe)
setup_main_executable(avpe STANDALONE NO_DEPLOY_CODESIGN
	INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/mac/Info.plist.in")
if(APPLE)
	pcsx2_resource(avpe "${CMAKE_CURRENT_SOURCE_DIR}/mac/avpe.icns" "${CMAKE_CURRENT_SOURCE_DIR}/mac")
	target_sources(avpe PRIVATE mac/StartingSign.h mac/StartingSign.mm)
	set_source_files_properties(mac/StartingSign.mm PROPERTIES SKIP_PRECOMPILE_HEADERS ON COMPILE_OPTIONS -fobjc-arc)
	target_link_libraries(avpe PRIVATE "-framework ApplicationServices" "-framework Cocoa" "-framework CoreText")
endif()

# The console ROM the game runs on, built from source for the console's own processors.
find_program(AVPE_FIRMWARE_MAKE NAMES gmake make REQUIRED)
find_program(AVPE_FIRMWARE_PYTHON NAMES python3 REQUIRED)
set(avpe_llvm_hints /opt/homebrew/opt/llvm/bin /usr/local/opt/llvm/bin /opt/homebrew/opt/lld/bin /usr/local/opt/lld/bin)
if(NOT APPLE)
	# Apple's own clang has no MIPS.
	find_program(AVPE_FIRMWARE_CLANG NAMES clang clang-23 clang-22 clang-21 clang-20 REQUIRED)
else()
	find_program(AVPE_FIRMWARE_CLANG NAMES clang PATHS ${avpe_llvm_hints} NO_DEFAULT_PATH REQUIRED)
endif()
find_program(AVPE_FIRMWARE_LLD NAMES ld.lld ld.lld-23 ld.lld-22 ld.lld-21 ld.lld-20 HINTS ${avpe_llvm_hints} REQUIRED)
find_program(AVPE_FIRMWARE_OBJCOPY NAMES llvm-objcopy llvm-objcopy-23 llvm-objcopy-22 llvm-objcopy-21 llvm-objcopy-20 HINTS ${avpe_llvm_hints} REQUIRED)
set(avpe_firmware_source "${CMAKE_SOURCE_DIR}/3rdparty/openps2bios")
set(avpe_firmware_build "${CMAKE_BINARY_DIR}/firmware")
set(avpe_firmware "${CMAKE_BINARY_DIR}/bin/resources/firmware")
# Make itself knows what is out of date.
add_custom_target(avpe-firmware
	COMMAND "${AVPE_FIRMWARE_MAKE}" --no-print-directory -s -C "${avpe_firmware_source}"
		"BUILD=${avpe_firmware_build}" "CC=${AVPE_FIRMWARE_CLANG}" "LD=${AVPE_FIRMWARE_LLD}"
		"OBJCOPY=${AVPE_FIRMWARE_OBJCOPY}" "PYTHON=${AVPE_FIRMWARE_PYTHON}"
	COMMAND "${CMAKE_COMMAND}" -E make_directory "${avpe_firmware}"
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${avpe_firmware_build}/OpenPS2BIOS.bin" "${avpe_firmware}/OpenPS2BIOS.bin"
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${avpe_firmware_source}/LICENSE" "${avpe_firmware}/LICENSE"
	COMMENT "Building the console ROM"
	VERBATIM)
add_dependencies(avpe avpe-firmware)
if(APPLE)
	add_custom_command(TARGET avpe POST_BUILD VERBATIM
		COMMAND "${CMAKE_COMMAND}" -E copy_directory "${avpe_firmware}" "$<TARGET_BUNDLE_CONTENT_DIR:avpe>/Resources/firmware")
endif()

# The AVPE host owns a relocatable install boundary for hosted/package checks.
# PCSX2's legacy developer install rules target its source-tree bin directory;
# this product rule keeps the standalone host packageable on every desktop OS.
if(UNIX AND NOT APPLE)
	list(GET CMAKE_PREFIX_PATH 0 avpe_dependency_prefix)
	set_target_properties(avpe PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
	install(TARGETS avpe RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT avpe)
	foreach(avpe_libdir lib lib64)
		install(DIRECTORY "${avpe_dependency_prefix}/${avpe_libdir}/"
			DESTINATION ${CMAKE_INSTALL_LIBDIR}
			COMPONENT avpe
			OPTIONAL FILES_MATCHING PATTERN "*.so*")
	endforeach()
	install(DIRECTORY "${avpe_dependency_prefix}/plugins/"
		DESTINATION plugins
		COMPONENT avpe
		OPTIONAL)
	install(FILES "${CMAKE_CURRENT_SOURCE_DIR}/qt.conf"
		DESTINATION ${CMAKE_INSTALL_BINDIR}
		COMPONENT avpe)
else()
	install(TARGETS avpe
		RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT avpe
		BUNDLE DESTINATION . COMPONENT avpe)
endif()
if(NOT APPLE)
	install(DIRECTORY "${CMAKE_BINARY_DIR}/bin/resources/"
		DESTINATION "${CMAKE_INSTALL_BINDIR}/resources"
		COMPONENT avpe
		OPTIONAL
	)
endif()
