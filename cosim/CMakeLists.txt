set(_vioavr_default_cosim OFF)
if(EXISTS "${PROJECT_SOURCE_DIR}/../VioMATRIXC/src/include/ngspice/cosim.h")
    set(_vioavr_default_cosim ON)
endif()
option(VIOAVR_BUILD_COSIM "Build d_cosim co-simulation shim" ${_vioavr_default_cosim})

if(VIOAVR_BUILD_COSIM)
    set(VioMATRIXC_ROOT "${PROJECT_SOURCE_DIR}/../VioMATRIXC"
        CACHE PATH "Path to VioMATRIXC source tree")

    set(VioMATRIXC_INCLUDE_DIR "${VioMATRIXC_ROOT}/src/include"
        CACHE PATH "Path to directory containing ngspice/cosim.h")

    if(NOT EXISTS "${VioMATRIXC_INCLUDE_DIR}/ngspice/cosim.h")
        message(FATAL_ERROR
            "ngspice/cosim.h not found in '${VioMATRIXC_INCLUDE_DIR}'. "
            "Set VioMATRIXC_INCLUDE_DIR or disable VIOAVR_BUILD_COSIM.")
    endif()

    # ------------------------------------------------------------------
    # d_cosim co-simulation shim (loaded by VioMATRIXC's d_cosim code model)
    # Only needs self-contained ngspice/cosim.h, cmtypes.h, miftypes.h
    # (no configured VioMATRIXC build tree / ngspice/config.h required).
    # ------------------------------------------------------------------
    add_library(avr_cosim SHARED avr_cosim_shim.cpp)
    target_link_libraries(avr_cosim PRIVATE VioAVR::core)
    target_include_directories(avr_cosim PRIVATE "${VioMATRIXC_INCLUDE_DIR}")

    if(WIN32)
        target_compile_definitions(avr_cosim PRIVATE _CRT_SECURE_NO_WARNINGS)
    endif()

    enable_lto(avr_cosim)
    set_target_properties(avr_cosim PROPERTIES
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cosim"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/cosim"
    )
    include(GNUInstallDirs)
    install(TARGETS avr_cosim
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_LIBDIR}
    )

    # ------------------------------------------------------------------
    # viospice.cm — VioAVR XSPICE code model library (analog bridges)
    # Loaded by ngspice via .spiceinit: codemodel /path/to/viospice.cm
    #
    # Requires ngspice/config.h from a configured VioMATRIXC build tree
    # (needed by dlmain.c's XSPICE/ngspice internal headers).
    # Built once as viospice.cm and copied to cosim/avr_adc_bridge.cm for
    # backwards compatibility with existing examples and tests.
    # ------------------------------------------------------------------
    if(EXISTS "${VioMATRIXC_ROOT}/build/src/include/ngspice/config.h")
        set(_default_build_include "${VioMATRIXC_ROOT}/build/src/include")
    elseif(EXISTS "${VioMATRIXC_ROOT}/release/src/include/ngspice/config.h")
        set(_default_build_include "${VioMATRIXC_ROOT}/release/src/include")
    else()
        set(_default_build_include "${VioMATRIXC_INCLUDE_DIR}")
    endif()

    set(VioMATRIXC_BUILD_INCLUDE "${_default_build_include}"
        CACHE PATH "Path to VioMATRIXC build include dir (for ngspice/config.h)")

    if(EXISTS "${VioMATRIXC_BUILD_INCLUDE}/ngspice/config.h")
        set(VioAVR_COSIM_CM_INCLUDES
            "${VioMATRIXC_INCLUDE_DIR}"
            "${VioMATRIXC_BUILD_INCLUDE}"
        )

        set(VIOSPICE_CM_SRCS
            avr_analog_bridge/ifspec.c
            avr_analog_bridge/cfunc.c
            avr_analog_bridge/dlmain.c
        )

        add_library(viospice_cm MODULE ${VIOSPICE_CM_SRCS})
        target_include_directories(viospice_cm PRIVATE ${VioAVR_COSIM_CM_INCLUDES})
        if(WIN32)
            target_link_libraries(viospice_cm PRIVATE psapi)
        else()
            target_link_libraries(viospice_cm PRIVATE ${CMAKE_DL_LIBS})
        endif()

        enable_lto(viospice_cm)
        set_target_properties(viospice_cm PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
            PREFIX ""
            OUTPUT_NAME "viospice"
            SUFFIX ".cm"
        )

        # Backwards-compatible alias without recompiling VIOSPICE_CM_SRCS
        add_custom_command(TARGET viospice_cm POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/cosim"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:viospice_cm>"
                "${CMAKE_BINARY_DIR}/cosim/avr_adc_bridge.cm"
            COMMENT "Copying viospice.cm to cosim/avr_adc_bridge.cm alias"
        )
        install(TARGETS viospice_cm
            LIBRARY DESTINATION cm
        )
        install(FILES "${CMAKE_BINARY_DIR}/cosim/avr_adc_bridge.cm"
            DESTINATION cm
        )
    else()
        message(STATUS
            "VioAVR cosim: building avr_cosim only; skipping viospice.cm because "
            "ngspice/config.h was not found in '${VioMATRIXC_BUILD_INCLUDE}'. "
            "Configure VioMATRIXC (./configure) or set VioMATRIXC_BUILD_INCLUDE to build viospice.cm.")
    endif()
endif()
