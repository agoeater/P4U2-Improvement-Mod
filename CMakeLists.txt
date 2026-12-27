cmake_minimum_required(VERSION 3.20)
project(p4u2_improvement_mod CXX)
if(WIN32)
  enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Visual C++ の再頒布パッケージが無くても動くよう、実行時ライブラリを静的に組み込む
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
  add_compile_options(/MP /utf-8 /W4 /permissive- /EHsc)
  add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE)
endif()

# Windows に依存しない中核（Linux でもテストできる）
add_library(p4im_core STATIC
  src/core/config.cpp
  src/core/defaults.cpp
  src/core/i18n.cpp
  src/core/i18n_table.cpp
  src/core/sigscan.cpp
  src/core/mode_gate.cpp
  src/core/net_meter.cpp
  src/core/perf_log.cpp
  src/core/online.cpp
  src/core/flow_log.cpp
  src/core/share.cpp
  src/core/net_delay.cpp
  src/core/train_set.cpp
  src/core/auto_login.cpp
  src/core/rank_entry.cpp
  src/core/join_notice.cpp
  src/core/room_mods.cpp
  src/core/rematch.cpp
  src/core/bgm_pack.cpp
  src/core/music_files.cpp
  src/core/hitbox.cpp
  src/core/frame_meter.cpp
  src/core/game_layout.cpp
  src/core/controller.cpp
  src/core/controller_tools.cpp
  src/core/recording.cpp
  src/core/input_log.cpp
  src/core/controller_replay.cpp
  src/core/controller_color.cpp
  src/core/controller_share.cpp
  src/core/controller_update.cpp
  src/core/update.cpp
  src/core/color_edit.cpp
  src/core/state_save.cpp
  src/core/dummy_action.cpp
  src/core/dummy_menu.cpp
  src/core/scene_control.cpp
  src/core/palette_file.cpp
  src/core/preview.cpp
  src/core/preview_make.cpp
)

# 単体テスト
add_executable(test_core tests/test_core.cpp)
target_link_libraries(test_core PRIVATE p4im_core)
target_compile_definitions(test_core PRIVATE P4IM_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
enable_testing()
add_test(NAME core COMMAND test_core)

if(WIN32)
  # ゲームフォルダに置く d3d9.dll（代理）
  add_library(p4im_d3d9 SHARED
    src/win/proxy.cpp
    src/win/hooks.cpp
    src/win/log.cpp
    src/win/memory.cpp
    src/win/overlay.cpp
    src/win/ui.cpp
    src/win/input.cpp
    src/win/pad.cpp
    src/win/restart.cpp
    src/win/updater.cpp
    src/win/game_files.cpp
    src/win/jukebox.cpp
    src/win/room_ready.cpp
    src/win/crash_note.cpp
    src/win/train_hook.cpp
    src/win/steam_net.cpp
    src/win/music_decode.cpp
    src/win/music_picker.cpp
    src/win/preview_build.cpp
    src/win/mod.cpp
    src/win/version.rc
    src/win/d3d9.def
  )
  target_link_libraries(p4im_d3d9 PRIVATE p4im_core gdi32 user32 shell32 ole32 mfuuid)
  set_target_properties(p4im_d3d9 PROPERTIES OUTPUT_NAME d3d9 PREFIX "")

  # 画面の見た目を、ゲームを起動せずに画像で確かめる道具（ふだんは作らない）
  add_executable(ui_preview EXCLUDE_FROM_ALL tools/ui_preview.cpp src/win/overlay.cpp src/win/ui.cpp src/win/log.cpp)
  target_link_libraries(ui_preview PRIVATE p4im_core gdi32 user32 d3d9)
  # 曲の取り込み（読み取りと組み立て）を、ゲームを起動せずに確かめる道具（ふだんは作らない）
  add_executable(music_probe EXCLUDE_FROM_ALL tools/music_probe.cpp src/win/music_decode.cpp src/win/music_picker.cpp)
  target_link_libraries(music_probe PRIVATE p4im_core ole32 shell32 user32 mfuuid mf mfplat mfreadwrite)
  # 新しい版の確認を、ゲームを起動せずに確かめる道具（ふだんは作らない）
  add_executable(update_probe EXCLUDE_FROM_ALL tools/update_probe.cpp src/win/updater.cpp)
  target_link_libraries(update_probe PRIVATE p4im_core ole32 shell32 user32)
  # 隣に mod の d3d9.dll があると、そちらを読んでしまうので別のフォルダに出す
  set_target_properties(ui_preview PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/preview")
endif()
