cmake_minimum_required(VERSION 3.24)
project(GoldSrcAIMapStudio VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(GAMS_VIEWPORT_LAB "Build the experimental GoldSrc viewport comparison editor" OFF)
find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Concurrent Network)
set(GAMS_GODOT_EXECUTABLE "" CACHE FILEPATH "Existing Godot 4 executable for preview and integration tests")

add_library(gams_settings INTERFACE)
target_include_directories(gams_settings INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}")
if(MSVC)
  target_compile_options(gams_settings INTERFACE /W4 /permissive- /utf-8)
  target_compile_definitions(gams_settings INTERFACE NOMINMAX)
else()
  target_compile_options(gams_settings INTERFACE -Wall -Wextra -Wpedantic)
endif()

add_library(gams_project core/project/project.cpp)
add_library(gams_map core/map_core/source.cpp core/map_core/document.cpp core/map_core/draft.cpp
  core/map_core/entity_index.cpp core/map_core/entity_link.cpp core/map_core/brush_edit.cpp core/map_core/brush_mesh.cpp core/map_core/primitive_profile.cpp core/map_core/freehand.cpp core/map_core/map_copy.cpp core/map_core/autosave.cpp
  core/fgd/catalog.cpp core/fgd/bundled_fields.cpp)
add_library(gams_bsp core/bsp_core/visibility.cpp core/bsp_core/bsp.cpp core/bsp_core/scene.cpp)
add_library(gams_wad core/wad_core/archive.cpp core/wad_core/image_texture.cpp core/wad_core/image_pack.cpp)
target_sources(gams_map PRIVATE core/map_core/map_textures.cpp)
target_link_libraries(gams_map PRIVATE gams_wad)
target_link_libraries(gams_wad PUBLIC gams_settings Qt6::Gui)
add_library(gams_mdl core/mdl_core/model.cpp)
add_library(gams_spr core/spr_core/sprite.cpp)
target_link_libraries(gams_spr PUBLIC gams_settings Qt6::Gui)
add_library(gams_assets core/assets/index.cpp core/assets/sky_face.cpp core/assets/wave.cpp)
target_link_libraries(gams_assets PUBLIC gams_map gams_bsp gams_wad gams_mdl gams_spr)
target_link_libraries(gams_mdl PUBLIC gams_settings Qt6::Gui)
target_link_libraries(gams_bsp PUBLIC Qt6::Gui gams_wad)
add_library(gams_preview services/ipc/preview.cpp)
target_link_libraries(gams_preview PUBLIC gams_bsp Qt6::Network)
foreach(target IN ITEMS gams_project gams_map gams_bsp)
  target_link_libraries(${target} PUBLIC gams_settings Qt6::Core)
endforeach()
target_link_libraries(gams_map PUBLIC gams_project Qt6::Gui PRIVATE Qt6::GuiPrivate)
add_library(gams_guidance services/guidance/session.cpp)
target_link_libraries(gams_guidance PUBLIC gams_map)
add_library(gams_inspector services/inspector/inspector.cpp)
target_link_libraries(gams_inspector PUBLIC gams_assets)
add_library(gams_review services/ai/broker.cpp services/ai/explanation.cpp services/ai/repair.cpp
  services/ai/repair_history.cpp services/ai/point_plan.cpp)
target_link_libraries(gams_review PUBLIC gams_inspector)
add_library(gams_reading services/tutorials/reading.cpp services/tutorials/troubleshooting.cpp)
target_link_libraries(gams_reading PUBLIC gams_settings Qt6::Core)
qt_add_resources(gams_reading gams_tutorials PREFIX "/tutorials" BASE "resources/tutorials"
  FILES resources/tutorials/catalog.json resources/tutorials/reading.json)
add_library(gams_qa services/qa/qa.cpp)
target_link_libraries(gams_qa PUBLIC gams_bsp)
add_library(gams_compiler services/compiler/adapter.cpp services/compiler/build.cpp services/compiler/history.cpp services/compiler/map2curve.cpp services/compiler/snapshot.cpp)
target_link_libraries(gams_compiler PUBLIC gams_project gams_map gams_qa gams_assets PRIVATE Qt6::CorePrivate)
target_sources(gams_compiler PRIVATE services/compiler/brush_mdl.cpp services/compiler/mdl_faces.cpp services/compiler/deferred_mdl.cpp)
target_sources(gams_compiler PRIVATE services/compiler/bsp_capacity.cpp services/compiler/carve_seams.cpp services/compiler/bsp_precision.cpp)
target_sources(gams_compiler PRIVATE services/compiler/map_diagnostics.cpp services/compiler/map_leak.cpp services/compiler/sloped_slit.cpp)
target_sources(gams_compiler PRIVATE services/compiler/player_clearance.cpp)
add_library(gams_ui apps/desktop/problem_location.cpp apps/desktop/map_workspace.cpp apps/desktop/window.cpp apps/desktop/editor_window.cpp apps/desktop/compile_options.cpp apps/desktop/compiler_parameters.cpp apps/desktop/compile_profiles.cpp apps/desktop/compile_file_copies.cpp apps/desktop/map_editor.cpp apps/desktop/pattern_dialog.cpp apps/desktop/surface_mapping.cpp apps/desktop/surface_dialog.cpp apps/desktop/brush_stamp.cpp apps/desktop/brush_selection.cpp apps/desktop/brush_clipboard.cpp apps/desktop/brush_rotation.cpp apps/desktop/entity_rotation.cpp apps/desktop/brush_reshape.cpp apps/desktop/selection_curve.cpp apps/desktop/stroke_extension.cpp apps/desktop/selection_curve_panel.cpp apps/desktop/preview_walk.cpp apps/desktop/walk_entities.cpp apps/desktop/walk_lighting.cpp
  apps/desktop/editor_sky.cpp apps/desktop/editor_command_bar.cpp apps/desktop/map_models.cpp apps/desktop/map_reports.cpp apps/desktop/object_properties.cpp apps/desktop/resource_file_dialog.cpp apps/desktop/configuration.cpp apps/desktop/game_textures.cpp apps/desktop/viewport_layout.cpp apps/desktop/map_import.cpp apps/desktop/brush_scene.cpp apps/desktop/editor_materials.cpp apps/desktop/material_browser.cpp apps/desktop/editor_render.cpp apps/desktop/model_browser.cpp apps/desktop/wad_browser.cpp apps/desktop/entity_browser.cpp apps/desktop/entity_studio.cpp
  apps/desktop/map_review.cpp apps/desktop/sprite_browser.cpp apps/desktop/asset_manager.cpp apps/desktop/inspector_view.cpp apps/desktop/explanation_view.cpp apps/desktop/repair_view.cpp apps/desktop/repair_history_view.cpp apps/desktop/point_plan_view.cpp)
