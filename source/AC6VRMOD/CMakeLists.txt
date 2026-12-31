cmake_minimum_required(VERSION 3.20)
project(AC6VR VERSION 0.1.0 LANGUAGES C CXX)
# The C++ runtime is part of the DLLs. A msvcp140.dll older than the compiler (14.36 and before) crashes in std::mutex,
# and which one the PC has is not ours to say. Before the add_subdirectory lines: the loader and minhook have to agree.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Use MSVC x64")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Until 41s the cache's empty CMAKE_CXX_FLAGS_RELEASE left everything unoptimized, the shipped files too.
# The tests are built the same way as what they check. No NDEBUG: assert stays.
add_compile_options($<$<CONFIG:Release>:/O2>)
set(REF_DIR "${CMAKE_CURRENT_SOURCE_DIR}/参考" CACHE PATH "Root of local reference checkouts")
# Local captures under offline/ (the working tree). A staged source copy
# (build/stage-src, LIVE_HOWTO) builds with this pointing at the working tree.
set(AC6VR_DATA_ROOT "${CMAKE_CURRENT_SOURCE_DIR}" CACHE PATH "Folder that holds offline/addons captures")
set(XR_SDK "${REF_DIR}/OpenXR-SDK" CACHE PATH "OpenXR SDK 1.1.63")
option(AC6VR_PLUGIN "Build the experimental offline game add-on" ON)
set(ER "${REF_DIR}/EldenringVR/src/ervr")
if(NOT EXISTS "${XR_SDK}/include/openxr/openxr.h")
  message(FATAL_ERROR "Set XR_SDK to an OpenXR-SDK checkout")
endif()
enable_testing()
# Upstream's midhook.cpp stops the other threads and then allocates (a stopped one may hold the heap's lock), and a
# thread stopped inside the bytes being replaced would go on in the middle of the new jump.
file(READ "${ER}/midhook.cpp" MIDHOOK)
string(REPLACE "    SuspendGuard() {" "    SuspendGuard(const uint8_t* at, size_t length) {\n        threads.reserve(4096);" MIDHOOK "${MIDHOOK}")
string(REPLACE "OpenThread(THREAD_SUSPEND_RESUME," "OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT," MIDHOOK "${MIDHOOK}")
string(REPLACE "if (h) { SuspendThread(h); threads.push_back(h); }" [=[if (!h) continue;
            for (int tries = 0; SuspendThread(h) != DWORD(-1); ++tries) {
                CONTEXT c{}; c.ContextFlags = CONTEXT_CONTROL;   // asking for it also waits until the thread has stopped
                if (!GetThreadContext(h, &c) || c.Rip <= (DWORD64)at || c.Rip >= (DWORD64)at + length || tries >= 200) break;
                ResumeThread(h);
                Sleep(tries < 50 ? 0 : 1);
            }
            threads.push_back(h);]=] MIDHOOK "${MIDHOOK}")
string(REGEX REPLACE "(h->stubSize = stubSize;.*)SuspendGuard guard;(.*)SuspendGuard guard;" "\\1SuspendGuard guard(target, stolen);\\2SuspendGuard guard(h->target, h->stolen);" MIDHOOK "${MIDHOOK}")
foreach(_part "threads.reserve" "THREAD_GET_CONTEXT" "GetThreadContext\\(h" "guard\\(target, stolen\\)" "guard\\(h->target, h->stolen\\)")
  if(NOT MIDHOOK MATCHES "${_part}")
    message(FATAL_ERROR "Unexpected ERVR midhook revision: ${_part}")
  endif()
endforeach()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ac6_midhook.cpp" CONTENT "@MIDHOOK@" @ONLY)
set(MIDHOOK_CPP "${CMAKE_CURRENT_BINARY_DIR}/ac6_midhook.cpp")
add_custom_target(offline_checks)
function(ac6_offline_test name target)
  add_dependencies(offline_checks ${target})
  if("${ARGV2}" STREQUAL "NEW_SCRATCH")
    # Allocate a fresh relative output path at test time, even on CTest retries.
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/run-scratch.cmake" CONTENT [=[
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef id)
if(DEFINED fixture AND NOT fixture STREQUAL "")
  execute_process(COMMAND "${exe}" "${fixture}" "${test}/${id}" ${part} COMMAND_ERROR_IS_FATAL ANY)
else()
  execute_process(COMMAND "${exe}" "${test}/${id}" COMMAND_ERROR_IS_FATAL ANY)
endif()
]=] @ONLY)
    add_test(NAME ${name} COMMAND "${CMAKE_COMMAND}" "-Dexe=$<TARGET_FILE:${target}>" "-Dtest=${name}"
             "-Dfixture=${ARGV3}" "-Dpart=${ARGV4}" -P "${CMAKE_CURRENT_BINARY_DIR}/run-scratch.cmake")
  else()
    add_test(NAME ${name} COMMAND ${target} ${ARGN})
  endif()
  set_tests_properties(${name} PROPERTIES LABELS offline TIMEOUT 900)
endfunction()
function(ac6_cpu_test name)
  add_executable(${name}_test tests/${name}.cpp)
  target_include_directories(${name}_test PRIVATE src "${XR_SDK}/include")
  target_compile_options(${name}_test PRIVATE /utf-8 /W4 /EHsc)
  ac6_offline_test(${name} ${name}_test ${ARGN})
