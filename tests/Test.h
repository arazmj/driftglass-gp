#pragma once

#include <cstdio>
#include <cstdlib>

#define REQUIRE(expression) do { if (!(expression)) { \
    std::fprintf(stderr, "%s:%d: expected %s\n", __FILE__, __LINE__, #expression); \
    std::exit(1); } } while (false)

void lanTests();