target_sources(gams_ui PRIVATE apps/desktop/history_visibility.cpp apps/desktop/manual_search.cpp apps/desktop/ui_language.cpp
  apps/desktop/backup_retention.cpp)
target_sources(gams_ui PRIVATE apps/desktop/entity_graph.cpp apps/desktop/entity_graph_create.cpp
  apps/desktop/entity_graph_copy.cpp apps/desktop/entity_graph_save.cpp)
target_sources(gams_ui PRIVATE apps/desktop/brush_preserving_merge.cpp)
target_sources(gams_ui PRIVATE apps/desktop/bsp_transfer.cpp apps/desktop/bsp_view.cpp apps/desktop/bsp_textures.cpp apps/desktop/bsp_assets.cpp)
target_sources(gams_ui PRIVATE apps/desktop/walk_navigation.cpp)
target_sources(gams_ui PRIVATE apps/desktop/road_seam.cpp)
target_sources(gams_ui PRIVATE apps/desktop/editor_layers.cpp apps/desktop/editor_paths.cpp apps/desktop/editor_layer_tools.cpp)
target_sources(gams_ui PRIVATE apps/desktop/texture_replace_dialog.cpp)
target_sources(gams_ui PRIVATE apps/desktop/zhlt_texture_help.cpp)
target_sources(gams_ui PRIVATE apps/desktop/history_log.cpp)
target_link_libraries(gams_ui PRIVATE Qt6::CorePrivate)
target_sources(gams_ui PRIVATE apps/desktop/mcp_service_dialog.cpp)
target_sources(gams_ui PRIVATE apps/desktop/walk_gpu.cpp apps/desktop/brush_mdl.cpp apps/desktop/convert_mdl.cpp)
target_sources(gams_ui PRIVATE apps/desktop/view_profiler.cpp apps/desktop/view_pacing.cpp apps/desktop/map_memory.cpp apps/desktop/brush_vulkan.cpp apps/desktop/vulkan_shadows.cpp)
target_link_libraries(gams_ui PRIVATE Qt6::GuiPrivate)
find_path(GAMS_VULKAN_HEADERS vulkan/vulkan.h HINTS "$ENV{VULKAN_SDK}/Include" REQUIRED)
target_include_directories(gams_ui SYSTEM PRIVATE "${GAMS_VULKAN_HEADERS}")
get_target_property(qmake_path Qt6::qmake IMPORTED_LOCATION)
get_filename_component(qt_tools_path "${qmake_path}" DIRECTORY)
find_program(GAMS_QSB NAMES qsb HINTS "${qt_tools_path}" REQUIRED)
foreach(stage IN ITEMS brush_vulkan.vert brush_instances.vert brush_vulkan.frag brush_wire.vert brush_wire.frag paint_guide.vert paint_guide.frag view_present.vert view_present.frag view_guides.frag)
  set(source "${CMAKE_CURRENT_SOURCE_DIR}/apps/desktop/${stage}")
  set(shader "${CMAKE_CURRENT_BINARY_DIR}/${stage}.qsb")
  add_custom_command(OUTPUT "${shader}" COMMAND "${GAMS_QSB}" -o "${shader}" "${source}"
    DEPENDS "${source}" "${GAMS_QSB}" VERBATIM)
  list(APPEND vulkan_shaders "${shader}")
endforeach()
# Rebuild the ray-query shader when glslang is installed; SDK-free builds embed the same SPIR-V.
find_program(GAMS_GLSLANG NAMES glslang glslangValidator HINTS "$ENV{VULKAN_SDK}/Bin")
if(GAMS_GLSLANG)
  set(shadow_shader "${CMAKE_CURRENT_BINARY_DIR}/shadow_query.spv")
  add_custom_command(OUTPUT "${shadow_shader}" COMMAND "${GAMS_GLSLANG}" -V --target-env vulkan1.2
    -o "${shadow_shader}" "${CMAKE_CURRENT_SOURCE_DIR}/apps/desktop/shadow_query.comp"
    DEPENDS apps/desktop/shadow_query.comp "${GAMS_GLSLANG}" VERBATIM)
else()
  set(shadow_shader "${CMAKE_CURRENT_SOURCE_DIR}/apps/desktop/shadow_query.spv")
