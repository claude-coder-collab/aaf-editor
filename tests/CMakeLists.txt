include(FetchContent)
FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.16.0
    GIT_SHALLOW TRUE
    SYSTEM
)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)

add_executable(aaf_tests
    cfb/test_builder.cpp
    cfb/test_container.cpp
    cfb/test_corruption.cpp
    cfb/test_fixtures.cpp
    cfb/test_types.cpp
    core/test_auid.cpp
    core/test_document.cpp
    core/test_labels.cpp
    core/test_metamodel.cpp
    core/test_value.cpp
    core/test_writer.cpp
    editor/test_menu_model.cpp
    editor/test_settings.cpp
    ${PROJECT_SOURCE_DIR}/apps/editor/menu_model.cpp
    ${PROJECT_SOURCE_DIR}/apps/editor/settings.cpp
    edit/test_references.cpp
    edit/test_session.cpp
    preview/test_preview.cpp
    rpc/test_file_url.cpp
    rpc/test_media_relink.cpp
    rpc/test_server.cpp
    timeline/test_edit_ops.cpp
    timeline/test_multichannel.cpp
    timeline/test_rendered.cpp
    timeline/test_timeline.cpp
    support/fixtures.cpp
)
target_include_directories(aaf_tests PRIVATE support ${PROJECT_SOURCE_DIR}/apps/editor)
target_link_libraries(aaf_tests PRIVATE aaf::rpc aaf::preview aaf::timeline aaf::project_options Catch2::Catch2WithMain)
target_compile_definitions(aaf_tests PRIVATE AAF_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
catch_discover_tests(aaf_tests)
