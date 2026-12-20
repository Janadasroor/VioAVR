# CMakeLists.txt for CustomAVR Test Kit

# Add custom chip test executable
add_executable(vioavr_custom_avr_test
    test_custom_avr.cpp
)

target_link_libraries(vioavr_custom_avr_test PRIVATE VioAVR::core)

# Include the custom chip header directory
target_include_directories(vioavr_custom_avr_test PRIVATE 
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../core
)

# Add to test suite (runs all 10 CustomAVR test categories in a single invocation)
add_test(NAME vioavr_custom_avr_full_suite COMMAND vioavr_custom_avr_test)
set_tests_properties(vioavr_custom_avr_full_suite PROPERTIES TIMEOUT 45)
