if(NOT DEFINED TINYUSB_SOURCE_DIR)
    message(FATAL_ERROR "TINYUSB_SOURCE_DIR is required")
endif()

if(NOT DEFINED TINYUSB_PATCH_DIR)
    message(FATAL_ERROR "TINYUSB_PATCH_DIR is required")
endif()

find_package(Git REQUIRED)

# 0001は機能修正のため常に適用。0002/0003はIssue #15診断用で MGA_DIAG=ON のときだけ適用する
set(TINYUSB_PATCHES
    "${TINYUSB_PATCH_DIR}/0001-usbd-event-queue-recovery.patch"
)
if(MGA_DIAG)
    list(APPEND TINYUSB_PATCHES
        "${TINYUSB_PATCH_DIR}/0002-issue15-diagnostics.patch"
        "${TINYUSB_PATCH_DIR}/0003-issue15-completion-trace.patch"
    )
    set(PATCHSET_ID "MGA_DIAG=ON")
else()
    set(PATCHSET_ID "MGA_DIAG=OFF")
endif()
set(PATCHSET_STAMP "${TINYUSB_SOURCE_DIR}/.mga-patchset")

# 判定用のgit applyはGitリポジトリ外で実行する。
# リポジトリ内のサブディレクトリで実行すると、git applyは対象パスを無視して成功(exit 0)を返すため、
# 未適用でも「適用済み」と誤判定する。GIT_CEILING_DIRECTORIESで親方向のリポジトリ探索を止める。
get_filename_component(DEPS_DIR "${TINYUSB_SOURCE_DIR}" DIRECTORY)
set(CHECK_DIR "${DEPS_DIR}/tinyusb-patch-check")

function(mga_git_apply_in_check_dir RESULT_VAR)
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${DEPS_DIR}"
                "${GIT_EXECUTABLE}" apply --verbose ${ARGN}
        WORKING_DIRECTORY "${CHECK_DIR}"
        RESULT_VARIABLE APPLY_RESULT
        OUTPUT_VARIABLE APPLY_OUT
        ERROR_VARIABLE APPLY_ERR
    )
    # 念のため、パス無視(Skipped patch)を成功扱いにしない
    if(APPLY_RESULT EQUAL 0 AND "${APPLY_OUT}${APPLY_ERR}" MATCHES "Skipped patch")
        set(APPLY_RESULT 1)
    endif()
    set(${RESULT_VAR} ${APPLY_RESULT} PARENT_SCOPE)
endfunction()

# 後続の診断パッチは先行パッチの前後行を変えるため、まず選択したパッチ列全体を逆順に外せるか確認する
set(REVERSE_PATCHES ${TINYUSB_PATCHES})
list(REVERSE REVERSE_PATCHES)
file(REMOVE_RECURSE "${CHECK_DIR}")
file(MAKE_DIRECTORY "${CHECK_DIR}/src/device")
configure_file("${TINYUSB_SOURCE_DIR}/src/device/usbd.c" "${CHECK_DIR}/src/device/usbd.c" COPYONLY)
set(SERIES_PRESENT TRUE)
foreach(PATCH_FILE IN LISTS REVERSE_PATCHES)
    mga_git_apply_in_check_dir(REVERSE_RESULT --reverse "${PATCH_FILE}")
    if(NOT REVERSE_RESULT EQUAL 0)
        set(SERIES_PRESENT FALSE)
        break()
    endif()
endforeach()
# 逆適用後のファイルが未改変のTinyUSBと一致することも確認する(選択外の診断パッチが残っていないこと)
if(SERIES_PRESENT)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" show HEAD:src/device/usbd.c
        WORKING_DIRECTORY "${TINYUSB_SOURCE_DIR}"
        OUTPUT_FILE "${CHECK_DIR}/usbd.orig.c"
        RESULT_VARIABLE SHOW_RESULT
    )
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E compare_files --ignore-eol "${CHECK_DIR}/src/device/usbd.c" "${CHECK_DIR}/usbd.orig.c"
        RESULT_VARIABLE COMPARE_RESULT
    )
    if(NOT SHOW_RESULT EQUAL 0 OR NOT COMPARE_RESULT EQUAL 0)
        message(FATAL_ERROR "TinyUSB source contains patches other than the selected set (${PATCHSET_ID}). "
                            "Delete ${DEPS_DIR}/tinyusb_021-* and reconfigure.")
    endif()
endif()
file(REMOVE_RECURSE "${CHECK_DIR}")

if(NOT SERIES_PRESENT)
    foreach(PATCH_FILE IN LISTS TINYUSB_PATCHES)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" apply --check "${PATCH_FILE}"
            WORKING_DIRECTORY "${TINYUSB_SOURCE_DIR}"
            RESULT_VARIABLE APPLY_CHECK_RESULT
            OUTPUT_QUIET
            ERROR_QUIET
        )

        if(APPLY_CHECK_RESULT EQUAL 0)
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" apply "${PATCH_FILE}"
                WORKING_DIRECTORY "${TINYUSB_SOURCE_DIR}"
                RESULT_VARIABLE APPLY_RESULT
            )
            if(NOT APPLY_RESULT EQUAL 0)
                message(FATAL_ERROR "Failed to apply TinyUSB patch: ${PATCH_FILE}")
            endif()
            message(STATUS "Applied TinyUSB patch: ${PATCH_FILE}")
        else()
            message(FATAL_ERROR "TinyUSB patch cannot be applied (${PATCHSET_ID}): ${PATCH_FILE}. "
                                "If the patch set was changed, delete ${DEPS_DIR}/tinyusb_021-* and reconfigure.")
        endif()
    endforeach()
endif()

# 適用したパッチ列をスタンプとして残し、CMakeLists.txt側で MGA_DIAG 設定との不一致を検出する
file(WRITE "${PATCHSET_STAMP}" "${PATCHSET_ID}\n")
