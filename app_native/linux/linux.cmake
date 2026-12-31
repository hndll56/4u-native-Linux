# Desktop Linux (unofficial, modified version).
#   cmake -S app_native -B <build> -G Ninja -DMH4N_DIR=<repo>/mh4n -DCMAKE_PREFIX_PATH=<SDL3 >= 3.4.18>
#   cmake --build <build> --target mh4u-linux mh4u-linux-test mh4u-linux-core-test
#   cmake --install <build> --prefix /usr/local
get_filename_component(mh4u_tools ${MH4N_DIR}/tools ABSOLUTE)

add_library(mh4u_linux_session STATIC ${CMAKE_CURRENT_LIST_DIR}/linux_session.cpp
            ${CMAKE_CURRENT_LIST_DIR}/zero_copy.cpp
            ${CMAKE_CURRENT_LIST_DIR}/core/kv_file.cpp ${CMAKE_CURRENT_LIST_DIR}/core/settings.cpp
            ${CMAKE_CURRENT_LIST_DIR}/core/profiles.cpp ${CMAKE_CURRENT_LIST_DIR}/core/game_source.cpp
            ${CMAKE_CURRENT_LIST_DIR}/core/preparation.cpp ${CMAKE_CURRENT_LIST_DIR}/core/launch.cpp
            ${CMAKE_CURRENT_LIST_DIR}/core/heavenfall.cpp
            ${CMAKE_CURRENT_LIST_DIR}/core/heavenfall_repo.cpp
            ${CMAKE_CURRENT_LIST_DIR}/core/heavenfall_install.cpp ${CMAKE_CURRENT_LIST_DIR}/core/process.cpp
            ${CMAKE_CURRENT_LIST_DIR}/core/installation.cpp
            ${CMAKE_CURRENT_LIST_DIR}/core/file_ops.cpp ${CMAKE_CURRENT_LIST_DIR}/core/python_env.cpp
            ${CMAKE_CURRENT_LIST_DIR}/graphics_pipeline.cpp ${CMAKE_CURRENT_LIST_DIR}/post_fx.cpp
            ${CMAKE_CURRENT_LIST_DIR}/core/game_options.cpp ${CMAKE_CURRENT_LIST_DIR}/core/saves.cpp
            ${CMAKE_CURRENT_LIST_DIR}/vulkan_devices.cpp
            ${CMAKE_CURRENT_LIST_DIR}/display_sync.cpp ${CMAKE_CURRENT_LIST_DIR}/sys_monitor.cpp
            ${CMAKE_CURRENT_LIST_DIR}/crash_handler.cpp
            ${CMAKE_CURRENT_SOURCE_DIR}/vignette.cpp)
target_compile_features(mh4u_linux_session PUBLIC cxx_std_20)
target_compile_options(mh4u_linux_session PRIVATE -Wall -Wextra)
# (Vulkan's structures are written with their leading members only: the rest are zero)
set_source_files_properties(${CMAKE_CURRENT_LIST_DIR}/zero_copy.cpp TARGET_DIRECTORY mh4u_linux_session
                            PROPERTIES COMPILE_OPTIONS -Wno-missing-field-initializers)
target_include_directories(mh4u_linux_session PUBLIC ${CMAKE_CURRENT_LIST_DIR} ${CMAKE_CURRENT_SOURCE_DIR}
                           ${MH4N_DIR}/native/src ${MH4N_DIR}/port/src)
target_link_libraries(mh4u_linux_session PUBLIC mh4n::all mh4n::app SDL3::SDL3 ${CMAKE_DL_LIBS})
target_include_directories(mh4u_linux_session PRIVATE ${MH4N_DIR}/native/third_party/vulkan/include)
# (whole: the session registers its boot step from a static initialiser)
set(session $<LINK_LIBRARY:WHOLE_ARCHIVE,mh4u_linux_session>)

add_executable(mh4u-linux ${CMAKE_CURRENT_LIST_DIR}/linux_main.cpp
               ${CMAKE_CURRENT_LIST_DIR}/linux_ui.cpp
               ${CMAKE_CURRENT_LIST_DIR}/mh4u_theme.cpp
               ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui_backends/imgui_impl_sdlrenderer3.cpp)
