# The following variables contains the files used by the different stages of the build process.
set(WXM_Demo_default_default_XC8_FILE_TYPE_assemble)
set_source_files_properties(${WXM_Demo_default_default_XC8_FILE_TYPE_assemble} PROPERTIES LANGUAGE ASM)

# For assembly files, add "." to the include path for each file so that .include with a relative path works
foreach(source_file ${WXM_Demo_default_default_XC8_FILE_TYPE_assemble})
        set_source_files_properties(${source_file} PROPERTIES INCLUDE_DIRECTORIES "$<PATH:NORMAL_PATH,$<PATH:REMOVE_FILENAME,${source_file}>>")
endforeach()

set(WXM_Demo_default_default_XC8_FILE_TYPE_assemblePreprocess)
set_source_files_properties(${WXM_Demo_default_default_XC8_FILE_TYPE_assemblePreprocess} PROPERTIES LANGUAGE ASM)

# For assembly files, add "." to the include path for each file so that .include with a relative path works
foreach(source_file ${WXM_Demo_default_default_XC8_FILE_TYPE_assemblePreprocess})
        set_source_files_properties(${source_file} PROPERTIES INCLUDE_DIRECTORIES "$<PATH:NORMAL_PATH,$<PATH:REMOVE_FILENAME,${source_file}>>")
endforeach()

set(WXM_Demo_default_default_XC8_FILE_TYPE_compile
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../eeprom_24c128.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../i2c_hw.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../keys_self.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../main.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../oled.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../pwm_self.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../qmi8658b.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../rpr0521rs.c")
set_source_files_properties(${WXM_Demo_default_default_XC8_FILE_TYPE_compile} PROPERTIES LANGUAGE C)
set(WXM_Demo_default_default_XC8_FILE_TYPE_link)
set(WXM_Demo_default_image_name "default.elf")
set(WXM_Demo_default_image_base_name "default")

# The output directory of the final image.
set(WXM_Demo_default_output_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../../out/WXM_Demo")

# The full path to the final image.
set(WXM_Demo_default_full_path_to_image ${WXM_Demo_default_output_dir}/${WXM_Demo_default_image_name})

# Potential output file extensions
set(output_extensions
    .hex
    .hxl
    .mum
    .o
    .sdb
    .sym
    .cmf)
list(TRANSFORM output_extensions PREPEND "${WXM_Demo_default_output_dir}/${WXM_Demo_default_image_base_name}")