endif()
set_source_files_properties("${shadow_shader}" PROPERTIES QT_RESOURCE_ALIAS "shadow_query.spv")
list(APPEND vulkan_shaders "${shadow_shader}")
qt_add_resources(gams_ui gams_brush_shaders PREFIX "/shaders" BASE "${CMAKE_CURRENT_BINARY_DIR}" FILES ${vulkan_shaders})
target_sources(gams_ui PRIVATE apps/desktop/game_fgd_profiles.cpp apps/desktop/installed_game_models.cpp)
target_sources(gams_ui PRIVATE apps/desktop/game_playtest.cpp)
file(GLOB game_fgd_files CONFIGURE_DEPENDS "resources/fgd/*/*.fgd")
list(FILTER game_fgd_files EXCLUDE REGEX "/Sven Co-op 4[.]8/")
file(GLOB_RECURSE game_fgd_assets CONFIGURE_DEPENDS "resources/fgd/*.mdl" "resources/fgd/*.spr")
qt_add_resources(gams_ui gams_fgd PREFIX "/fgd" BASE "resources/fgd"
  FILES ${game_fgd_files} ${game_fgd_assets} resources/fgd/LICENSE)
qt_add_resources(gams_ui gams_compiler_fgd_zh PREFIX "/fgd-locales" BASE "resources/fgd-locales"
  FILES resources/fgd-locales/zhlt.zh-CN.fgd resources/fgd-locales/sdhlt.zh-CN.fgd)
