#include "test.h"

// h3_unit [filter]: runs the tests whose name contains the filter.
int main(int argc, char** argv) { return test::RunAll(argc > 1 ? argv[1] : nullptr) ? 1 : 0; }
