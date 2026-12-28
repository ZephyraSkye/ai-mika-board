include("${CMAKE_CURRENT_LIST_DIR}/rule.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/file.cmake")

set(WXM_Demo_default_library_list )

set(OUTPUT_SUFFIX elf)
# Handle files with suffix (s|as|asm|AS|ASM|As|aS|Asm), for group default-XC8
if(WXM_Demo_default_default_XC8_FILE_TYPE_assemble)
add_library(WXM_Demo_default_default_XC8_assemble OBJECT ${WXM_Demo_default_default_XC8_FILE_TYPE_assemble})
    WXM_Demo_default_default_XC8_assemble_rule(WXM_Demo_default_default_XC8_assemble)
    list(APPEND WXM_Demo_default_library_list "$<TARGET_OBJECTS:WXM_Demo_default_default_XC8_assemble>")

endif()

# Handle files with suffix S, for group default-XC8
if(WXM_Demo_default_default_XC8_FILE_TYPE_assemblePreprocess)
add_library(WXM_Demo_default_default_XC8_assemblePreprocess OBJECT ${WXM_Demo_default_default_XC8_FILE_TYPE_assemblePreprocess})
    WXM_Demo_default_default_XC8_assemblePreprocess_rule(WXM_Demo_default_default_XC8_assemblePreprocess)
    list(APPEND WXM_Demo_default_library_list "$<TARGET_OBJECTS:WXM_Demo_default_default_XC8_assemblePreprocess>")

endif()

# Handle files with suffix [cC], for group default-XC8
if(WXM_Demo_default_default_XC8_FILE_TYPE_compile)
add_library(WXM_Demo_default_default_XC8_compile OBJECT ${WXM_Demo_default_default_XC8_FILE_TYPE_compile})
    WXM_Demo_default_default_XC8_compile_rule(WXM_Demo_default_default_XC8_compile)
    list(APPEND WXM_Demo_default_library_list "$<TARGET_OBJECTS:WXM_Demo_default_default_XC8_compile>")

endif()


# Main target for this project
add_executable(WXM_Demo_default_image_K9HRTAWN ${WXM_Demo_default_library_list})

set_target_properties(WXM_Demo_default_image_K9HRTAWN PROPERTIES
    OUTPUT_NAME "default"
    SUFFIX ".elf"
    ADDITIONAL_CLEAN_FILES "${output_extensions}"
    RUNTIME_OUTPUT_DIRECTORY "${WXM_Demo_default_output_dir}")
target_link_libraries(WXM_Demo_default_image_K9HRTAWN PRIVATE ${WXM_Demo_default_default_XC8_FILE_TYPE_link})
# Add the link options from the rule file.
WXM_Demo_default_link_rule( WXM_Demo_default_image_K9HRTAWN)



