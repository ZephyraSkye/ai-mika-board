# The following functions contains all the flags passed to the different build stages.

# Root of the MPLAB pack repository (where MPLAB Pack Manager installs DFPs).
# Defaults to %USERPROFILE%/.mchp_packs on Windows, $HOME/.mchp_packs elsewhere.
# Override with -DPACK_REPO_PATH=<dir> or environment variable MCHP_PACKS.
if(NOT PACK_REPO_PATH)
    if(DEFINED ENV{MCHP_PACKS})
        file(TO_CMAKE_PATH "$ENV{MCHP_PACKS}" _packs_dir)
    elseif(WIN32)
        file(TO_CMAKE_PATH "$ENV{USERPROFILE}/.mchp_packs" _packs_dir)
    else()
        set(_packs_dir "$ENV{HOME}/.mchp_packs")
    endif()
    set(PACK_REPO_PATH "${_packs_dir}" CACHE PATH "Path to the root of a pack repository." FORCE)
endif()

# Pick the installed PIC18F-Q DFP automatically; override with -DPIC18F_DFP=<dir>.
if(NOT PIC18F_DFP)
    file(GLOB _dfp_dirs LIST_DIRECTORIES true "${PACK_REPO_PATH}/Microchip/PIC18F-Q_DFP/*")
    if(_dfp_dirs)
        list(SORT _dfp_dirs)
        list(REVERSE _dfp_dirs)
        list(GET _dfp_dirs 0 _dfp_newest)
        set(PIC18F_DFP "${_dfp_newest}" CACHE PATH "PIC18F-Q_DFP pack directory")
    endif()
endif()
if(NOT PIC18F_DFP)
    message(FATAL_ERROR "PIC18F-Q_DFP not found under ${PACK_REPO_PATH}/Microchip/PIC18F-Q_DFP. Install it via MPLAB Pack Manager, or pass -DPACK_REPO_PATH=<repo> / -DPIC18F_DFP=<pack dir>.")
endif()

function(WXM_Demo_default_default_XC8_assemble_rule target)
    set(options
        "-c"
        "${MP_EXTRA_AS_PRE}"
        "-mcpu=18F27Q10"
        "-mdfp=${PIC18F_DFP}/xc8"
        "-fno-short-double"
        "-fno-short-float"
        "-memi=wordwrite"
        "-O0"
        "-maddrqual=ignore"
        "-mwarn=-3"
        "-msummary=-psect,-class,+mem,-hex,-file"
        "-ginhx32"
        "-Wl,--data-init"
        "-mno-keep-startup"
        "-mno-download"
        "-mno-default-config-bits"
        "-std=c99"
        "-gdwarf-3"
        "-mstack=compiled:auto:auto:auto")
    list(REMOVE_ITEM options "")
    target_compile_options(${target} PRIVATE "${options}")
    target_compile_definitions(${target}
        PRIVATE "__18F27Q10__"
        PRIVATE "XPRJ_default=default")
endfunction()
function(WXM_Demo_default_default_XC8_assemblePreprocess_rule target)
    set(options
        "-c"
        "${MP_EXTRA_AS_PRE}"
        "-mcpu=18F27Q10"
        "-x"
        "assembler-with-cpp"
        "-mdfp=${PIC18F_DFP}/xc8"
        "-fno-short-double"
        "-fno-short-float"
        "-memi=wordwrite"
        "-O0"
        "-maddrqual=ignore"
        "-mwarn=-3"
        "-msummary=-psect,-class,+mem,-hex,-file"
        "-ginhx32"
        "-Wl,--data-init"
        "-mno-keep-startup"
        "-mno-download"
        "-mno-default-config-bits"
        "-std=c99"
        "-gdwarf-3"
        "-mstack=compiled:auto:auto:auto")
    list(REMOVE_ITEM options "")
    target_compile_options(${target} PRIVATE "${options}")
    target_compile_definitions(${target}
        PRIVATE "__18F27Q10__"
        PRIVATE "XPRJ_default=default")
endfunction()
function(WXM_Demo_default_default_XC8_compile_rule target)
    set(options
        "-c"
        "${MP_EXTRA_CC_PRE}"
        "-mcpu=18F27Q10"
        "-mdfp=${PIC18F_DFP}/xc8"
        "-fno-short-double"
        "-fno-short-float"
        "-memi=wordwrite"
        "-O0"
        "-maddrqual=ignore"
        "-mwarn=-3"
        "-msummary=-psect,-class,+mem,-hex,-file"
        "-ginhx32"
        "-Wl,--data-init"
        "-mno-keep-startup"
        "-mno-download"
        "-mno-default-config-bits"
        "-std=c99"
        "-gdwarf-3"
        "-mstack=compiled:auto:auto:auto")
    list(REMOVE_ITEM options "")
    target_compile_options(${target} PRIVATE "${options}")
    target_compile_definitions(${target}
        PRIVATE "__18F27Q10__"
        PRIVATE "XPRJ_default=default")
endfunction()
function(WXM_Demo_default_link_rule target)
    set(options
        "-Wl,-Map=mem.map"
        "${MP_EXTRA_LD_PRE}"
        "-mcpu=18F27Q10"
        "-Wl,--defsym=__MPLAB_BUILD=1"
        "-mdfp=${PIC18F_DFP}/xc8"
        "-fno-short-double"
        "-fno-short-float"
        "-memi=wordwrite"
        "-O0"
        "-maddrqual=ignore"
        "-mwarn=-3"
        "-msummary=-psect,-class,+mem,-hex,-file"
        "-ginhx32"
        "-Wl,--data-init"
        "-mno-keep-startup"
        "-mno-download"
        "-mno-default-config-bits"
        "-std=c99"
        "-gdwarf-3"
        "-mstack=compiled:auto:auto:auto"
        "-Wl,--memorysummary,memoryfile.xml")
    list(REMOVE_ITEM options "")
    target_link_options(${target} PRIVATE "${options}")
    target_compile_definitions(${target} PRIVATE "XPRJ_default=default")
endfunction()
