# The name this fork shows to its readers, kept in this one place.
#
# Upstream reserves "Kobalt" for the original project (README, "Publishing a fork"), so the
# packages of this fork carry another name in their interface. Only what a reader sees
# changes: the interface strings are generated with this name in place of "Kobalt"
# (cmake/strings.cmake), and code that needs the name reads the "app.name" string. The
# library, the folders on the device, the build variables and the widget names stay as
# upstream has them, so its changes keep merging.
set(KOBALT_FORK_APP_NAME "Kobre")

# Strings that keep the original project's name: the notice on About that upstream asks of a
# fork, the credits heading of the original project, and the names of presets that a
# profile may already hold.
set(KOBALT_UPSTREAM_NAME_KEYS
    about.fork_notice
    acknowledgments.group_kobalt
    header_footer.preset.default
    text_presets.example_kobalt)

# The desktop build and the test suites keep upstream's name, which their expectations
# spell out. The device packages carry the fork's.
function(kobalt_app_name result)
    if(KOBALT_TARGET STREQUAL "desktop" OR KOBALT_BUILD_TESTS)
        set(${result} "Kobalt" PARENT_SCOPE)
    else()
        set(${result} "${KOBALT_FORK_APP_NAME}" PARENT_SCOPE)
    endif()
endfunction()
