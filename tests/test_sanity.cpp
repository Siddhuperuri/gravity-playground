#include <gtest/gtest.h>

#include "core/version.hpp"

TEST(Sanity, CoreLibraryLinks) {
    EXPECT_STREQ(gravity::version(), "3.0.0");
}
