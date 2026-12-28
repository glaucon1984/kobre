// This fork's Kobo releases are named after the upstream version they are built on, with
// "-plugins.<n>" added. The update channels judge the upstream part, and the number orders
// two builds of one upstream version.
#include "hosts/kobo/update/manifest.h"
#include "check.h"

using namespace kobalt;
using namespace kobalt::update;

// Checks which update channels take this fork's Kobo versions and how they are ordered.
int main()
{
    const auto stable = UpdateChannel::Stable, beta = UpdateChannel::Beta,
               nightly = UpdateChannel::Nightly;
    // Upstream's own names are judged as before.
    require(acceptsTag(stable, "v1.0") && !acceptsTag(stable, "v1.0-RC.1")
                    && acceptsTag(beta, "v1.0-RC.1") && acceptsTag(beta, "v1.0-beta.12")
                    && !acceptsTag(beta, "v1.0-nightly.400") && acceptsTag(nightly, "anything"),
            "upstream versions keep their channels");
    // A release candidate with plugins is a release candidate.
    require(acceptsTag(beta, "v1.0-RC.1-plugins.2") && acceptsTag(beta, "v1.0-beta.11-plugins.3")
                    && !acceptsTag(stable, "v1.0-RC.1-plugins.2")
                    && acceptsTag(nightly, "v1.0-RC.1-plugins.2"),
            "Beta takes this fork's candidates, Stable does not");
    // A final release with plugins is a final release.
    require(acceptsTag(stable, "v1.0-plugins.1") && acceptsTag(beta, "v1.1.2-plugins.14")
                    && !acceptsTag(beta, "v1.0-nightly.400-plugins.1"),
            "Stable takes this fork's final releases");
    // Only a genuine beta replaces the Beta feed in an emergency.
    require(acceptsTag(beta, "v1.0-beta.12-plugins.1", true)
                    && !acceptsTag(beta, "v1.0-RC.1-plugins.1", true),
            "the emergency rule reads the upstream part");
    // What is not this fork's suffix stays unknown to Stable and Beta.
    for (const auto *tag :
         { "v1.0-RC.1-plugins.1-test", "v1.0-RC.1-plugins.", "v1.0-RC.1-plugins.0",
           "v1.0-RC.1-plugins.01", "v1.0-plugins.1-plugins.2", "v1.0-RC.1-extra.1" })
        require(!acceptsTag(beta, tag) && !acceptsTag(stable, tag), tag);
    // Order: the upstream version first, then the fork's number.
    require(newerRelease("v1.0-RC.1-plugins.2", "v1.0-RC.1-plugins.1")
                    && !newerRelease("v1.0-RC.1-plugins.1", "v1.0-RC.1-plugins.2")
                    && !newerRelease("v1.0-RC.1-plugins.1", "v1.0-RC.1-plugins.1"),
            "the fork's number orders two builds of one upstream version");
    require(newerRelease("v1.0-plugins.1", "v1.0-RC.1-plugins.9")
                    && newerRelease("v1.0-RC.1-plugins.1", "v1.0-beta.12-plugins.7")
                    && newerRelease("v1.0-RC.1-plugins.1", "v1.0-RC.1")
                    && newerRelease("v1.0-RC.2", "v1.0-RC.1-plugins.5"),
            "the upstream version comes first");
    // Build numbers still decide when both sides have one.
    require(newerPackage("v1.0-RC.1-plugins.2", 537, "v1.0-RC.1-plugins.1", 535)
                    && !newerPackage("v1.0-RC.1-plugins.2", 535, "v1.0-RC.1-plugins.1", 535),
            "build numbers decide between numbered packages");
    return 0;
}
