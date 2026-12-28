# Convenience wrapper so the project can be configured straight from the repository root:
#   cmake --preset default
#   cmake --build _build/WXM_Demo/default
# (MPLAB extension users can ignore this file; its own project lives in cmake/WXM_Demo/default.)
cmake_minimum_required(VERSION 3.24.0)
project(ai_mika_snake LANGUAGES C ASM)
add_subdirectory(cmake/WXM_Demo/default)