target_compile_options(mh4u-linux PRIVATE -Wall -Wextra)
target_include_directories(mh4u-linux PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui_backends)
target_compile_definitions(mh4u-linux PRIVATE MH4U_LINUX_TOOLS_DIR="${mh4u_tools}")
target_compile_definitions(mh4u-linux PRIVATE MH4U_LINUX_VERSION="1.3.0-linux")
target_link_libraries(mh4u-linux PRIVATE ${session} mh4n_imgui)

add_executable(mh4u-linux-test ${CMAKE_CURRENT_LIST_DIR}/tests/linux_session_test.cpp)
target_link_libraries(mh4u-linux-test PRIVATE ${session})

add_executable(mh4u-linux-core-test ${CMAKE_CURRENT_LIST_DIR}/tests/linux_core_test.cpp)
target_link_libraries(mh4u-linux-core-test PRIVATE ${session})

# Linux desktop install targets (XDG / freedesktop conventions)
include(GNUInstallDirs)
set_target_properties(mh4u-linux PROPERTIES INSTALL_RPATH "$ORIGIN/../lib")  # (a bundled SDL3, else the system's)
install(TARGETS mh4u-linux RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
# What build_game.py reads, so an installed program does not need the source tree.
install(DIRECTORY ${MH4N_DIR}/tools ${MH4N_DIR}/config DESTINATION ${CMAKE_INSTALL_DATADIR}/mh4u-linux/mh4n
        PATTERN "__pycache__" EXCLUDE PATTERN "tests" EXCLUDE)
install(FILES ${MH4N_DIR}/port/src/game_shifts.h DESTINATION ${CMAKE_INSTALL_DATADIR}/mh4u-linux/mh4n/port/src)
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE ${CMAKE_CURRENT_SOURCE_DIR}/../ADDITIONAL-TERMS
              ${CMAKE_CURRENT_SOURCE_DIR}/../THIRD_PARTY_NOTICES
        DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/mh4u-linux)
install(FILES ${CMAKE_CURRENT_LIST_DIR}/packaging/org.mh4u.linux.unofficial.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${CMAKE_CURRENT_LIST_DIR}/packaging/org.mh4u.linux.unofficial.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES ${CMAKE_CURRENT_LIST_DIR}/packaging/org.mh4u.linux.unofficial.metainfo.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo)

add_executable(mh4u-heavenfall-repo-test ${CMAKE_CURRENT_LIST_DIR}/tests/heavenfall_repo_test.cpp)
target_link_libraries(mh4u-heavenfall-repo-test PRIVATE ${session})

add_executable(mh4u-heavenfall-install-test ${CMAKE_CURRENT_LIST_DIR}/tests/heavenfall_install_test.cpp)
target_link_libraries(mh4u-heavenfall-install-test PRIVATE ${session})

add_executable(mh4u-postfx-test ${CMAKE_CURRENT_LIST_DIR}/tests/post_fx_test.cpp)
target_link_libraries(mh4u-postfx-test PRIVATE ${session})

add_executable(mh4u-platform-test ${CMAKE_CURRENT_LIST_DIR}/tests/platform_test.cpp)
target_link_libraries(mh4u-platform-test PRIVATE ${session})

add_executable(mh4u-python-env-test ${CMAKE_CURRENT_LIST_DIR}/tests/python_env_test.cpp)
target_link_libraries(mh4u-python-env-test PRIVATE ${session})

add_executable(mh4u-upload-bench ${CMAKE_CURRENT_LIST_DIR}/tests/upload_bench.cpp)
target_link_libraries(mh4u-upload-bench PRIVATE ${session})

add_executable(mh4u-zero-copy-test ${CMAKE_CURRENT_LIST_DIR}/tests/zero_copy_test.cpp)
target_include_directories(mh4u-zero-copy-test PRIVATE ${MH4N_DIR}/native/third_party/vulkan/include)
target_link_libraries(mh4u-zero-copy-test PRIVATE ${session})