endfunction()
ac6_cpu_test(stereo)
ac6_cpu_test(crash_note)
target_compile_definitions(crash_note_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(elbow_clear "${AC6VR_DATA_ROOT}/offline/addons/pilot.ac6mesh" "${AC6VR_DATA_ROOT}/offline/addons/cockpit.ac6mesh")
target_include_directories(elbow_clear_test PRIVATE tools)
target_compile_definitions(elbow_clear_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(panel_reboot)
ac6_cpu_test(cabin_down)
ac6_cpu_test(input_rest)
target_compile_definitions(input_rest_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(start_labels)
target_compile_definitions(start_labels_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(switch_feel)
ac6_cpu_test(detach_words)
target_compile_definitions(detach_words_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(circle_turn)
target_compile_definitions(circle_turn_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(ally_button)
target_include_directories(ally_button_test PRIVATE "${ER}")
target_compile_definitions(ally_button_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(ally_button_test PRIVATE d3d12 d3dcompiler gdi32)
ac6_cpu_test(coop_line)
target_include_directories(coop_line_test PRIVATE "${ER}")
target_compile_definitions(coop_line_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(coop_line_test PRIVATE d3d12 dxgi d3dcompiler gdi32)
ac6_cpu_test(fit_projection)
ac6_cpu_test(marker_distance)
ac6_cpu_test(body_feed)
ac6_cpu_test(ac6_body)
target_compile_definitions(ac6_body_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(ac6_scene)
target_compile_definitions(ac6_scene_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(scene_copy)
target_compile_definitions(scene_copy_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(present_core)
target_compile_definitions(present_core_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(slow_motion)
target_compile_definitions(slow_motion_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(body_adapter)
ac6_cpu_test(actor_identity)
ac6_cpu_test(ac6_downed)
ac6_cpu_test(view_timing)
ac6_cpu_test(seat_view_evidence NEW_SCRATCH)
target_compile_definitions(seat_view_evidence_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(seat_view_evidence_test PRIVATE /UNDEBUG)
ac6_cpu_test(scene_audit NEW_SCRATCH)
target_include_directories(scene_audit_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REF_DIR}/reshade/include" "${ER}" "${REF_DIR}/minhook/include")
target_compile_definitions(scene_audit_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(scene_audit_test PRIVATE /UNDEBUG)
ac6_cpu_test(seat_control)
target_compile_definitions(seat_control_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(seat_control_test PRIVATE /UNDEBUG)
ac6_cpu_test(seat_heading)
target_compile_definitions(seat_heading_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(seat_heading_test PRIVATE /UNDEBUG)
ac6_cpu_test(training_view)
ac6_cpu_test(glove_fingers)
ac6_cpu_test(hand_hold)
ac6_cpu_test(low_pad)
target_compile_definitions(low_pad_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(low_pad_test PRIVATE /UNDEBUG)
ac6_cpu_test(training_mount_trial)
target_compile_definitions(training_mount_trial_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(core_training_mount)
target_compile_definitions(core_training_mount_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(seat_hud_turn)
target_compile_definitions(seat_hud_turn_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(seat_hud_turn_test PRIVATE /UNDEBUG)
ac6_cpu_test(coop_gesture)
target_compile_definitions(coop_gesture_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(coop_gesture_test PRIVATE /UNDEBUG)
ac6_cpu_test(garage_confirm_settle)
target_compile_definitions(garage_confirm_settle_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(garage_confirm_settle_test PRIVATE /UNDEBUG)
ac6_cpu_test(memory_hold)
target_compile_options(memory_hold_test PRIVATE /UNDEBUG)
ac6_cpu_test(coop_owner30)
target_compile_definitions(coop_owner30_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(coop_owner30_test PRIVATE /UNDEBUG)
ac6_cpu_test(ac_test_strafe)
ac6_cpu_test(ac_test_present_cost NEW_SCRATCH)
ac6_cpu_test(ac_test_solo_survey)
target_compile_definitions(ac_test_present_cost_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(ac_test_strafe_test PRIVATE /UNDEBUG)
target_compile_definitions(ac_test_strafe_test PRIVATE _CRT_SECURE_NO_WARNINGS)
# The calibration test drives the trial from within assert expressions.
target_compile_options(training_view_test PRIVATE /UNDEBUG)
ac6_cpu_test(core_b5_domain)
ac6_cpu_test(core_rig_links)
target_compile_definitions(core_rig_links_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(voice)
target_compile_definitions(voice_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(voice_tally)
target_compile_definitions(voice_tally_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(voice_even)
ac6_cpu_test(voice_echo)
ac6_cpu_test(voice_clean)
target_compile_definitions(voice_clean_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(voice_even_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(voice_loudness)
target_compile_definitions(voice_loudness_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(voice_worker)
target_compile_definitions(voice_worker_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_offline_test(voice_recovery_counter voice_worker_test --counter)
ac6_cpu_test(voice_lamps25 "${CMAKE_CURRENT_BINARY_DIR}/voice-lamps25.csv")
target_compile_definitions(voice_lamps25_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(voice_lamps25_test PRIVATE /UNDEBUG)
ac6_cpu_test(ac_test_part_lag)
target_include_directories(ac_test_part_lag_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REF_DIR}/reshade/include" "${ER}" "${REF_DIR}/minhook/include")
target_compile_definitions(ac_test_part_lag_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(ac_test_part_lag_test PRIVATE /UNDEBUG)
ac6_cpu_test(b8_availability NEW_SCRATCH)
target_include_directories(b8_availability_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REF_DIR}/reshade/include" "${ER}" "${REF_DIR}/minhook/include")
target_compile_definitions(b8_availability_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(b8_availability_test PRIVATE /UNDEBUG)
ac6_cpu_test(depth_clock NEW_SCRATCH)
target_include_directories(depth_clock_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REF_DIR}/reshade/include" "${ER}" "${REF_DIR}/minhook/include")
target_compile_definitions(depth_clock_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(depth_clock_test PRIVATE /UNDEBUG)
ac6_cpu_test(draw_probe NEW_SCRATCH)
target_include_directories(draw_probe_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REF_DIR}/reshade/include" "${ER}" "${REF_DIR}/minhook/include")
target_compile_definitions(draw_probe_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(draw_probe_test PRIVATE /UNDEBUG)
ac6_cpu_test(core_part_shape)
target_include_directories(core_part_shape_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REF_DIR}/reshade/include" "${ER}" "${REF_DIR}/minhook/include")
target_compile_definitions(core_part_shape_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
target_compile_options(core_part_shape_test PRIVATE /UNDEBUG)
ac6_cpu_test(voice_sortie)
target_compile_definitions(voice_sortie_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# The own row of the lobby on the disk, and the lamp of the microphone (docs/voice_lobby.md).
ac6_cpu_test(voice_memory "${CMAKE_CURRENT_BINARY_DIR}")
ac6_cpu_test(voice_friends "${CMAKE_CURRENT_BINARY_DIR}")
ac6_cpu_test(voice_mark)
target_include_directories(voice_mark_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(voice_mark_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_link_libraries(voice_mark_test PRIVATE d3d12 dxgi dxguid d3dcompiler gdi32 user32)
# Both radio tests supply synthetic audio. The backend test replaces WinMM
# and Steam calls in its own translation unit.
foreach(_radio IN ITEMS voice_load voice_backends voice_lobby)
  ac6_cpu_test(${_radio})
  target_compile_definitions(${_radio}_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endforeach()
# Two minutes in real time, up to six on a PC that is busy.
set_tests_properties(voice_lobby PROPERTIES TIMEOUT 900)
ac6_cpu_test(coop_streams)
ac6_cpu_test(coop_control)
target_compile_definitions(coop_control_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(coop_streams_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(controls_regression)
ac6_cpu_test(locomotion)
target_compile_definitions(locomotion_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(pad_plan)
ac6_cpu_test(locomotion_strafe)
target_sources(locomotion_strafe_test PRIVATE "${MIDHOOK_CPP}" "${ER}/log.cpp")
target_include_directories(locomotion_strafe_test PRIVATE "${ER}" "${REF_DIR}/minhook/src/hde")
target_compile_definitions(locomotion_strafe_test PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(locomotion_strafe_test PRIVATE minhook)
ac6_cpu_test(midhook_safe)
target_sources(midhook_safe_test PRIVATE "${MIDHOOK_CPP}" "${ER}/log.cpp")
target_include_directories(midhook_safe_test PRIVATE "${ER}" "${REF_DIR}/minhook/src/hde")
target_compile_definitions(midhook_safe_test PRIVATE NOMINMAX _CRT_SECURE_NO_WARNINGS)
target_link_libraries(midhook_safe_test PRIVATE minhook)
ac6_cpu_test(ac6_action)
ac6_cpu_test(aim_level)
ac6_cpu_test(mouse_rest)
target_compile_definitions(aim_level_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(ac6_vitals)
ac6_cpu_test(cockpit_spark_fx)
ac6_cpu_test(cabin_glitch)
ac6_cpu_test(cabin_spark_sound)
target_compile_definitions(cabin_spark_sound_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(coop_invite)
add_executable(coop_invite_steam_test tests/coop_invite_steam_test.cpp src/coop_invite_steam.cpp)
target_include_directories(coop_invite_steam_test PRIVATE src)
target_compile_options(coop_invite_steam_test PRIVATE /utf-8 /W4 /EHsc)
target_compile_definitions(coop_invite_steam_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_offline_test(coop_invite_steam coop_invite_steam_test)
foreach(_invite IN ITEMS coop_garage_row coop_garage_invite coop_steam_invitation)
  ac6_cpu_test(${_invite})
endforeach()
target_compile_definitions(coop_steam_invitation_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_sources(coop_steam_invitation_test PRIVATE src/coop_invite_steam.cpp)
ac6_cpu_test(coop_menu)
ac6_cpu_test(coop_menu_prep)
target_compile_definitions(coop_menu_prep_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(coop_mission)
ac6_cpu_test(coop_mission_disconnect)
target_compile_options(coop_mission_disconnect_test PRIVATE /UNDEBUG)
ac6_cpu_test(pilot_motion)
ac6_cpu_test(hand_reach)
ac6_cpu_test(deck_knees)
ac6_cpu_test(stick_modes)
ac6_cpu_test(choice_pad)
ac6_cpu_test(unseen_hand)
ac6_cpu_test(stick_hold)
ac6_cpu_test(stick_tilt)
ac6_cpu_test(hand_replay)   # hands.tsv of a headset session, written and played again
target_compile_definitions(hand_replay_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(grip_storm)
target_compile_definitions(grip_storm_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(click_sound)
target_compile_definitions(click_sound_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(haptics)
target_compile_definitions(haptics_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(TEST haptics)
  set_tests_properties(haptics PROPERTIES RUN_SERIAL TRUE) # its guard goes by the clock
endif()
target_compile_definitions(unseen_hand_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(stick_hold_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(stick_tilt_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(choice_pad_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(stick_modes_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(control_stick "${CMAKE_CURRENT_BINARY_DIR}/control-stick.txt")
target_compile_definitions(control_stick_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# Only for tools/prepare_stick.py.
foreach(_tool stick_bake stick_field)
  add_executable(${_tool} EXCLUDE_FROM_ALL tools/stick/${_tool}.cpp)
  target_include_directories(${_tool} PRIVATE tools src "${XR_SDK}/include")
  target_compile_definitions(${_tool} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_compile_options(${_tool} PRIVATE /utf-8 /EHsc)
endforeach()
ac6_cpu_test(pilot_follow)
ac6_cpu_test(pilot_wrist "pilot-wrist.txt")
ac6_cpu_test(draw_order)
target_compile_definitions(draw_order_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(xr_layers)
ac6_cpu_test(xr_pace)
target_compile_definitions(xr_pace_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(steam_wait)
ac6_cpu_test(steam_smoothing)
target_compile_definitions(steam_smoothing_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(xr_pace_stuck)
target_compile_definitions(xr_pace_stuck_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(xr_pace_stuck_test PRIVATE "${ER}")
target_sources(xr_pace_stuck_test PRIVATE "${ER}/log.cpp")
target_link_libraries(xr_pace_stuck_test PRIVATE d3d12 dxgi)
ac6_cpu_test(ac6_arms)
target_compile_definitions(ac6_arms_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(weapon_hold)
target_compile_definitions(weapon_hold_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(gpu_wait)
target_compile_definitions(gpu_wait_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(gpu_wait_test PRIVATE d3d12 dxgi)
ac6_cpu_test(arm_trace)
target_compile_definitions(arm_trace_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(cockpit_combined)
target_compile_definitions(cockpit_combined_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(trace_dial "${AC6VR_DATA_ROOT}/offline/addons/cockpit.ac6mesh")
target_include_directories(trace_dial_test PRIVATE "${ER}")
target_compile_definitions(trace_dial_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(trace_dial_test PRIVATE d3d12 d3dcompiler gdi32)
ac6_cpu_test(finger_push)
target_include_directories(finger_push_test PRIVATE "${ER}")
target_compile_definitions(finger_push_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(finger_push_test PRIVATE d3d12 d3dcompiler gdi32)
ac6_cpu_test(cap_stay)
target_include_directories(cap_stay_test PRIVATE "${ER}")
target_compile_definitions(cap_stay_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(cap_stay_test PRIVATE d3d12 d3dcompiler gdi32)
ac6_cpu_test(panel_buttons)
target_include_directories(panel_buttons_test PRIVATE "${ER}")
target_compile_definitions(panel_buttons_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(panel_buttons_test PRIVATE d3d12 d3dcompiler gdi32)
ac6_cpu_test(lever_detach)
target_compile_definitions(lever_detach_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(stick_keys)
target_compile_definitions(stick_keys_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(lever_feel)
target_compile_definitions(lever_feel_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(lever_walk)
target_compile_definitions(lever_walk_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(lever_angle)
target_compile_definitions(lever_angle_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(grip_pick)
ac6_cpu_test(finger_point)
ac6_cpu_test(stick_glove "${AC6VR_DATA_ROOT}/offline/addons/stick.ac6mesh")
target_compile_definitions(stick_glove_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(grip_pick_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(finger_point_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(pitch_lever)
ac6_cpu_test(deck_slide)
target_include_directories(pitch_lever_test PRIVATE "${ER}")
target_compile_definitions(pitch_lever_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(deck_slide_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(pitch_lever_test PRIVATE d3d12 d3dcompiler gdi32)
ac6_cpu_test(master_volume "${AC6VR_DATA_ROOT}/offline/addons/cockpit.ac6mesh" "${CMAKE_BINARY_DIR}/master_volume")
target_include_directories(master_volume_test PRIVATE "${ER}")
target_compile_definitions(master_volume_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# DISPLAY below the centre display: what pushes it, its mesh, its setting.
ac6_cpu_test(display_switch "${AC6VR_DATA_ROOT}/offline/addons/cockpit.ac6mesh")
ac6_cpu_test(lever_lock "${AC6VR_DATA_ROOT}/offline/addons/cockpit.ac6mesh")
target_include_directories(lever_lock_test PRIVATE "${ER}")
target_compile_definitions(lever_lock_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(desk_keys "${AC6VR_DATA_ROOT}/offline/addons/cockpit.ac6mesh")
target_include_directories(desk_keys_test PRIVATE "${ER}")
target_compile_definitions(desk_keys_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(sense_switches "${AC6VR_DATA_ROOT}/offline/addons/cockpit.ac6mesh")
target_include_directories(sense_switches_test PRIVATE "${ER}")
target_compile_definitions(sense_switches_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(option_pad)
target_include_directories(option_pad_test PRIVATE "${ER}")
target_compile_definitions(option_pad_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(option_pad_test PRIVATE d3d12 d3dcompiler gdi32)
ac6_cpu_test(input_transitions)
target_compile_definitions(input_transitions_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# The VR pad in the game's Steam Input: a stand-in for Steam and for the game's device (ws-cabin).
ac6_cpu_test(steam_pad)
target_compile_definitions(steam_pad_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# Whose turn it is, the hands' or a gamepad's that is plugged in as well (ws-desktop).
ac6_cpu_test(pad_turn)
target_compile_definitions(pad_turn_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# Seat ejection handle, starter lamp, emergency camera, REBOOT STANDBY (ws-cabin).
ac6_cpu_test(cabin_reboot)
target_compile_definitions(cabin_reboot_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# Seat position lever, limits, ring, pilot on the moved seat, settings file (ws-cabin).
ac6_cpu_test(seat_home NEW_SCRATCH)
ac6_cpu_test(head_room)
target_compile_definitions(seat_home_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# AP half on restart and NoDead hold, against a fake process (ws-cabin).
foreach(_squad IN ITEMS coop_lobby_room coop_lobby_panel coop_lobby_draw coop_lobby_hand coop_squad_rows coop_squad_steam coop_partner_stream coop_partner_arms coop_squadron coop_squad_down coop_voice_air coop_foes_native coop_partner_native coop_partner_posture coop_partner_sight coop_down_native coop_sortie_native coop_foes_shared coop_foes_shield coop_mission_news coop_skip coop_catch_up coop_catch_up_native coop_two_pcs coop_foes_link coop_foes_squad coop_origin world_origin ally_lock coop_partner_aim coop_friendly_fire coop_scale coop_story coop_fighters coop_partner_wreck friend_tags coop_down_sorties coop_down_pcs coop_foes_mind coop_partner_stores coop_partner_stun coop_worm coop_foes_form coop_foes_boss coop_foes_reaction coop_strain coop_foes_lead coop_foes_lead_line coop_foes_flown coop_foes_places coop_map_scene coop_numbers coop_start_aside coop_start_wait coop_start_gate coop_disband coop_first coop_campaign coop_story_evening coop_far_friends coop_wipe)
    ac6_cpu_test(${_squad})
    target_compile_definitions(${_squad}_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endforeach()
# Speaks and listens in real time: half a minute alone, up to a minute and a half on a busy PC.
set_tests_properties(coop_voice_air PROPERTIES TIMEOUT 900)
foreach(_squad IN ITEMS coop_squad_steam coop_two_pcs coop_foes_squad coop_down_pcs coop_origin coop_campaign coop_story_evening coop_far_friends)
    target_sources(${_squad}_test PRIVATE src/coop_invite_steam.cpp)
    target_link_libraries(${_squad}_test PRIVATE user32)
endforeach()
set_tests_properties(coop_down_pcs coop_far_friends PROPERTIES TIMEOUT 180)
set_tests_properties(coop_campaign PROPERTIES TIMEOUT 300)
set_tests_properties(coop_story_evening PROPERTIES TIMEOUT 120)
ac6_cpu_test(coop_revive_memory)
target_compile_definitions(coop_revive_memory_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
set(_cockpit_mesh "${AC6VR_DATA_ROOT}/offline/addons/cockpit.ac6mesh")
if(EXISTS "${_cockpit_mesh}")
  ac6_cpu_test(cockpit_sparks "${_cockpit_mesh}")
  ac6_cpu_test(cabin_damage "${_cockpit_mesh}")
  target_compile_definitions(cabin_damage_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  ac6_cpu_test(scan_cases "${_cockpit_mesh}")
  ac6_cpu_test(panel_print "${_cockpit_mesh}")
  ac6_cpu_test(cabin_sharp "${_cockpit_mesh}")
  ac6_cpu_test(hand_stop "${_cockpit_mesh}")
  ac6_cpu_test(drawn_push "${_cockpit_mesh}")
  target_include_directories(drawn_push_test PRIVATE "${ER}")
  target_compile_definitions(drawn_push_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(drawn_push_test PRIVATE d3d12 d3dcompiler gdi32)
  ac6_cpu_test(push_lost "${_cockpit_mesh}")
  target_include_directories(push_lost_test PRIVATE "${ER}")
  target_compile_definitions(push_lost_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(push_lost_test PRIVATE d3d12 d3dcompiler gdi32)
  ac6_cpu_test(push_leap "${_cockpit_mesh}")
  target_include_directories(push_leap_test PRIVATE "${ER}")
  target_compile_definitions(push_leap_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(push_leap_test PRIVATE d3d12 d3dcompiler gdi32)
  ac6_cpu_test(push_again "${_cockpit_mesh}")
  target_include_directories(push_again_test PRIVATE "${ER}")
  target_compile_definitions(push_again_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(push_again_test PRIVATE d3d12 d3dcompiler gdi32)
  ac6_cpu_test(drawn_purge "${_cockpit_mesh}")
  target_include_directories(drawn_purge_test PRIVATE "${ER}")
  target_compile_definitions(drawn_purge_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  target_link_libraries(drawn_purge_test PRIVATE d3d12 d3dcompiler gdi32)
else()
  message(STATUS "Skipping cockpit_sparks and cabin_damage: missing ${_cockpit_mesh}")
  ac6_cpu_test(scan_cases)
  ac6_cpu_test(panel_print)
  ac6_cpu_test(cabin_sharp)
  ac6_cpu_test(hand_stop)
endif()
target_compile_definitions(hand_stop_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(panel_print_test PRIVATE "${ER}")
target_compile_definitions(panel_print_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(panel_print_test PRIVATE d3d12 d3dcompiler gdi32)
target_compile_definitions(cabin_sharp_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(cabin_sharp_test PRIVATE d3d11 d3dcompiler)
target_compile_definitions(scan_cases_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN AC6VR_SCAN_CONNECTED)
ac6_cpu_test(hud_probe)
target_compile_definitions(hud_probe_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(hud_draw_probe)
ac6_cpu_test(garage_hud_capture)
target_include_directories(garage_hud_capture_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${REF_DIR}/reshade/include" "${ER}" "${REF_DIR}/minhook/include" "${REF_DIR}/minhook/src/hde")
target_compile_definitions(garage_hud_capture_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(garage_hud_capture_test PRIVATE /UNDEBUG)
target_include_directories(hud_draw_probe_test PRIVATE "${REF_DIR}/reshade/include" "${ER}")
target_compile_definitions(hud_draw_probe_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
add_executable(hud_delta_test tests/hud_delta.cpp)
target_include_directories(hud_delta_test PRIVATE src)
target_compile_definitions(hud_delta_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_compile_options(hud_delta_test PRIVATE /utf-8 /W4 /EHsc /UNDEBUG)
target_link_libraries(hud_delta_test PRIVATE d3dcompiler d3d12 dxgi)
ac6_offline_test(hud_delta hud_delta_test)
ac6_offline_test(hud_delta_joint hud_delta_test --joint)

# Replay local captures only when the complete set is available.
get_filename_component(_recordings "${CMAKE_CURRENT_SOURCE_DIR}/../../Enshrouded/vrmod/test_env" ABSOLUTE)
set(AC6VR_CAMERA_RECORDINGS "${_recordings}" CACHE PATH "Directory of six recorded camera traces")
set(_camera_ready TRUE)
foreach(trace IN ITEMS static-real-optics-1963 real-head-optics-1963 tracking-recovery
                       yaw-turn-pose-1280x1440 head-turn-pose-20261111 runtime-loss)
  if(NOT EXISTS "${AC6VR_CAMERA_RECORDINGS}/world-${trace}.csv")
    set(_camera_ready FALSE)
  endif()
endforeach()
if(_camera_ready)
  ac6_cpu_test(camera_recovery "${AC6VR_CAMERA_RECORDINGS}" "camera-recovery.csv")
else()
  message(STATUS "Skipping camera_recovery: incomplete AC6VR_CAMERA_RECORDINGS")
endif()

# The in-memory WARP path also runs with the add-on disabled. Local
# measurement replays are additional checks, never prerequisites.
add_executable(gauge_instruments_warp_test tests/gauge_instruments_warp.cpp)
target_include_directories(gauge_instruments_warp_test PRIVATE src "${XR_SDK}/include")
target_compile_options(gauge_instruments_warp_test PRIVATE /utf-8 /W4 /EHsc)
target_compile_definitions(gauge_instruments_warp_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
target_link_libraries(gauge_instruments_warp_test PRIVATE d3d12 dxgi d3dcompiler)
ac6_offline_test(gauge_instruments_warp_synthetic gauge_instruments_warp_test --synthetic)
set_tests_properties(gauge_instruments_warp_synthetic PROPERTIES LABELS "offline;instrument_synthetic" TIMEOUT 900)

# This synthetic probe owns its WARP resources. Never enable it on the add-on.
option(AC6VR_GAUGE_PREFIX_WARP "Register the isolated gauge prefix WARP experiment" OFF)
if(AC6VR_GAUGE_PREFIX_WARP)
  ac6_cpu_test(gauge_prefix --warp-gauge-prefix)
  target_compile_definitions(gauge_prefix_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN AC6VR_GAUGE_PREFIX_WARP)
  target_link_libraries(gauge_prefix_test PRIVATE d3d12 dxgi d3dcompiler)
  set_tests_properties(gauge_prefix PROPERTIES LABELS "offline;instrument_synthetic" TIMEOUT 900)
endif()

# Asset-free panel replay. Build the real cockpit in a separate simulator
# target, with only the blit callback ABI needed to invoke its overlay.
add_executable(panel_layers_synthetic_test tests/panel_layers_synthetic.cpp src/cockpit.cpp)
target_include_directories(panel_layers_synthetic_test PRIVATE tests/panel_stub src "${XR_SDK}/include")
target_compile_options(panel_layers_synthetic_test PRIVATE /utf-8 /W4 /EHsc /bigobj)
target_compile_definitions(panel_layers_synthetic_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
                           _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR AC6VR_PANEL_LAYERS_TEST)
target_link_libraries(panel_layers_synthetic_test PRIVATE d3d12 dxgi d3dcompiler)
ac6_offline_test(panel_layers_synthetic panel_layers_synthetic_test NEW_SCRATCH)
set_tests_properties(panel_layers_synthetic PROPERTIES LABELS "offline;instrument_synthetic" TIMEOUT 900)

# Explicit local fixtures only. The deck test supplies its own logger and
# uses the standalone overlay ABI, so it also works with AC6VR_PLUGIN=OFF.
set(AC6VR_DECK_ADDONS "" CACHE PATH "Local addons directory for the optional cockpit deck WARP test")
if(AC6VR_DECK_ADDONS STREQUAL "" AND EXISTS "${AC6VR_DATA_ROOT}/offline/addons/cockpit.ac6mesh" AND
   EXISTS "${AC6VR_DATA_ROOT}/offline/addons/pilot.ac6cloth")
  set(AC6VR_DECK_ADDONS "${AC6VR_DATA_ROOT}/offline/addons" CACHE PATH "" FORCE)
endif()
if(NOT AC6VR_DECK_ADDONS STREQUAL "")
  set(_deck_inputs "")
  foreach(_input IN ITEMS cockpit.ac6mesh glove.ac6mesh pilot.ac6mesh pilot.ac6cloth)
    if(NOT EXISTS "${AC6VR_DECK_ADDONS}/${_input}" OR IS_DIRECTORY "${AC6VR_DECK_ADDONS}/${_input}")
      message(FATAL_ERROR "AC6VR_DECK_ADDONS is missing ${_input}")
    endif()
    list(APPEND _deck_inputs "${AC6VR_DECK_ADDONS}/${_input}")
  endforeach()
  if(NOT EXISTS "${ER}/log.h")
    message(FATAL_ERROR "deck_runtime needs the log.h declaration under REF_DIR/EldenringVR/src/ervr")
  endif()
  add_executable(deck_runtime_test tests/deck_runtime.cpp src/cockpit.cpp)
  target_include_directories(deck_runtime_test PRIVATE src "${XR_SDK}/include" "${ER}" tests/panel_stub)
  target_compile_options(deck_runtime_test PRIVATE /utf-8 /EHsc /bigobj)
  target_compile_definitions(deck_runtime_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
                             _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(deck_runtime_test PRIVATE d3d12 dxgi d3dcompiler)
  add_executable(panel_acs_test tests/panel_acs.cpp src/cockpit.cpp)
  target_include_directories(panel_acs_test PRIVATE src "${XR_SDK}/include" "${ER}" tests/panel_stub)
  target_compile_options(panel_acs_test PRIVATE /utf-8 /EHsc /bigobj)
  target_compile_definitions(panel_acs_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
  target_link_libraries(panel_acs_test PRIVATE d3d12 dxgi d3dcompiler)
  ac6_offline_test(panel_acs panel_acs_test "${AC6VR_DECK_ADDONS}")
  set_tests_properties(panel_acs PROPERTIES ENVIRONMENT "AC6VR_SHADER_CACHE=0" TIMEOUT 600 REQUIRED_FILES "${_deck_inputs}")
  ac6_offline_test(deck_runtime deck_runtime_test NEW_SCRATCH "${AC6VR_DECK_ADDONS}")
  set_tests_properties(deck_runtime PROPERTIES LABELS "offline;deck_replay" ENVIRONMENT "AC6VR_SHADER_CACHE=0" TIMEOUT 1800
                       REQUIRED_FILES "${_deck_inputs}")
endif()

set(AC6VR_INSTRUMENT_FIXTURE "" CACHE PATH "Output directory of tools/ac_test_gauge_instruments.py")
if(NOT AC6VR_INSTRUMENT_FIXTURE STREQUAL "")
  if(NOT EXISTS "${AC6VR_INSTRUMENT_FIXTURE}/instruments.bin")
    message(FATAL_ERROR "AC6VR_INSTRUMENT_FIXTURE missing instruments.bin")
  endif()
  ac6_offline_test(gauge_instruments_warp gauge_instruments_warp_test
                   "${AC6VR_INSTRUMENT_FIXTURE}/instruments.bin" "${CMAKE_CURRENT_BINARY_DIR}/instrument-warp-output")
  set_tests_properties(gauge_instruments_warp PROPERTIES LABELS "offline;instrument_replay" TIMEOUT 900)
endif()

set(AC6VR_INSTRUMENT_JOINT_FIXTURE "" CACHE FILEPATH "Joint .bin file from tools/ac_test_gauge_flat.py")
if(NOT AC6VR_INSTRUMENT_JOINT_FIXTURE STREQUAL "")
  if(NOT EXISTS "${AC6VR_INSTRUMENT_JOINT_FIXTURE}" OR IS_DIRECTORY "${AC6VR_INSTRUMENT_JOINT_FIXTURE}")
    message(FATAL_ERROR "AC6VR_INSTRUMENT_JOINT_FIXTURE must be an existing file")
  endif()
  ac6_offline_test(gauge_instruments_warp_joint gauge_instruments_warp_test
                   "${AC6VR_INSTRUMENT_JOINT_FIXTURE}" "${CMAKE_CURRENT_BINARY_DIR}/instrument-joint-output" --joint)
  set_tests_properties(gauge_instruments_warp_joint PROPERTIES LABELS "offline;instrument_replay" TIMEOUT 900)
endif()

if(NOT AC6VR_PLUGIN)
  return()
endif()
set(DYNAMIC_LOADER OFF CACHE BOOL "" FORCE)
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(BUILD_API_LAYERS OFF CACHE BOOL "" FORCE)
set(BUILD_CONFORMANCE_CLI OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
add_subdirectory("${XR_SDK}" openxr EXCLUDE_FROM_ALL)
# Its own CMakeLists asks for the DLL runtime by name; ours is inside (CMAKE_MSVC_RUNTIME_LIBRARY above).
set_target_properties(openxr_loader PROPERTIES MSVC_RUNTIME_LIBRARY "${CMAKE_MSVC_RUNTIME_LIBRARY}")
# Its asserts keep __FILE__: without this the add-on carries the folder names of this PC.
file(TO_NATIVE_PATH "${XR_SDK}" _xr_native) # no trailing backslash: it would escape the closing quote
target_compile_options(openxr_loader PRIVATE "/d1trimfile:${_xr_native}")
add_subdirectory("${REF_DIR}/minhook" minhook EXCLUDE_FROM_ALL)
# Queue and lists must belong to the same D3D12 interface. A ReShade swap
# chain can return a wrapped device from the back buffer's GetDevice.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ER}/dx12_blit.cpp")
file(READ "${ER}/dx12_blit.cpp" BLIT)
file(READ "${ER}/dx12_blit.h" BLIT_H)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ER}/dx12_blit.h")
string(REPLACE "bool  Identity() const {" "const float* eyeWarp = nullptr; bool Identity() const { if(eyeWarp) return false;" BLIT_H "${BLIT_H}")
string(REPLACE "void SubmitList();" "bool SubmitList();" BLIT_H "${BLIT_H}")
string(REPLACE "const float* eyeWarp" "void* context=nullptr; void (*overlay)(void*,ID3D12GraphicsCommandList*,D3D12_CPU_DESCRIPTOR_HANDLE,int)=nullptr; const float* eyeWarp" BLIT_H "${BLIT_H}")
string(REPLACE "l->DrawInstanced(3, 1, 0, 0);" "l->DrawInstanced(3, 1, 0, 0); if(params.overlay) {static_assert(kRing==3); params.overlay(params.context,l,rtv,slot);}" BLIT "${BLIT}")
string(REPLACE "const float* eyeWarp" "bool sharpen=false; const float* eyeWarp" BLIT_H "${BLIT_H}")
# The overlay may read the game's whole picture, not only the part that the eye sees (src/scene_light.hpp). It lies in the
# blitter's own copy of this slot, PIXEL_SHADER_RESOURCE before and after.
string(REPLACE "const float* eyeWarp" "struct Staged { ID3D12Resource* picture = nullptr; bool encoded = false; }; Staged* staged = nullptr; const float* eyeWarp" BLIT_H "${BLIT_H}")
string(REPLACE "if(params.overlay) {" "if(params.staged) *params.staged={stage, params.linearizeSrc}; if(params.overlay) {" BLIT "${BLIT}")
# Between its copy of the game's picture and the eye another picture may be made of it, which is drawn in its place, with its own
# warp (src/smaa.hpp). What is staged above stays the game's.
string(REPLACE "const float* eyeWarp" [=[struct Instead { ID3D12Resource* picture = nullptr; DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN; const float* warp = nullptr; };
    Instead (*before)(void*, ID3D12Device*, ID3D12CommandQueue*, ID3D12GraphicsCommandList*, ID3D12Resource*, int) = nullptr; void* beforeContext = nullptr;
    const float* eyeWarp]=] BLIT_H "${BLIT_H}")
string(REPLACE "    // Draw the fullscreen triangle into the XR image.\n" [=[    BlitParams::Instead instead{};
    if (params.before && !direct) instead = params.before(params.beforeContext, dev_, queue_, l, stage, slot);
    if (instead.picture) {
        srv.Format = instead.format;
        dev_->CreateShaderResourceView(instead.picture, &srv, srvCpu);
        dev_->CreateShaderResourceView(instead.picture, &srv, srvCpu2);
    }
    // Draw the fullscreen triangle into the XR image.
]=] BLIT "${BLIT}")
if(NOT BLIT_H MATCHES "Instead \\(\\*before\\)" OR NOT BLIT MATCHES "params.before\\(params.beforeContext")
  message(FATAL_ERROR "Unexpected ERVR blitter revision (before)")
endif()
if(NOT BLIT_H MATCHES "Staged\\* staged" OR NOT BLIT MATCHES "params.staged=")
  message(FATAL_ERROR "Unexpected ERVR blitter revision (staged)")
endif()
# AC TEST retires only its own blitters. The thumbnail readback is queued
# after Copy(), so it needs its own completion point on that same queue.
string(REPLACE "void WaitIdle();" [=[void WaitIdle();
    bool TrackReadback(ID3D12CommandQueue* queue) {
        if (!queue || queue != queue_ || !fence_ || !fenceVal_ || fenceVal_ >= UINT64_MAX-1) return false;
        if (FAILED(queue->Signal(fence_, fenceVal_+1))) return false;
        ++fenceVal_;
        return true;
    }
    bool TryRetire() {
        if (!fence_ || !fenceVal_) return false;
        const auto completed = fence_->GetCompletedValue();
        if (completed == UINT64_MAX || completed < fenceVal_) return false;
        fenceVal_ = 0; // Release's WaitIdle returns immediately.
        Release();
        return true;
    }]=] BLIT_H "${BLIT_H}")
string(REPLACE "    float alphaScale = 1.f;\n" "    float alphaScale = 1.f;\n    // Shading rates for the tiles of the destination, null for every pixel.\n    ID3D12Resource* rates = nullptr;\n" BLIT_H "${BLIT_H}")
if(NOT BLIT_H MATCHES "ID3D12Resource\\* rates = nullptr")
  message(FATAL_ERROR "Unexpected ERVR blitter revision (rates)")
endif()
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.h" CONTENT "@BLIT_H@" @ONLY)
# Never recycle a descriptor/allocator on a timeout, or treat a rejected
# command list as an image that can be handed back to the compositor.
string(REPLACE "if (FAILED(alloc_[slot]->Reset()))" "if(fence_->GetCompletedValue()<ringFence_[slot] || fence_->GetCompletedValue()==UINT64_MAX) return false; if (FAILED(alloc_[slot]->Reset()))" BLIT "${BLIT}")
# The tests draw on the CPU, at idle priority: on a busy PC a picture before it can take seconds. In the game it stays one second.
string(REPLACE "WaitForSingleObject(event_, 1000);" "WaitForSingleObject(event_,
#ifdef AC6VR_SIMULATED_XR
                30000
#else
                1000
#endif
            );" BLIT "${BLIT}")
if(NOT BLIT MATCHES "AC6VR_SIMULATED_XR")
  message(FATAL_ERROR "Unexpected ERVR blitter revision (wait)")
endif()
# WaitIdle comes before everything is freed: not after 2 s while the GPU still draws. It returns as soon as that is done.
string(REPLACE "WaitForSingleObject(event_, 2000);" "WaitForSingleObject(event_, 20000);" BLIT "${BLIT}")
if(NOT BLIT MATCHES "event_, 20000")
  message(FATAL_ERROR "Unexpected ERVR blitter revision (idle)")
endif()
string(REPLACE "void Dx12Blitter::SubmitList()" "bool Dx12Blitter::SubmitList()" BLIT "${BLIT}")
string(REPLACE "if (FAILED(list_->Close())) return;" "if (FAILED(list_->Close())) return false;" BLIT "${BLIT}")
string(REPLACE "queue_->Signal(fence_, fenceVal_);" "return SUCCEEDED(queue_->Signal(fence_, fenceVal_));" BLIT "${BLIT}")
string(REPLACE "    SubmitList();" "    if(!SubmitList()) return false;" BLIT "${BLIT}")
string(REPLACE "dx12_blit.h" "ac6_blit.h" BLIT "${BLIT}")
# Shading rates for the tiles of the headset's picture (src/unseen_rate.hpp): for this draw and the overlay behind it.
string(REPLACE "    l->RSSetScissorRects(1, &sc);\n    l->SetGraphicsRootSignature(rootSig_);" [=[    l->RSSetScissorRects(1, &sc);
    if (params.rates) {
        ID3D12GraphicsCommandList5* rated = nullptr;
        if (SUCCEEDED(l->QueryInterface(IID_PPV_ARGS(&rated)))) {
            const D3D12_SHADING_RATE_COMBINER with[]{D3D12_SHADING_RATE_COMBINER_PASSTHROUGH, D3D12_SHADING_RATE_COMBINER_OVERRIDE};
            rated->RSSetShadingRate(D3D12_SHADING_RATE_1X1, with);
            rated->RSSetShadingRateImage(params.rates);
            rated->Release();
        }
    }
    l->SetGraphicsRootSignature(rootSig_);]=] BLIT "${BLIT}")
if(NOT BLIT MATCHES "RSSetShadingRateImage\\(params.rates\\)")
  message(FATAL_ERROR "Unexpected ERVR blitter revision (rates)")
endif()
string(REPLACE "uint gPad;" "uint useWarp; float4 w0; float4 wu; float4 wv;" BLIT "${BLIT}")
string(REPLACE "float2 uv = i.uv * gUv.xy + gUv.zw;" "float3 h=w0.xyz+wu.xyz*i.uv.x+wv.xyz*i.uv.y; float2 uv=useWarp!=0?h.xy/max(h.z,0.00001):i.uv*gUv.xy+gUv.zw;" BLIT "${BLIT}")
string(REPLACE "uint32_t pad; };" "uint32_t pad; float warp[12]; };" BLIT "${BLIT}")
string(REPLACE "Num32BitValues = 8;" "Num32BitValues = 20;" BLIT "${BLIT}")
string(REPLACE "l->SetGraphicsRoot32BitConstants(1, 8, &rc, 0);" "if(params.eyeWarp){ rc.pad=1; std::copy_n(instead.warp?instead.warp:params.eyeWarp,12,rc.warp); } static_assert(sizeof(rc)==80); l->SetGraphicsRoot32BitConstants(1, 20, &rc, 0);" BLIT "${BLIT}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/eye_sharpen.hlsl")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/src/eye_sharpen.hlsl" SHARPEN)
string(REPLACE "rc.pad=1;" "rc.pad=params.sharpen?2:1;" BLIT "${BLIT}")
string(REPLACE "\"float4 PSMain(" "R\"ac6(\n${SHARPEN}\n)ac6\"\n    \"float4 PSMain(" BLIT "${BLIT}")
string(REPLACE "float4 c = gTex.Sample(gSmp, uv);" "float4 c = gTex.Sample(gSmp, uv); [branch] if(useWarp==2 && gAlphaMode==0) c.rgb=sharpenEye(uv,c.rgb);" BLIT "${BLIT}")
if(NOT BLIT MATCHES "useWarp!=0" OR NOT BLIT MATCHES "copy_n" OR NOT BLIT MATCHES "Num32BitValues = 20"
   OR NOT BLIT MATCHES "float3 sharpenEye" OR NOT BLIT MATCHES "c.rgb=sharpenEye")
  message(FATAL_ERROR "Unexpected ERVR blitter revision")
endif()
string(REPLACE "src->GetDevice(IID_PPV_ARGS(&dev))" "queue->GetDevice(IID_PPV_ARGS(&dev))" BLIT "${BLIT}")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" CONTENT "@BLIT@" @ONLY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ER}/hud.cpp")
file(READ "${ER}/hud.cpp" HUD)
string(REPLACE "dx12_blit.h" "ac6_blit.h" HUD "${HUD}")
string(REPLACE "g_redirect.store(want && live && stereo," "g_redirect.store(want && live && stereo && GameERPlayerActive()," HUD "${HUD}")
# In AC6 the first draw into the interface's picture is a part of the interface, not the frame (src/hud_first_draw.hpp).
set(_first_draw "    if (n <= FirstDrawCfg()) return;")
string(FIND "${HUD}" "${_first_draw}" _first_at)
string(FIND "${HUD}" "${_first_draw}" _first_last REVERSE)
if(_first_at EQUAL -1 OR NOT _first_at EQUAL _first_last)
  message(FATAL_ERROR "The HUD source changed: the first draw into its target")
endif()
string(REPLACE "${_first_draw}" "    if (::ac6::hudfirst::framesOwn(n, FirstDrawCfg(), dc.kind, dc.a)) return;" HUD "${HUD}")
set(_first_ui "    if (!g_captured.exchange(true)) {\n        // First UI draw of the pass.")
string(FIND "${HUD}" "${_first_ui}" _first_at)
if(_first_at EQUAL -1)
  message(FATAL_ERROR "The HUD source changed: the first draw of the interface")
endif()
# The first one draws the frame of the ACS gauge, which the panel has already: its ink goes out of the track before the next draw.
set(_first_state "    bool              ours = false;   // our capture RTV is bound on this list right now\n")
string(FIND "${HUD}" "${_first_state}" _first_at)
if(_first_at EQUAL -1)
  message(FATAL_ERROR "The HUD source changed: what is kept for each command list")
endif()
string(REPLACE "${_first_state}" "${_first_state}    bool              first = false;  // the interface's first draw went by on this list, the next one has not yet\n" HUD "${HUD}")
string(REPLACE "${_first_ui}" [==[
    if (st->first) {
        st->first = false;
        const auto track = ::ac6::hudfirst::acsTrack(g_cap.w, g_cap.h);
        const rs::rect area{track.left, track.top, track.right, track.bottom};
        const float none[4] = {0.f, 0.f, 0.f, 0.f}, full[4] = {1.f, 1.f, 1.f, 1.f};
        cl->clear_render_target_view(g_cap.rtv[0], none, 1, &area);
        if (g_cap.pair) cl->clear_render_target_view(g_cap.rtv[1], full, 1, &area);
    }
    if (!g_captured.exchange(true)) {
        st->first = true;
        if (::ac6::hudfirst::told.news(dc.kind, dc.a, g_cap.w, g_cap.h))
            LOGI("[hud] first draw of the interface: %s %u, %ux%u", dc.kind == 1 ? "indexed" : dc.kind ? "indirect" : "plain", dc.a, g_cap.w, g_cap.h);
        // First UI draw of the pass.]==] HUD "${HUD}")
string(PREPEND HUD "#include \"hud_first_draw.hpp\"\n")
string(APPEND HUD "\nnamespace ervr { bool TryRetireTestMirror() { return g_mirror.TryRetire(); } }\n")
# The game's own picture comes next (the monitor, src/view_mode.hpp): its interface stays in it from now on.
string(APPEND HUD "\nnamespace ervr { void HudForgetStereoFrame() { g_lastStereo.store(0, std::memory_order_relaxed); } }\n")
# Observe a private target only while its opposite is bound.
# The optional white probe additionally requires a previous private black bind.
# Pair mode closes at 96. Group mode closes at 97 without a fourth copy.
# Keep the original replay and both target binds in their original order.
set(_white_bind "        cl->bind_render_targets_and_depth_stencil(1, &g_cap.rtv[1], st->dsv);")
set(_black_bind "        cl->bind_render_targets_and_depth_stencil(1, &g_cap.rtv[0], st->dsv);")
set(_white_replay "${_white_bind}\n        Replay(cl, dc);\n${_black_bind}")
string(FIND "${HUD}" "${_white_replay}" _white_first)
string(FIND "${HUD}" "${_white_replay}" _white_last REVERSE)
if(_white_first EQUAL -1 OR NOT _white_first EQUAL _white_last)
  message(FATAL_ERROR "Expected exactly one white HUD replay between the white and black target binds")
endif()
string(PREPEND HUD "#include \"hud_delta_bridge.hpp\"\n")
string(REPLACE "${_white_replay}"
  "        if(st->ours && ((n>=23 && n<=33) || (n>=110 && n<=113))) ::ac6::passes::hudtrace::whiteBridge(cl,g_cap.tex[0].handle,g_cap.tex[1].handle,\n            res,n,dc.kind,dc.a,dc.b,dc.c,dc.d,dc.e,true);\n${_white_bind}\n        if((n>=23 && n<=33) || (n>=94 && n<=97) || (n>=110 && n<=113)) ::ac6::passes::hudtrace::whiteBridge(cl,g_cap.tex[0].handle,g_cap.tex[1].handle,\n            res,n,dc.kind,dc.a,dc.b,dc.c,dc.d,dc.e);\n        Replay(cl, dc);\n${_black_bind}"
  HUD "${HUD}")
# The UI is drawn by the game's own run of the frame only: in the second eye's run of the same commands the
# pictures the UI keeps would be made from textures that hold another part by then (src/hud_replay_gate.hpp).
string(PREPEND HUD "#include \"hud_replay_gate.hpp\"\n")
string(REPLACE "    g_cap.pair = wantPair;\n"
  "    g_cap.pair = wantPair;\n    ::ac6::hudgate::own(g_cap.rtv[0].handle, g_cap.rtv[1].handle);\n" HUD "${HUD}")
string(REPLACE "        w = h = 0; fmt = rs::format::unknown; pair = false; dev = nullptr;\n"
  "        w = h = 0; fmt = rs::format::unknown; pair = false; dev = nullptr;\n        ::ac6::hudgate::own(0, 0);\n" HUD "${HUD}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ER}/replay_stereo.cpp")
file(READ "${ER}/replay_stereo.cpp" REPLAY)
string(PREPEND REPLAY "#include \"hud_replay_gate.hpp\"\n")
# The replay takes no call of OFXR Bridge (src/frame_layer.hpp) for the game's: src/foreign_calls.hpp. Each place is there exactly once.
string(PREPEND REPLAY "#include \"foreign_calls.hpp\"\n")
function(ac6_foreign_edit _old _new)
  string(FIND "${REPLAY}" "${_old}" _first)
  string(FIND "${REPLAY}" "${_old}" _last REVERSE)
  if(_first LESS 0 OR NOT _first EQUAL _last)
    message(FATAL_ERROR "replay_stereo.cpp: not exactly once: ${_old}")
  endif()
  string(REPLACE "${_old}" "${_new}" REPLAY "${REPLAY}")
  set(REPLAY "${REPLAY}" PARENT_SCOPE)
endfunction()
# Submissions: no copy joins the frame's batch, and the mark between this frame's constant buffers and the next's stays.
ac6_foreign_edit("void STDMETHODCALLTYPE HkExec(ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* lists) {"
  "void STDMETHODCALLTYPE HkExec(ID3D12CommandQueue* q, UINT n, ID3D12CommandList* const* lists) {\n    const ::ac6::foreign::Scope foreignCall{t_inErvrPresent, _ReturnAddress(), ::ac6::foreign::What::submit};")
# Fence signals on the game's queue: not held back until the next present.
ac6_foreign_edit("HRESULT STDMETHODCALLTYPE HkSignal(ID3D12CommandQueue* q, ID3D12Fence* f, UINT64 v) {"
  "HRESULT STDMETHODCALLTYPE HkSignal(ID3D12CommandQueue* q, ID3D12Fence* f, UINT64 v) {\n    const ::ac6::foreign::Scope foreignCall{t_inErvrPresent, _ReturnAddress(), ::ac6::foreign::What::signal};")
# A list that is made open: no copy is started.
ac6_foreign_edit("    const HRESULT hr = g_origCreateList(d, mask, type, a, pso, riid, pp);"
  "    const ::ac6::foreign::Scope foreignCall{t_inErvrPresent, _ReturnAddress(), ::ac6::foreign::What::made};\n    const HRESULT hr = g_origCreateList(d, mask, type, a, pso, riid, pp);")
# Once per present: while such a layer is loaded its modules are looked at again each second, and the valve.
ac6_foreign_edit("void ReplayStereoOnPresent(const Dx12Frame& f) {"
  "void ReplayStereoOnPresent(const Dx12Frame& f) {\n    ::ac6::foreign::presented(GetTickCount64());")
# Every 5 s beside the replay's own line, while there is anything to say.
ac6_foreign_edit("    size_t inflight = 0, free = 0; int total = 0;"
  "    size_t inflight = 0, free = 0; int total = 0;\n    if (char foreignLine[300]; ::ac6::foreign::text(foreignLine, sizeof foreignLine) > 0) LOGI(\"[replay] %s\", foreignLine);")
string(REPLACE "    bool oncePso = false;\n};\n"
  "    bool oncePso = false;\n    ::ac6::hudgate::List hud;   // what the UI's gate knows of this recording\n};\n" REPLAY "${REPLAY}")
string(REPLACE "        s->oncePso = g_simOnce && IsOncePso(pso);\n"
  "        s->oncePso = g_simOnce && IsOncePso(pso);\n        s->hud = {};\n" REPLAY "${REPLAY}")
set(_gate_at "            bool mirror = true;   // [Experimental] ReplaySkipShadowMap: the shadow map's own draws are not recorded again\n")
string(REPLACE "${_gate_at}" "${_gate_at}            if constexpr (::ac6::hudgate::watched<Slot>) {
                if (!t_inErvrPresent && ShadowOf(self) && t_lastShadow) {
                    const auto args = std::tuple<A...>(a...);
                    (void)args;
                    uint64_t view = 0;
                    if constexpr (Slot == 48) view = std::get<0>(args).ptr;
                    else if constexpr (Slot == 46) { if (std::get<0>(args) && std::get<1>(args)) view = std::get<1>(args)->ptr; }
                    else if constexpr (Slot == 68) { if (std::get<0>(args) && std::get<1>(args)) view = std::get<1>(args)->cpuDescriptor.ptr; }
                    if (::ac6::hudgate::leaveOut<Slot>(t_lastShadow->hud, view)) mirror = false;
                }
            }
" REPLAY "${REPLAY}")
set(_gate_log "    if (g_skipShadowMap) LOGI(\"[replay] 5 s shadow-map draws")
string(REPLACE "${_gate_log}" "    if (const auto n = ::ac6::hudgate::kept.exchange(0)) LOGI(\"[replay] 5 s draws and clears of the UI's own kept pictures left out of the replay: %llu\", n);\n${_gate_log}" REPLAY "${REPLAY}")
if(NOT HUD MATCHES "hudgate::own\\(g_cap" OR NOT HUD MATCHES "hudgate::own\\(0, 0\\)" OR NOT REPLAY MATCHES "hudgate::List hud"
   OR NOT REPLAY MATCHES "s->hud = {}" OR NOT REPLAY MATCHES "hudgate::leaveOut" OR NOT REPLAY MATCHES "hudgate::kept")
  message(FATAL_ERROR "Unexpected ERVR HUD or replay revision")
endif()
# Flat pictures the game keeps from one frame to the next (ambient occlusion, antialiasing): one set for each eye, as
# the replay already does for the fog's volumes (src/eye_history.hpp).
string(PREPEND REPLAY "#include \"eye_history.hpp\"\n")
# AC6VR_FRAME_COST (src/frame_cost.hpp): time stamps around every submission, and inside the lists at a change of the target.
string(PREPEND REPLAY "#include \"frame_cost.hpp\"\n#include \"unseen_rate.hpp\"\n")
# How long the second eye took on the graphics card, for the fineness that follows it (src/fine_follow.hpp).
string(PREPEND REPLAY "#include \"fine_follow.hpp\"\n")
ac6_foreign_edit("    g_gpuTimed.fetch_add(1, std::memory_order_relaxed);"
  "    g_gpuTimed.fetch_add(1, std::memory_order_relaxed);\n    ::ac6::fine::replays.add((uint32_t)((t[2] - t[1]) * us));")
string(REPLACE "    g_origExec(q, n, lists);\n}\n"
  "    ::ac6::framecost::submit(g_origExec, q, n, lists, t_inErvrPresent ? ::ac6::framecost::current : ::ac6::framecost::Gpu::game);\n}\n" REPLAY "${REPLAY}")
string(REPLACE "        g_origExec(f.queue, (UINT)lists.size(), lists.data());\n        if (capStep == 3)"
  "        ::ac6::framecost::submit(g_origExec, f.queue, (UINT)lists.size(), lists.data(), ::ac6::framecost::Gpu::replay);\n        if (capStep == 3)" REPLAY "${REPLAY}")
# The frame's constant views in order and once each, faster (src/view_order.hpp).
string(PREPEND REPLAY "#include \"view_order.hpp\"\n")
string(REPLACE "    std::sort(vas.begin(), vas.end());\n    vas.erase(std::unique(vas.begin(), vas.end()), vas.end());\n    if (census) MatrixCensus(vas);"
  "    ::ac6::views::sortUnique(vas);\n    if (census) MatrixCensus(vas);" REPLAY "${REPLAY}")
string(REPLACE "    if (!g_simOnce || !pso) return;\n    std::string name;\n"
  "    if (cs && cs->pShaderBytecode && ::ac6::framecost::requested() == 2)
        ::ac6::framecost::meter.pipeline(pso, ShortShaderName(ShaderDebugName(cs->pShaderBytecode, cs->BytecodeLength)), true);
    if (!g_simOnce || !pso) return;\n    std::string name;\n" REPLAY "${REPLAY}")
string(REPLACE "    ::ac6::hudgate::List hud;   // what the UI's gate knows of this recording\n"
  "    ::ac6::hudgate::List hud;   // what the UI's gate knows of this recording\n    ::ac6::eyehistory::List kept;\n    ::ac6::framecost::List cost;\n    ::ac6::unseen::Recording unseen;\n" REPLAY "${REPLAY}")
string(REPLACE "        s->hud = {};\n" "        s->hud = {};\n        s->kept = {::ac6::eyehistory::pipelines.has(pso), 0};\n        s->cost = {::ac6::framecost::meter.nameOf(pso), false};\n        s->unseen = {};\n" REPLAY "${REPLAY}")
string(REPLACE "const D3D12_SHADER_BYTECODE* StreamComputeShader(const D3D12_PIPELINE_STATE_STREAM_DESC* d) {\n"
  "const D3D12_SHADER_BYTECODE* StreamShader(const D3D12_PIPELINE_STATE_STREAM_DESC* d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE wanted) {\n" REPLAY "${REPLAY}")
string(REPLACE "        if (type == D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS) return reinterpret_cast" "        if (type == wanted) return reinterpret_cast" REPLAY "${REPLAY}")
string(REPLACE "using PfnCreateGfxPso = " "const D3D12_SHADER_BYTECODE* StreamComputeShader(const D3D12_PIPELINE_STATE_STREAM_DESC* d) {
    return StreamShader(d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_CS);
}
// A graphics pipeline the game made: does it draw a picture that the next frame reads?
void NoteHistory(void* pso, const D3D12_SHADER_BYTECODE* ps) {
    if (!pso || !::ac6::eyehistory::enabled()) return;
    std::string name;
    if (ps && ps->pShaderBytecode && ps->BytecodeLength) name = ShaderDebugName(ps->pShaderBytecode, ps->BytecodeLength);
    const bool history = ::ac6::eyehistory::writesHistory(name);
    ::ac6::eyehistory::pipelines.made(pso, history);
    if (history) LOGI(\"[replay] %s: each eye keeps its own of what it draws\", ShortShaderName(name).c_str());
}

using PfnCreateGfxPso = " REPLAY "${REPLAY}")
string(REPLACE "NotePipeline(*pp, nullptr);" "{ NotePipeline(*pp, nullptr); NoteHistory(*pp, desc ? &desc->PS : nullptr); }" REPLAY "${REPLAY}")
string(REPLACE "NotePipeline(*pp, StreamComputeShader(desc));"
  "{ NotePipeline(*pp, StreamComputeShader(desc)); NoteHistory(*pp, StreamShader(desc, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS)); }" REPLAY "${REPLAY}")
string(REPLACE "template <int Slot, typename MF> struct LH;\n" "void VolAdd(ID3D12Resource* r, const D3D12_RESOURCE_DESC& d);
::ac6::eyehistory::Views<ID3D12Resource> g_targetViews;
using PfnCreateRtv = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
PfnCreateRtv g_origCreateRtv = nullptr;
void STDMETHODCALLTYPE HkCreateRtv(ID3D12Device* d, ID3D12Resource* r, const D3D12_RENDER_TARGET_VIEW_DESC* desc, D3D12_CPU_DESCRIPTOR_HANDLE h) {
    g_origCreateRtv(d, r, desc, h);
    g_targetViews.made(h.ptr, r);
}
// Recording threads, once or twice a frame: the target of such a draw joins the per-eye volumes.
void KeepForEachEye(uint64_t view) {
    ID3D12Resource* r = g_targetViews.find(view);
    if (!r) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true)) LOGW(\"[replay] a kept picture's target %llx is not known: the eyes share it\", (unsigned long long)view);
        return;
    }
    const int n = std::min(g_volResN.load(std::memory_order_acquire), kVolMax);
    for (int i = 0; i < n; ++i) if (g_volRes[i].load(std::memory_order_relaxed) == r) return;
    VolAdd(r, r->GetDesc());
}

template <int Slot, typename MF> struct LH;\n" REPLAY "${REPLAY}")
string(REPLACE "${_gate_at}" "${_gate_at}            if constexpr (Slot == 11 || Slot == 12 || Slot == 13 || Slot == 25 || Slot == 46 || Slot == 68) {
                if (!t_inErvrPresent && ShadowOf(self) && t_lastShadow) {
                    const auto args = std::tuple<A...>(a...);
                    auto& kept = t_lastShadow->kept;
                    if constexpr (Slot == 11 || Slot == 25) kept.history = ::ac6::eyehistory::pipelines.has(std::get<0>(args));
                    else if constexpr (Slot == 46) kept.target = std::get<0>(args) && std::get<1>(args) ? std::get<1>(args)->ptr : 0;
                    else if constexpr (Slot == 68) kept.target = std::get<0>(args) && std::get<1>(args) ? std::get<1>(args)->cpuDescriptor.ptr : 0;
                    else if (kept.history) KeepForEachEye(kept.target);
                }
            }
" REPLAY "${REPLAY}")
# AC6VR_KEEP_SHADOWS (src/shadow_keep.hpp): the second eye takes over the shadow maps that are drawn once a frame.
string(PREPEND REPLAY "#include \"shadow_keep.hpp\"\n")
string(REPLACE "void STDMETHODCALLTYPE HkCreateDsv(ID3D12Device* d," "bool KeptShadow(uint64_t view) {
    return IsShadowDsv(view) && (!::ac6::shadowkeep::requested() || ::ac6::shadowkeep::maps.keeps(view));
}
bool ClearsKeptShadow(D3D12_CPU_DESCRIPTOR_HANDLE view, D3D12_CLEAR_FLAGS, FLOAT, UINT8, UINT n, const D3D12_RECT* part) {
    if (!IsShadowDsv(view.ptr)) return false;
    const bool kept = KeptShadow(view.ptr);
    if (::ac6::shadowkeep::requested()) {
        const auto place = [](const D3D12_RECT& r) { return 1 + ((uint64_t)(uint16_t)r.left | (uint64_t)(uint16_t)r.top << 16 | (uint64_t)(uint16_t)r.right << 32 | (uint64_t)(uint16_t)r.bottom << 48); };
        if (!n || !part) ::ac6::shadowkeep::maps.cleared(view.ptr, 0);
        else for (UINT i = 0; i < n; ++i) ::ac6::shadowkeep::maps.cleared(view.ptr, place(part[i]));
    }
    return kept;
}
void STDMETHODCALLTYPE HkCreateDsv(ID3D12Device* d," REPLAY "${REPLAY}")
string(REPLACE "    NoteShadowDsv(h.ptr, shadow);\n" "    NoteShadowDsv(h.ptr, shadow);\n    if (shadow && ::ac6::shadowkeep::requested()) ::ac6::shadowkeep::maps.made(h.ptr);\n" REPLAY "${REPLAY}")
string(REPLACE "t_dsvShadow = h && IsShadowDsv(h);" "t_dsvShadow = h && KeptShadow(h);" REPLAY "${REPLAY}")
string(REPLACE "if (g_skipShadowMap && IsShadowDsv(std::get<0>(std::tuple<A...>(a...)).ptr))" "if (g_skipShadowMap && !t_inErvrPresent && ClearsKeptShadow(a...))" REPLAY "${REPLAY}")
string(REPLACE "    g_skipShadowMap = Cfg().replaySkipShadowMap;" "    g_skipShadowMap = Cfg().replaySkipShadowMap || ::ac6::shadowkeep::requested();" REPLAY "${REPLAY}")
string(REPLACE "    if (Cfg().replayDepthCensus > 0.f || Cfg().replaySkipShadowMap ||" "    if (Cfg().replayDepthCensus > 0.f || g_skipShadowMap ||" REPLAY "${REPLAY}")
# Names of the graphics pipelines, with the formats they draw into.
string(REPLACE "using PfnCreateGfxPso = HRESULT" "void NoteCost(void* pso, const D3D12_SHADER_BYTECODE* ps, UINT n, const DXGI_FORMAT* targets, DXGI_FORMAT depth) {
    if (::ac6::framecost::requested() != 2) return;
    std::string name;
    if (ps && ps->pShaderBytecode && ps->BytecodeLength) name = ShortShaderName(ShaderDebugName(ps->pShaderBytecode, ps->BytecodeLength));
    if (name.empty() && ps && ps->pShaderBytecode && ps->BytecodeLength >= 32) {   // no name in the shader: the digest of its container tells it apart
        uint32_t digest = 0;
        std::memcpy(&digest, static_cast<const uint8_t*>(ps->pShaderBytecode) + 4, 4);
        char tag[32];
        std::snprintf(tag, sizeof(tag), \"ps-%08x-%zu\", digest, (size_t)ps->BytecodeLength);
        name = tag;
    }
    name += \" [\";
    for (UINT i = 0; i < n && i < 8; ++i) name += (i ? \" \" : \"\") + std::to_string((int)targets[i]);
    ::ac6::framecost::meter.pipeline(pso, name + \"/\" + std::to_string((int)depth) + \"]\", false);
}
void NoteCost(void* pso, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* d) {
    if (d) NoteCost(pso, &d->PS, d->NumRenderTargets, d->RTVFormats, d->DSVFormat);
}
void NoteCost(void* pso, const D3D12_PIPELINE_STATE_STREAM_DESC* d) {
    if (!d || StreamComputeShader(d)) return;
    const auto* t = reinterpret_cast<const D3D12_RT_FORMAT_ARRAY*>(StreamShader(d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS));
    const auto* z = reinterpret_cast<const DXGI_FORMAT*>(StreamShader(d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL_FORMAT));
    NoteCost(pso, StreamShader(d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS), t ? t->NumRenderTargets : 0, t ? t->RTFormats : nullptr, z ? *z : DXGI_FORMAT_UNKNOWN);
}
using PfnCreateGfxPso = HRESULT" REPLAY "${REPLAY}")
string(REPLACE "NoteHistory(*pp, desc ? &desc->PS : nullptr);" "NoteHistory(*pp, desc ? &desc->PS : nullptr); NoteCost(*pp, desc);" REPLAY "${REPLAY}")
string(REPLACE "NoteHistory(*pp, StreamShader(desc, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS));" "NoteHistory(*pp, StreamShader(desc, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS)); NoteCost(*pp, desc);" REPLAY "${REPLAY}")
string(REPLACE "${_gate_at}" "${_gate_at}            if constexpr (Slot == 9 || Slot == 11 || Slot == 12 || Slot == 13 || Slot == 14 || Slot == 21 || Slot == 25 || Slot == 46 || Slot == 59 || Slot == 68) {
                if (::ac6::framecost::meter.passes() && !t_inErvrPresent) {
                    if (ID3D12GraphicsCommandList* sh = ShadowOf(self); sh && t_lastShadow) {
                        auto& cost = t_lastShadow->cost;
                        if constexpr (Slot == 11 || Slot == 25) ::ac6::framecost::bind(CostStamp, cost, self, sh, std::get<0>(std::tuple<A...>(a...)));
                        else if constexpr (Slot == 21) ::ac6::framecost::viewport(cost, std::get<0>(std::tuple<A...>(a...)), std::get<1>(std::tuple<A...>(a...)));
                        else if constexpr (Slot == 9 || Slot == 46 || Slot == 68) ::ac6::framecost::pass(CostStamp, cost, self, sh);
                        else cost.drew = true;
                    }
                }
            }
            // Coarse pixels where the eye does not look (src/unseen_rate.hpp), on the game's list and on its copy.
            if constexpr (Slot == 11 || Slot == 12 || Slot == 13 || Slot == 21 || Slot == 46 || Slot == 59 || Slot == 68) {
                if (::ac6::unseen::requested() && ::ac6::hudgate::enabled() && !t_inErvrPresent) {
                    if (ID3D12GraphicsCommandList* sh = ShadowOf(self); sh && t_lastShadow) {
                        auto& unseen = t_lastShadow->unseen;
                        if constexpr (Slot == 11) unseen = {};
                        else if constexpr (Slot == 21) unseen.viewport(std::get<0>(std::tuple<A...>(a...)), std::get<1>(std::tuple<A...>(a...)));
                        else if constexpr (Slot == 46 || Slot == 68) unseen.changed = true;
                        else unseen.draw(self, sh, t_lastShadow->hud.ui, UnseenRate, UnseenImage);
                    }
                }
            }
" REPLAY "${REPLAY}")
string(REPLACE "                if (ID3D12GraphicsCommandList* sh = ShadowOf(self)) orig(sh, a...);   // the same command, recorded again\n"
  "                if (ID3D12GraphicsCommandList* sh = ShadowOf(self)) {   // the same command, recorded again
                    if (::ac6::framecost::meter.passes()) { const auto t = __rdtsc(); orig(sh, a...); secondCost = __rdtsc() - t; }
                    else orig(sh, a...);
                }\n" REPLAY "${REPLAY}")
string(REPLACE "        return orig(self, a...);\n    }\n};\n\n#define ERVR_LIST_HOOK"
  "        if (::ac6::framecost::meter.passes() && !t_inErvrPresent) {
            struct Own { uint64_t from, second; ~Own() { ::ac6::framecost::calls.add(__rdtsc() - from, second); } } own{__rdtsc(), secondCost};
            return orig(self, a...);
        }
        return orig(self, a...);\n    }\n};\n\n#define ERVR_LIST_HOOK" REPLAY "${REPLAY}")
string(REPLACE "        if constexpr (Slot == 10) {   // Reset: the game's first" "        [[maybe_unused]] uint64_t secondCost = 0;   // AC6VR_FRAME_COST=2
        if constexpr (Slot == 10) {   // Reset: the game's first" REPLAY "${REPLAY}")
string(REPLACE "template <int Slot, typename MF> struct LH;\n"
  "void CostStamp(ID3D12GraphicsCommandList* l, ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT i);   // EndQuery before the hooks
void UnseenRate(ID3D12GraphicsCommandList* l, D3D12_SHADING_RATE rate, const D3D12_SHADING_RATE_COMBINER* with);
void UnseenImage(ID3D12GraphicsCommandList* l, ID3D12Resource* image);\ntemplate <int Slot, typename MF> struct LH;\n" REPLAY "${REPLAY}")
string(REPLACE "struct SlotHook { int slot;"
  "void CostStamp(ID3D12GraphicsCommandList* l, ID3D12QueryHeap* h, D3D12_QUERY_TYPE t, UINT i) { LH<53, decltype(&ID3D12GraphicsCommandList::EndQuery)>::orig(l, h, t, i); }
void UnseenRate(ID3D12GraphicsCommandList* l, D3D12_SHADING_RATE rate, const D3D12_SHADING_RATE_COMBINER* with) {
    if (const auto set = LH<77, decltype(&ID3D12GraphicsCommandList5::RSSetShadingRate)>::orig) set(l, rate, with);
}
void UnseenImage(ID3D12GraphicsCommandList* l, ID3D12Resource* image) {
    if (const auto set = LH<78, decltype(&ID3D12GraphicsCommandList5::RSSetShadingRateImage)>::orig) set(l, image);
}
struct SlotHook { int slot;" REPLAY "${REPLAY}")
foreach(_part "framecost::submit\\(g_origExec, q" "framecost::submit\\(g_origExec, f.queue" "framecost::List cost" "s->cost = " "framecost::bind\\(CostStamp"
              "void CostStamp\\(ID3D12GraphicsCommandList\\* l, ID3D12QueryHeap\\* h, D3D12_QUERY_TYPE t, UINT i\\) {" "BytecodeLength\\)\\), true\\)" "secondCost = __rdtsc" "framecost::calls.add" "views::sortUnique\\(vas" "uint64_t secondCost = 0"
              "ClearsKeptShadow\\(a" "h && KeptShadow" "maps.made" "replaySkipShadowMap [|][|] ::ac6" "replayDepthCensus > 0.f [|][|] g_skipShadowMap" "bool KeptShadow"
              "unseen::Recording unseen" "unseen.draw\\(self" "s->unseen = " "void UnseenImage\\(ID3D12GraphicsCommandList\\* l, ID3D12Resource\\* image\\) {"
              "PS : nullptr...NoteCost\\(\\*pp, desc" "SUBOBJECT_TYPE_PS....NoteCost\\(\\*pp, desc" "void NoteCost\\(void\\* pso, const D3D12_PIPELINE")
  if(NOT REPLAY MATCHES "${_part}")
    message(FATAL_ERROR "Unexpected ERVR replay revision: ${_part}")
  endif()
endforeach()
string(REPLACE "    HookSlot(d, 17, (void*)&HkCreateCbv," "    if (ReplayLevel() >= 3 && ::ac6::eyehistory::enabled())
        HookSlot(d, 20, (void*)&HkCreateRtv, (void**)&g_origCreateRtv, \"ID3D12Device::CreateRenderTargetView\");
    HookSlot(d, 17, (void*)&HkCreateCbv," REPLAY "${REPLAY}")
string(REPLACE "    if (g_volResN.load(std::memory_order_relaxed)) VolRemove(r);\n"
  "    g_targetViews.gone(r);\n    if (g_volResN.load(std::memory_order_relaxed)) VolRemove(r);\n" REPLAY "${REPLAY}")
foreach(_part "eyehistory::List kept" "g_targetViews.gone" "s->kept = " "type == wanted" "void NoteHistory" "NoteHistory\\(\\*pp, desc" "NoteHistory\\(\\*pp, StreamShader"
              "void KeepForEachEye" "KeepForEachEye\\(kept" "&HkCreateRtv")
  if(NOT REPLAY MATCHES "${_part}")
    message(FATAL_ERROR "Unexpected ERVR replay revision: ${_part}")
  endif()
endforeach()
# The markers dim behind things (src/scene_depth.hpp): where the game copies the finished scene's depth, one more copy
# goes into a texture of ours, in the game's list and in the one recorded for the right eye.
string(PREPEND REPLAY "#include \"scene_depth.hpp\"\n")
# (After the lines that frame_cost.hpp put there, above.)
set(_mirror_at "                    else orig(sh, a...);\n                }\n")
string(REPLACE "${_mirror_at}" "${_mirror_at}            if constexpr (Slot == 16) {
                if (!t_inErvrPresent && ::ac6::scenedepth::enabled()) {
                    const auto args = std::tuple<A...>(a...);
                    if (ID3D12Resource* own = ::ac6::scenedepth::store.take(std::get<0>(args), std::get<4>(args), std::get<5>(args))) {
                        D3D12_TEXTURE_COPY_LOCATION to{};
                        to.pResource = own;
                        if (mirror)
                            if (ID3D12GraphicsCommandList* sh = ShadowOf(self)) orig(sh, &to, 0, 0, 0, std::get<4>(args), nullptr);
                        orig(self, &to, 0, 0, 0, std::get<4>(args), nullptr);
                    }
                }
            }
" REPLAY "${REPLAY}")
# The shaders of the camera patch take 1.6 s to compile. The replay did that on the Present that first showed both eyes, and the
# picture stood still for it. They are compiled on a thread of their own from the moment the device is there.
string(REPLACE "std::atomic<bool> g_deviceHooked{false};\n" "void CompilePatchEarly();\nstd::atomic<bool> g_deviceHooked{false};\n" REPLAY "${REPLAY}")
string(REPLACE "        InstallPipelineHooks(d);   // before" "        CompilePatchEarly();\n        InstallPipelineHooks(d);   // before" REPLAY "${REPLAY}")
string(REPLACE "bool GpuPatcherInit(ID3D12Device* dev) {\n" "struct PatchShader { const char* name; ID3DBlob* code; ID3DBlob* error; HRESULT result; };
PatchShader g_patchShaders[] = {{\"CSClear\"}, {\"CSFind\"}, {\"CSCount\"}, {\"CSFold\"}, {\"CSFoldAll\"}, {\"CSPatch\"}, {\"CSRestore\"}};
std::once_flag g_patchCompiled;
// Whoever comes second waits until the first is done.
void CompilePatch() {
    std::call_once(g_patchCompiled, [] {
        const ULONGLONG from = GetTickCount64();
        for (PatchShader& p : g_patchShaders)
            p.result = D3DCompile(kPatchHLSL, sizeof(kPatchHLSL) - 1, \"ervr_replay_patch\", nullptr, nullptr, p.name, \"cs_5_0\", 0, 0, &p.code, &p.error);
        LOGI(\"[replay] camera patch compiled in %llu ms\", GetTickCount64() - from);
    });
}
void CompilePatchEarly() {
    try {
        std::thread([] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            CompilePatch();
        }).detach();
    } catch (...) {}   // then the Present does it, as before
}
// Hands the shader over: called once for each.
HRESULT TakePatchShader(const char* name, ID3DBlob** code, ID3DBlob** error) {
    CompilePatch();
    for (PatchShader& p : g_patchShaders) {
        if (strcmp(p.name, name) != 0) continue;
        *code = std::exchange(p.code, nullptr);
        *error = std::exchange(p.error, nullptr);
        return *code ? p.result : FAILED(p.result) ? p.result : E_FAIL;
    }
    return E_FAIL;
}
bool GpuPatcherInit(ID3D12Device* dev) {\n" REPLAY "${REPLAY}")
string(REPLACE "        if (FAILED(D3DCompile(kPatchHLSL, sizeof(kPatchHLSL) - 1, \"ervr_replay_patch\", nullptr, nullptr, e.name, \"cs_5_0\", 0, 0,
                              &cs, &err))) {" "        if (FAILED(TakePatchShader(e.name, &cs, &err))) {" REPLAY "${REPLAY}")
# The camera a picture was drawn with, for the add-on (src/picture_pose.hpp): read from the frame's own constants before the replay
# takes the list of them. The blocks are those CSFind looks for: a view matrix at +0 and its position at +240.
string(REPLACE "std::vector<std::pair<uint64_t, uint32_t>> TakeFrameViews() {\n" "std::vector<std::pair<uint64_t, uint32_t>> g_viewCarry;\n
std::vector<std::pair<uint64_t, uint32_t>> TakeFrameViews() {\n" REPLAY "${REPLAY}")
string(REPLACE "    static std::vector<std::pair<uint64_t, uint32_t>> s_carry;" "    auto& s_carry = g_viewCarry;" REPLAY "${REPLAY}")
string(REPLACE "bool ReplayStereoCanSubmit() {\n" [=[// Present thread. Gives the cameras of this frame's scene blocks to `take` until it returns false: three rows (axis, offset), and the position.
int ReplayStereoSceneCameras(void* context, bool (*take)(void*, const float*, const float*)) {
    if (!take || !g_ring.res || ReplayLevel() < 3) return 0;
    const uint8_t* const ring = CpuOf(g_ring.gpu, 256);
    if (!ring) return 0;
    const int n = std::min(g_frameCbvN.load(), kFrameCbv);
    const int cut = std::min(std::max(g_cbvAtLastExec.load(), 0), n);
    int given = 0, looked = 0;
    uint64_t last = 0;
    const auto look = [&](uint64_t va, uint32_t size) {
        if (size < 256 || va == last || (va & 15) || va < g_ring.gpu || va - g_ring.gpu + 256 > g_ring.size) return true;
        last = va;
        if (++looked > 4000) return false;   // write-combined memory: a tenth of a microsecond for each
        const uint8_t* const b = ring + (va - g_ring.gpu);
        float m[12], w[4], p[4];
        memcpy(w, b + 48, 16);
        if (!(std::fabs(w[0]) + std::fabs(w[1]) + std::fabs(w[2]) <= 1e-5f && std::fabs(w[3] - 1.f) <= 1e-5f)) return true;
        memcpy(m, b, 48);
        memcpy(p, b + 240, 16);
        for (int i = 0; i < 3; ++i) {
            const float *r = m + 4 * i, *s = m + 4 * ((i + 1) % 3);
            const float along = r[0] * p[0] + r[1] * p[1] + r[2] * p[2];
            if (!(std::fabs(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] - 1.f) <= 2e-3f && std::fabs(r[0] * s[0] + r[1] * s[1] + r[2] * s[2]) <= 2e-3f &&
                  std::fabs(r[3] + along) <= 1e-4f * std::max(1.f, std::fabs(along)))) return true;
        }
        ++given;
        return take(context, m, p);
    };
    for (const auto& [va, size] : g_viewCarry) if (!look(va, size)) return given;
    for (int i = 0; i < cut; ++i) if (!look(g_frameCbv[i].va, g_frameCbv[i].size)) return given;
    return given;
}

bool ReplayStereoCanSubmit() {
]=] REPLAY "${REPLAY}")
foreach(_part "auto& s_carry = g_viewCarry;" "uint32_t>> g_viewCarry;" "int ReplayStereoSceneCameras\\(void")
  if(NOT REPLAY MATCHES "${_part}")
    message(FATAL_ERROR "Unexpected ERVR replay revision: ${_part}")
  endif()
endforeach()
foreach(_part "scenedepth::store.take" "        CompilePatchEarly\\(\\);" "void CompilePatchEarly\\(\\);" "void CompilePatch\\(\\) {" "FAILED\\(TakePatchShader")
  if(NOT REPLAY MATCHES "${_part}")
    message(FATAL_ERROR "Unexpected ERVR replay revision: ${_part}")
  endif()
endforeach()
# The right eye's camera of the frame before. AC6 keeps it in the scene block at +448 (SC_PrevCameraPos; the camera itself is at +48).
# The replay moved it only while the camera stood still to 0.1 mm; else it stayed the left eye's, everything near seemed to have moved by
# the distance between the eyes, and antialiasing smeared the right eye. AC6VR_EYE_PREVIOUS=0: as before. tests/eye_previous.cpp.
# The fourth number there is worked out by the game: in about every second frame it is not 1 to the last bit (0x3f7ffffc to 0x3f800001).
string(REPLACE "    float3 pr = cp + D.xyz;\n" "    float3 pr = cp + D.xyz;
    bool scene = false;   // a scene block of this camera, whichever of its views moved it first
    if (size == 2048 && v.y == size && !(Pad.y & 256)) {
        const float4 now = asfloat(Ring.Load4(base + 48)), before = asfloat(Ring.Load4(base + 448));
        const float3 by = 1e-4 * max(1.0, abs(cp));
        scene = now.w == 1.0 && abs(before.w - 1.0) < 1e-5 && all(abs(before.xyz) < 1e30) && all(min(abs(now.xyz - cp), abs(now.xyz - pr)) <= by);
        if (scene && tid.x == 0) Put3(base + 448, asuint(before.xyz + D.xyz));
    }
" REPLAY "${REPLAY}")
string(REPLACE "!(size == 2048 && (Pad.x & Offset2048Bit(s))) && s + 12 <= size) {" "!(size == 2048 && (Pad.x & Offset2048Bit(s))) && !(scene && s == 448) && s + 12 <= size) {" REPLAY "${REPLAY}")
string(REPLACE "    const uint32_t rulesOff = (uint32_t)Cfg().replayRulesOff;\n" "    static const uint32_t leftBefore = [] {
        char v[4]{}; const bool off = GetEnvironmentVariableA(\"AC6VR_EYE_PREVIOUS\", v, sizeof v) == 1 && v[0] == '0';
        LOGI(\"[replay] the right eye's camera of the frame before: %s\", off ? \"as the game has it (AC6VR_EYE_PREVIOUS=0)\" : \"its own\");
        return off ? 256u : 0u;
    }();
    const uint32_t rulesOff = (uint32_t)Cfg().replayRulesOff | leftBefore;\n" REPLAY "${REPLAY}")
foreach(_part "Put3\\(base \\+ 448" "!\\(scene && s == 448\\)" "replayRulesOff \\| leftBefore")
  if(NOT REPLAY MATCHES "${_part}")
    message(FATAL_ERROR "Unexpected ERVR replay revision: ${_part}")
  endif()
endforeach()
# Light and shadow of the right eye, where no block of the frame is laid out as CSFind wants it: the camera from the scene's own constants.
# AC6VR_EYE_SCENE=0: as before. tests/eye_previous.cpp. (Before the steps that rename what the shaders read with: patch_copy.hpp.)
function(_scene_step _old _new)
  string(FIND "${REPLAY}" "${_old}" _scene_at)
  if(_scene_at EQUAL -1)
    message(FATAL_ERROR "Unexpected ERVR replay revision, the scene's camera: ${_old}")
  endif()
  string(REPLACE "${_old}" "${_new}" _scene_all "${REPLAY}")
  set(REPLAY "${_scene_all}" PARENT_SCOPE)
endfunction()
_scene_step([==[R"(// Every scene block of the frame against the camera CSFind kept]==] [==[R"(// Whole seconds hold no block of that kind (2026-12-23: AC TEST for minutes, a mission's quiet parts). Then the camera is
// taken from the constants the game's passes share (cbSceneParam, 2048 B: position +48, view +80, projection +256). Without
// it only what holds the camera itself was moved: the inverse view-projection and the sun's matrices stayed the left eye's,
// and in the right eye light and shadow lay beside what they belong to by the distance between the eyes.
// Stat +0 is 2 then. AC6VR_EYE_SCENE=0: as before.
[numthreads(64, 1, 1)]
void CSFindScene(uint3 dt : SV_DispatchThreadID) {
    if (dt.x >= ViewCount || Stat.Load(SlotOff) != 0 || (Pad.y & 512)) return;
    uint2 v = Views.Load2(dt.x * 8);
    if (v.y != 2048) return;
    uint b = v.x;
    float4 at = asfloat(Ring.Load4(b + 48));
    float3 p = at.xyz;
    if (at.w != 1.0 || !(distance(p, P.xyz) <= 3.0)) return;
    float4 r0 = asfloat(Ring.Load4(b + 80)), r1 = asfloat(Ring.Load4(b + 96)), r2 = asfloat(Ring.Load4(b + 112));
    if (abs(dot(r0.xyz, r0.xyz) - 1) > 2e-3 || abs(dot(r1.xyz, r1.xyz) - 1) > 2e-3 || abs(dot(r2.xyz, r2.xyz) - 1) > 2e-3) return;
    if (abs(dot(r0.xyz, r1.xyz)) > 2e-3 || abs(dot(r0.xyz, r2.xyz)) > 2e-3 || abs(dot(r1.xyz, r2.xyz)) > 2e-3) return;
    // -axis.p of a far place comes out of large numbers that cancel: the room is by the place, not by what is left.
    const float room = 1e-6 * max(100.0, max(abs(p.x), max(abs(p.y), abs(p.z))));
    if (!all(abs(float3(r0.w + dot(r0.xyz, p), r1.w + dot(r1.xyz, p), r2.w + dot(r2.xyz, p))) <= room)) return;
    float4 last = asfloat(Ring.Load4(b + 304));   // with perspective: a shadow's view has none
    if (!all(abs(last.xyw) <= 1e-4) || abs(abs(last.z) - 1) > 1e-4) return;
    // A square picture is not the screen's. Such a camera, 90 degrees wide, stood still for 8 s in a recording of 2026-12-23.
    if (abs(asfloat(Ring.Load(b + 256)) - asfloat(Ring.Load(b + 276))) < 1e-3) return;
    if (dot(r2.xyz, F.xyz) < 0.5 || dot(r0.xyz, R.xyz) < 0.5) return;
    uint was;
    Stat.InterlockedCompareExchange(SlotOff, 0, 2, was);
    if (was == 0) {
        Stat.Store3(SlotOff + 32, asuint(r0.xyz));
        Stat.Store3(SlotOff + 48, asuint(r1.xyz));
        Stat.Store3(SlotOff + 64, asuint(r2.xyz));
        Stat.Store3(SlotOff + 80, asuint(p));
        [unroll] for (uint i = 0; i < 4; ++i) Stat.Store4(SlotOff + 96 + 16 * i, Ring.Load4(b + 256 + 16 * i));   // projection
    }
}

)"
R"(// Every scene block of the frame against the camera CSFind kept]==])
_scene_step([==[{"CSFind"}, {"CSCount"}]==] [==[{"CSFind"}, {"CSFindScene"}, {"CSCount"}]==])
_scene_step([==[{"CSFind", &g.psoFind}, ]==] [==[{"CSFind", &g.psoFind}, {"CSFindScene", &g.psoFindScene}, ]==])
_scene_step([==[    ID3D12PipelineState* psoFind = nullptr;
]==] [==[    ID3D12PipelineState* psoFind = nullptr;
    ID3D12PipelineState* psoFindScene = nullptr;
]==])
_scene_step([==[    g.list->SetPipelineState(g.psoCount);
]==] [==[    g.list->SetPipelineState(g.psoFindScene);   // returns at once where CSFind found one
    g.list->Dispatch((n + 63) / 64, 1, 1);
    g.list->ResourceBarrier(1, &us);
    g.list->SetPipelineState(g.psoCount);
]==])
_scene_step([==[replayRulesOff | leftBefore;
]==] [==[replayRulesOff | leftBefore | sceneOff;
]==])
_scene_step([==[    static const uint32_t leftBefore = [] {
]==] [==[    static const uint32_t sceneOff = [] {
        char v[4]{}; const bool off = GetEnvironmentVariableA("AC6VR_EYE_SCENE", v, sizeof v) == 1 && v[0] == '0';
        LOGI("[replay] frames without the usual camera block: %s", off ? "light and shadow as the left eye's (AC6VR_EYE_SCENE=0)" : "the scene's own constants");
        return off ? 512u : 0u;
    }();
    static const uint32_t leftBefore = [] {
]==])
_scene_step([==[g_patchCamFound{0}, g_patchNone{0};
]==] [==[g_patchCamFound{0}, g_patchCamScene{0}, g_patchNone{0};
]==])
_scene_step([==[        if (st[0]) g_patchCamFound.fetch_add(1, std::memory_order_relaxed);
]==] [==[        if (st[0]) g_patchCamFound.fetch_add(1, std::memory_order_relaxed);
        if (st[0] == 2) g_patchCamScene.fetch_add(1, std::memory_order_relaxed);
]==])
_scene_step([==[        LOGI("[replay] 5 s camera patch: views made after a frame's last submission]==] [==[        LOGI("[replay] 5 s the frame's own camera from the scene's constants: %ld of %ld", g_patchCamScene.exchange(0), pf);
        LOGI("[replay] 5 s camera patch: views made after a frame's last submission]==])
# The same for the add-on, which asks what camera a picture was drawn with (src/picture_pose.hpp): only where the first layout gave none.
_scene_step([==[    for (const auto& [va, size] : g_viewCarry) if (!look(va, size)) return given;
    for (int i = 0; i < cut; ++i) if (!look(g_frameCbv[i].va, g_frameCbv[i].size)) return given;
    return given;
]==] [==[    for (const auto& [va, size] : g_viewCarry) if (!look(va, size)) return given;
    for (int i = 0; i < cut; ++i) if (!look(g_frameCbv[i].va, g_frameCbv[i].size)) return given;
    if (given) return given;
    looked = 0, last = 0;
    const auto scene = [&](uint64_t va, uint32_t size) {
        if (size != 2048 || va == last || (va & 15) || va < g_ring.gpu || va - g_ring.gpu + 2048 > g_ring.size) return true;
        last = va;
        if (++looked > 1000) return false;
        const uint8_t* const b = ring + (va - g_ring.gpu);
        float m[12], p[4], q[4];
        memcpy(p, b + 48, 16);
        if (p[3] != 1.f) return true;
        memcpy(q, b + 304, 16);
        if (!(std::fabs(q[0]) + std::fabs(q[1]) + std::fabs(q[3]) <= 1e-4f && std::fabs(std::fabs(q[2]) - 1.f) <= 1e-4f)) return true;
        memcpy(m, b + 80, 48);
        const float room = 1e-6f * std::max({100.f, std::fabs(p[0]), std::fabs(p[1]), std::fabs(p[2])});
        for (int i = 0; i < 3; ++i) {
            const float *r = m + 4 * i, *s = m + 4 * ((i + 1) % 3);
            if (!(std::fabs(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] - 1.f) <= 2e-3f && std::fabs(r[0] * s[0] + r[1] * s[1] + r[2] * s[2]) <= 2e-3f &&
                  std::fabs(r[3] + r[0] * p[0] + r[1] * p[1] + r[2] * p[2]) <= room)) return true;
        }
        ++given;
        return take(context, m, p);
    };
    for (const auto& [va, size] : g_viewCarry) if (!scene(va, size)) return given;
    for (int i = 0; i < cut; ++i) if (!scene(g_frameCbv[i].va, g_frameCbv[i].size)) return given;
    return given;
]==])
# Smoke and flames in blocks of 2x2 pixels (src/effect_rate.hpp). Off: AC6VR_COARSE_EFFECTS.
string(PREPEND REPLAY "#include \"effect_rate.hpp\"\n")
function(_effect_step _old _new)
  string(FIND "${REPLAY}" "${_old}" _effect_at)
  if(_effect_at EQUAL -1)
    message(FATAL_ERROR "Unexpected ERVR replay revision, effect rate: ${_old}")
  endif()
  string(REPLACE "${_old}" "${_new}" _effect_all "${REPLAY}")
  set(REPLAY "${_effect_all}" PARENT_SCOPE)
endfunction()
_effect_step("using PfnCreateGfxPso = " [==[// Does a pipeline draw smoke or flames (src/effect_rate.hpp)?
void NoteEffect(void* pso, const D3D12_SHADER_BYTECODE* ps, UINT n, const DXGI_FORMAT* targets, const D3D12_BLEND_DESC* blend, const D3D12_DEPTH_STENCIL_DESC* depth) {
    if (!pso || !::ac6::effectrate::requested()) return;
    const bool drawn = ps && ps->pShaderBytecode && ps->BytecodeLength;
    ::ac6::effectrate::pipelines.made(pso, drawn && ::ac6::effectrate::effect(ShaderDebugName(ps->pShaderBytecode, ps->BytecodeLength), n, targets, blend, depth));
}
void NoteEffect(void* pso, const D3D12_GRAPHICS_PIPELINE_STATE_DESC* d) {
    if (d) NoteEffect(pso, &d->PS, d->NumRenderTargets, d->RTVFormats, &d->BlendState, &d->DepthStencilState);
}
void NoteEffect(void* pso, const D3D12_PIPELINE_STATE_STREAM_DESC* d) {
    const auto* t = reinterpret_cast<const D3D12_RT_FORMAT_ARRAY*>(StreamShader(d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_RENDER_TARGET_FORMATS));
    const auto* z = StreamShader(d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL);
    if (!z) z = StreamShader(d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_DEPTH_STENCIL1);   // begins with the same members
    NoteEffect(pso, StreamShader(d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_PS), t ? t->NumRenderTargets : 0, t ? t->RTFormats : nullptr,
               reinterpret_cast<const D3D12_BLEND_DESC*>(StreamShader(d, D3D12_PIPELINE_STATE_SUBOBJECT_TYPE_BLEND)), reinterpret_cast<const D3D12_DEPTH_STENCIL_DESC*>(z));
}
using PfnCreateGfxPso = ]==])
_effect_step("NoteCost(*pp, desc);" "NoteCost(*pp, desc); NoteEffect(*pp, desc);")
_effect_step([==[Slot == 21 || Slot == 46 || Slot == 59 || Slot == 68) {
                if (::ac6::unseen::requested()]==] [==[Slot == 21 || Slot == 25 || Slot == 46 || Slot == 59 || Slot == 68) {
                if (::ac6::unseen::requested()]==])
_effect_step("if constexpr (Slot == 11) unseen = {};" "if constexpr (Slot == 11) { unseen = {}; unseen.pipeline(::ac6::effectrate::coarse(std::get<0>(std::tuple<A...>(a...)))); }
                        else if constexpr (Slot == 25) unseen.pipeline(::ac6::effectrate::coarse(std::get<0>(std::tuple<A...>(a...))));")
_effect_step("        s->unseen = {};" "        s->unseen = {}; s->unseen.pipeline(::ac6::effectrate::coarse(pso));")
_effect_step("void ReplayStereoOnPresent(const Dx12Frame& f) {
" [==[void ReplayStereoOnPresent(const Dx12Frame& f) {
    if (::ac6::effectrate::requested()) {
        const bool coarse = ::ac6::effectrate::frame(GetTickCount64());
        if (::ac6::effectrate::own().turns) ::ac6::framecost::variant = coarse;
        static uint32_t told = 0;
        if (const uint32_t n = ::ac6::effectrate::pipelines.size(); n && (told == 0 || n >= told * 2)) {
            told = n;
            LOGI("[replay] smoke and flames in blocks of 2x2 pixels (AC6VR_COARSE_EFFECTS=1%s): %u pipelines", ::ac6::effectrate::own().turns ? "a" : "", n);
        }
    }
]==])
# A camera is made of numbers. CSFind refuses a block by "farther than", "not near": fxc writes !(a <= b) as a > b, and what is no number (NaN) is greater
# than nothing. So a block with any upright matrix at its start - the unit matrix, that of an object - and something left over in memory where the
# place would be passed for the frame's camera, and the first to be found wins: in 1 to 20 of 100 frames of a mission it was such a one (2026-12-24, 42g: all of 233).
# Nothing of the screen's was moved then, the right eye was drawn from the left eye's place for that frame, and where the picture's colour matrix, a unit matrix
# too, was taken for one of that camera's rows, the distance between the eyes was added to its red. The bits say what is a number. tests/patch_copy.cpp.
function(_number_step _old _new)
  string(FIND "${REPLAY}" "${_old}" _number_at)
  string(FIND "${REPLAY}" "${_old}" _number_last REVERSE)
  if(_number_at EQUAL -1 OR NOT _number_at EQUAL _number_last)
    message(FATAL_ERROR "Unexpected ERVR replay revision, a camera is made of numbers: ${_old}")
  endif()
  string(REPLACE "${_old}" "${_new}" _number_all "${REPLAY}")
  set(REPLAY "${_number_all}" PARENT_SCOPE)
endfunction()
_number_step([==[bool Near(float a, float b, float rel) { return abs(a - b) <= rel * max(1.0, abs(b)); }
]==] [==[bool Near(float a, float b, float rel) { return abs(a - b) <= rel * max(1.0, abs(b)); }
// By the bits: a comparison lets through what is no number, as fxc turns it round (CMakeLists.txt).
bool Numbers(float4 v) { return all((asuint(v) & 0x7f800000u) != 0x7f800000u); }
bool CameraNumbers(float4 r0, float4 r1, float4 r2, float4 r3, float3 p) {
    return Numbers(r0) && Numbers(r1) && Numbers(r2) && Numbers(r3) && Numbers(float4(p, 0));
}
]==])
_number_step([==[    if (distance(p, P.xyz) > 3.0 || dot(r2.xyz, F.xyz) < 0.5 || dot(r0.xyz, R.xyz) < 0.5) return;
]==] [==[    if (distance(p, P.xyz) > 3.0 || dot(r2.xyz, F.xyz) < 0.5 || dot(r0.xyz, R.xyz) < 0.5) return;
    if (!CameraNumbers(r0, r1, r2, r3, p)) return;
]==])
_number_step([==[    if (dot(r2.xyz, F.xyz) < 0.5 || dot(r0.xyz, R.xyz) < 0.5) return;
]==] [==[    if (dot(r2.xyz, F.xyz) < 0.5 || dot(r0.xyz, R.xyz) < 0.5) return;
    if (!CameraNumbers(r0, r1, r2, last, p)) return;
]==])
_number_step([==[    if (distance(p, P.xyz) > 3.0) return;
]==] [==[    if (distance(p, P.xyz) > 3.0) return;
    if (!CameraNumbers(r0, r1, r2, r3, p)) return;
]==])
# The camera patch looks at a copy of the frame's constants in the graphics card's own memory (src/patch_copy.hpp). Off: AC6VR_PATCH_COPY.
string(PREPEND REPLAY "#include \"patch_copy.hpp\"\n")
function(_patch_step _old _new)
  string(FIND "${REPLAY}" "${_old}" _patch_at)
  if(_patch_at EQUAL -1)
    message(FATAL_ERROR "Unexpected ERVR replay revision, patch copy: ${_old}")
  endif()
  string(REPLACE "${_old}" "${_new}" _patch_all "${REPLAY}")
  set(REPLAY "${_patch_all}" PARENT_SCOPE)
endfunction()
_patch_step("Ring.Load4(" "At4(")
_patch_step("Ring.Load3(" "At3(")
_patch_step("Ring.Load(" "At1(")
_patch_step("Views.Load2(gid.x * 8)" "View(gid.x)")
_patch_step("Views.Load2(dt.x * 8)" "View(dt.x)")
_patch_step("    Ring.Store(addr, val);\n" "    Store(addr, val);\n")
_patch_step([==[#define UNDO_CAP 32768
]==] [==[#define UNDO_CAP 32768
#ifdef SEEN_COPY   // src/patch_copy.hpp: read is a copy of the ring's parts; written are both
RWByteAddressBuffer Seen : register(u4);
static uint gTo = 0;   // from an offset in the ring to the same bytes in the copy, for the view at hand
uint2 View(uint i) { uint3 v = Views.Load3(i * 12); gTo = v.z; return v.xy; }
uint At1(uint a) { return Seen.Load(a + gTo); }
uint3 At3(uint a) { return Seen.Load3(a + gTo); }
uint4 At4(uint a) { return Seen.Load4(a + gTo); }
void Store(uint a, uint v) { Ring.Store(a, v); Seen.Store(a + gTo, v); }
#else
uint2 View(uint i) { return Views.Load2(i * 8); }
uint At1(uint a) { return Ring.Load(a); }
uint3 At3(uint a) { return Ring.Load3(a); }
uint4 At4(uint a) { return Ring.Load4(a); }
void Store(uint a, uint v) { Ring.Store(a, v); }
#endif
]==])
_patch_step([==[        const ULONGLONG from = GetTickCount64();
        for (PatchShader& p]==] [==[        const ULONGLONG from = GetTickCount64();
        const D3D_SHADER_MACRO copied[] = {{"SEEN_COPY", "1"}, {nullptr, nullptr}};
        const D3D_SHADER_MACRO* const how = ::ac6::patchcopy::requested() ? copied : nullptr;
        for (PatchShader& p]==])
_patch_step([==["ervr_replay_patch", nullptr, nullptr, p.name]==] [==["ervr_replay_patch", how, nullptr, p.name]==])
_patch_step("    D3D12_ROOT_PARAMETER rp[6]{};\n" "    D3D12_ROOT_PARAMETER rp[7]{};
    rp[6].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;   // the copy (src/patch_copy.hpp)
    rp[6].Descriptor = {4, 0};
    rp[6].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;\n")
_patch_step("rsd{6, rp, 0," "rsd{::ac6::patchcopy::requested() ? 7u : 6u, rp, 0,")
_patch_step("    bd.Width = (uint64_t)GpuPatcher::kSlots * GpuPatcher::kMaxViews * 8;\n" "    bd.Width = (uint64_t)GpuPatcher::kSlots * GpuPatcher::kMaxViews * 12;\n")
_patch_step("    uint32_t* out = (uint32_t*)(g.viewsCpu + (size_t)s * GpuPatcher::kMaxViews * 8);\n" "    uint32_t* out = (uint32_t*)(g.viewsCpu + (size_t)s * GpuPatcher::kMaxViews * 12);
    // src/patch_copy.hpp: each view with the way from the ring to the copy, or 0 where the ring itself is looked at.
    auto& copy = ::ac6::patchcopy::copy;
    const bool seen = ::ac6::patchcopy::requested() != 0;
    bool copied = seen && !::ac6::patchcopy::resting(GetTickCount64());
    copy.pieces.clear();\n")
_patch_step("        out[n * 2] = (uint32_t)(va - g_ring.gpu);
        out[n * 2 + 1] = sz;
" "        if (seen) {
            out[n * 3] = (uint32_t)(va - g_ring.gpu);
            out[n * 3 + 1] = sz;
            out[n * 3 + 2] = copied ? copy.pieces.add((uint32_t)(va - g_ring.gpu), sz) : 0;
        } else {
            out[n * 2] = (uint32_t)(va - g_ring.gpu);
            out[n * 2 + 1] = sz;
        }
")
_patch_step([==[    GpuTimingCollect(s);   // the slot's previous frame has finished: its stamps are in
]==] [==[    GpuTimingCollect(s);   // the slot's previous frame has finished: its stamps are in
    if (copied) {
        const uint32_t room = copy.pieces.bytes();
        copied = g_dev && copy.fits(g_dev, g_replayFence, g_replayFenceVal + 1);
        if (copied && ::ac6::patchcopy::requested() == 1) copied = copy.submit(g_dev, g_ring.res, g_replayFence, g_replayFenceVal, s);
        static ULONGLONG s_said = 0;
        static bool s_first = true;
        if (const ULONGLONG now = GetTickCount64(); (copied && std::exchange(s_first, false)) || now - s_said >= 5000) {
            s_said = now;
            LOGI("[replay] camera patch from a copy (AC6VR_PATCH_COPY=%d%s): %u views in %zu pieces, %.2f MB%s", ::ac6::patchcopy::requested(),
                 ::ac6::patchcopy::own().turns ? "a" : "", n, copy.pieces.list().size(), room / 1048576.0,
                 copied ? "" : copy.failed() ? ", not made: the copy failed" : ", not made: no room yet");
        }
        if (!copied)
            for (uint32_t i = 0; i < n; ++i) out[i * 3 + 2] = 0;
    }
    if (::ac6::patchcopy::own().turns) ::ac6::framecost::variant = copied;
]==])
_patch_step([==[    if (g.rbCpu) g.list->EndQuery(g.qh, D3D12_QUERY_TYPE_TIMESTAMP, (UINT)s * 3 + 0);
]==] [==[    if (g.rbCpu) g.list->EndQuery(g.qh, D3D12_QUERY_TYPE_TIMESTAMP, (UINT)s * 3 + 0);
    if (copied && ::ac6::patchcopy::requested() == 2) copy.into(g.list, g_ring.res);
]==])
_patch_step([==[    g.list->SetComputeRootShaderResourceView(1, g.views->GetGPUVirtualAddress() + (uint64_t)s * GpuPatcher::kMaxViews * 8);
]==] [==[    g.list->SetComputeRootShaderResourceView(1, g.views->GetGPUVirtualAddress() + (uint64_t)s * GpuPatcher::kMaxViews * 12);
    if (seen) g.list->SetComputeRootUnorderedAccessView(6, copied ? copy.memory()->GetGPUVirtualAddress() : g_ring.gpu);
]==])
_patch_step([==[patchList = GpuPatchList(c, vas);
]==] [==[patchList = GpuPatchList(c, vas);
        ::ac6::patchcopy::copy.before(f.queue, g_origWait);   // nothing to wait for unless it was just submitted
]==])
# Gaps between threads. The two trampolines are stored one after the other: a list opened in between called
# an empty g_listReset. A volume the game frees while the right eye's lists are being made is used by the
# submission that signals next, not by the last one. And the camera of a frame without one was left unset.
string(REPLACE "|| !g_listClose) return nullptr;" "|| !g_listClose || !g_listReset) return nullptr;" REPLAY "${REPLAY}")
string(REPLACE "{it->right, g_replayFenceVal}" "{it->right, g_replayFenceVal + 1}" REPLAY "${REPLAY}")
string(REPLACE "{it->save, g_replayFenceVal}" "{it->save, g_replayFenceVal + 1}" REPLAY "${REPLAY}")
string(REPLACE "        CamPatch c;\n        bool haveCam" "        CamPatch c{};\n        bool haveCam" REPLAY "${REPLAY}")
foreach(_part "!g_listClose \\|\\| !g_listReset" "it->right, g_replayFenceVal \\+ 1" "it->save, g_replayFenceVal \\+ 1" "CamPatch c{}")
  if(NOT REPLAY MATCHES "${_part}")
    message(FATAL_ERROR "Unexpected ERVR replay revision: ${_part}")
  endif()
endforeach()
# The lens flares' fade runs once a frame, not once for each eye (src/flare_once.hpp). Off: AC6VR_FLARE_ONCE.
string(PREPEND REPLAY "#include \"flare_once.hpp\"\n")
function(_flare_step _old _new)
  string(FIND "${REPLAY}" "${_old}" _flare_at)
  if(_flare_at EQUAL -1)
    message(FATAL_ERROR "Unexpected ERVR replay revision, lens flares: ${_old}")
  endif()
  string(REPLACE "${_old}" "${_new}" _flare_all "${REPLAY}")
  set(REPLAY "${_flare_all}" PARENT_SCOPE)
endfunction()
_flare_step([==[    if (!g_simOnce || !pso) return;
    std::string name;
]==] [==[    if (::ac6::flareonce::requested())
        ::ac6::flareonce::pipelines.made(pso, cs && cs->pShaderBytecode && ::ac6::flareonce::isFlare(ShaderDebugName(cs->pShaderBytecode, cs->BytecodeLength)));
    if (!g_simOnce || !pso) return;
    std::string name;
]==])
_flare_step([==[    ::ac6::eyehistory::List kept;
]==] [==[    ::ac6::eyehistory::List kept;
    ::ac6::flareonce::List flare;
]==])
_flare_step([==[        s->kept = {::ac6::eyehistory::pipelines.has(pso), 0};
]==] [==[        s->kept = {::ac6::eyehistory::pipelines.has(pso), 0};
        ::ac6::flareonce::bound(s->flare, pso);
]==])
_flare_step([==[            // ReplaySimulateOnce: the list's pipeline (ClearState]==] [==[            if constexpr (Slot == 11 || Slot == 14 || Slot == 25 || Slot == 59 || Slot == 75) {   // src/flare_once.hpp
                if (::ac6::flareonce::requested() && !t_inErvrPresent && ShadowOf(self) && t_lastShadow) {
                    if constexpr (Slot == 75) ::ac6::flareonce::bound(t_lastShadow->flare, nullptr);
                    else if constexpr (Slot == 11 || Slot == 25) ::ac6::flareonce::bound(t_lastShadow->flare, std::get<0>(std::tuple<A...>(a...)));
                    else if (::ac6::flareonce::leaveOut(t_lastShadow->flare)) mirror = false;
                }
            }
            // ReplaySimulateOnce: the list's pipeline (ClearState]==])
_flare_step([==[    if (g_skipShadowMap) LOGI("[replay] 5 s shadow-map draws]==] [==[    if (::ac6::flareonce::requested())
        LOGI("[replay] 5 s lens flare fades left out of the replay: %llu (AC6VR_FLARE_ONCE=%d%s)", ::ac6::flareonce::left.exchange(0),
             ::ac6::flareonce::requested(), ::ac6::flareonce::own().turns ? "a" : "");
    if (g_skipShadowMap) LOGI("[replay] 5 s shadow-map draws]==])
# Fog volumes that are filled anew in every frame are not copied for each eye (src/fog_copies.hpp). Off: AC6VR_FOG_COPIES.
string(PREPEND REPLAY "#include \"fog_copies.hpp\"\n#include <utility>\n")
function(_fog_step _old _new)
  string(FIND "${REPLAY}" "${_old}" _fog_at)
  if(_fog_at EQUAL -1)
    message(FATAL_ERROR "Unexpected ERVR replay revision, fog copies: ${_old}")
  endif()
  string(REPLACE "${_old}" "${_new}" _fog_all "${REPLAY}")
  set(REPLAY "${_fog_all}" PARENT_SCOPE)
endfunction()
_fog_step([==[    if (!g_simOnce || !pso) return;
    std::string name;
]==] [==[    if (::ac6::fogcopies::requested())
        ::ac6::fogcopies::pipelines.made(pso, cs && cs->pShaderBytecode ? ::ac6::fogcopies::passOf(ShaderDebugName(cs->pShaderBytecode, cs->BytecodeLength))
                                                                        : ::ac6::fogcopies::Pass::None);
    if (!g_simOnce || !pso) return;
    std::string name;
]==])
_fog_step([==[    ::ac6::eyehistory::List kept;
]==] [==[    ::ac6::eyehistory::List kept;
    ::ac6::fogcopies::Pass fog{};   // the fog shader bound now
]==])
_fog_step([==[        s->kept = {::ac6::eyehistory::pipelines.has(pso), 0};
]==] [==[        s->kept = {::ac6::eyehistory::pipelines.has(pso), 0};
        s->fog = ::ac6::fogcopies::pipelines.of(pso);
]==])
_fog_step([==[            // ReplaySimulateOnce: the list's pipeline (ClearState]==] [==[            if constexpr (Slot == 11 || Slot == 14 || Slot == 25 || Slot == 59 || Slot == 75) {   // src/fog_copies.hpp
                if (::ac6::fogcopies::requested() && !t_inErvrPresent && ShadowOf(self) && t_lastShadow) {
                    auto& fog = t_lastShadow->fog;
                    if constexpr (Slot == 75) fog = {};
                    else if constexpr (Slot == 11 || Slot == 25) fog = ::ac6::fogcopies::pipelines.of(std::get<0>(std::tuple<A...>(a...)));
                    else if (fog != ::ac6::fogcopies::Pass::None) {
                        const bool once = ::ac6::fogcopies::once.load(std::memory_order_relaxed);
                        if (once) mirror = false;
                        t_lastShadow->volStates.push_back({nullptr, (uint32_t)fog | (once ? ::ac6::fogcopies::kOnce : 0)});
                    }
                }
            }
            // ReplaySimulateOnce: the list's pipeline (ClearState]==])
_fog_step([==[    {   // where the game left each volume this frame (the last transition wins]==] [==[    const bool fogRests = ::ac6::fogcopies::resting(GetTickCount64());
    bool fogOnce = false;   // this frame's second eye went without the fog's passes
    if (::ac6::fogcopies::requested()) {   // src/fog_copies.hpp
        auto& watch = ::ac6::fogcopies::watch;
        std::vector<::ac6::fogcopies::Volume> all;
        for (const EyeVolume& v : g_vols)
            if (v.desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D)
                all.push_back({v.res, (uint32_t)v.desc.Width, v.desc.Height, v.desc.DepthOrArraySize, (uint32_t)v.desc.Format, (uint32_t)v.state});
        watch.begin(all);
        for (Shadow* sh : batch)
            for (auto& [r, st] : sh->volStates) {
                if (!r && (st & ::ac6::fogcopies::kOnce)) fogOnce = true;
                r ? watch.moved(r, st) : watch.ran((::ac6::fogcopies::Pass)(st & 0xFF));
            }
        if (watch.end()) LOGI("[replay] fog volumes: %d need no copy for each eye (AC6VR_FOG_COPIES=%d%s)", watch.count(),
                              ::ac6::fogcopies::requested(), ::ac6::fogcopies::own().turns ? "a" : "");
        if (::ac6::fogcopies::own().turns) ::ac6::framecost::variant = !fogRests;
        const bool next = ::ac6::fogcopies::requested() == 3 && !fogRests && watch.regular();
        if (::ac6::fogcopies::once.exchange(next) != next && !::ac6::fogcopies::own().turns)
            LOGI("[replay] fog volumes: worked out %s", next ? "once for both eyes" : "for each eye");
    }
    {   // where the game left each volume this frame (the last transition wins]==])
_fog_step([==[    std::vector<EyeVolume*> vs;
]==] [==[    std::vector<EyeVolume*> vs, spare;
]==])
_fog_step([==[        if (!v.right || !v.save) {
            const D3D12_HEAP_PROPERTIES hp]==] [==[        if (fogOnce ? ::ac6::fogcopies::watch.fog(v.res) : !fogRests && ::ac6::fogcopies::watch.spare(v.res)) {
            spare.push_back(&v);
            if (!::ac6::fogcopies::own().turns)   // nor the memory for them
                for (ID3D12Resource** own : {&v.right, &v.save})
                    if (ID3D12Resource* old = std::exchange(*own, nullptr)) g_volGraveyard.push_back({old, g_replayFenceVal + 1});
            v.rightValid = false;
            continue;
        }
        if (!v.right || !v.save) {
            const D3D12_HEAP_PROPERTIES hp]==])
_fog_step([==[        if (!post.empty()) l->ResourceBarrier((UINT)post.size(), post.data());
        g_listClose(l);
]==] [==[        if (!post.empty()) l->ResourceBarrier((UINT)post.size(), post.data());
        if (::ac6::fogcopies::nonsense()) for (EyeVolume* v : spare) FogNonsense(dev, l, v->res, v->desc, v->state);
        g_listClose(l);
]==])
_fog_step([==[// Present thread: this frame's transitions (its lists in submission order) say where]==] [==[// AC6VR_FOG_COPIES=2: a volume that nobody should read is filled with a bright pattern. The buffer stays for the session.
void FogNonsense(ID3D12Device* dev, ID3D12GraphicsCommandList* l, ID3D12Resource* r, const D3D12_RESOURCE_DESC& d, D3D12_RESOURCE_STATES state) {
    static ID3D12Resource* s_from = nullptr;
    constexpr UINT64 kBytes = 32ull << 20;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT at{};
    UINT64 bytes = 0;
    dev->GetCopyableFootprints(&d, 0, 1, 0, &at, nullptr, nullptr, &bytes);
    if (!s_from) {
        const D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_UPLOAD, D3D12_CPU_PAGE_PROPERTY_UNKNOWN, D3D12_MEMORY_POOL_UNKNOWN, 0, 0};
        const D3D12_RESOURCE_DESC b{D3D12_RESOURCE_DIMENSION_BUFFER, 0, kBytes, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
        void* p = nullptr;
        if (FAILED(dev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&s_from)))) { s_from = nullptr; return; }
        if (FAILED(s_from->Map(0, nullptr, &p))) { s_from->Release(); s_from = nullptr; return; }
        for (size_t i = 0; i < kBytes / 4; ++i) static_cast<uint32_t*>(p)[i] = 0x51404200u;   // half floats: 3, 42
        s_from->Unmap(0, nullptr);
        LOGI("[replay] fog volumes: what is not copied is filled with nonsense (a test)");
    }
    if (bytes > kBytes || state == D3D12_RESOURCE_STATE_COPY_DEST) return;
    D3D12_RESOURCE_BARRIER x{};
    x.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    x.Transition = {r, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, state, D3D12_RESOURCE_STATE_COPY_DEST};
    l->ResourceBarrier(1, &x);
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = r; to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    from.pResource = s_from; from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; from.PlacedFootprint = at;
    l->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::swap(x.Transition.StateBefore, x.Transition.StateAfter);
    l->ResourceBarrier(1, &x);
}

// Present thread: this frame's transitions (its lists in submission order) say where]==])
_fog_step([==[        g_vols.erase(it);
]==] [==[        ::ac6::fogcopies::watch.gone(r);
        g_vols.erase(it);
]==])
# On the monitor there is one eye (src/view_mode.hpp): nothing is recorded twice and no signal of the game is held. The
# hooks stay: the depth for the markers and the frame's cost hang on them.
# With picture_pose.hpp the list of the frame's constants stays, too: the camera of the picture is read from it. The replay
# would empty it, so that is done here, at the present, after the add-on has read it.
string(PREPEND REPLAY "#include \"view_mode.hpp\"\n")
foreach(_part "            if (ReplayLevel() >= 2) g_frameCbvArmed.store(true);" "            if (ReplayLevel() > 0) {\n                g_shadowOn.store(true);"
              "    if (ReplayLevel() > 0 && g_origExec) {\n        // Hold the game's fence signals")
  string(FIND "${REPLAY}" "${_part}" _desk_at)
  if(_desk_at LESS 0)
    message(FATAL_ERROR "The replay changed: desktop display")
  endif()
endforeach()
if(REPLAY MATCHES "g_viewCarry;")
  string(REPLACE "    if (ReplayLevel() > 0 && g_origExec) {\n        // Hold the game's fence signals" [=[    if (::ac6::viewmode::desktop()) {
        g_rootCbvN.store(0);   // noted for the replay in every frame, and emptied by nobody else here
        const int n = std::min(g_frameCbvN.exchange(0), kFrameCbv);
        const int cut = std::min(std::max(g_cbvAtLastExec.exchange(0), 0), n);
        g_viewCarry.clear();   // made after the frame's last submission: the next frame's
        for (int i = cut; i < n; ++i) g_viewCarry.push_back({g_frameCbv[i].va, g_frameCbv[i].size});
    }
    if (ReplayLevel() > 0 && g_origExec) {
        // Hold the game's fence signals]=] REPLAY "${REPLAY}")
else()
  string(REPLACE "    if (ReplayLevel() > 0 && g_origExec) {\n        // Hold the game's fence signals" "    if (::ac6::viewmode::desktop()) g_rootCbvN.store(0);\n    if (ReplayLevel() > 0 && g_origExec) {\n        // Hold the game's fence signals" REPLAY "${REPLAY}")
  string(REPLACE "            if (ReplayLevel() >= 2) g_frameCbvArmed.store(true);" "            if (ReplayLevel() >= 2 && !::ac6::viewmode::desktop()) g_frameCbvArmed.store(true);" REPLAY "${REPLAY}")
endif()
string(REPLACE "            if (ReplayLevel() > 0) {\n                g_shadowOn.store(true);" "            if (ReplayLevel() > 0 && !::ac6::viewmode::desktop()) {\n                g_shadowOn.store(true);" REPLAY "${REPLAY}")
string(REPLACE "    if (ReplayLevel() > 0 && g_origExec) {\n        // Hold the game's fence signals" "    if (ReplayLevel() > 0 && g_origExec && !::ac6::viewmode::desktop()) {\n        // Hold the game's fence signals" REPLAY "${REPLAY}")
# For measurements (AC6VR_STALL_LOG): what the queues waited for in a frame that took too long (src/stall_log.hpp).
string(PREPEND REPLAY "#include \"stall_log.hpp\"\n")
string(REPLACE "    if (Ev* e = Rec(EvExec)) {\n" "    if (n) ::ac6::stall::note(::ac6::stall::Kind::submit, q, q == g_gameQueue.load(std::memory_order_relaxed), nullptr, n, t_inErvrPresent);\n    if (Ev* e = Rec(EvExec)) {\n" REPLAY "${REPLAY}")
string(REPLACE "    for (const HeldSignal& h : g_held) g_origSignal(h.q, h.f, h.v);\n" "    for (const HeldSignal& h : g_held) { ::ac6::stall::note(::ac6::stall::Kind::released, h.q, true, h.f, h.v, true); g_origSignal(h.q, h.f, h.v); }\n" REPLAY "${REPLAY}")
string(REPLACE "        g_held.push_back({q, f, v});\n" "        g_held.push_back({q, f, v});\n        ::ac6::stall::note(::ac6::stall::Kind::held, q, true, f, v, false);\n" REPLAY "${REPLAY}")
string(REPLACE "    return g_origSignal(q, f, v);\n}\nHRESULT STDMETHODCALLTYPE HkWait(ID3D12CommandQueue* q, ID3D12Fence* f, UINT64 v) {\n"
  "    ::ac6::stall::note(::ac6::stall::Kind::signal, q, q == g_gameQueue.load(std::memory_order_relaxed), f, v, t_inErvrPresent);\n    return g_origSignal(q, f, v);\n}\nHRESULT STDMETHODCALLTYPE HkWait(ID3D12CommandQueue* q, ID3D12Fence* f, UINT64 v) {\n    ::ac6::stall::note(::ac6::stall::Kind::wait, q, q == g_gameQueue.load(std::memory_order_relaxed), f, v, t_inErvrPresent);\n" REPLAY "${REPLAY}")
string(REPLACE "    if (Ev* e = Rec(EvCpuWait)) { e->a = f; e->v = v; }\n" "    if (Ev* e = Rec(EvCpuWait)) { e->a = f; e->v = v; }\n    ::ac6::stall::note(::ac6::stall::Kind::cpuWait, nullptr, false, f, v, t_inErvrPresent);\n" REPLAY "${REPLAY}")
foreach(_part "Kind::submit, q" "Kind::released, h.q" "Kind::held, q" "Kind::signal, q" "Kind::wait, q" "Kind::cpuWait, nullptr")
  if(NOT REPLAY MATCHES "${_part}")
    message(FATAL_ERROR "Unexpected ERVR replay revision for the stall log: ${_part}")
  endif()
endforeach()
# AC6VR_VIEW_LISTS (src/view_list.hpp): the recording threads no longer wait for each other at the list of the frame's views.
string(PREPEND REPLAY "#include \"view_list.hpp\"\n")
function(_views_step from to)
  string(FIND "${REPLAY}" "${from}" _views_at)
  if(_views_at LESS 0)
    message(FATAL_ERROR "The replay changed: lists of views: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" REPLAY "${REPLAY}")
  set(REPLAY "${REPLAY}" PARENT_SCOPE)
endfunction()
_views_step("    g_origCreateCbv(d, desc, h);\n    g_cbvCreates.fetch_add(1, std::memory_order_relaxed);\n"
  "    g_origCreateCbv(d, desc, h);\n    const bool apart = ::ac6::views::apart();\n    if (!apart) g_cbvCreates.fetch_add(1, std::memory_order_relaxed);   // for the census alone\n")
_views_step("    if (desc && g_frameCbvArmed.load(std::memory_order_relaxed)) {\n        const int i = "
  "    if (apart) {\n        if (desc) ::ac6::views::way.lists->add(desc->BufferLocation, desc->SizeInBytes);\n    } else if (desc && g_frameCbvArmed.load(std::memory_order_relaxed)) {\n        const int i = ")
_views_step("    const int i = g_frameCbvN.fetch_add(1, std::memory_order_relaxed);\n    if (i < kFrameCbv) g_frameCbv[i] = {g_ring.gpu + off, (uint32_t)n, 0, GetCurrentThreadId()};\n"
  "    if (::ac6::views::apart()) ::ac6::views::way.lists->add(g_ring.gpu + off, (uint32_t)n);\n    else if (const int i = g_frameCbvN.fetch_add(1, std::memory_order_relaxed); i < kFrameCbv) g_frameCbv[i] = {g_ring.gpu + off, (uint32_t)n, 0, GetCurrentThreadId()};\n")
_views_step("            if (!t_inErvrPresent) g_cbvAtLastExec.store(g_frameCbvN.load(std::memory_order_relaxed), std::memory_order_relaxed);\n"
  "            if (!t_inErvrPresent) { g_cbvAtLastExec.store(g_frameCbvN.load(std::memory_order_relaxed), std::memory_order_relaxed); ::ac6::views::way.lists->submitted(); }\n")
_views_step("        g_viewCarry.clear();   // made after the frame's last submission: the next frame's\n" "        g_viewCarry.clear();   // made after the frame's last submission: the next frame's\n        ::ac6::views::way.lists->drop();\n")
_views_step("    ::ac6::views::sortUnique(vas);\n" "    ::ac6::views::way.lists->take(vas);\n    ::ac6::views::sortUnique(vas);\n")
_views_step("    for (int i = 0; i < cut; ++i) if (!look(g_frameCbv[i].va, g_frameCbv[i].size)) return given;\n"
  "    for (int i = 0; i < cut; ++i) if (!look(g_frameCbv[i].va, g_frameCbv[i].size)) return given;\n    ::ac6::views::way.lists->peek(look);\n")
# The second search over the frame's views, where the set with CSFindScene is laid (the camera from the scene's own constants).
set(_views_known 14)
string(FIND "${REPLAY}" "if (!scene(g_frameCbv[i].va, g_frameCbv[i].size)) return given;\n" _views_scene)
if(NOT _views_scene EQUAL -1)
  _views_step("    for (int i = 0; i < cut; ++i) if (!scene(g_frameCbv[i].va, g_frameCbv[i].size)) return given;\n"
    "    for (int i = 0; i < cut; ++i) if (!scene(g_frameCbv[i].va, g_frameCbv[i].size)) return given;\n    ::ac6::views::way.lists->peek(scene);\n")
  set(_views_known 16)
endif()
# The shared array is empty while the lists are in use: whoever begins to read it has to look into them as well.
string(REPLACE "g_frameCbv[" "" _views_without "${REPLAY}")
string(LENGTH "${REPLAY}" _views_a)
string(LENGTH "${_views_without}" _views_b)
math(EXPR _views_places "(${_views_a} - ${_views_b}) / 11")
if(NOT _views_places EQUAL _views_known)
  message(FATAL_ERROR "src/view_list.hpp: g_frameCbv is used in ${_views_places} places, ${_views_known} are known. A new reader needs way.lists->peek() too (see _views_step above).")
endif()
_views_step("    static bool s_installed = false;\n    if (!s_installed) {\n        s_installed = true;\n        if (Cfg().replayCensus || ReplayLevel() > 0) {\n"
  [=[    if (::ac6::views::requested()) {
        const bool apart = ::ac6::views::step(GetTickCount64(), g_frameCbvArmed.load() && ReplayLevel() >= 3 && !Cfg().replayCensus && !::ac6::viewmode::desktop());
        if (::ac6::views::own().turns) ::ac6::framecost::variant = apart;
        static bool told = false;
        if (!told) { told = true; LOGI("[replay] each thread keeps its own list of the frame's views (AC6VR_VIEW_LISTS=1%s)", ::ac6::views::own().turns ? "a" : ""); }
        static uint64_t slow = 0;
        static ULONGLONG said = 0;
        slow += ::ac6::views::way.lists->slow();
        if (slow && GetTickCount64() - said >= 5000) {   // not in every frame: a line is written on this thread
            LOGI("[replay] %llu views did not fit into their thread's list (%d threads have written so far)", (unsigned long long)slow, ::ac6::views::way.lists->threads());
            said = GetTickCount64(); slow = 0;
        }
    }
    static bool s_installed = false;
    if (!s_installed) {
        s_installed = true;
        if (Cfg().replayCensus || ReplayLevel() > 0) {
]=])
# src/present_lean.hpp: less work on the presenting thread for the second eye, the same picture (AC6VR_SIGNAL_ONCE, AC6VR_LIST_MISS).
string(PREPEND REPLAY "#include \"present_lean.hpp\"\n")
function(_lean_step from to)
  string(FIND "${REPLAY}" "${from}" _lean_at)
  if(_lean_at LESS 0)
    message(FATAL_ERROR "The replay changed: present_lean: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" REPLAY "${REPLAY}")
  set(REPLAY "${REPLAY}" PARENT_SCOPE)
endfunction()
# AC6VR_SIGNAL_ONCE: of the held signals for one fence, sent one behind the other, only the last says anything.
_lean_step([=[
    for (const HeldSignal& h : g_held) { ::ac6::stall::note(::ac6::stall::Kind::released, h.q, true, h.f, h.v, true); g_origSignal(h.q, h.f, h.v); }
    g_held.clear();
]=] [=[
    static std::vector<uint8_t> s_skip;   // these four under g_heldMtx, like g_held
    static uint64_t s_given = 0, s_sent = 0;
    static ULONGLONG s_said = GetTickCount64();
    const ULONGLONG leanNow = GetTickCount64();
    const bool once = ::ac6::lean::signalOnce(leanNow);   // src/present_lean.hpp
    if (once) ::ac6::lean::needless(g_held, s_skip);
    if (::ac6::lean::signalOwn().turns) ::ac6::framecost::variant = once;
    size_t leanAt = 0;
    for (const HeldSignal& h : g_held) {
        ::ac6::stall::note(::ac6::stall::Kind::released, h.q, true, h.f, h.v, true);
        if (once && s_skip[leanAt++]) continue;   // the next one for this fence carries at least this value
        g_origSignal(h.q, h.f, h.v);
        ++s_sent;
    }
    s_given += g_held.size();
    if (leanNow - s_said >= 5000) {
        if (s_given && ::ac6::lean::signalOwn().value >= 0) LOGI("[replay] 5 s fence signals held for the second eye: %llu from the game, %llu sent on (AC6VR_SIGNAL_ONCE=%d%s)",
                          (unsigned long long)s_given, (unsigned long long)s_sent, ::ac6::lean::signalOwn().value ? 1 : 0, ::ac6::lean::signalOwn().turns ? "a" : "");
        s_said = leanNow; s_given = s_sent = 0;
    }
    g_held.clear();
]=])
# AC6VR_LIST_MISS: "this list has no copy" is remembered by the thread until some list is given a copy.
_lean_step("thread_local Shadow* t_lastShadow = nullptr;\n"
  "thread_local Shadow* t_lastShadow = nullptr;\nthread_local uint64_t t_missEpoch = 0;   // src/present_lean.hpp: t_lastGame had no copy when the count stood here\n")
_lean_step([=[
    if (game == t_lastGame && c && c->owner == game && c->gen == t_lastGen) return c->list;
    AcquireSRWLockShared(&g_mapLock);
]=] [=[
    if (game == t_lastGame && c && c->owner == game && c->gen == t_lastGen) return c->list;
    const uint64_t leanEpoch = ::ac6::lean::listEpoch.load(std::memory_order_acquire);   // before the table is asked
    if (::ac6::lean::stillNone(game == t_lastGame, !c, t_missEpoch, leanEpoch)) return nullptr;
    AcquireSRWLockShared(&g_mapLock);
]=])
_lean_step([=[
    ReleaseSRWLockShared(&g_mapLock);
    t_lastGame = game; t_lastShadow = s; t_lastGen = s ? s->gen : 0;
    return s ? s->list : nullptr;
]=] [=[
    ReleaseSRWLockShared(&g_mapLock);
    t_lastGame = game; t_lastShadow = s; t_lastGen = s ? s->gen : 0; t_missEpoch = s ? 0 : leanEpoch;
    return s ? s->list : nullptr;
]=])
_lean_step("    t_lastGame = game; t_lastShadow = s; t_lastGen = s ? s->gen : 0;\n}\n"
  "    t_lastGame = game; t_lastShadow = s; t_lastGen = s ? s->gen : 0; t_missEpoch = 0;   // 0: the table is asked once\n}\n")
_lean_step([=[
        g_shadowOf[game] = s;
        g_everShadowed.insert(game);
]=] [=[
        g_shadowOf[game] = s;
        g_everShadowed.insert(game);
        ::ac6::lean::listEpoch.fetch_add(1, std::memory_order_release);   // under g_mapLock, the entry is in: every "has none" is asked again
]=])
_lean_step("    static bool s_installed = false;\n" [=[
    {   // src/present_lean.hpp
        ::ac6::lean::step(GetTickCount64());
        if (::ac6::lean::missOwn().turns) ::ac6::framecost::variant = ::ac6::lean::listMissOn.load();
        static bool told = false;
        if (!told) {
            told = true;
            const auto say = [](const ::ac6::light::Own& o) { return o.value == 0 ? "0" : o.turns ? "1a" : "1"; };
            LOGI("[replay] the presenting thread's lighter ways: AC6VR_SIGNAL_ONCE=%s AC6VR_LIST_MISS=%s", say(::ac6::lean::signalOwn()),
                 say(::ac6::lean::missOwn()));
        }
    }
    static bool s_installed = false;
]=])
# The glow's picture of the frame before is the second target of its pass (src/eye_history.hpp).
function(_glow_step _old _new)
  string(FIND "${REPLAY}" "${_old}" _glow_at)
  if(_glow_at EQUAL -1)
    message(FATAL_ERROR "Unexpected ERVR replay revision, the glow's history: ${_old}")
  endif()
  string(REPLACE "${_old}" "${_new}" _glow_all "${REPLAY}")
  set(REPLAY "${_glow_all}" PARENT_SCOPE)
endfunction()
_glow_step([==[        s->kept = {::ac6::eyehistory::pipelines.has(pso), 0};
]==] [==[        s->kept = {::ac6::eyehistory::pipelines.has(pso), 0, ::ac6::eyehistory::seconds.has(pso), 0};
]==])
_glow_step([==[    ::ac6::eyehistory::pipelines.made(pso, history);
    if (history) LOGI(]==] [==[    ::ac6::eyehistory::pipelines.made(pso, history);
    const bool second = ::ac6::eyehistory::writesSecond(name);
    ::ac6::eyehistory::seconds.made(pso, second);
    if (history || second) LOGI(]==])
_glow_step([==[    g_origCreateRtv(d, r, desc, h);
]==] [==[    g_origCreateRtv(d, r, desc, h);
    if (!::ac6::eyehistory::viewStep.load(std::memory_order_relaxed))
        ::ac6::eyehistory::viewStep.store(d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV), std::memory_order_relaxed);
]==])
_glow_step([==[    VolAdd(r, r->GetDesc());
}
]==] [==[    VolAdd(r, r->GetDesc());
}
void KeepSecondForEachEye(uint64_t view, uint64_t first) {
    ID3D12Resource *a = g_targetViews.find(first), *b = g_targetViews.find(view);
    if (b && (!a || a == b || !::ac6::eyehistory::together(a->GetDesc(), b->GetDesc()))) {
        static std::atomic<bool> said{false};
        if (!said.exchange(true)) LOGW("[replay] a kept second target %llx does not go with the first: the eyes share it", (unsigned long long)view);
        return;
    }
    KeepForEachEye(view);
}
]==])
_glow_step([==[                    if constexpr (Slot == 11 || Slot == 25) kept.history = ::ac6::eyehistory::pipelines.has(std::get<0>(args));
]==] [==[                    if constexpr (Slot == 11 || Slot == 25) kept.second = ::ac6::eyehistory::seconds.has(std::get<0>(args));
                    else if constexpr (Slot == 46) kept.other = ::ac6::eyehistory::secondTarget(std::get<0>(args), std::get<1>(args), std::get<2>(args) != 0,
                                                                                               ::ac6::eyehistory::viewStep.load(std::memory_order_relaxed));
                    else if constexpr (Slot == 68) kept.other = std::get<0>(args) > 1 && std::get<1>(args) ? std::get<1>(args)[1].cpuDescriptor.ptr : 0;
                    else if (kept.second && kept.other) KeepSecondForEachEye(kept.other, kept.target);
                    if constexpr (Slot == 11 || Slot == 25) kept.history = ::ac6::eyehistory::pipelines.has(std::get<0>(args));
]==])
# A long session: what ran full and never came back, or grew without end.
function(_long_step name from to)
  string(FIND "${${name}}" "${from}" _long_at)
  if(_long_at LESS 0)
    message(FATAL_ERROR "The source changed: long session: ${from}")
  endif()
  string(REPLACE "${from}" "${to}" ${name} "${${name}}")
  set(${name} "${${name}}" PARENT_SCOPE)
endfunction()
# src/shadow_views.hpp: the 64 places for shadow maps are used again.
string(PREPEND REPLAY "#include \"shadow_views.hpp\"\n")
_long_step(REPLAY [=[
    const int n = std::min(g_shadowDsvN.load(std::memory_order_acquire), 64);
    for (int i = 0; i < n; ++i)
        if (g_shadowDsv[i].load(std::memory_order_relaxed) == h) return true;
    return false;
]=] "    return ::ac6::shadowviews::views.has(h);\n")
_long_step(REPLAY [=[
    const int n = std::min(g_shadowDsvN.load(std::memory_order_relaxed), 64);
    for (int i = 0; i < n; ++i)
        if (g_shadowDsv[i].load(std::memory_order_relaxed) == h) { if (!shadow) g_shadowDsv[i].store(1); return; }
    if (!shadow || n >= 64) return;
    g_shadowDsv[n].store(h);
    g_shadowDsvN.store(n + 1, std::memory_order_release);
]=] [=[
    auto& views = ::ac6::shadowviews::views;
    views.note(h, shadow);
    static bool told = false;
    if (!told && views.gave()) { told = true; LOGI("[replay] more shadow maps than places (%d): the oldest gives way from now on", views.most); }
]=])
_long_step(REPLAY "std::atomic<uint64_t> g_shadowDsv[64];\nstd::atomic<int> g_shadowDsvN{0};\n" "")
# AC6VR_FRAME_COST=2: when a list that was submitted is recorded again (src/frame_cost.hpp).
_long_step(REPLAY "        if constexpr (Slot == 10) {   // Reset: the game's first, then a fresh shadow\n            const R r = orig(self, a...);\n"
  "        if constexpr (Slot == 10) {   // Reset: the game's first, then a fresh shadow\n            const R r = orig(self, a...);\n            if (::ac6::framecost::meter.passes()) ::ac6::framecost::meter.again(self);\n")
# One line for every large buffer: two thousand in the minute in which a sortie is loaded, two thirds of the log.
_long_step(REPLAY "    if (d.Width >= (1u << 20)) {   // the big ones: per-frame rings live in these\n" [=[
    static std::atomic<uint32_t> s_large{0};
    if (const uint32_t large = d.Width >= (1u << 20) ? s_large.fetch_add(1, std::memory_order_relaxed) : 64; large < 64) {   // the big ones: per-frame rings live in these
        if (large == 63) LOGI("[replay] CPU-visible buffers: this is the last one that is listed");
]=])
# The camera a picture was drawn with: only blocks of the size the camera stood in before are read (src/camera_search.hpp).
string(PREPEND REPLAY "#include \"camera_search.hpp\"\n")
_long_step(REPLAY [==[    int given = 0, looked = 0;
    uint64_t last = 0;
    const auto look = [&](uint64_t va, uint32_t size) {
        if (size < 256 || va == last]==] [==[    uint64_t last = 0;
    const auto usual = [&](const auto& wanted) {
    ::ac6::camerasearch::Got got;
    int &given = got.given, &looked = got.read;
    last = 0;
    const auto look = [&](uint64_t va, uint32_t size) {
        if (size < 256 || !wanted(size) || va == last]==])
_long_step(REPLAY [==[        ++given;
        return take(context, m, p);
    };
    for (const auto& [va, size] : g_viewCarry) if (!look(va, size)) return given;
    for (int i = 0; i < cut; ++i) if (!look(g_frameCbv[i].va, g_frameCbv[i].size)) return given;
    ::ac6::views::way.lists->peek(look);
    if (given) return given;
    looked = 0, last = 0;
]==] [==[        ++given;
        if (take(context, m, p)) return true;
        got.enough = size;
        return false;
    };
    for (const auto& [va, size] : g_viewCarry) if (!look(va, size)) return got;
    for (int i = 0; i < cut; ++i) if (!look(g_frameCbv[i].va, g_frameCbv[i].size)) return got;
    ::ac6::views::way.lists->peek(look);
    return got;
    };
    const auto shared = [&]() {
    ::ac6::camerasearch::Got got;
    int &given = got.given, &looked = got.read;
    last = 0;
]==])
_long_step(REPLAY [==[    for (const auto& [va, size] : g_viewCarry) if (!scene(va, size)) return given;
    for (int i = 0; i < cut; ++i) if (!scene(g_frameCbv[i].va, g_frameCbv[i].size)) return given;
    ::ac6::views::way.lists->peek(scene);
    return given;
]==] [==[    for (const auto& [va, size] : g_viewCarry) if (!scene(va, size)) return got;
    for (int i = 0; i < cut; ++i) if (!scene(g_frameCbv[i].va, g_frameCbv[i].size)) return got;
    ::ac6::views::way.lists->peek(scene);
    return got;
    };
    return ::ac6::camerasearch::order(usual, shared);
]==])
_long_step(REPLAY [==[        LOGI("[replay] 5 s the frame's own camera from the scene's constants: %ld of %ld", g_patchCamScene.exchange(0), pf);
]==] [==[        LOGI("[replay] 5 s the frame's own camera from the scene's constants: %ld of %ld", g_patchCamScene.exchange(0), pf);
        if (char searched[320]; ::ac6::camerasearch::order.text(searched, sizeof searched)) LOGI("[replay] 5 s %s", searched);
]==])
# The HUD's target is known by its address only: when it is gone, another texture may get that address, and would be taken for the HUD.
_long_step(REPLAY [=[
void ReplayStereoOnDestroyResource(ID3D12Resource* r) {
]=] [=[
void HudForgetTarget(uint64_t resource);   // ac6_hud.cpp
void ReplayStereoOnDestroyResource(ID3D12Resource* r) {
    if (r) HudForgetTarget(reinterpret_cast<uint64_t>(r));
]=])
# OFXR Bridge once more: a list that is reset starts no copy. Last of all, for other steps look for the lines below this one.
ac6_foreign_edit("        if constexpr (Slot == 10) {   // Reset: the game's first, then a fresh shadow"
  "        if constexpr (Slot == 10) {   // Reset: the game's first, then a fresh shadow\n            const ::ac6::foreign::Scope foreignCall{t_inErvrPresent, _ReturnAddress(), ::ac6::foreign::What::reset};")
# Newer Windows gives a list that records the driver's own functions, past our hooks: put the runtime's back (src/list_table.hpp).
_long_step(REPLAY "#include <unordered_set>\n" "#include <unordered_set>\n#include \"list_table.hpp\"\n")
_long_step(REPLAY "            const R r = orig(self, a...);\n            if (::ac6::framecost::meter.passes()) ::ac6::framecost::meter.again(self);\n"
  "            const R r = orig(self, a...);\n            KeepListTable(self);\n            if (::ac6::framecost::meter.passes()) ::ac6::framecost::meter.again(self);\n")
_long_step(REPLAY "            bool mirror = true;   // [Experimental] ReplaySkipShadowMap"
  "            if constexpr (Slot == 9) NoteClosingTable(self);\n            bool mirror = true;   // [Experimental] ReplaySkipShadowMap")
_long_step(REPLAY "template <int Slot, typename MF> struct LH;\n" [=[
void KeepListTable(ID3D12GraphicsCommandList* l) {
    if (l->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT && ::ac6::listtable::table.putBack(l))
        LOGI("[replay] this Windows hands a recording list the driver's own functions: the runtime's are put back at every reset");
}
void NoteClosingTable(ID3D12GraphicsCommandList* l) {
    if (l->GetType() == D3D12_COMMAND_LIST_TYPE_DIRECT && ::ac6::listtable::table.closing(l))
        LOGW("[replay] a list changed its functions while it recorded (after %ld resets put right)", ::ac6::listtable::table.back.load());
}
PfnListReset g_listResetPlain = nullptr;
HRESULT STDMETHODCALLTYPE ResetOwnList(ID3D12GraphicsCommandList* l, ID3D12CommandAllocator* a, ID3D12PipelineState* pso) {
    const HRESULT r = g_listResetPlain(l, a, pso);
    KeepListTable(l);
    return r;
}
template <int Slot, typename MF> struct LH;
]=])
_long_step(REPLAY "    void** vt = *(void***)l;\n" [=[
    // From a new list: one that was submitted may still have the driver's functions.
    void** vt = nullptr;
    {
        ID3D12Device* d = nullptr; ID3D12CommandAllocator* a = nullptr; ID3D12GraphicsCommandList* fresh = nullptr;
        if (SUCCEEDED(l->GetDevice(IID_PPV_ARGS(&d))) && d && SUCCEEDED(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a))) && a) {
            t_creatingShadow = true;
            if (g_origCreateList) g_origCreateList(d, 0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, IID_PPV_ARGS(&fresh));
            else d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a, nullptr, IID_PPV_ARGS(&fresh));
            t_creatingShadow = false;
        }
        vt = ::ac6::listtable::table.learn(l, fresh);
        if (fresh) { fresh->Close(); fresh->Release(); }
        if (a) a->Release();
        if (d) d->Release();
    }
]=])
_long_step(REPLAY "    g_listReset = LH<10, decltype(&ID3D12GraphicsCommandList::Reset)>::orig;\n"
  "    g_listResetPlain = LH<10, decltype(&ID3D12GraphicsCommandList::Reset)>::orig;\n    g_listReset = g_listResetPlain ? &ResetOwnList : nullptr;\n")
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ac6_replay.cpp" CONTENT "@REPLAY@" @ONLY)
# Which targets a frame draws to is only asked for after 60 frames without a HUD (RelearnTarget). hud.cpp notes it in every frame
# once the HUD has its own target: every draw of every recording thread through one lock, 1.4 % of their time (12-23).
set(_census "    if (Cfg().hudProbe || (TargetMode)g_targetMode.load(std::memory_order_relaxed) == TargetMode::Learned ||\n        g_missStreak.load(std::memory_order_relaxed) > 0) {\n")
string(FIND "${HUD}" "${_census}" _census_at)
if(_census_at LESS 0)
  message(FATAL_ERROR "The HUD source changed: census of the targets")
endif()
string(REPLACE "${_census}" "    if (Cfg().hudProbe || g_missStreak.load(std::memory_order_relaxed) > 0) {\n" HUD "${HUD}")
string(FIND "${HUD}" "std::atomic<uint64_t> g_learned{0};" _learned_at)
if(_learned_at LESS 0)
  message(FATAL_ERROR "The HUD source changed: the target it has learned")
endif()
string(APPEND HUD [=[

namespace ervr { void HudForgetTarget(uint64_t resource) {   // it is being destroyed
    if (g_learned.compare_exchange_strong(resource, 0)) LOGI("[hud] the UI target is gone, looking for the next one");
} }
]=])
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/ac6_hud.cpp" CONTENT "@HUD@" @ONLY)
add_library(AC6VRBoot MODULE src/boot.cpp src/garage.cpp "${MIDHOOK_CPP}" "${ER}/log.cpp")
target_include_directories(AC6VRBoot PRIVATE src "${ER}" "${REF_DIR}/minhook/src/hde")
target_compile_definitions(AC6VRBoot PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(AC6VRBoot PRIVATE /utf-8 /EHsc)
target_link_libraries(AC6VRBoot PRIVATE minhook dinput8 dxguid)
add_library(AC6VR MODULE src/addon.cpp src/camera.cpp src/xr.cpp src/cockpit.cpp src/pad.cpp
    src/voice_device.cpp src/voice_steam.cpp src/coop_invite_steam.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/ac6_hud.cpp"
    "${MIDHOOK_CPP}" "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${CMAKE_CURRENT_BINARY_DIR}/ac6_replay.cpp" "${ER}/log.cpp")
target_include_directories(AC6VR PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${REF_DIR}/reshade/include" "${REF_DIR}/minhook/src/hde")
target_compile_definitions(AC6VR PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(AC6VR PRIVATE /utf-8 /bigobj /EHsc)
# Offline garage only. Use a specific SDK location, never the DLL search path.
set(AC6_DXC "C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64/dxcompiler.dll")
if(EXISTS "${AC6_DXC}")
  target_compile_definitions(AC6VR PRIVATE AC6_SDK_DXC=L\"${AC6_DXC}\")
endif()
target_link_options(AC6VR PRIVATE /MAP)
target_link_libraries(AC6VR PRIVATE minhook openxr_loader d3d12 dxgi dxguid d3dcompiler xinput9_1_0 winmm windowscodecs ole32)
# The recording of a headset session (docs/hmd_check.md), on WARP.
add_executable(hmd_record_test tests/hmd_record.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
target_include_directories(hmd_record_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(hmd_record_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(hmd_record_test PRIVATE /utf-8 /EHsc)
target_link_libraries(hmd_record_test PRIVATE d3d12 dxgi dxguid d3dcompiler windowscodecs ole32 oleaut32)
ac6_offline_test(hmd_record hmd_record_test NEW_SCRATCH)
add_executable(voice_panel_test tests/voice_panel.cpp src/cockpit.cpp "${ER}/log.cpp")
target_include_directories(voice_panel_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(voice_panel_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
target_compile_options(voice_panel_test PRIVATE /utf-8 /EHsc)
target_link_libraries(voice_panel_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
ac6_offline_test(voice_panel voice_panel_test)
# Mock binocular images of the cockpit functions (a tool, not a test):
#   cabin_preview_test <out dir>, run from the repository root, then
#   python -I -B tools/ppm_pairs.py <out dir> <png dir>
add_executable(cabin_preview_test tests/cabin_preview.cpp src/cockpit.cpp "${ER}/log.cpp")
target_include_directories(cabin_preview_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(cabin_preview_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
target_compile_options(cabin_preview_test PRIVATE /utf-8 /EHsc)
target_link_libraries(cabin_preview_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
add_executable(scene_light_test tests/scene_light.cpp "${ER}/log.cpp")
target_include_directories(scene_light_test PRIVATE src "${XR_SDK}/include" "${ER}")
target_compile_definitions(scene_light_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE AC6VR_SIMULATED_XR)
target_compile_options(scene_light_test PRIVATE /utf-8 /EHsc)
target_link_libraries(scene_light_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
ac6_offline_test(scene_light scene_light_test)
add_executable(night_lamp_test tests/night_lamp.cpp)
target_include_directories(night_lamp_test PRIVATE src "${XR_SDK}/include" "${ER}")
target_compile_definitions(night_lamp_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE AC6VR_SIMULATED_XR)
target_compile_options(night_lamp_test PRIVATE /utf-8 /EHsc)
ac6_offline_test(night_lamp night_lamp_test)
add_executable(marker_overlay_test tests/marker_overlay.cpp)
target_include_directories(marker_overlay_test PRIVATE src "${XR_SDK}/include")
target_compile_definitions(marker_overlay_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(marker_overlay_test PRIVATE /utf-8 /EHsc)
target_link_libraries(marker_overlay_test PRIVATE d3d12 dxgi d3dcompiler)
ac6_offline_test(marker_overlay marker_overlay_test)
ac6_cpu_test(marker_targets)
target_compile_definitions(marker_targets_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(hud_stretch)
ac6_cpu_test(list_table)
ac6_cpu_test(hud_lock_hide)
target_compile_definitions(hud_lock_hide_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(hud_aim)
target_compile_definitions(hud_aim_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(hud_strips)
target_include_directories(hud_strips_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(hud_strips_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
ac6_cpu_test(hud_sight_hide)
target_compile_definitions(hud_sight_hide_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
add_executable(frame_cost_test tests/frame_cost.cpp)
target_include_directories(frame_cost_test PRIVATE src)
target_compile_definitions(frame_cost_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(frame_cost_test PRIVATE d3d12 dxgi dxguid)
ac6_offline_test(frame_cost frame_cost_test)
ac6_cpu_test(desktop_view)
ac6_cpu_test(desktop_start)
ac6_cpu_test(desktop_keys)
target_compile_definitions(desktop_keys_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(desktop_start_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(desktop_view_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(window_mirror)
target_compile_definitions(window_mirror_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(window_fit)
target_include_directories(window_fit_test PRIVATE "${REF_DIR}/minhook/include")
target_compile_definitions(window_fit_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(window_fit_test PRIVATE minhook)
ac6_cpu_test(view_order)
# src/present_lean.hpp
ac6_cpu_test(signal_once)
target_compile_definitions(signal_once_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(list_miss)
target_compile_definitions(list_miss_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(view_list)
ac6_cpu_test(camera_search)
target_compile_definitions(view_list_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(shadow_keep)
ac6_cpu_test(shadow_views)
ac6_cpu_test(light_level)
ac6_cpu_test(stall_log)
target_compile_definitions(stall_log_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(stall_log_test PRIVATE d3d12 dxgi dxguid)
target_compile_definitions(light_level_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(ally_sound)
target_compile_definitions(ally_sound_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(hide_sound)
target_compile_definitions(hide_sound_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(own_sounds)
target_compile_definitions(own_sounds_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(ally_sound_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# The machine's line at the start of a sortie, kept back until the monitor comes up.
ac6_cpu_test(start_voice)
target_compile_definitions(start_voice_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(boot_sound)
target_compile_definitions(boot_sound_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# The limits of every sound of the MOD, and the line that says how loud the game is. Nothing is played.
ac6_cpu_test(sound_gate)
target_include_directories(sound_gate_test PRIVATE "${ER}")
target_compile_definitions(sound_gate_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(sound_gate_test PRIVATE ole32)
ac6_cpu_test(shadow_fit)
ac6_cpu_test(vram_watch)
target_compile_definitions(vram_watch_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(vram_watch_test PRIVATE dxgi)
ac6_cpu_test(scene_behind)
target_compile_definitions(scene_behind_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(lens_effects)
target_compile_definitions(lens_effects_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(shadow_fit_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(lens_mask)
target_compile_definitions(lens_mask_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
add_executable(unseen_rate_test tests/unseen_rate.cpp)
target_include_directories(unseen_rate_test PRIVATE src)
target_compile_definitions(unseen_rate_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(unseen_rate_test PRIVATE d3d12 dxgi dxguid)
ac6_offline_test(unseen_rate unseen_rate_test)
# The stairs along edges (src/smaa.hpp), drawn on the CPU.
add_executable(smaa_test tests/smaa.cpp "${ER}/log.cpp")
target_include_directories(smaa_test PRIVATE src "${ER}")
target_compile_definitions(smaa_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(smaa_test PRIVATE d3d12 dxgi d3dcompiler dxguid)
ac6_offline_test(smaa smaa_test)
ac6_cpu_test(narrow_view)
target_compile_definitions(narrow_view_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(fine_follow)
target_compile_definitions(fine_follow_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(temp_aa)
target_compile_definitions(temp_aa_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(world_ends)
ac6_cpu_test(game_quality)
target_compile_definitions(game_quality_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(edge_choice)
target_compile_definitions(edge_choice_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(fog_copies)
target_compile_definitions(fog_copies_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(picture_pose)
ac6_cpu_test(eye_history)
target_compile_definitions(eye_history_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(flare_once)
target_compile_definitions(flare_once_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(eye_previous)
target_compile_definitions(eye_previous_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN AC6_REPLAY_SOURCE="${CMAKE_CURRENT_BINARY_DIR}/ac6_replay.cpp")
target_link_libraries(eye_previous_test PRIVATE d3d11 d3dcompiler)
# The camera patch from a copy of the constants (src/patch_copy.hpp), on the software device: the same bytes as without it.
ac6_cpu_test(patch_copy)
target_compile_definitions(patch_copy_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN AC6_REPLAY_SOURCE="${CMAKE_CURRENT_BINARY_DIR}/ac6_replay.cpp")
target_link_libraries(patch_copy_test PRIVATE d3d12 dxgi d3dcompiler)
ac6_cpu_test(scene_depth)
target_compile_definitions(scene_depth_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(scene_depth_test PRIVATE d3d12 dxgi d3dcompiler)
ac6_cpu_test(frame_layer)
target_compile_definitions(frame_layer_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(foreign_calls)
target_compile_definitions(foreign_calls_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(frame_clock)
ac6_cpu_test(hud_replay_gate)
target_compile_definitions(hud_replay_gate_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# The add-on's own hud.cpp, as it is written above, with a command list that notes where the draws land.
add_executable(hud_first_draw_test tests/hud_first_draw.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
target_include_directories(hud_first_draw_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${REF_DIR}/reshade/include")
target_compile_definitions(hud_first_draw_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6_HUD_SOURCE="${CMAKE_CURRENT_BINARY_DIR}/ac6_hud.cpp")
target_compile_options(hud_first_draw_test PRIVATE /utf-8 /EHsc)
target_link_libraries(hud_first_draw_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
ac6_offline_test(hud_first_draw hud_first_draw_test)
ac6_cpu_test(mission_power)
target_compile_definitions(mission_power_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(mission_start)
target_compile_definitions(mission_start_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(page_wait)
target_compile_definitions(page_wait_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(mission_progress)
target_compile_definitions(mission_progress_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(hud_marker_lists)
target_compile_definitions(hud_marker_lists_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(marker_native)
target_compile_definitions(marker_native_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(marker_native_test PRIVATE d3d12 dxgi)
ac6_cpu_test(marker_sign)
target_compile_definitions(marker_sign_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(marker_sign_test PRIVATE d3d12 dxgi gdi32)
ac6_cpu_test(marker_compass)
target_compile_definitions(marker_compass_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(marker_compass_test PRIVATE d3d12 dxgi d3dcompiler)
ac6_cpu_test(marker_plain)
target_compile_definitions(marker_plain_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(marker_plain_test PRIVATE d3d12 dxgi d3dcompiler gdi32)
ac6_cpu_test(cabin_rim)
ac6_cpu_test(marker_ally)
target_compile_definitions(marker_ally_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(marker_ally_test PRIVATE d3d12 dxgi)
ac6_cpu_test(marker_recovery)
target_include_directories(marker_recovery_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}"
                           "${REF_DIR}/reshade/include" "${REF_DIR}/minhook/include")
target_compile_definitions(marker_recovery_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
                           _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
target_link_libraries(marker_recovery_test PRIVATE d3d12 dxgi d3dcompiler)

# Optional measured replays. Never search for local recordings or pick the latest run.
set(AC6VR_REPLAY_52932 "" CACHE PATH "Explicit ac-test-20261222-033447-52932 capture directory")
if(NOT AC6VR_REPLAY_52932 STREQUAL "")
  get_filename_component(_run_name "${AC6VR_REPLAY_52932}" NAME)
  if(NOT _run_name STREQUAL "ac-test-20261222-033447-52932")
    message(FATAL_ERROR "AC6VR_REPLAY_52932 requires the original ac-test-20261222-033447-52932 directory")
  endif()
  foreach(_input IN ITEMS AC6VR.log display.ac6hud reticle.ac6layer manual-camera.tsv
          seat-probe.tsv view-timing.tsv core-actors.tsv core-points-8070.bin hud-passes-10022.tsv)
    if(NOT EXISTS "${AC6VR_REPLAY_52932}/${_input}")
      message(FATAL_ERROR "AC6VR_REPLAY_52932 is missing ${_input}")
    endif()
  endforeach()
  if(NOT EXISTS "${_cockpit_mesh}")
    message(FATAL_ERROR "seat_mock requires ${_cockpit_mesh}")
  endif()
  find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
  foreach(_case IN ITEMS seat_mock reticle_warp)
    add_executable(${_case}_test tests/${_case}.cpp)
    target_include_directories(${_case}_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
    target_compile_definitions(${_case}_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE
                               _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
    target_compile_options(${_case}_test PRIVATE /utf-8 /bigobj /EHsc)
    target_link_libraries(${_case}_test PRIVATE d3d12 dxgi d3dcompiler)
    add_dependencies(offline_checks ${_case}_test)
    add_test(NAME ${_case} COMMAND "${Python3_EXECUTABLE}" -I -B
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/replay_warp.py" "${_case}"
      "$<TARGET_FILE:${_case}_test>" "${AC6VR_REPLAY_52932}" "${_cockpit_mesh}")
    set_tests_properties(${_case} PROPERTIES LABELS "offline;replay_52932" TIMEOUT 900)
  endforeach()
  target_sources(seat_mock_test PRIVATE src/cockpit.cpp)
endif()
set_target_properties(AC6VR PROPERTIES SUFFIX ".addon64")
ac6_cpu_test(core_parts)
ac6_cpu_test(part_fade)
add_executable(part_fade_pass_test tests/part_fade_pass.cpp)
target_include_directories(part_fade_pass_test PRIVATE src "${XR_SDK}/include" "${ER}")
target_compile_definitions(part_fade_pass_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(part_fade_pass_test PRIVATE /utf-8 /W4 /EHsc)
target_link_libraries(part_fade_pass_test PRIVATE d3d12 dxgi d3dcompiler bcrypt)
ac6_offline_test(part_fade_pass part_fade_pass_test)
ac6_cpu_test(core_fades)
ac6_cpu_test(core_cover_tilt)
ac6_cpu_test(arm_clear)
ac6_cpu_test(seat_steady)
ac6_cpu_test(pitch_lock)
set(_veil_mesh)
if(EXISTS "${_cockpit_mesh}")
  set(_veil_mesh "${_cockpit_mesh}")
endif()
ac6_cpu_test(seat_veil ${_veil_mesh})    # PITCH LOCK: the back of the seat gets thin when it comes to the eyes (177)
target_compile_definitions(seat_veil_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(seat_start)   # the seat stands level while a sortie begins (222)
target_compile_definitions(seat_start_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(view_level)   # PITCH LOCK: the seat leans, the view does not (177)
target_compile_definitions(view_level_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(cinema_view)   # a cutscene fills the same opening from cut to cut (199)
target_compile_definitions(cinema_view_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(flinch)
target_compile_definitions(pitch_lock_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(flinch_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(seat_steady_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(core_cover_waist)
ac6_cpu_test(world_scale)
target_compile_definitions(world_scale_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(core_near)
ac6_cpu_test(core_monitor_glitch)
ac6_cpu_test(core_monitor_seams)
ac6_cpu_test(hand_screen)
target_compile_definitions(hand_screen_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(shader_cache)
target_compile_definitions(shader_cache_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(boot_names)
ac6_cpu_test(save_guard)
target_compile_definitions(save_guard_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_definitions(core_parts_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
add_executable(core_descriptor_test tests/core_descriptor_tables.cpp)
target_compile_options(core_descriptor_test PRIVATE /utf-8 /EHsc)
target_compile_definitions(core_descriptor_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(core_descriptor_test PRIVATE src "${REF_DIR}/reshade/include" "${ER}" "${XR_SDK}/include")
ac6_offline_test(core_descriptors core_descriptor_test)
ac6_cpu_test(core_training_pose)
target_sources(core_training_pose_test PRIVATE "${ER}/log.cpp")
target_include_directories(core_training_pose_test PRIVATE "${REF_DIR}/reshade/include" "${ER}" "${REF_DIR}/minhook/include")
target_compile_definitions(core_training_pose_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
ac6_cpu_test(core_skin_audit NEW_SCRATCH)
ac6_cpu_test(core_b5_pose NEW_SCRATCH)
ac6_cpu_test(core_actors NEW_SCRATCH)
ac6_cpu_test(actor_timing NEW_SCRATCH)
ac6_cpu_test(pose_receipt NEW_SCRATCH)
ac6_cpu_test(core_moving_mount)
ac6_cpu_test(core_visibility)
ac6_cpu_test(core_part_links)
target_compile_options(core_part_links_test PRIVATE /UNDEBUG)
target_compile_options(core_visibility_test PRIVATE /UNDEBUG)
ac6_cpu_test(core_copy_origin)
ac6_cpu_test(core_t25_evidence)
add_executable(core_b5_compare_test tests/core_b5_compare.cpp)
target_include_directories(core_b5_compare_test PRIVATE src "${XR_SDK}/include")
target_compile_options(core_b5_compare_test PRIVATE /utf-8 /W4 /EHsc)
foreach(_audit IN ITEMS core_skin_audit_test core_b5_pose_test core_actors_test actor_timing_test pose_receipt_test core_moving_mount_test core_visibility_test core_part_links_test core_copy_origin_test core_t25_evidence_test core_b5_compare_test)
  target_include_directories(${_audit} PRIVATE "${REF_DIR}/reshade/include" "${ER}" "${REF_DIR}/minhook/include")
  target_compile_definitions(${_audit} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endforeach()
ac6_cpu_test(bone_weights)
target_compile_definitions(bone_weights_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# Exercise both DXIL handle encodings with synthetic shaders only.
get_filename_component(_sdk_bin "${AC6_DXC}" DIRECTORY)
function(ac6_b5_fixture name profile shader define)
  set(_output "${CMAKE_CURRENT_BINARY_DIR}/${name}.dxil")
  add_custom_command(OUTPUT "${_output}"
    COMMAND "${_sdk_bin}/dxc.exe" -T "${profile}" -E main -D "${define}" -Fo "${_output}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/${shader}.hlsl"
    DEPENDS "tests/${shader}.hlsl" "${_sdk_bin}/dxc.exe" "${AC6_DXC}" VERBATIM)
  list(APPEND _b5_shaders "${name}.dxil")
  set(_b5_shaders "${_b5_shaders}" PARENT_SCOPE)
endfunction()
set(_b5_shaders)
foreach(_profile IN ITEMS vs_6_0 vs_6_6)
  # core_b5_usage.cpp chooses its expected result from each input filename.
  ac6_b5_fixture("core_b5_${_profile}" "${_profile}" core_b5_usage DIRECT=0)
  ac6_b5_fixture("core_b5_${_profile}_direct" "${_profile}" core_b5_usage DIRECT=1)
  foreach(_variant IN ITEMS PLAIN COND INDIRECT CM CLAMP CAST)
    string(TOLOWER "${_variant}" _suffix)
    ac6_b5_fixture("base-${_profile}-${_suffix}" "${_profile}" core_b5_base "${_variant}=1")
  endforeach()
endforeach()
ac6_cpu_test(core_b5_usage ${_b5_shaders})
target_sources(core_b5_usage_test PRIVATE ${_b5_shaders})
target_include_directories(core_b5_usage_test PRIVATE "${REF_DIR}/reshade/include" "${ER}")
target_compile_definitions(core_b5_usage_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN AC6_SDK_DXC=L\"${AC6_DXC}\")
target_link_libraries(core_b5_usage_test PRIVATE d3dcompiler dxguid)
# Reuse the CAST fixtures generated by the usage test's build rules.
add_dependencies(core_b5_compare_test core_b5_usage_test)
target_compile_definitions(core_b5_compare_test PRIVATE AC6_SDK_DXC=L\"${AC6_DXC}\")
target_link_libraries(core_b5_compare_test PRIVATE d3dcompiler dxguid)
add_dependencies(offline_checks core_b5_compare_test)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/run-b5-compare.cmake" CONTENT [=[
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef id)
set(header "sample\tframe\tmodel\tprobe\tb10\thypothesisOnly\tcomparison\trefs\tcase0\tcase1\tslot\tindex0\tindex1\tstatus")
foreach(field IN ITEMS b5Pos b5Right b5Up b5Forward b4Pos b4Right b4Up b4Forward dPos)
  string(APPEND header "\t${field}X\t${field}Y\t${field}Z")
endforeach()
string(APPEND header "\tdAngleDeg")
foreach(profile IN ITEMS vs_6_0 vs_6_6)
  set(dir "core_b5_compare/${id}/${profile}")
  execute_process(COMMAND "${exe}" "base-${profile}-cast.dxil" "${dir}" COMMAND_ERROR_IS_FATAL ANY)
  file(STRINGS "${dir}/core-b5-hypothesis.tsv" rows)
  list(POP_FRONT rows actual)
  list(LENGTH rows count)
  if(NOT actual STREQUAL header OR NOT count EQUAL 4 OR EXISTS "${dir}/core-b5.tsv")
    message(FATAL_ERROR "${profile}: unexpected b5 hypothesis schema, row count or normal output")
  endif()
  foreach(slot IN ITEMS 4 8 11 13)
    list(POP_FRONT rows row)
    math(EXPR index0 "${slot}+8")
    math(EXPR index1 "${slot}+7")
    string(FIND "${row}" "1\t42\t8070\t4\t1\t1\tdifferent-references\t4\tin-range\tin-range\t${slot}\t${index0}\t${index1}\trigid\t" at)
    if(NOT at EQUAL 0)
      message(FATAL_ERROR "${profile}: inconsistent hypothesis or index pair at slot ${slot}")
    endif()
  endforeach()
  message(STATUS "${profile}: 42 hypothesis-only columns, 4 slots, separate output OK")
endforeach()
]=] @ONLY)
add_test(NAME core_b5_compare COMMAND "${CMAKE_COMMAND}" "-Dexe=$<TARGET_FILE:core_b5_compare_test>"
         -P "${CMAKE_CURRENT_BINARY_DIR}/run-b5-compare.cmake")
set_tests_properties(core_b5_compare PROPERTIES LABELS offline TIMEOUT 900)
ac6_cpu_test(rig_diagnostics)
target_include_directories(rig_diagnostics_test PRIVATE "${ER}" "${REF_DIR}/minhook/include")
target_compile_definitions(rig_diagnostics_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
add_executable(garage_inspect_test tests/garage_inspect.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
target_include_directories(garage_inspect_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(garage_inspect_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(garage_inspect_test PRIVATE /utf-8 /EHsc)
target_link_libraries(garage_inspect_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
ac6_offline_test(garage_inspect garage_inspect_test)
ac6_cpu_test(native_strafe)
target_compile_definitions(native_strafe_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
ac6_cpu_test(native_stop)
target_compile_definitions(native_stop_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
ac6_cpu_test(moving_rejection)
target_compile_definitions(moving_rejection_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# The rows and the pages of this MOD in the game's pause menu, the pages on WARP (docs/pause_menu.md).
ac6_cpu_test(pause_rows)
target_compile_definitions(pause_rows_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
add_executable(pause_menu_test tests/pause_menu.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
target_include_directories(pause_menu_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${XR_SDK}/include")
target_compile_definitions(pause_menu_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_GUIDE="${CMAKE_CURRENT_SOURCE_DIR}/tools/guide")
target_compile_options(pause_menu_test PRIVATE /utf-8 /EHsc)
target_link_libraries(pause_menu_test PRIVATE minhook d3d12 dxgi dxguid d3dcompiler gdi32 windowscodecs ole32)
ac6_offline_test(pause_menu pause_menu_test)
# The ten seconds before the VR bug report and its hand-over to the zip maker, on WARP.
add_executable(report_ring_test tests/report_ring.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
target_include_directories(report_ring_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(report_ring_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(report_ring_test PRIVATE /utf-8 /EHsc)
target_link_libraries(report_ring_test PRIVATE d3d12 dxgi dxguid d3dcompiler windowscodecs ole32 oleaut32)
ac6_offline_test(report_ring report_ring_test NEW_SCRATCH)
ac6_cpu_test(view_screen)
ac6_cpu_test(view_pad)
target_compile_definitions(view_pad_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# Every operation from every controller, in every state.
ac6_cpu_test(menu_stick)
target_compile_definitions(menu_stick_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(menu_press)
target_compile_definitions(menu_press_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(front_again)
target_compile_definitions(front_again_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(start_press)
target_compile_definitions(start_press_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(lying_hands)
target_compile_definitions(lying_hands_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(controller_reach)
target_compile_definitions(controller_reach_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# The line under the reticle of the game's own view (docs/view_mode.md).
add_executable(view_notice_test tests/view_notice.cpp)
target_include_directories(view_notice_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(view_notice_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(view_notice_test PRIVATE /utf-8 /EHsc)
target_link_libraries(view_notice_test PRIVATE d3d12 d3dcompiler gdi32)
ac6_offline_test(view_notice view_notice_test)
ac6_cpu_test(view_mode)
# From the cabin to the game's own view and back, with an AC that is down.
add_executable(view_change_test tests/view_change.cpp src/cockpit.cpp)
target_include_directories(view_change_test PRIVATE src "${XR_SDK}/include" "${ER}" tests/panel_stub)
target_compile_options(view_change_test PRIVATE /utf-8 /EHsc /bigobj)
target_compile_definitions(view_change_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(view_change_test PRIVATE d3d12 dxgi d3dcompiler)
ac6_offline_test(view_change view_change_test)
add_executable(cabin_power_test tests/cabin_power.cpp src/cockpit.cpp)
target_include_directories(cabin_power_test PRIVATE src "${XR_SDK}/include" "${ER}" tests/panel_stub)
target_compile_options(cabin_power_test PRIVATE /utf-8 /EHsc /bigobj)
target_compile_definitions(cabin_power_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(cabin_power_test PRIVATE d3d12 dxgi d3dcompiler)
ac6_offline_test(cabin_power cabin_power_test)
# PITCH LOCK and the hands (177): the same hands, once in a still cabin and once in one that is thrown about, give the same pad.
add_executable(stick_level_test tests/stick_level.cpp src/cockpit.cpp)
target_include_directories(stick_level_test PRIVATE src "${XR_SDK}/include" "${ER}" tests/panel_stub)
target_compile_options(stick_level_test PRIVATE /utf-8 /EHsc /bigobj)
target_compile_definitions(stick_level_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(stick_level_test PRIVATE d3d12 dxgi d3dcompiler)
ac6_offline_test(stick_level stick_level_test)
# A panel that sways at a finger pushes nothing (177).
add_executable(cabin_sway_test tests/cabin_sway.cpp src/cockpit.cpp)
target_include_directories(cabin_sway_test PRIVATE src "${XR_SDK}/include" "${ER}" tests/panel_stub)
target_compile_options(cabin_sway_test PRIVATE /utf-8 /EHsc /bigobj)
target_compile_definitions(cabin_sway_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(cabin_sway_test PRIVATE d3d12 dxgi d3dcompiler)
if(EXISTS "${_cockpit_mesh}")
  ac6_offline_test(cabin_sway cabin_sway_test "${_cockpit_mesh}")
else()
  ac6_offline_test(cabin_sway cabin_sway_test)
endif()
# Every control that a finger works, with the forefinger straight and with it lying on its trigger (237).
add_executable(bent_finger_test tests/bent_finger.cpp src/cockpit.cpp)
target_include_directories(bent_finger_test PRIVATE src "${XR_SDK}/include" "${ER}" tests/panel_stub)
target_compile_options(bent_finger_test PRIVATE /utf-8 /EHsc /bigobj)
target_compile_definitions(bent_finger_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(bent_finger_test PRIVATE d3d12 dxgi d3dcompiler)
if(EXISTS "${_cockpit_mesh}")
  ac6_offline_test(bent_finger bent_finger_test "${_cockpit_mesh}")
else()
  ac6_offline_test(bent_finger bent_finger_test)
endif()
# A fade of the UI past the edge of its board, on WARP.
add_executable(view_surround_test tests/view_surround.cpp)
target_include_directories(view_surround_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(view_surround_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(view_surround_test PRIVATE /utf-8 /EHsc)
target_link_libraries(view_surround_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
ac6_offline_test(view_surround view_surround_test)
ac6_cpu_test(panel_mask_coverage)
target_include_directories(panel_mask_coverage_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(panel_mask_coverage_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(panel_mask_coverage_test PRIVATE d3d12 dxgi)
ac6_cpu_test(coop_garage_present)
target_include_directories(coop_garage_present_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(coop_garage_present_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
ac6_cpu_test(coop_garage_layer)
target_sources(coop_garage_layer_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
target_include_directories(coop_garage_layer_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(coop_garage_layer_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_link_libraries(coop_garage_layer_test PRIVATE d3d12 dxgi dxguid d3dcompiler)

# Replay only when the caller explicitly supplies a prepared fixture.
set(AC6VR_TORSO_FIXTURE "" CACHE PATH "Directory with joints.txt, 59236.dat and 57800.dat")
if(NOT AC6VR_TORSO_FIXTURE STREQUAL "")
  foreach(_file IN ITEMS joints.txt 59236.dat 57800.dat)
    if(NOT EXISTS "${AC6VR_TORSO_FIXTURE}/${_file}")
      message(FATAL_ERROR "AC6VR_TORSO_FIXTURE missing ${_file}")
    endif()
  endforeach()
  ac6_cpu_test(mission_torso)
  target_include_directories(mission_torso_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${REF_DIR}/reshade/include" "${REF_DIR}/minhook/include")
  target_compile_definitions(mission_torso_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(mission_torso_test PRIVATE /bigobj /Gy)
  target_link_options(mission_torso_test PRIVATE /OPT:REF)
  set_tests_properties(mission_torso PROPERTIES WORKING_DIRECTORY "${AC6VR_TORSO_FIXTURE}" LABELS "offline;torso_replay")
endif()

ac6_cpu_test(dual_hud_warp NEW_SCRATCH)
target_include_directories(dual_hud_warp_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${REF_DIR}/reshade/include" "${REF_DIR}/minhook/include")
target_compile_definitions(dual_hud_warp_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
target_compile_options(dual_hud_warp_test PRIVATE /bigobj /UNDEBUG)
target_link_libraries(dual_hud_warp_test PRIVATE d3d12 dxgi dxguid user32 d3dcompiler)
set_tests_properties(dual_hud_warp PROPERTIES TIMEOUT 900)

ac6_cpu_test(garage_spark_census)
target_include_directories(garage_spark_census_test PRIVATE "${REF_DIR}/reshade/include" "${ER}")
target_compile_definitions(garage_spark_census_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
target_compile_options(garage_spark_census_test PRIVATE /UNDEBUG)

set(AC6VR_GAUGE_FIXTURE "" CACHE PATH "Output directory of tools/ac_test_gauge_layers.py")
if(NOT AC6VR_GAUGE_FIXTURE STREQUAL "")
  if(NOT EXISTS "${AC6VR_GAUGE_FIXTURE}/layers.bin")
    message(FATAL_ERROR "AC6VR_GAUGE_FIXTURE missing layers.bin")
  endif()
  ac6_cpu_test(gauge_overlay_warp "${AC6VR_GAUGE_FIXTURE}/layers.bin" "${CMAKE_CURRENT_BINARY_DIR}/gauge-warp-output")
  target_include_directories(gauge_overlay_warp_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${REF_DIR}/reshade/include" "${REF_DIR}/minhook/include")
  target_compile_definitions(gauge_overlay_warp_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_link_libraries(gauge_overlay_warp_test PRIVATE d3d12 dxgi d3dcompiler)
  set_tests_properties(gauge_overlay_warp PROPERTIES LABELS "offline;gauge_replay" TIMEOUT 900)
endif()

set(AC6VR_DISTANCE_FIXTURE "" CACHE PATH "Output directory of tools/distance_warp_fixture.py")
if(NOT AC6VR_DISTANCE_FIXTURE STREQUAL "")
  foreach(_file IN ITEMS transfer.bin seat.txt)
    if(NOT EXISTS "${AC6VR_DISTANCE_FIXTURE}/${_file}")
      message(FATAL_ERROR "AC6VR_DISTANCE_FIXTURE missing ${_file}")
    endif()
  endforeach()
  ac6_cpu_test(distance_warp "${AC6VR_DISTANCE_FIXTURE}/transfer.bin"
               "${AC6VR_DISTANCE_FIXTURE}/seat.txt" "${CMAKE_CURRENT_BINARY_DIR}/distance-warp-output")
  target_include_directories(distance_warp_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(distance_warp_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_link_libraries(distance_warp_test PRIVATE d3d12 dxgi d3dcompiler)
  set_tests_properties(distance_warp PROPERTIES LABELS "offline;distance_replay" TIMEOUT 900)
endif()
ac6_cpu_test(ac_test_controls)
ac6_cpu_test(trainer_boot)
target_include_directories(trainer_boot_test PRIVATE "${ER}" "${REF_DIR}/minhook/include")
target_compile_definitions(trainer_boot_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
target_link_libraries(trainer_boot_test PRIVATE dinput8 dxguid)
# Replay the local HUD and trainer menu captures from the project root.
if(EXISTS "${AC6VR_DATA_ROOT}/offline/addons/ac-test-20261221-204500-58728/manual-0070.ppm")
  ac6_cpu_test(trainer_route)
  target_include_directories(trainer_route_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(trainer_route_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
  set_tests_properties(trainer_route PROPERTIES WORKING_DIRECTORY "${AC6VR_DATA_ROOT}")
else()
  message(STATUS "Skipping trainer_route: no local trainer menu capture")
endif()
ac6_cpu_test(manual_menu)
ac6_cpu_test(manual_steam)
target_compile_definitions(manual_steam_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/manual-steam")
set_tests_properties(manual_steam PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/manual-steam")
ac6_cpu_test(manual_camera)
target_include_directories(manual_camera_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${XR_SDK}/include")
target_compile_definitions(manual_camera_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
# Both standalone seat tests supply aborting hook and log stubs.
ac6_cpu_test(seat_probe)
ac6_cpu_test(seat_aim)
foreach(_seat_test IN ITEMS seat_probe_test seat_aim_test)
  target_sources(${_seat_test} PRIVATE src/camera.cpp)
  target_include_directories(${_seat_test} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${REF_DIR}/reshade/include" "${REF_DIR}/minhook/include")
  target_compile_definitions(${_seat_test} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endforeach()
set(_manual_frame "${AC6VR_DATA_ROOT}/offline/addons/ac-test-20261221-200423-13832/inspect-005.ppm")
if(EXISTS "${_manual_frame}")
  add_executable(ac_test_manual_display_test tests/ac_test_manual_display.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(ac_test_manual_display_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${XR_SDK}/include")
  target_compile_definitions(ac_test_manual_display_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
  target_compile_options(ac_test_manual_display_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(ac_test_manual_display_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(ac_test_manual_display ac_test_manual_display_test "ac-test-manual-display" "${_manual_frame}")
else()
  message(STATUS "Skipping ac_test_manual_display: missing ${_manual_frame}")
endif()
target_include_directories(ac_test_controls_test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(ac_test_controls_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
set(_head_trace "${AC6VR_CAMERA_RECORDINGS}/grip-real-head-20261026.csv")
if(EXISTS "${_head_trace}")
  add_executable(ac_test_display_test tests/ac_test_display.cpp)
  target_include_directories(ac_test_display_test PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${XR_SDK}/include")
  target_compile_definitions(ac_test_display_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS)
  target_compile_options(ac_test_display_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(ac_test_display_test PRIVATE d3d12 dxgi dxguid)
  ac6_offline_test(ac_test_display ac_test_display_test "ac-test-display" "${_head_trace}")
else()
  message(STATUS "Skipping ac_test_display: missing ${_head_trace}")
endif()
add_executable(blit_test tests/blit.cpp tests/runtime.cpp tests/garage_replay.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
target_include_directories(blit_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
target_compile_definitions(blit_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
target_compile_options(blit_test PRIVATE /utf-8 /EHsc)
target_link_libraries(blit_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
ac6_offline_test(blit blit_test)
# The seat lever through Display and a scripted OpenXR runtime (ws-cabin):
# grab, move, release, recentre, end stops, restart with the saved position.
if(EXISTS "${_cockpit_mesh}")
  # The cabin keeps its size, to the pixel, whatever the size of the world outside (ws-corehide).
  add_executable(cabin_size_test tests/cabin_size.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(cabin_size_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(cabin_size_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(cabin_size_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(cabin_size_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(cabin_size cabin_size_test "${_cockpit_mesh}") # renders on WARP
  add_executable(seat_runtime_test tests/seat_runtime.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(seat_runtime_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(seat_runtime_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(seat_runtime_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(seat_runtime_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(seat_runtime seat_runtime_test NEW_SCRATCH "${_cockpit_mesh}")
  add_executable(hud_glass_test tests/hud_glass.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(hud_glass_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(hud_glass_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(hud_glass_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(hud_glass_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(hud_glass hud_glass_test NEW_SCRATCH "${_cockpit_mesh}")
  set_tests_properties(seat_runtime PROPERTIES TIMEOUT 900) # renders on WARP
  # A headset connection that breaks and comes back, on a scripted OpenXR runtime (ws-strafe).
  add_executable(xr_relink_test tests/xr_relink.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(xr_relink_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(xr_relink_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(xr_relink_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(xr_relink_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(xr_relink xr_relink_test NEW_SCRATCH "${_cockpit_mesh}")
  set_tests_properties(xr_relink PROPERTIES TIMEOUT 900) # renders on WARP
  # Cinema and the cold cabin by the game's state, on the same scripted runtime (ws-bodycam).
  add_executable(scene_runtime_test tests/scene_runtime.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(scene_runtime_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(scene_runtime_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(scene_runtime_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(scene_runtime_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  # The sticks before the power is on (ws-stick).
  add_executable(deck_hands_test tests/deck_hands.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(deck_hands_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(deck_hands_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(deck_hands_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(deck_hands_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(deck_hands deck_hands_test NEW_SCRATCH "${_cockpit_mesh}")
  set_tests_properties(deck_hands PROPERTIES TIMEOUT 1800)   # some 1600 pictures on the CPU: 4 minutes alone, 12 beside others
  add_executable(start_sticks_test tests/start_sticks.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(start_sticks_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(start_sticks_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(start_sticks_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(start_sticks_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(start_sticks start_sticks_test NEW_SCRATCH "${_cockpit_mesh}")
  ac6_offline_test(player_options start_sticks_test NEW_SCRATCH "${_cockpit_mesh}" options) # what F7 and F10 did, from VR MENU
  # An AC that was down when its sortie ended, and the cabin of the next one (ws-coop).
  add_executable(coop_down_scene_test tests/coop_down_scene.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(coop_down_scene_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(coop_down_scene_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(coop_down_scene_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(coop_down_scene_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(coop_down_scene coop_down_scene_test NEW_SCRATCH "${_cockpit_mesh}")
  set_tests_properties(coop_down_scene PROPERTIES TIMEOUT 1800) # renders on WARP
  ac6_offline_test(cabin_power_scene coop_down_scene_test NEW_SCRATCH "${_cockpit_mesh}" power) # REBOOT, the pilot's own
  set_tests_properties(cabin_power_scene PROPERTIES TIMEOUT 1800) # renders on WARP
  ac6_offline_test(scene_runtime scene_runtime_test NEW_SCRATCH "${_cockpit_mesh}")
  set_tests_properties(scene_runtime PROPERTIES TIMEOUT 1800) # renders on WARP

  add_executable(solo_trace_test tests/solo_trace.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(solo_trace_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(solo_trace_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(solo_trace_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(solo_trace_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(solo_trace solo_trace_test NEW_SCRATCH "${_cockpit_mesh}")
  set_tests_properties(solo_trace PROPERTIES TIMEOUT 900) # renders on WARP
  # No headset at all: one eye and the HUD into the game's window, the hands on the player's own pad (ws-desktop).
  add_executable(desktop_runtime_test tests/desktop_runtime.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(desktop_runtime_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(desktop_runtime_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(desktop_runtime_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(desktop_runtime_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  ac6_offline_test(desktop_runtime desktop_runtime_test NEW_SCRATCH "${_cockpit_mesh}")
  set_tests_properties(desktop_runtime PROPERTIES TIMEOUT 1800) # renders on WARP
  # Every button of every supported controller through Display to the pad (ws-cabin).
  add_executable(controllers_test tests/controllers.cpp src/xr.cpp src/cockpit.cpp "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
  target_include_directories(controllers_test PRIVATE src "${XR_SDK}/include" "${CMAKE_CURRENT_BINARY_DIR}" "${ER}")
  target_compile_definitions(controllers_test PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_SIMULATED_XR)
  target_compile_options(controllers_test PRIVATE /utf-8 /EHsc)
  target_link_libraries(controllers_test PRIVATE d3d12 dxgi dxguid d3dcompiler)
  foreach(_part RANGE 1 5)
    ac6_offline_test(controllers_${_part} controllers_test NEW_SCRATCH "${_cockpit_mesh}" ${_part}/5)
    set_tests_properties(controllers_${_part} PROPERTIES TIMEOUT 900) # renders on WARP
  endforeach()
  # They open the cabin 1 to 6 times each: its shaders are compiled once and read after that (src/shader_cache.hpp; a file is named after all that the compiler gets).
  foreach(_t deck_hands start_sticks seat_runtime xr_relink scene_runtime solo_trace desktop_runtime controllers_1 controllers_2 controllers_3 controllers_4 controllers_5)
    set_property(TEST ${_t} APPEND PROPERTY ENVIRONMENT "AC6VR_SHADER_CACHE=${CMAKE_CURRENT_BINARY_DIR}/test-shaders")
    set_tests_properties(${_t} PROPERTIES TIMEOUT 1800) # the first time all of them compile, beside each other
  endforeach()
  set_tests_properties(controllers_1 controllers_2 controllers_3 controllers_4 controllers_5 PROPERTIES PROCESSORS 4 COST 400) # strokes of 150 ms in real time: two at once, of the eight
endif()
add_executable(AC6VRSeat WIN32 tests/seat_preview.cpp src/xr.cpp src/cockpit.cpp
    "${CMAKE_CURRENT_BINARY_DIR}/ac6_blit.cpp" "${ER}/log.cpp")
target_include_directories(AC6VRSeat PRIVATE src "${CMAKE_CURRENT_BINARY_DIR}" "${ER}" "${REF_DIR}/reshade/include")
target_compile_definitions(AC6VRSeat PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _CRT_SECURE_NO_WARNINGS AC6VR_FITTING)
target_compile_options(AC6VRSeat PRIVATE /utf-8 /EHsc)
target_link_libraries(AC6VRSeat PRIVATE openxr_loader d3d12 dxgi dxguid d3dcompiler)
# These watch the clock: alone, not beside the ones that take every processor (tools/integrate.ps1 runs six at once).
foreach(_t voice_lobby voice_worker voice_load voice_sortie coop_voice_air coop_line coop_squad_steam marker_sign unseen_rate frame_cost gpu_wait hmd_record steam_pad view_timing paced_runtime midhook_safe)
  if(TEST ${_t})
    set_tests_properties(${_t} PROPERTIES RUN_SERIAL TRUE)
  endif()
endforeach()

# The long tests first, side by side: ctest does not know how long a test takes until it has passed under this name.
foreach(long scene_runtime:690 desktop_runtime:680 solo_trace:611 seat_runtime:452 xr_relink:369 deck_runtime:300)
  string(REPLACE ":" ";" long "${long}")
  list(GET long 0 long_name)
  list(GET long 1 long_cost)
  if(TEST ${long_name})
    set_tests_properties(${long_name} PROPERTIES COST ${long_cost})
  endif()
endforeach()
if(TEST desktop_runtime)
  set_tests_properties(desktop_runtime PROPERTIES RUN_SERIAL FALSE)
endif()
