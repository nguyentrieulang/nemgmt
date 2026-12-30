#include "testlib.h"

TEST(smoke_true)        { CHECK(1 + 1 == 2); }
TEST(smoke_wait_until)  { int n = 0; CHECK(waitUntil([&]{ return ++n >= 3; }, 100)); }
