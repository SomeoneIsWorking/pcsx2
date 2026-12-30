set(CMAKE_AUTOMOC ON)

# The neutral host modules are AVP:E's port's, used where they are.
add_executable(cvs2
	ControlChannel.cpp
	ControlChannel.h
	HostWindow.cpp
	HostWindow.h
	Main.cpp
	PadHold.cpp
	PadHold.h
	Rehearsal.cpp
	Rehearsal.h
	Settings.cpp
	Settings.h
	../pcsx2-avpe/EmulationThread.cpp
	../pcsx2-avpe/EmulationThread.h
	../pcsx2-avpe/HostBackend.h
	../pcsx2-avpe/HostControllers.cpp
	../pcsx2-avpe/HostControllers.h
	../pcsx2-avpe/HostServices.cpp
	../pcsx2-avpe/HostTermination.cpp
	../pcsx2-avpe/HostTermination.h
	../pcsx2-avpe/InputQueue.cpp
	../pcsx2-avpe/InputQueue.h
	../pcsx2-avpe/NativeWindow.cpp
	../pcsx2-avpe/NativeWindow.h
	../pcsx2-avpe/RenderScale.h
	../pcsx2-avpe/RenderSurface.cpp
	../pcsx2-avpe/RenderSurface.h
	../pcsx2-avpe/Runtime.cpp
	../pcsx2-avpe/Runtime.h
	../pcsx2-qt/QtKeyCodes.cpp
)
target_include_directories(cvs2 PRIVATE
	${Qt6Gui_PRIVATE_INCLUDE_DIRS}
	"${CMAKE_BINARY_DIR}/common/include"
	"${CMAKE_SOURCE_DIR}"
)
target_link_libraries(cvs2 PRIVATE PCSX2_FLAGS PCSX2 lucent::lucent Qt6::Core Qt6::Gui Qt6::Widgets)
if(LINUX)
	target_link_libraries(cvs2 PRIVATE Qt6::GuiPrivate X11::X11)
endif()
target_compile_definitions(cvs2 PRIVATE QT_NO_EXCEPTIONS)
fixup_file_properties(cvs2)
setup_main_executable(cvs2 STANDALONE NO_DEPLOY_CODESIGN)

# The console ROM the game runs on, built from source for the console's own processors.
find_program(CVS2_FIRMWARE_MAKE NAMES gmake make REQUIRED)
find_program(CVS2_FIRMWARE_CLANG NAMES clang clang-23 clang-22 clang-21 clang-20 REQUIRED)
find_program(CVS2_FIRMWARE_LLD NAMES ld.lld ld.lld-23 ld.lld-22 ld.lld-21 ld.lld-20 REQUIRED)
find_program(CVS2_FIRMWARE_OBJCOPY NAMES llvm-objcopy llvm-objcopy-23 llvm-objcopy-22 llvm-objcopy-21 llvm-objcopy-20 REQUIRED)
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
set(cvs2_firmware_source "${CMAKE_SOURCE_DIR}/3rdparty/openps2bios")
set(cvs2_firmware_build "${CMAKE_BINARY_DIR}/firmware")
set(cvs2_firmware "${CMAKE_BINARY_DIR}/bin/resources/firmware")
# Make itself knows what is out of date.
add_custom_target(cvs2-firmware
	COMMAND "${CVS2_FIRMWARE_MAKE}" --no-print-directory -s -C "${cvs2_firmware_source}"
		"BUILD=${cvs2_firmware_build}" "CC=${CVS2_FIRMWARE_CLANG}" "LD=${CVS2_FIRMWARE_LLD}"
		"OBJCOPY=${CVS2_FIRMWARE_OBJCOPY}" "PYTHON=${Python3_EXECUTABLE}"
	COMMAND "${CMAKE_COMMAND}" -E make_directory "${cvs2_firmware}"
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${cvs2_firmware_build}/OpenPS2BIOS.bin" "${cvs2_firmware}/OpenPS2BIOS.bin"
	COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${cvs2_firmware_source}/LICENSE" "${cvs2_firmware}/LICENSE"
	COMMENT "Building the console ROM"
	VERBATIM)
add_dependencies(cvs2 cvs2-firmware)
