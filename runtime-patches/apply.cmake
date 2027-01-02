# Applies this repo's patches to the submodules (README.md here). Doing it again changes nothing.
#   include(runtime-patches/apply.cmake)       from CMakeLists.txt
#   cmake -P runtime-patches/apply.cmake       from the repo's root
set(BM64_PATCH_ROOT "${CMAKE_CURRENT_LIST_DIR}/..")

function(bm64_apply_patch patch dir)
    get_filename_component(file "${BM64_PATCH_ROOT}/runtime-patches/${patch}" ABSOLUTE)
    get_filename_component(dir "${BM64_PATCH_ROOT}/${dir}" ABSOLUTE)
    execute_process(COMMAND git apply --reverse --check --ignore-whitespace "${file}"
        WORKING_DIRECTORY "${dir}" RESULT_VARIABLE applied OUTPUT_QUIET ERROR_QUIET)
    if (applied EQUAL 0)
        return()
    endif()
    execute_process(COMMAND git apply --ignore-whitespace --whitespace=nowarn "${file}"
        WORKING_DIRECTORY "${dir}" RESULT_VARIABLE result ERROR_VARIABLE error)
    if (NOT result EQUAL 0)
        message(FATAL_ERROR "runtime-patches/${patch} does not apply to ${dir}:\n${error}")
    endif()
    message(STATUS "Applied runtime-patches/${patch}")
endfunction()

bm64_apply_patch(rt64-stereo-and-texture-packs.patch lib/rt64)
bm64_apply_patch(plume-1-image-to-buffer-readback.patch lib/rt64/src/contrib/plume)
bm64_apply_patch(RecompFrontend-stereo-and-texture-packs.patch lib/RecompFrontend)
bm64_apply_patch(N64ModernRuntime-save-states.patch N64ModernRuntime)
