#include "test_harness.h"

#include "version.h"

TEST(version, beta_is_found_in_any_case_and_position)
{
    CHECK(quark::IsBetaVersion("v1.0.3-beta"));
    CHECK(quark::IsBetaVersion("v2.0.0-Beta.4"));
    CHECK(quark::IsBetaVersion("BETA"));
    CHECK(quark::IsBetaVersion("v1.1-betafix"));
    CHECK(!quark::IsBetaVersion("v1.0.3"));
    CHECK(!quark::IsBetaVersion("v1.0.3-bet"));
    CHECK(!quark::IsBetaVersion("v1.0-alpha"));
    CHECK(!quark::IsBetaVersion(""));
}