install(FILES resources/fgd/LICENSE DESTINATION licenses/GoldSrcFGDCollection)
install(FILES resources/fgd-locales/SDHLT-LICENSE.md DESTINATION licenses/SDHLT)
if(WIN32 AND GAMS_VIEWPORT_LAB)
  get_filename_component(windows_kits "[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots;KitsRoot10]" ABSOLUTE)
  file(GLOB sdk_shader_tools "${windows_kits}/bin/*/x64")
  list(SORT sdk_shader_tools COMPARE NATURAL ORDER DESCENDING)
  find_program(GAMS_FXC fxc HINTS ${sdk_shader_tools} REQUIRED)
  foreach(stage IN ITEMS vs ps)
    set(shader_header "${CMAKE_CURRENT_BINARY_DIR}/brush_d3d11_${stage}.h")
    add_custom_command(OUTPUT "${shader_header}" COMMAND "${GAMS_FXC}" /nologo /T ${stage}_4_0
      /E ${stage}Main /O3 /Vn brush_${stage} /Fh "${shader_header}"
      "${CMAKE_CURRENT_SOURCE_DIR}/apps/desktop/brush_d3d11.hlsl" DEPENDS apps/desktop/brush_d3d11.hlsl VERBATIM)
    target_sources(gams_ui PRIVATE "${shader_header}")
  endforeach()
  target_include_directories(gams_ui PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_sources(gams_ui PRIVATE apps/desktop/brush_d3d11.cpp)
  target_link_libraries(gams_ui PRIVATE d3d11)
endif()
qt_add_resources(gams_ui gams_languages PREFIX "/i18n" BASE "resources/i18n" FILES resources/i18n/en.json resources/i18n/ru.json resources/i18n/ja.json resources/i18n/ko.json)
qt_add_resources(gams_ui gams_app_update PREFIX "/updates" BASE "services/updates"
  FILES services/updates/install_app.ps1 services/updates/compilers.json)
qt_add_resources(gams_ui gams_feedback PREFIX "/feedback" BASE "services/feedback" FILES services/feedback/ca.pem)
target_link_libraries(gams_ui PUBLIC gams_compiler gams_preview gams_assets gams_review Qt6::Widgets Qt6::Concurrent)
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  # Let the x86 editor and its UI tests use the full address space available under WoW64.
  target_link_options(gams_ui INTERFACE /LARGEADDRESSAWARE)
endif()
set(manual_files)
foreach(locale IN ITEMS "." en ru ja ko)
  foreach(chapter IN ITEMS getting-started projects objects views materials toolbars compiler shortcuts)
    list(APPEND manual_files "docs/manual/${locale}/${chapter}.md")
  endforeach()
endforeach()
qt_add_resources(gams_ui gams_manual PREFIX "/manual" BASE "docs/manual" FILES ${manual_files})
target_compile_definitions(gams_ui PRIVATE GAMS_DEFAULT_GODOT="${GAMS_GODOT_EXECUTABLE}")
qt_add_executable(gams WIN32 apps/desktop/main.cpp)
if(GAMS_VIEWPORT_LAB)
  target_sources(gams_ui PRIVATE apps/desktop/viewport_diagnostics.cpp apps/desktop/viewport_lab.cpp)
  target_compile_definitions(gams_ui PUBLIC GAMS_VIEWPORT_LAB)
  set_target_properties(gams PROPERTIES OUTPUT_NAME "gams-viewport-test")
  add_custom_command(TARGET gams POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/viewport_lab/Start-Viewport-Test.cmd" "$<TARGET_FILE_DIR:gams>"
    VERBATIM)
endif()
qt_add_resources(gams gams_icon PREFIX "/icons" BASE "resources/icons" FILES resources/icons/gams.png)
if(WIN32)
  target_sources(gams PRIVATE resources/icons/gams.rc)
endif()
set(GAMS_RELEASE_REVISION 27)
set(GAMS_RELEASE_VERSION "${PROJECT_VERSION}-beta.25")
target_sources(gams_compiler PRIVATE services/updates/compiler_install.cpp services/updates/feed.cpp)
target_link_libraries(gams_compiler PRIVATE Qt6::Network)
if(WIN32)
  target_link_libraries(gams_compiler PRIVATE bcrypt)
endif()
target_sources(gams_ui PRIVATE apps/desktop/release_updates.cpp
  apps/desktop/shape_library.cpp apps/desktop/shape_library_dialog.cpp apps/desktop/terrain_variation.cpp
  apps/desktop/passage_editor.cpp
  apps/desktop/road_editor.cpp
  apps/desktop/custom_terrain.cpp
  apps/desktop/entity_library.cpp apps/desktop/entity_kit_assets.cpp apps/desktop/entity_library_dialog.cpp
  apps/desktop/entity_kit_preview.cpp)
target_sources(gams_ui PRIVATE apps/desktop/texture_light_file.cpp apps/desktop/texture_light_dialog.cpp)
target_sources(gams_ui PRIVATE apps/desktop/sound_browser.cpp apps/desktop/sound_output.cpp apps/desktop/sound_range.cpp)
target_sources(gams_ui PRIVATE apps/desktop/sky_browser.cpp apps/desktop/resource_browser.cpp)
target_sources(gams_ui PRIVATE apps/desktop/object_distance.cpp)
target_sources(gams_ui PRIVATE apps/desktop/player_clearance_dialog.cpp)
target_sources(gams_ui PRIVATE apps/desktop/diagnostics.cpp apps/desktop/diagnostic_session.cpp)
target_sources(gams_ui PRIVATE apps/desktop/imported_texture.cpp
                               apps/desktop/entity_guide.cpp apps/desktop/entity_field_help.cpp
                               apps/desktop/fgd_class_field.cpp)
target_sources(gams_ui PRIVATE apps/desktop/door_lesson.cpp apps/desktop/workshop_lessons.cpp apps/desktop/first_map.cpp apps/desktop/door_guidance.cpp apps/desktop/lesson_focus.cpp)
qt_add_resources(gams_ui gams_courses PREFIX "/guidance" BASE "resources/guidance"
  FILES resources/guidance/courses.json)
target_sources(gams_ui PRIVATE apps/desktop/assistant_questions.cpp apps/desktop/map_assistant.cpp apps/desktop/tool_practice.cpp apps/desktop/assistant_follow_up.cpp apps/desktop/assistant_goals.cpp apps/desktop/assistant_review.cpp apps/desktop/tutorial_answer.cpp apps/desktop/build_evidence.cpp
  apps/desktop/map_overview.cpp apps/desktop/trigger_chain.cpp apps/desktop/assistant_diagnosis.cpp apps/desktop/assistant_repair.cpp
  apps/desktop/assistant_structure.cpp
  apps/desktop/assistant_dialogue.cpp apps/desktop/assistant_coach.cpp apps/desktop/basic_operations.cpp
  apps/desktop/lesson_examples.cpp apps/desktop/tutorial_lessons.cpp
  apps/desktop/mountain_join.cpp
  apps/desktop/assistant_stroke.cpp
  apps/desktop/carve_review.cpp
  apps/desktop/interior_texture.cpp
    apps/desktop/tutor_request.cpp apps/desktop/tutor_preview.cpp)
target_sources(gams_ui PRIVATE apps/desktop/tutor_panel.cpp apps/desktop/tutor_checks.cpp)
option(GAMS_LOCAL_TUTOR_MODEL "Enable one-time, user-approved requests to a loopback tutor model" OFF)
option(GAMS_GEMINI_ASSISTANT "Enable opt-in Google Gemini assistant in QA builds" OFF)
option(GAMS_QA_TRACE "Enable the local F3 diagnostic timeline in QA builds" OFF)
if(GAMS_QA_TRACE)
  target_sources(gams_ui PRIVATE apps/desktop/qa_trace.cpp)
  target_compile_definitions(gams_ui PUBLIC GAMS_QA_TRACE GAMS_TRACE_BUILD="${GAMS_RELEASE_VERSION}")
endif()
if(GAMS_LOCAL_TUTOR_MODEL OR GAMS_GEMINI_ASSISTANT)
  target_sources(gams_ui PRIVATE apps/desktop/tutor_model.cpp)
  set_property(SOURCE apps/desktop/assistant_questions.cpp apps/desktop/tutor_preview.cpp
      APPEND PROPERTY COMPILE_DEFINITIONS GAMS_TUTOR_TRANSPORT)
endif()
if(GAMS_LOCAL_TUTOR_MODEL)
  set_property(SOURCE apps/desktop/assistant_questions.cpp apps/desktop/tutor_preview.cpp tests/integration/assistant_questions.cpp
      APPEND PROPERTY COMPILE_DEFINITIONS GAMS_LOCAL_TUTOR_MODEL)
endif()
if(GAMS_GEMINI_ASSISTANT)
  qt_wrap_cpp(gemini_moc apps/desktop/gemini_settings.h)
  target_sources(gams_ui PRIVATE apps/desktop/gemini_settings.cpp ${gemini_moc})
  set_property(SOURCE apps/desktop/configuration.cpp apps/desktop/assistant_questions.cpp
      apps/desktop/map_assistant.cpp apps/desktop/tutor_model.cpp apps/desktop/tutor_preview.cpp
      tests/integration/desktop.cpp tests/integration/assistant_questions.cpp
      APPEND PROPERTY COMPILE_DEFINITIONS GAMS_GEMINI_ASSISTANT)
endif()
qt_add_resources(gams_ui gams_entity_guide PREFIX "/tutorials" BASE "resources/tutorials"
  FILES resources/tutorials/entity_guide.json resources/tutorials/mod_entities.json
        resources/tutorials/entity_fields.zh-CN.json resources/tutorials/lessons.zh-CN.json)
qt_add_resources(gams_ui gams_lessons PREFIX "/lessons" BASE "resources/tutorials"
  FILES resources/tutorials/button-door.map resources/tutorials/door-walk.map resources/tutorials/first-map.map
        resources/tutorials/tool-practice.map resources/tutorials/point-link.map)
qt_add_resources(gams_ui gams_practice_textures PREFIX "/lessons" BASE "tests/fixtures/wad"
  FILES tests/fixtures/wad/workshop.wad)
target_link_libraries(gams_ui PRIVATE gams_reading gams_guidance)
set_source_files_properties(apps/desktop/release_updates.cpp PROPERTIES COMPILE_DEFINITIONS "GAMS_RELEASE_REVISION=${GAMS_RELEASE_REVISION}")
if(WIN32)
  target_link_libraries(gams_map PRIVATE bcrypt)
  target_link_libraries(gams_wad PRIVATE bcrypt)
  target_link_libraries(gams_ui PRIVATE bcrypt xaudio2 ole32 dwmapi)
endif()
target_compile_definitions(gams PRIVATE GAMS_RELEASE_VERSION="${GAMS_RELEASE_VERSION}")
target_link_libraries(gams PRIVATE gams_ui)
install(TARGETS gams RUNTIME DESTINATION bin)
set(GAMS_BUNDLED_SDHLT_DIR "" CACHE PATH "Existing unpacked SDHLT Windows package")
set(GAMS_BUNDLED_HLTOOLS_DIR "" CACHE PATH "Existing unpacked HLTools Windows package")
if(WIN32 AND (GAMS_BUNDLED_SDHLT_DIR OR GAMS_BUNDLED_HLTOOLS_DIR))
  function(gams_bundle_compiler name package)
    if(NOT IS_DIRECTORY "${package}")
      message(FATAL_ERROR "${name} package directory does not exist: ${package}")
    endif()
    file(GLOB_RECURSE files CONFIGURE_DEPENDS RELATIVE "${package}"
      "${package}/*.exe" "${package}/*.dll" "${package}/*.fgd" "${package}/*.wad" "${package}/*.rad"
      "${package}/wad.cfg" "${package}/settings.txt" "${package}/LICENSE*" "${package}/THIRD_PARTY_NOTICES*"
      "${package}/README*")
    if(NOT files MATCHES "[.]exe($|;)")
      message(FATAL_ERROR "${name} package contains no Windows executables: ${package}")
    endif()
    set(commands)
    foreach(file IN LISTS files)
      string(TOLOWER "${file}" lower_file)
      if(lower_file MATCHES "(^|/)sdhlt[.]wad$")
        # SDHLT is visited first. Both families use a single shared WAD.
        if(NOT gams_shared_tool_wad)
          set(gams_shared_tool_wad "${package}/${file}" PARENT_SCOPE)
        endif()
        continue()
      endif()
      get_filename_component(folder "${file}" DIRECTORY)
      set(destination "compiler-toolsets/${name}/${folder}")
      list(APPEND commands
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:gams>/${destination}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${package}/${file}" "$<TARGET_FILE_DIR:gams>/${destination}/")
      install(FILES "${package}/${file}" DESTINATION "bin/${destination}" COMPONENT CompilerToolsets)
    endforeach()
    add_custom_target(gams_bundle_${name} ALL ${commands} VERBATIM)
    add_dependencies(gams gams_bundle_${name})
  endfunction()
  set(gams_shared_tool_wad "")
  if(GAMS_BUNDLED_SDHLT_DIR)
    gams_bundle_compiler(sdhlt "${GAMS_BUNDLED_SDHLT_DIR}")
  endif()
  if(GAMS_BUNDLED_HLTOOLS_DIR)
    gams_bundle_compiler(hltools "${GAMS_BUNDLED_HLTOOLS_DIR}")
  endif()
  if(gams_shared_tool_wad)
    add_custom_target(gams_bundle_tool_wad ALL
      COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:gams>/compiler-toolsets/shared"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${gams_shared_tool_wad}" "$<TARGET_FILE_DIR:gams>/compiler-toolsets/shared/sdhlt.wad"
      VERBATIM)
    add_dependencies(gams gams_bundle_tool_wad)
    install(FILES "${gams_shared_tool_wad}" DESTINATION bin/compiler-toolsets/shared RENAME sdhlt.wad COMPONENT CompilerToolsets)
  endif()
endif()
find_program(DOTNET_EXECUTABLE dotnet REQUIRED)
set(map_import_dir "${CMAKE_CURRENT_BINARY_DIR}/map-import-publish/$<CONFIG>")
add_custom_command(OUTPUT "${map_import_dir}/complete"
  COMMAND "${DOTNET_EXECUTABLE}" publish "${CMAKE_CURRENT_SOURCE_DIR}/services/map_import/Gams.MapImport.csproj"
    -c Release --artifacts-path "${CMAKE_CURRENT_BINARY_DIR}/map-import-obj/$<CONFIG>"
    -o "${map_import_dir}" -p:NuGetAudit=false
  COMMAND ${CMAKE_COMMAND} -E touch "${map_import_dir}/complete"
  DEPENDS services/map_import/Gams.MapImport.csproj services/map_import/Program.cs
    services/map_import/QuakeText.cs services/map_import/LICENSE-Sledge.txt VERBATIM)
add_custom_target(gams_map_import DEPENDS "${map_import_dir}/complete"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${map_import_dir}" "$<TARGET_FILE_DIR:gams>/map-import")
install(DIRECTORY "${map_import_dir}/" DESTINATION bin/map-import PATTERN "complete" EXCLUDE PATTERN "*.pdb" EXCLUDE)
add_dependencies(gams gams_map_import)
add_executable(gams_mcp services/mcp/main.cpp services/mcp/map_tools.cpp)
target_link_libraries(gams_mcp PRIVATE gams_ui gams_reading)
add_dependencies(gams_mcp gams_map_import)
set(mcp_http_dir "${CMAKE_CURRENT_BINARY_DIR}/mcp-http-publish/$<CONFIG>")
add_custom_command(OUTPUT "${mcp_http_dir}/complete"
  COMMAND "${DOTNET_EXECUTABLE}" publish "${CMAKE_CURRENT_SOURCE_DIR}/services/mcp/http/Gams.McpHost.csproj"
    -c Release --artifacts-path "${CMAKE_CURRENT_BINARY_DIR}/mcp-http-obj/$<CONFIG>"
    -o "${mcp_http_dir}" -p:NuGetAudit=false
  COMMAND ${CMAKE_COMMAND} -E touch "${mcp_http_dir}/complete"
  DEPENDS services/mcp/http/Gams.McpHost.csproj services/mcp/http/Program.cs VERBATIM)
add_custom_target(gams_mcp_host DEPENDS "${mcp_http_dir}/complete"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${mcp_http_dir}" "$<TARGET_FILE_DIR:gams>/mcp-http")
add_dependencies(gams gams_mcp gams_mcp_host)
install(TARGETS gams_mcp RUNTIME DESTINATION bin)
install(DIRECTORY "${mcp_http_dir}/" DESTINATION bin/mcp-http PATTERN "complete" EXCLUDE PATTERN "*.pdb" EXCLUDE)
if(WIN32)
  # External stdio clients start the executable without the editor launcher's Qt environment.
  add_custom_command(TARGET gams_mcp POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:gams_mcp> "$<TARGET_FILE_DIR:gams_mcp>"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:gams_mcp>/platforms"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>"
      "$<TARGET_FILE:Qt6::QWindowsIntegrationPlugin>" "$<TARGET_FILE_DIR:gams_mcp>/platforms"
    COMMAND_EXPAND_LISTS VERBATIM)
  install(FILES $<TARGET_RUNTIME_DLLS:gams_mcp> DESTINATION bin)
  install(FILES "$<TARGET_FILE:Qt6::QOffscreenIntegrationPlugin>" "$<TARGET_FILE:Qt6::QWindowsIntegrationPlugin>"
    DESTINATION bin/platforms)
  # Keep the editor's image, TLS and style plugins discoverable beside its local Qt DLLs.
  add_custom_command(TARGET gams POST_BUILD COMMAND "$<TARGET_FILE:Qt6::windeployqt>"
    --no-translations --no-compiler-runtime --no-opengl-sw --no-system-d3d-compiler
    "$<TARGET_FILE:gams>" VERBATIM)
  qt_generate_deploy_app_script(TARGET gams OUTPUT_SCRIPT gams_qt_deploy NO_TRANSLATIONS NO_COMPILER_RUNTIME)
  install(SCRIPT "${gams_qt_deploy}")
endif()
set(preview_project "${CMAKE_CURRENT_SOURCE_DIR}/apps/godot_preview")
add_custom_target(gams_viewer_assets ALL
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${preview_project}" "$<TARGET_FILE_DIR:gams_preview>/godot_preview")
add_dependencies(gams gams_viewer_assets)
install(DIRECTORY "${preview_project}/" DESTINATION bin/godot_preview)

include(CTest)
option(GAMS_VULKAN_PREVIEW "Build the standalone Vulkan geometry viewer" OFF)
if(GAMS_VULKAN_PREVIEW)
  add_subdirectory(apps/vulkan_preview)
endif()
if(BUILD_TESTING)
  find_package(Python3 3.9 REQUIRED COMPONENTS Interpreter)
  find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
  if(EXISTS "${GAMS_GTEST_SOURCE}/CMakeLists.txt")
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    add_subdirectory("${GAMS_GTEST_SOURCE}" googletest EXCLUDE_FROM_ALL)
  else()
    find_package(GTest CONFIG REQUIRED)
  endif()
  if(GAMS_VULKAN_PREVIEW)
    add_executable(gams_vulkan_mesh_tests tests/unit/vulkan_mesh.cpp)
    target_link_libraries(gams_vulkan_mesh_tests PRIVATE gams_vulkan_mesh GTest::gtest_main)
    target_compile_definitions(gams_vulkan_mesh_tests PRIVATE GAMS_ROOM_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/room/room.map")
    add_test(NAME vulkan_preview_mesh COMMAND gams_vulkan_mesh_tests)
    set_tests_properties(vulkan_preview_mesh PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
  endif()
  add_executable(gams_mock_csg tests/fixtures/mock.cpp)
  if(WIN32)
    add_executable(gams_update_tests tests/unit/release_feed.cpp tests/unit/compiler_install.cpp)
    target_sources(gams_update_tests PRIVATE tests/unit/app_install.cpp)
    target_compile_definitions(gams_update_tests PRIVATE APP_INSTALL_SCRIPT="${CMAKE_CURRENT_SOURCE_DIR}/services/updates/install_app.ps1")
    add_dependencies(gams_update_tests gams_mock_csg)
    target_compile_definitions(gams_update_tests PRIVATE MOCK_PROGRAM="$<TARGET_FILE:gams_mock_csg>")
    target_compile_definitions(gams_update_tests PRIVATE GAMS_UPDATE_FIXTURE="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/update-signatures.json")
    target_link_libraries(gams_update_tests PRIVATE gams_compiler Qt6::CorePrivate bcrypt GTest::gtest_main)
    add_test(NAME signed_release_feed COMMAND gams_update_tests)
  endif()
  target_link_libraries(gams_mock_csg PRIVATE gams_map)
  target_compile_definitions(gams_mock_csg PRIVATE GAMS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  foreach(stage IN ITEMS bsp vis rad)
    add_custom_command(TARGET gams_mock_csg POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "$<TARGET_FILE:gams_mock_csg>" "$<TARGET_FILE_DIR:gams_mock_csg>/gams_mock_${stage}${CMAKE_EXECUTABLE_SUFFIX}")
  endforeach()
  add_executable(gams_compat tests/integration/compat.cpp)
  target_link_libraries(gams_compat PRIVATE gams_compiler)
  add_executable(gams_tests tests/unit/bootstrap.cpp tests/unit/adapter.cpp tests/unit/bsp.cpp
    tests/unit/project.cpp tests/unit/qa.cpp tests/unit/p15.cpp tests/unit/entity_qa.cpp
    tests/unit/map_document.cpp tests/unit/entity_studio.cpp tests/unit/map_copy.cpp tests/integration/build.cpp
    tests/integration/build_snapshot.cpp tests/unit/preview.cpp tests/unit/wad.cpp tests/unit/assets_spr.cpp tests/unit/ai_broker.cpp tests/unit/inspector.cpp tests/unit/explanation.cpp tests/unit/repair.cpp tests/unit/batch_repair.cpp tests/unit/repair_history.cpp tests/unit/point_plan.cpp)
  target_link_libraries(gams_tests PRIVATE gams_compiler gams_assets gams_review gams_reading GTest::gtest_main Qt6::CorePrivate)
  if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 4)
    # Match the editor's address space for large synthetic MAP tests under WoW64.
    target_link_options(gams_tests PRIVATE /LARGEADDRESSAWARE)
  endif()
  target_sources(gams_tests PRIVATE tests/unit/tutorial_reading.cpp)
  target_sources(gams_tests PRIVATE tests/unit/guidance.cpp)
  target_link_libraries(gams_tests PRIVATE gams_guidance)
  target_sources(gams_tests PRIVATE tests/unit/terrain_seam.cpp)
  target_sources(gams_tests PRIVATE tests/unit/wave.cpp)
  target_sources(gams_tests PRIVATE tests/unit/sky_box.cpp)
  target_sources(gams_tests PRIVATE tests/unit/player_clearance.cpp)
  target_compile_definitions(gams_tests PRIVATE GAMS_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
  add_executable(gams_ui_tests tests/integration/map_import.cpp tests/integration/editor_layout.cpp tests/integration/walk_entities.cpp tests/integration/entity_link.cpp tests/integration/brush_carve.cpp tests/integration/special_paste.cpp tests/integration/brush_clipboard.cpp tests/integration/brush_selection.cpp tests/integration/brush_stamp.cpp tests/integration/brush_reshape.cpp tests/integration/map_editor.cpp tests/integration/desktop.cpp tests/integration/entity_studio.cpp
    tests/integration/map_copy.cpp tests/integration/history_visibility.cpp tests/integration/snapshot_desktop.cpp tests/integration/mdl.cpp tests/integration/wad_browser.cpp tests/integration/editor_materials.cpp tests/integration/asset_browser.cpp tests/integration/inspector.cpp tests/integration/repair_history.cpp tests/integration/point_plan.cpp)
  add_dependencies(gams_ui_tests gams_map_import)
  target_sources(gams_ui_tests PRIVATE tests/integration/bsp_transfer.cpp tests/integration/view_performance.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/terrain_motion.cpp)
  add_dependencies(gams_ui_tests gams_mcp gams_mcp_host)
  target_sources(gams_ui_tests PRIVATE tests/integration/mcp_service_dialog.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/diagnostics.cpp)
  if(GAMS_QA_TRACE)
    target_sources(gams_ui_tests PRIVATE tests/integration/qa_trace.cpp)
  endif()
  target_sources(gams_ui_tests PRIVATE tests/integration/entity_guide.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/entity_graph_create.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/door_lesson.cpp tests/integration/workshop_lessons.cpp tests/integration/first_map.cpp tests/integration/door_guidance.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/lesson_focus.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/carve_review.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/interior_texture.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/assistant_questions.cpp tests/integration/assistant_follow_up.cpp tests/integration/assistant_goals.cpp tests/integration/assistant_acceptance.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/tutor_panel.cpp)
  add_test(NAME feedback_receiver COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/feedback_receiver.py")
  target_sources(gams_ui_tests PRIVATE tests/integration/history_capacity.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/walk_gpu.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/wad_performance.cpp tests/integration/brush_mdl.cpp)
  target_link_libraries(gams_ui_tests PRIVATE Qt6::CorePrivate)
  target_sources(gams_ui_tests PRIVATE tests/integration/shape_library.cpp tests/integration/entity_library.cpp)
  target_sources(gams_ui_tests PRIVATE tests/integration/sound_browser.cpp)
  if(GAMS_VIEWPORT_LAB)
    target_sources(gams_ui_tests PRIVATE tests/integration/viewport_lab.cpp)
  endif()
  target_sources(gams_ui_tests PRIVATE tests/integration/editor_layers_paths.cpp tests/integration/localized_layout.cpp)
  target_link_libraries(gams_ui_tests PRIVATE gams_ui Qt6::Test GTest::gtest)
  target_compile_definitions(gams_ui_tests PRIVATE GAMS_PYTHON_EXECUTABLE="${Python3_EXECUTABLE}" GAMS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  foreach(target IN ITEMS gams_tests gams_ui_tests)
    add_dependencies(${target} gams_mock_csg)
    target_compile_definitions(${target} PRIVATE MOCK_DIR="$<TARGET_FILE_DIR:gams_mock_csg>")
  endforeach()
  add_test(NAME core_and_pipeline COMMAND gams_tests)
  add_executable(gams_mcp_tests tests/integration/mcp.cpp)
  target_link_libraries(gams_mcp_tests PRIVATE Qt6::Core GTest::gtest_main)
  target_compile_definitions(gams_mcp_tests PRIVATE GAMS_MCP_EXE="$<TARGET_FILE:gams_mcp>")
  add_dependencies(gams_mcp_tests gams_mcp)
  add_test(NAME mcp_stdio COMMAND gams_mcp_tests)
  set_tests_properties(mcp_stdio PROPERTIES TIMEOUT 90)
  add_executable(gams_preview_tests tests/integration/preview.cpp)
  target_link_libraries(gams_preview_tests PRIVATE gams_preview GTest::gtest)
  target_compile_definitions(gams_preview_tests PRIVATE GAMS_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_dependencies(gams_preview_tests gams_viewer_assets)
  if(EXISTS "${GAMS_GODOT_EXECUTABLE}")
    find_package(Python3 QUIET COMPONENTS Interpreter)
    option(GAMS_LEGACY_MOVEMENT_TESTS "Run archived KZ and CS movement calibration suites" OFF)
    if(GAMS_LEGACY_MOVEMENT_TESTS)
    add_test(NAME kz_movement COMMAND "${GAMS_GODOT_EXECUTABLE}" --headless
      --path "$<TARGET_FILE_DIR:gams>/godot_preview" --log-file "${CMAKE_CURRENT_BINARY_DIR}/kz-motion.log"
      --script "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/kz_motion.gd")
    set_tests_properties(kz_movement PROPERTIES TIMEOUT 25 PASS_REGULAR_EXPRESSION "KZ_TESTS_PASSED"
      FAIL_REGULAR_EXPRESSION "SCRIPT ERROR|FAIL ")
    add_test(NAME cs_movement_calibration COMMAND "${GAMS_GODOT_EXECUTABLE}" --headless
      --path "$<TARGET_FILE_DIR:gams>/godot_preview" --log-file "${CMAKE_CURRENT_BINARY_DIR}/calibration.log"
      --script "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/calibration.gd" --
      "${CMAKE_CURRENT_SOURCE_DIR}/tests/reference/cs-pm-100hz.csv")
    set_tests_properties(cs_movement_calibration PROPERTIES TIMEOUT 30 PASS_REGULAR_EXPRESSION "CALIBRATION_PASSED"
      FAIL_REGULAR_EXPRESSION "SCRIPT ERROR|FAIL ")
    endif()
    add_test(NAME bsp_collision_shell COMMAND "${GAMS_GODOT_EXECUTABLE}" --headless
      --path "$<TARGET_FILE_DIR:gams>/godot_preview" --log-file "${CMAKE_CURRENT_BINARY_DIR}/shell.log"
      --script "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/hull_shell.gd")
    set_tests_properties(bsp_collision_shell PROPERTIES TIMEOUT 30 PASS_REGULAR_EXPRESSION "HULL_SHELL_PASSED"
      FAIL_REGULAR_EXPRESSION "SCRIPT ERROR|FAIL ")
    if(Python3_Interpreter_FOUND)
      add_test(NAME godot_protocol_frames COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration/preview_protocol.py" "${GAMS_GODOT_EXECUTABLE}"
        "$<TARGET_FILE_DIR:gams>/godot_preview" "$<TARGET_FILE:gams_preview_tests>")
      set_tests_properties(godot_protocol_frames PROPERTIES TIMEOUT 45)
    endif()
    add_test(NAME godot_preview_ipc COMMAND gams_preview_tests)
    set_tests_properties(godot_preview_ipc PROPERTIES ENVIRONMENT "GAMS_GODOT_EXECUTABLE=${GAMS_GODOT_EXECUTABLE}" TIMEOUT 100)
  endif()
  add_test(NAME desktop_start COMMAND gams --smoke-test)
  add_test(NAME desktop_workflow COMMAND gams_ui_tests)
  if(WIN32)
    # Qt's offscreen platform cannot create the native Vulkan instance used by the main viewport.
    set_tests_properties(desktop_start desktop_workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
  else()
    set_tests_properties(desktop_start desktop_workflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
  endif()
  if(EXISTS "${GAMS_GODOT_EXECUTABLE}")
    set_property(TEST desktop_workflow APPEND PROPERTY ENVIRONMENT "GAMS_GODOT_EXECUTABLE=${GAMS_GODOT_EXECUTABLE}")
  endif()
  set_tests_properties(core_and_pipeline desktop_start PROPERTIES TIMEOUT 90)
  set_tests_properties(desktop_workflow PROPERTIES TIMEOUT 180)
endif()
